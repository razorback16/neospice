/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(acan.c / cktacload) and derive from the earlier SPICE2G6 (1983)
Fortran, tracing to L. Nagel's SPICE, UC Berkeley ERL Memorandum
M382 (1973).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/ac.hpp"
#include "core/ac_events.hpp"
#include "event/event_op.hpp"
#include "event/event_result.hpp"
#include "core/analysis_cache.hpp"
#include "core/dc.hpp"
#include "core/freq_utils.hpp"
#include "core/frequency_sweep.hpp"
#include "core/newton.hpp"
#include "core/convergence.hpp"
#include "core/neo_solver.hpp"
#include "core/ckt_mode.hpp"
#include "core/ngspice_vectors.hpp"
#include "devices/ltra.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "devices/asrc/asrc_device.hpp"
#include <algorithm>
#include <chrono>
#include <mutex>
#include <optional>
#include <stdexcept>

namespace neospice {

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

static SimOptions direct_attempt_options(const SimOptions& opts) {
    SimOptions direct_opts = opts;
    direct_opts.max_iter = opts.itl1;
    return direct_opts;
}

void require_no_hertz_expressions(const Circuit& ckt, const char* analysis) {
    for (const auto& dev : ckt.devices()) {
        const auto* b = dynamic_cast<const ASRCDevice*>(dev.get());
        if (b && b->uses_hertz())
            throw UnsupportedInputError(
                std::string(analysis) + ": '" + dev->name() +
                "' uses hertz in its expression; re-solving the operating point "
                "at each frequency (ngspice 47 CKTvarHertz) is not supported");
    }
}

void require_ac_loads(const Circuit& ckt, const char* analysis) {
    for (const auto& dev : ckt.devices())
        if (const char* reason = dev->no_ac_load_reason())
            throw UnsupportedInputError(std::string(analysis) + ": '" + dev->name() +
                                        "' is not supported: " + reason);
}

DCResult keepopinfo_operating_point(const Circuit& ckt, const std::vector<double>& rhs_old) {
    // The vectors of solve_dc's DCResult (core/dc.cpp): node voltages
    // without device-internal nodes, branch currents, and for circuits with
    // ngspice 47's vector list the columns in equation order.
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();
    DCResult op;
    for (int32_t i = 0; i < num_nodes; ++i) {
        if (ckt.is_internal_node(i)) continue;
        op.node_voltages["v(" + to_lower(ckt.node_name(i)) + ")"] = rhs_old[i];
    }
    auto add_current = [&](int32_t br, const std::string& key) {
        if (br >= 0 && br < n) op.branch_currents[key] = rhs_old[br];
    };
    for (const auto& dev : ckt.devices()) {
        if (auto* hybrid = dynamic_cast<const XspiceHybridDevice*>(dev.get())) {
            const std::vector<std::string> names = hybrid->branch_vector_names();
            const std::vector<int32_t>& brs = hybrid->adapter().branches();
            for (std::size_t k = 0; k < brs.size() && k < names.size(); ++k)
                add_current(brs[k], "i(" + names[k] + ")");
            continue;
        }
        add_current(dev->branch_index(), dev->branch_current_key());
        for (const auto& [suffix, br] : dev->published_port_currents())
            add_current(br, dev->branch_current_key(suffix));
    }
    if (uses_ngspice_vectors(ckt)) {
        op.ngspice_columns = true;
        for (const NgspiceVector& v : ngspice_vectors(ckt))
            op.columns.push_back({v.name, v.current, rhs_old[v.equation]});
    }
    op.node_voltages_dense.assign(rhs_old.begin(), rhs_old.begin() + num_nodes);
    op.branch_currents_dense.assign(ckt.devices().size(), 0.0);
    for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
        const int32_t br = ckt.devices()[d]->branch_index();
        if (br >= 0 && br < n) op.branch_currents_dense[d] = rhs_old[br];
    }
    op.status.converged = true;
    return op;
}

static ACResult solve_ac_impl(Circuit& ckt, ACMode mode,
                  int npoints, double fstart, double fstop, AnalysisCache* reuse) {
    // re_solve_ac reuses the analog operating point and solvers; the event
    // path always re-runs EVTop (plan decision D5), so it is not offered.
    if (reuse) event::refuse_event_analysis(ckt, "AC analysis");
    // With a hertz-dependent parameter ngspice 47 re-runs the operating
    // point at every frequency (acan.c:239-276), for event circuits with
    // the AC analysis type still set (D5): refused for both kinds.
    require_no_hertz_expressions(ckt, "AC analysis");
    require_ac_loads(ckt, "AC analysis");
    auto t_start = std::chrono::steady_clock::now();
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();

    // ngspice 47 refuses bad sweep parameters in ACsetParm and at the top of
    // ACan, before the operating point runs.
    if (const char* error = frequency_sweep_error(mode, npoints, fstart, fstop))
        throw SimulationError(std::string("AC analysis: ") + error,
                              SimStatus{.converged = false});

    // 1. DC operating point.  If a same-circuit .op just ran, reuse its full
    // MNA vector and only do the small-signal initialization below.
    std::vector<double> dc_solution;
    const bool event_circuit = ckt.has_event_instances();
    std::optional<event::EventResult> events;
    if (event_circuit) {
        // The XSPICE block of ACan (acan.c:118-148, 208-216): EVTop,
        // EVTop_save and the MODEINITSMSIG CKTload, then the AC analysis
        // type. It replaces the analog operating point and the small-signal
        // pass below; the matrices and the frequency loop are shared. An
        // A card makes the circuit nonlinear, so noopac never applies
        // (frontend/inp.c:2022-2052, cktdojob.c:109).
        auto op_solver = make_solver(n, ckt.is_linear());
        op_solver->symbolic(ckt.pattern());
        ckt.continue_job_matrix(*op_solver);
        SimStatus op_status;
        const int op_rc =
            event_small_signal_op(ckt, *op_solver, dc_solution, "ac", op_status);
        ckt.keep_matrix(std::move(op_solver));
        events = event::make_event_result(*ckt.event_kernel(), "ac");
        events->rc = op_rc;
        if (!op_status.converged) {
            ACResult fail_result;
            fail_result.status = op_status;
            fail_result.events = std::move(events);
            return fail_result;
        }
    } else if (ckt.options.noopac && ckt.options.deck_is_linear) {
        // cktdojob.c CKTnoopac: acan.c skips CKTop for a linear deck; the
        // small-signal load runs on the zeroed solution vector.
        dc_solution.assign(n, 0.0);
    } else if (const auto* cached_op = ckt.operating_point();
        !ckt.has_code_model_devices() && cached_op &&
        static_cast<int32_t>(cached_op->size()) == n) {
        // A code model keeps state of its own, so its operating point is
        // always solved again, as ACan does (acan.c:130-133).
        dc_solution = *cached_op;
    } else {
        auto dc = reuse ? re_solve_dc(ckt) : solve_dc(ckt);
        if (!dc.status.converged) {
            ACResult fail_result;
            fail_result.status = dc.status;
            return fail_result;
        }
        const auto* cached = ckt.operating_point();
        if (!cached || static_cast<int32_t>(cached->size()) != n)
            throw std::logic_error("AC analysis: DC operating point cache missing");
        dc_solution = *cached;
    }
    ckt.integrator_ctx.options = &ckt.options;

    // acan.c:155-166: with keepopinfo, CKTdump of CKTrhsOld after the
    // MODEINITSMSIG CKTload, which leaves CKTrhsOld alone. Under noopac
    // CKTop did not run and CKTrhsOld is what the job left (zero for the
    // first analysis).
    std::shared_ptr<const DCResult> keepopinfo_plot;
    if (ckt.options.keepopinfo)
        keepopinfo_plot = std::make_shared<const DCResult>(keepopinfo_operating_point(
            ckt, !event_circuit && ckt.options.noopac && ckt.options.deck_is_linear
                     ? ckt.job_start_vector()
                     : dc_solution));

    // 2. MODEINITSMSIG pass — compute small-signal parameters (capacitances,
    //    transconductances) at the DC operating point.  ngspice runs this
    //    extra evaluation after DC convergence so the state vectors contain
    //    the small-signal values that ac_stamp() reads.
    if (!event_circuit) {
        ckt.integrator_ctx.mode = MODEAC_BIT | MODEINITSMSIG_BIT;

        NumericMatrix smsig_mat(ckt.pattern());
        smsig_mat.clear();

        SmallSignalLoad load(ckt.integrator_ctx, dc_solution);
        if (ckt.has_code_model_devices()) {
            // MIFload acts once per code-model type and once per CKTload.
            for (Device* dev : ckt.device_load_order())
                dev->evaluate(dc_solution, smsig_mat, load.rhs());
        } else {
            for (auto& dev : ckt.devices())
                dev->evaluate(dc_solution, smsig_mat, load.rhs());
        }
        event::publish_small_signal(ckt, false);
    }

    // 3. Build G and C matrices using the DC sparsity pattern
    const auto& pattern = ckt.pattern();
    NumericMatrix G(pattern);
    NumericMatrix C(pattern);
    G.clear();
    C.clear();

    if (event_circuit) {
        // CKTacLoad's order, by device type (cktacld.c): the hybrids'
        // MIFload calls come in the order ngspice 47 makes them.
        for (Device* dev : ckt.device_load_order()) dev->ac_stamp(dc_solution, G, C);
    } else {
        for (auto& dev : ckt.devices()) {
            dev->ac_stamp(dc_solution, G, C);
        }
    }
    ckt.stamp_dead_nodes(G);
    ckt.load_node_shunts(G);

    // 4. Build AC excitation vector (complex RHS)
    std::vector<std::complex<double>> ac_rhs(n, {0.0, 0.0});
    for (auto& dev : ckt.devices()) {
        dev->apply_ac_excitation(ac_rhs, n);
    }

    // 5. Generate frequency points
    auto freqs = generate_frequencies(mode, npoints, fstart, fstop, ckt.options.reltol);
    if (freqs.empty()) {
        throw SimulationError("AC analysis: invalid or empty frequency sweep", SimStatus{.converged = false});
    }

    // 6. Pre-cache G/C value arrays for direct indexing
    const int32_t nnz = pattern.nnz();
    std::vector<double> g_vals(nnz);
    std::vector<double> c_vals(nnz);
    for (int32_t k = 0; k < nnz; ++k) {
        g_vals[k] = G.data()[k];
        c_vals[k] = C.data()[k];
    }

    // 7. Symbolic factorization on n×n pattern (reuse DC pattern)
    std::unique_ptr<ISolver> owned_solver;
    ISolver* ac_solver;
    if (reuse) {
        auto policy=solver_env_policy();
        if (!reuse->ac_solver || reuse->ac_policy != policy) {
            reuse->ac_solver=make_ac_solver(n);
            reuse->ac_policy=policy;
            reuse->ac_solver->symbolic(pattern);
            ckt.continue_operating_point_matrix(*reuse->ac_solver);
            reuse->ac_ready=false;
            ++reuse->statistics.ac_symbolic_analyses;
        }
        ac_solver=reuse->ac_solver.get();
        ++reuse->statistics.ac_runs;
    } else {
        owned_solver=make_ac_solver(n);
        owned_solver->symbolic(pattern);
        ckt.continue_operating_point_matrix(*owned_solver);
        ac_solver=owned_solver.get();
    }

    // 8. Pre-compute result extraction indices (outside frequency loop)
    struct VoltageSlot {
        std::string key;
        int32_t var_idx;
    };
    struct CurrentSlot {
        std::string key;
        int32_t branch_idx;
    };
    std::vector<VoltageSlot> voltage_slots;
    voltage_slots.reserve(num_nodes);
    for (int32_t i = 0; i < num_nodes; ++i) {
        if (ckt.is_internal_node(i)) continue;
        voltage_slots.push_back({"v(" + to_lower(ckt.node_name(i)) + ")", i});
    }
    std::vector<CurrentSlot> current_slots;
    auto add_current = [&](int32_t br, const std::string& key) {
        if (br >= 0 && br < n)
            current_slots.push_back({key, br});
    };
    for (auto& dev : ckt.devices()) {
        if (dynamic_cast<const XspiceHybridDevice*>(dev.get())) continue;
        add_current(dev->branch_index(), dev->branch_current_key());
        for (const auto& [suffix, br] : dev->published_port_currents())
            add_current(br, dev->branch_current_key(suffix));
    }
    // The MIFsetup branches of the XSPICE MIF devices under their raw-file
    // labels: i(<name>), v(<name>#ibranch_<c>_<p>).
    for (const HybridResultVector& hv : hybrid_result_vectors(ckt)) {
        if (hv.voltage)
            voltage_slots.push_back({hv.key, hv.equation});
        else
            add_current(hv.equation, hv.key);
    }

    // Prepare result + cache direct pointers for zero-lookup frequency loop
    ACResult ac_result;
    ac_result.frequency = freqs;
    // The ngspice 47 vector list (raw-file order and spelling).
    std::vector<NgspiceVector> ac_vectors;
    if (uses_ngspice_vectors(ckt)) {
        ac_result.ngspice_columns = true;
        ac_vectors = ngspice_vectors(ckt);
        for (const NgspiceVector& v : ac_vectors)
            ac_result.columns.push_back(
                {v.name, v.current, std::vector<std::complex<double>>(freqs.size())});
    }
    for (auto& vs : voltage_slots)
        ac_result.voltages[vs.key].resize(freqs.size());
    for (auto& cs : current_slots)
        ac_result.currents[cs.key].resize(freqs.size());

    std::vector<std::complex<double>*> v_ptrs, c_ptrs;
    for (auto& vs : voltage_slots)
        v_ptrs.push_back(ac_result.voltages[vs.key].data());
    for (auto& cs : current_slots)
        c_ptrs.push_back(ac_result.currents[cs.key].data());

    // Initialize dense arrays for handle-based access
    ac_result.voltages_dense.resize(num_nodes, std::vector<std::complex<double>>(freqs.size()));
    ac_result.currents_dense.resize(ckt.devices().size(), std::vector<std::complex<double>>(freqs.size()));

    // 9. Complex RHS (copied per frequency)
    std::vector<double> rhs_z(2 * n, 0.0);
    for (int32_t i = 0; i < n; ++i) {
        rhs_z[2 * i]     = ac_rhs[i].real();
        rhs_z[2 * i + 1] = ac_rhs[i].imag();
    }

    // 10. Each thread has a complex Ax array, 2*nnz doubles (interleaved real, imag
    // per NNZ in CSC order), and a right-hand side. A code model keeps a state from
    // one frequency to the next, so its frequencies stay in order on one thread, and
    // only the factorization has more.
    const int threads = ckt.has_code_model_devices() ? 1 : std::max(ckt.options.threads, 1);
    struct Workspace {
        std::vector<double> ax, rhs;
    };
    std::vector<Workspace> workspaces(static_cast<std::size_t>(threads));
    std::mutex device_mutex;  // ac_stamp_freq() is for one thread at a time

    // 11. Frequency sweep
    const auto solve_at = [&](std::size_t fi, ISolver& solver, bool keep_pivots, int thread) {
        auto& [ax, rhs] = workspaces[static_cast<std::size_t>(thread)];
        const double omega = 2.0 * M_PI * freqs[fi];
        ax.resize(2 * static_cast<std::size_t>(nnz));
        for (int32_t k = 0; k < nnz; ++k) {
            ax[2 * k]     = g_vals[k];
            ax[2 * k + 1] = omega * c_vals[k];
        }

        // Per-frequency device stamps (e.g. transmission line cross-port coupling)
        {
            std::lock_guard lock(device_mutex);
            ckt.integrator_ctx.ac_freq = freqs[fi];
            if (ckt.has_code_model_devices()) {
                for (Device* dev : ckt.device_load_order())
                    dev->ac_stamp_freq(omega, ax, nnz, ac_rhs);
            } else {
                for (auto& dev : ckt.devices()) dev->ac_stamp_freq(omega, ax, nnz, ac_rhs);
            }
        }

        if (keep_pivots) {
            if (!solver.refactorize_complex_with_pivots(ax)) return false;
        } else {
            if (fi == 0 && (!reuse || !reuse->ac_ready)) {
                solver.numeric_complex(pattern, ax);
            } else if (solver.refactorize_complex(ax)) {
                solver.numeric_complex(pattern, ax);
            }
            if (reuse) reuse->ac_ready = true;
        }

        rhs = rhs_z;
        solver.solve_complex(rhs);

        for (std::size_t k = 0; k < voltage_slots.size(); ++k) {
            int32_t i = voltage_slots[k].var_idx;
            v_ptrs[k][fi] = {rhs[2*i], rhs[2*i+1]};
        }
        for (std::size_t k = 0; k < current_slots.size(); ++k) {
            int32_t br = current_slots[k].branch_idx;
            c_ptrs[k][fi] = {rhs[2*br], rhs[2*br+1]};
        }
        for (std::size_t k = 0; k < ac_vectors.size(); ++k) {
            const int32_t eq = ac_vectors[k].equation;
            ac_result.columns[k].values[fi] = {rhs[2 * eq], rhs[2 * eq + 1]};
        }

        // Dense node voltage array (ALL nodes, including internal)
        for (int32_t i = 0; i < num_nodes; ++i)
            ac_result.voltages_dense[i][fi] = {rhs[2*i], rhs[2*i+1]};
        // Dense branch current array (indexed by device ordinal)
        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            int32_t br = ckt.devices()[d]->branch_index();
            if (br >= 0 && br < n)
                ac_result.currents_dense[d][fi] = {rhs[2*br], rhs[2*br+1]};
        }
        return true;
    };
    FrequencySweep sweep(*ac_solver, threads, solve_at);
    if (threads == 1) ac_solver->set_threads(ckt.options.threads);
    sweep.run(0, freqs.size());
    ckt.integrator_ctx.ac_freq = freqs.back();

    // NIacIter swaps the solution into CKTrhsOld (niaciter.c:108), so ACan
    // leaves the real part of the last frequency's solution there.
    // The calling thread computed it.
    std::vector<double> rhs_old(static_cast<std::size_t>(n));
    for (int32_t i = 0; i < n; ++i) rhs_old[i] = workspaces[0].rhs[2 * i];
    ckt.set_job_rhs_old(rhs_old);
    if (owned_solver) ckt.keep_matrix(std::move(owned_solver));

    auto t_end = std::chrono::steady_clock::now();
    ac_result.status.converged = true;
    if (event_circuit) ac_result.events = std::move(events);
    ac_result.keepopinfo_plot = std::move(keepopinfo_plot);
    ac_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();

    return ac_result;
}

ACResult solve_ac(Circuit& ckt, ACMode mode, int npoints, double fstart, double fstop) {
    return solve_ac_impl(ckt,mode,npoints,fstart,fstop,nullptr);
}

ACResult re_solve_ac(Circuit& ckt, ACMode mode, int npoints, double fstart, double fstop) {
    auto& cache=ckt.analysis_cache();
    try {
        auto result=solve_ac_impl(ckt,mode,npoints,fstart,fstop,&cache);
        if (!result.status.converged) { cache.ac_solver.reset();cache.ac_ready=false; }
        return result;
    } catch (const std::runtime_error& error) {
        cache.ac_solver.reset();cache.ac_ready=false;
        ACResult failure;
        if (const auto* simulation = dynamic_cast<const SimulationError*>(&error))
            failure.status = simulation->status();
        failure.status.converged = false;
        failure.status.warnings.push_back(error.what());
        if (!ckt.options.no_throw) throw SimulationError(error.what(),failure.status);
        return failure;
    } catch (...) {
        cache.ac_solver.reset();cache.ac_ready=false;
        throw;
    }
}

ACResult solve_ac(Circuit& ckt, ACMode mode,
                  int npoints, double fstart, double fstop,
                  const ACOptions& opts) {
    if (opts.op_from) {
        for (const auto& [key, val] : opts.op_from->node_voltages) {
            if (key.size() > 3 && key.front() == 'v' && key[1] == '(') {
                std::string node_name = key.substr(2, key.size() - 3);
                int32_t idx = ckt.node_index(node_name);
                if (idx >= 0) {
                    ckt.nodeset[NodeId{idx}] = val;
                }
            }
        }
    }
    return solve_ac(ckt, mode, npoints, fstart, fstop);
}

} // namespace neospice
