/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(dctran.c / cktop.c) and derive from the earlier SPICE2G6 (1983)
Fortran, tracing to L. Nagel's SPICE, UC Berkeley ERL Memorandum
M382 (1973). The DC operating-point solve with source and GMIN
stepping follows the SPICE3 algorithm.

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/dc.hpp"
#include "core/analysis_cache.hpp"
#include <cstdlib>
#include "core/newton.hpp"
#include "core/convergence.hpp"
#include "core/neo_solver.hpp"
#include "core/node_classify.hpp"
#include "core/solver_iface.hpp"
#include "core/topology.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/ltra.hpp"
#include "core/ckt_mode.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace neospice {

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

// ngspice-compatible branch current key: for hierarchical device names
// (e.g. "x1.ehf"), prefix the element type letter → "i(e.x1.ehf)".
static std::string make_branch_key(const std::string& dname) {
    std::string lower = to_lower(dname);
    auto dot = lower.rfind('.');
    if (dot != std::string::npos && dot + 1 < lower.size()) {
        char type_letter = lower[dot + 1];
        return "i(" + std::string(1, type_letter) + "." + lower + ")";
    }
    return "i(" + lower + ")";
}

static SimOptions direct_attempt_options(const SimOptions& opts) {
    SimOptions direct_opts = opts;
    direct_opts.max_iter = opts.itl1;
    return direct_opts;
}

namespace {
struct DiagonalGminCleanup {
    SimOptions& options;
    // Fallbacks may leave temporary diagonal conductance for a following
    // continuation attempt. Once the whole analysis exits, it must not leak
    // into the next solve, including when an exception exits this function.
    ~DiagonalGminCleanup() { options.diag_gmin = options.gshunt; }
};
} // namespace

static DCResult solve_dc_impl(Circuit& ckt, AnalysisCache* reuse) {
    auto t_start = std::chrono::steady_clock::now();
    DiagonalGminCleanup diagonal_cleanup{ckt.options};
    ckt.clear_operating_point();
    // Invalid model expressions are input errors, not Newton nonconvergence.
    // Evaluate them outside the numerical fallback exception handlers.
    ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();

    // 1. Initial guess: zeros + .nodeset hints; .ic as fallback for unpinned nodes.
    // .nodeset wins when both are set.  .ic lets users rescue hard DC starts
    // (ring oscillators, bistable latches, precharged nodes) where the all-zero
    // seed lands in a region of vanishing MOSFET subthreshold conductance.
    std::vector<double> solution(n, 0.0);
    std::vector<char> pinned(n, 0);
    for (auto& [node_id, value] : ckt.nodeset) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n) {
            solution[node_idx] = value;
            pinned[node_idx] = 1;
        }
    }
    for (auto& [node_id, value] : ckt.ic) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n && !pinned[node_idx]) {
            solution[node_idx] = value;
        }
    }

    // 2. Create solver and perform symbolic analysis
    std::unique_ptr<ISolver> owned_solver;
    ISolver* solver;
    if (reuse) {
        auto policy=solver_env_policy();
        if (!reuse->dc_solver || reuse->dc_policy != policy) {
            reuse->dc_solver=make_solver(ckt.num_vars(),ckt.is_linear());
            reuse->dc_solver->symbolic(ckt.pattern());
            reuse->dc_workspace=std::make_unique<NewtonWorkspace>(ckt.pattern());
            reuse->dc_policy=policy;
            reuse->dc_ready=false;
            ++reuse->statistics.dc_symbolic_analyses;
        }
        solver=reuse->dc_solver.get();
        ++reuse->statistics.dc_runs;
    } else {
        owned_solver=make_solver(ckt.num_vars(),ckt.is_linear());
        owned_solver->symbolic(ckt.pattern());
        solver=owned_solver.get();
    }

    // Publish SimOptions for BSIM4v7Device (and any future state-storing
    // device) via the same integrator_ctx channel used for CKTmode/ag.
    ckt.integrator_ctx.options = &ckt.options;

    // Run topology check and emit diagnostics
    check_topology(ckt);

    // CKTmode bits (ngspice cktdefs.h; mirrored in devices/bsim4v7/bsim4v7_shim.hpp):
    //   MODEDC=0x70 (mask: DCOP|TRANOP|DCTRANCURVE), MODEDCOP=0x10,
    //   MODEINITJCT=0x200, MODEINITFIX=0x400.
    // Plain DC operating point uses MODEDCOP (0x10), NOT the full MODEDC mask.
    // This matters because BSIM4v7's load function checks MODEDCTRANCURVE to
    // decide whether to compute charges; for a plain DC op that bit must be off.

    SimStatus sim_status;

    // 3. Try newton_solve first (initial junction guess mode)
    ckt.integrator_ctx.mode = MODEDCOP_BIT |
        ((reuse && reuse->dc_ready && ckt.is_linear()) ? MODEINITFLOAT_BIT : MODEINITJCT_BIT);
    NewtonResult result;
    try {
        if (reuse)
            result = newton_solve(ckt,*solver,solution,direct_attempt_options(ckt.options),*reuse->dc_workspace);
        else
            result = newton_solve(ckt, *solver, solution, direct_attempt_options(ckt.options));
    } catch (const std::runtime_error& e) {
        result.converged = false;
        if (ckt.options.verbose)
            std::cerr << "[dc] direct Newton threw: " << e.what() << "\n";
    }
    if (result.converged) {
        sim_status.iterations = result.iterations;
        sim_status.residual = result.residual;
        sim_status.worst_node_idx = result.worst_node_idx;

    }
    if (!result.converged) {
        if (ckt.options.verbose)
            std::cerr << "[dc] direct Newton failed (iters=" << result.iterations
                      << " residual=" << result.residual << "), trying dynamic gmin stepping\n";
        try {
            result = gmin_stepping(ckt, *solver, solution, ckt.options,
                                   MODEDCOP_BIT | MODEINITJCT_BIT,
                                   MODEDCOP_BIT | MODEINITFLOAT_BIT);
            if (ckt.options.verbose)
                std::cerr << "[dc] dynamic gmin stepping: converged=" << result.converged
                          << " iters=" << result.iterations
                          << " residual=" << result.residual << "\n";
        } catch (const std::runtime_error& e) {
            result.converged = false;
            if (ckt.options.verbose)
                std::cerr << "[dc] true gmin stepping threw: " << e.what() << "\n";
        }
        if (result.converged) {
            sim_status.iterations = result.iterations;
            sim_status.convergence_method = ConvergenceMethod::GMIN_STEPPING;
            sim_status.residual = result.residual;
            sim_status.worst_node_idx = result.worst_node_idx;
            sim_status.gmin_steps = 1;
            sim_status.warnings.push_back("dynamic gmin stepping used");
        }
        if (!result.converged) {
            if (ckt.options.verbose)
                std::cerr << "[dc] trying true gmin stepping\n";
            try {
                result = true_gmin_stepping(ckt, *solver, solution, ckt.options,
                                            MODEDCOP_BIT | MODEINITJCT_BIT,
                                            MODEDCOP_BIT | MODEINITFLOAT_BIT);
                if (ckt.options.verbose)
                    std::cerr << "[dc] true gmin stepping: converged=" << result.converged
                              << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] gmin stepping threw: " << e.what() << "\n";
            }
            if (result.converged) {
                sim_status.iterations = result.iterations;
                sim_status.convergence_method = ConvergenceMethod::GMIN_STEPPING;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.gmin_steps = 1;
                sim_status.warnings.push_back("true gmin stepping used");
            }
        }
        if (!result.converged) {
            if (ckt.options.verbose)
                std::cerr << "[dc] trying source stepping\n";
            // 5. Try source stepping
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            try {
                result = source_stepping(ckt, *solver, solution, ckt.options);
                if (ckt.options.verbose)
                    std::cerr << "[dc] source stepping: converged=" << result.converged
                              << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] source stepping threw: " << e.what() << "\n";
            }
            if (result.converged) {
                sim_status.iterations = result.iterations;
                sim_status.convergence_method = ConvergenceMethod::SOURCE_STEPPING;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.source_steps = 1;
                sim_status.warnings.push_back("source stepping used");
            }
        }
        if (!result.converged) {
            if (ckt.options.verbose)
                std::cerr << "[dc] trying op-transient (OPtran)\n";
            // Match CKTop ordering exactly: OPtran follows failed source
            // stepping immediately and starts from its last accepted state.
            // Additional neospice-only fallbacks remain available below only
            // if the reference OPtran path itself fails.
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            try {
                result = transient_operating_point(ckt, *solver, solution, ckt.options);
                if (ckt.options.verbose)
                    std::cerr << "[dc] op-transient: converged=" << result.converged
                              << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] op-transient threw: " << e.what() << "\n";
            }
            if (result.converged) {
                // ngspice returns the final accepted transient point directly;
                // a subsequent DC solve can select a different operating-point
                // basin and therefore must not be inserted here.
                sim_status.iterations = result.iterations;
                sim_status.convergence_method = ConvergenceMethod::OP_TRANSIENT;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.warnings.push_back("op-transient (OPtran) used");
            }
        }
        if (!result.converged) {
            if (ckt.options.verbose)
                std::cerr << "[dc] trying gain stepping\n";
            // 5b. Try gain stepping (scales dependent source gains from 0 to 1)
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            try {
                result = gain_stepping(ckt, *solver, solution, ckt.options);
                if (ckt.options.verbose)
                    std::cerr << "[dc] gain stepping: converged=" << result.converged
                              << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] gain stepping threw: " << e.what() << "\n";
            }
            if (result.converged) {
                sim_status.iterations = result.iterations;
                sim_status.convergence_method = ConvergenceMethod::SOURCE_STEPPING;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.source_steps = 1;
                sim_status.warnings.push_back("gain stepping used");
            }
        }
        if (!result.converged) {
            if (ckt.options.verbose)
                std::cerr << "[dc] trying pseudo-transient\n";
            // 6. Try pseudo-transient continuation
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            try {
                result = pseudo_transient(ckt, *solver, solution, ckt.options);
                if (ckt.options.verbose)
                    std::cerr << "[dc] pseudo-transient: converged=" << result.converged
                              << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] pseudo-transient threw: " << e.what() << "\n";
            }
            if (result.converged) {
                sim_status.iterations = result.iterations;
                sim_status.convergence_method = ConvergenceMethod::PSEUDO_TRANSIENT;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.warnings.push_back("pseudo-transient continuation used");
            }
        }
        if (!result.converged) {
            if (ckt.options.verbose)
                std::cerr << "[dc] retrying op-transient from continuation state\n";
            // A failed reference-order OPtran restores its entry state.  Let
            // the inexpensive gain/PTC continuations above provide a new seed,
            // then retry the same physical transient fallback.  This path is
            // reached only after the reference sequence has already failed.
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            try {
                result = transient_operating_point(ckt, *solver, solution, ckt.options);
                if (ckt.options.verbose)
                    std::cerr << "[dc] op-transient retry: converged="
                              << result.converged << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] op-transient retry threw: " << e.what() << "\n";
            }
            if (result.converged) {
                sim_status.iterations = result.iterations;
                sim_status.convergence_method = ConvergenceMethod::OP_TRANSIENT;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.warnings.push_back(
                    "op-transient (continuation-seeded retry) used");
            }
        }
        if (!result.converged) {
            // [3C node-classify fallback] Last resort: retry direct Newton from a
            // physics-informed guess that seeds power-rail nodes to their rail
            // voltages.  Placed AFTER the entire existing cascade (incl. OPtran)
            // so a circuit that converges via any baseline method takes the
            // identical path and is never perturbed — only genuinely-failing
            // circuits reach here.  (Inserting it before the cascade flipped the
            // basin of ~130 op-amp macromodels via stale device limiting-state.)
            if (ckt.options.verbose)
                std::cerr << "[dc] trying node-classification initial guess\n";
            auto guess = compute_initial_guess(ckt);
            for (int32_t i = 0; i < n; ++i)
                if (pinned[i]) guess[i] = solution[i];
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            NewtonResult nc_result;
            try {
                nc_result = newton_solve(ckt, *solver, guess,
                                         direct_attempt_options(ckt.options));
            } catch (const std::runtime_error& e) {
                nc_result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] node-classify Newton threw: " << e.what() << "\n";
            }
            if (nc_result.converged) {
                solution = guess;
                result = nc_result;
                sim_status.iterations = result.iterations;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.warnings.push_back("node-classification initial guess used");
            }
        }
        if (!result.converged) {
            if (ckt.options.verbose)
                std::cerr << "[dc] trying variable-gain homotopy\n";
            // [3B gain-homotopy fallback] Ramp device_gain_fact 0->1 to scale
            // semiconductor-device nonlinearity (MOSFET/BJT) from ~0 (passive
            // network) to full. Distinct from gain stepping (which scales E/G/F/H
            // controlled-source gains via dep_src_fact). Placed after the full
            // cascade so converging circuits are never perturbed.
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            try {
                result = variable_gain_homotopy(ckt, *solver, solution, ckt.options);
                if (ckt.options.verbose)
                    std::cerr << "[dc] variable-gain homotopy: converged=" << result.converged
                              << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] variable-gain homotopy threw: " << e.what() << "\n";
            }
            if (result.converged) {
                sim_status.iterations = result.iterations;
                sim_status.convergence_method = ConvergenceMethod::GAIN_HOMOTOPY;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.warnings.push_back("variable-gain homotopy used");
            }
        }
        if (!result.converged) {
            // [3D equilibration fallback] Last resort: re-run a direct DC Newton
            // with row/column matrix equilibration enabled. Equilibration is OFF
            // for every path above (so converging circuits are bit-identical to
            // the certified baseline); it only ever runs here, after the full
            // cascade has failed. It rescales the Jacobian to power-of-2 row/col
            // norms, cutting the condition number for circuits whose impedances
            // span many decades (e.g. mOhm sense resistors next to 100 MOhm
            // feedback nets) — the ~77 "residual-zero" DC failures.
            if (ckt.options.verbose)
                std::cerr << "[dc] trying matrix equilibration\n";
            ckt.integrator_ctx.mode = MODEDCOP_BIT | MODEINITJCT_BIT;
            solver->set_equilibrate(true);
            try {
                result = newton_solve(ckt, *solver, solution,
                                      direct_attempt_options(ckt.options));
                if (ckt.options.verbose)
                    std::cerr << "[dc] matrix equilibration: converged="
                              << result.converged << " iters=" << result.iterations
                              << " residual=" << result.residual << "\n";
            } catch (const std::runtime_error& e) {
                result.converged = false;
                if (ckt.options.verbose)
                    std::cerr << "[dc] matrix equilibration threw: " << e.what() << "\n";
            }
            solver->set_equilibrate(false);
            if (result.converged) {
                sim_status.iterations = result.iterations;
                sim_status.residual = result.residual;
                sim_status.worst_node_idx = result.worst_node_idx;
                sim_status.warnings.push_back("matrix equilibration used");
            }
        }
        if (!result.converged) {
            // 8. All failed
            sim_status.converged = false;
            sim_status.iterations = result.iterations;
            sim_status.residual = result.residual;
            sim_status.worst_node_idx = result.worst_node_idx;
            if (!ckt.options.no_throw) {
                throw SimulationError("DC operating point failed to converge", sim_status);
            }
            // Fall through to build partial result with converged=false
        }
    }

    // A partial failed solution is useful diagnostic output, but cannot be
    // reused as a valid small-signal bias by AC or another analysis.
    if (sim_status.converged) {
        ckt.set_operating_point(solution);
        std::vector<int32_t> rows, cols;
        if (auto* neo = dynamic_cast<NeoSolver*>(solver);
            neo && neo->pivot_order(rows, cols))
            ckt.set_operating_point_pivots(std::move(rows), std::move(cols));
    }

    // 7. Build DCResult
    DCResult dc_result;

    // Node voltages (skip device-internal nodes)
    for (int32_t i = 0; i < num_nodes; ++i) {
        if (ckt.is_internal_node(i)) continue;
        std::string key = "v(" + to_lower(ckt.node_name(i)) + ")";
        dc_result.node_voltages[key] = solution[i];
    }

    // Branch currents for all devices with MNA branch variables
    auto add_dc_current = [&](int32_t br, const std::string& dname) {
        if (br >= 0 && br < n)
            dc_result.branch_currents[make_branch_key(dname)] = solution[br];
    };
    for (const auto& dev : ckt.devices()) {
        add_dc_current(dev->branch_index(), dev->name());
        if (auto* ltra = dynamic_cast<const LossyTransmissionLine*>(dev.get()))
            for (const auto& [key, br] : ltra->published_port_currents())
                add_dc_current(br, key);
    }

    // Dense node voltage array (ALL nodes, including internal)
    dc_result.node_voltages_dense.assign(num_nodes, 0.0);
    for (int32_t i = 0; i < num_nodes; ++i) {
        dc_result.node_voltages_dense[i] = solution[i];
    }

    // Dense branch current array (indexed by device ordinal)
    dc_result.branch_currents_dense.resize(ckt.devices().size(), 0.0);
    for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
        int32_t br = ckt.devices()[d]->branch_index();
        if (br >= 0 && br < n)
            dc_result.branch_currents_dense[d] = solution[br];
    }

    auto t_end = std::chrono::steady_clock::now();
    sim_status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
    dc_result.status = sim_status;

    return dc_result;
}

DCResult solve_dc(Circuit& ckt) { return solve_dc_impl(ckt,nullptr); }

DCResult re_solve_dc(Circuit& ckt) {
    auto& cache=ckt.analysis_cache();
    try {
        auto result=solve_dc_impl(ckt,&cache);
        cache.dc_ready=result.status.converged;
        if (!cache.dc_ready) cache.dc_solver.reset();
        return result;
    } catch (...) {
        cache.dc_ready=false;
        cache.dc_solver.reset();
        throw;
    }
}

// ---------------------------------------------------------------------------
// DC Sweep
// ---------------------------------------------------------------------------

static std::vector<double> make_sweep_values(double start, double stop, double step) {
    if (!std::isfinite(start) || !std::isfinite(stop) || !std::isfinite(step) || step == 0.0)
        throw std::invalid_argument("DC sweep requires finite endpoints and a finite nonzero step");
    if ((stop > start && step < 0) || (stop < start && step > 0))
        throw std::invalid_argument("DC sweep step points away from stop");
    std::vector<double> vals;
    // Retain the existing endpoint rounding allowance and incremental grid.
    const long double limit = static_cast<long double>(stop) + step * 1e-9L;
    for (double v = start; step > 0 ? v <= limit : v >= limit;) {
        vals.push_back(v);
        if (step > 0 ? v >= stop : v <= stop) break;
        const double next = v + step;
        if (next == v)
            throw std::invalid_argument("DC sweep step is too small to advance the source value");
        v = next;
    }
    return vals;
}

DCSweepResult solve_dc_sweep(Circuit& ckt, const std::vector<DCSweepParam>& params) {
    DiagonalGminCleanup diagonal_cleanup{ckt.options};
    auto t_start = std::chrono::steady_clock::now();
    if (params.empty() || params.size() > 2) {
        throw std::invalid_argument("DC sweep requires one or two sweep parameters");
    }

    const int32_t n         = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();

    // Find source pointers by name (VSource or ISource)
    // ngspice sweeps the first source fastest (inner = params[0]).
    auto find_source = [&](const std::string& name) -> Device* {
        std::string lname = to_lower(name);
        for (auto& dev : ckt.devices()) {
            if (auto* vs = dynamic_cast<VSource*>(dev.get())) {
                if (to_lower(vs->name()) == lname) return vs;
            }
            if (auto* is = dynamic_cast<ISource*>(dev.get())) {
                if (to_lower(is->name()) == lname) return is;
            }
        }
        return nullptr;
    };

    auto get_dc_value = [](Device* dev) -> double {
        if (auto* vs = dynamic_cast<VSource*>(dev)) return vs->dc_value();
        if (auto* is = dynamic_cast<ISource*>(dev)) return is->dc_value();
        return 0.0;
    };

    auto set_dc_value = [](Device* dev, double v) {
        if (auto* vs = dynamic_cast<VSource*>(dev)) vs->set_dc_value(v);
        else if (auto* is = dynamic_cast<ISource*>(dev)) is->set_dc_value(v);
    };

    Device* src0 = find_source(params[0].source_name);
    if (!src0) {
        throw std::invalid_argument("DC sweep: source '" +
                                    params[0].source_name + "' not found");
    }

    Device* src1 = nullptr;
    if (params.size() >= 2) {
        src1 = find_source(params[1].source_name);
        if (!src1) {
            throw std::invalid_argument("DC sweep: source '" +
                                        params[1].source_name + "' not found");
        }
        if (src0 == src1)
            throw std::invalid_argument("DC sweep sources must be distinct");
    }

    // Save original DC values so we can restore them after sweep
    const double orig_val0 = get_dc_value(src0);
    const double orig_val1 = src1 ? get_dc_value(src1) : 0.0;
    struct SourceValueGuard {
        Device* first;
        Device* second;
        double first_value;
        double second_value;
        void (*set)(Device*, double);
        ~SourceValueGuard() {
            set(first, first_value);
            if (second) set(second, second_value);
        }
    } restore_sources{src0, src1, orig_val0, orig_val1, +set_dc_value};

    // Build sweep point lists
    std::vector<double> inner_vals = make_sweep_values(params[0].start,
                                                       params[0].stop,
                                                       params[0].step);
    std::vector<double> outer_vals;
    if (src1) {
        outer_vals = make_sweep_values(params[1].start,
                                      params[1].stop,
                                      params[1].step);
    }

    // Result: inner sweep variable is the x-axis (ngspice convention)
    DCSweepResult sweep_result;
    sweep_result.sweep_var = to_lower(params.front().source_name);

    // Pre-initialise voltage/current vectors
    // Collect node and branch-current names (from a trial DC)
    // We'll build them on the fly as we iterate

    // Solver and initial solution vector
    auto solver = make_solver(ckt.num_vars(), ckt.is_linear());
    solver->symbolic(ckt.pattern());

    ckt.integrator_ctx.options = &ckt.options;

    // DC sweep uses MODEDCTRANCURVE (0x40), NOT the full MODEDC mask.
    // This is the ngspice convention: BSIM4v7's load function checks
    // MODEDCTRANCURVE to decide whether to compute charges during a DC sweep.

    // Initial guess: zeros
    std::vector<double> solution(n, 0.0);
    for (auto& [node_id, value] : ckt.nodeset) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n) solution[node_idx] = value;
    }
    for (auto& [node_id, value] : ckt.ic) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n) solution[node_idx] = value;
    }

    // Pre-compute extraction slots once (outside sweep loop)
    struct SweepSlot { std::string key; int32_t idx; };
    std::vector<SweepSlot> sv_slots, sc_slots;

    for (int32_t i = 0; i < num_nodes; ++i) {
        if (ckt.is_internal_node(i)) continue;
        sv_slots.push_back({"v(" + to_lower(ckt.node_name(i)) + ")", i});
    }
    auto add_sweep_slot = [&](int32_t br, const std::string& dname) {
        if (br >= 0 && br < n)
            sc_slots.push_back({make_branch_key(dname), br});
    };
    for (const auto& dev : ckt.devices()) {
        add_sweep_slot(dev->branch_index(), dev->name());
        if (auto* ltra = dynamic_cast<const LossyTransmissionLine*>(dev.get()))
            for (const auto& [key, br] : ltra->published_port_currents())
                add_sweep_slot(br, key);
    }

    std::vector<std::vector<double>*> sv_ptrs, sc_ptrs;
    for (auto& s : sv_slots)
        sv_ptrs.push_back(&sweep_result.voltages[s.key]);
    for (auto& s : sc_slots)
        sc_ptrs.push_back(&sweep_result.currents[s.key]);

    // Initialize dense arrays for handle-based access
    sweep_result.voltages_dense.resize(num_nodes);
    sweep_result.currents_dense.resize(ckt.devices().size());

    auto collect_point = [&](double sweep_x) {
        sweep_result.sweep_values.push_back(sweep_x);
        for (std::size_t k = 0; k < sv_slots.size(); ++k)
            sv_ptrs[k]->push_back(solution[sv_slots[k].idx]);
        for (std::size_t k = 0; k < sc_slots.size(); ++k)
            sc_ptrs[k]->push_back(solution[sc_slots[k].idx]);

        // Dense node voltage array (ALL nodes, including internal)
        for (int32_t i = 0; i < num_nodes; ++i)
            sweep_result.voltages_dense[i].push_back(solution[i]);
        // Dense branch current array (indexed by device ordinal)
        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            int32_t br = ckt.devices()[d]->branch_index();
            if (br >= 0 && br < n)
                sweep_result.currents_dense[d].push_back(solution[br]);
            else
                sweep_result.currents_dense[d].push_back(0.0);
        }
    };

    // Helper: run Newton at current source settings, using previous solution
    // as warm start. First point uses INITJCT (junction guess); subsequent
    // points use INITFIX so BSIM4 reads from the previous converged state.
    bool first_point = true;
    auto run_newton = [&]() {
        int init_bit = first_point ? MODEINITJCT_BIT : MODEINITFIX_BIT;
        ckt.integrator_ctx.mode = MODEDCTRANCURVE_BIT | init_bit;
        auto res = newton_solve(ckt, *solver, solution, ckt.options);
        if (res.converged) {
            first_point = false;
            return true;
        }
        res = gmin_stepping(ckt, *solver, solution, ckt.options,
                            MODEDCTRANCURVE_BIT | MODEINITJCT_BIT,
                            MODEDCTRANCURVE_BIT | MODEINITFLOAT_BIT);
        if (res.converged) {
            first_point = false;
            return true;
        }
        ckt.integrator_ctx.mode = MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
        res = source_stepping(ckt, *solver, solution, ckt.options);
        if (res.converged) {
            first_point = false;
            return true;
        }
        ckt.integrator_ctx.mode = MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
        res = gain_stepping(ckt, *solver, solution, ckt.options);
        if (res.converged) {
            first_point = false;
            return true;
        }
        ckt.integrator_ctx.mode = MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
        res = pseudo_transient(ckt, *solver, solution, ckt.options);
        if (res.converged) {
            first_point = false;
            return true;
        }
        // Final fallback: OPtran (see solve_dc).  Re-solve one DC Newton from
        // the relaxed final state so device loads reflect a DC operating point.
        ckt.integrator_ctx.mode = MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
        res = transient_operating_point(ckt, *solver, solution, ckt.options);
        if (res.converged) {
            const std::vector<double> op_solution = solution;
            ckt.integrator_ctx.mode = MODEDCTRANCURVE_BIT | MODEINITFIX_BIT;
            auto re = newton_solve(ckt, *solver, solution, ckt.options);
            if (re.converged) res = re;
            else solution = op_solution;
            first_point = false;
            return true;
        }
        // [3B gain-homotopy fallback] last resort: ramp device_gain_fact 0->1
        // (semiconductor nonlinearity). Placed after OPtran so sweep points that
        // converge via any baseline method take the identical path and are never
        // perturbed.
        ckt.integrator_ctx.mode = MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
        res = variable_gain_homotopy(ckt, *solver, solution, ckt.options);
        if (res.converged) {
            first_point = false;
            return true;
        }
        SimStatus sweep_fail_status;
        sweep_fail_status.converged = false;
        sweep_fail_status.residual = res.residual;
        sweep_fail_status.worst_node_idx = res.worst_node_idx;
        if (!ckt.options.no_throw) {
            throw SimulationError("DC sweep: convergence failed", sweep_fail_status);
        }
        sweep_result.status = sweep_fail_status;
        return false;
    };

    if (!src1) {
        // Single-variable sweep
        for (double v : inner_vals) {
            set_dc_value(src0, v);
            if (!run_newton()) break;
            collect_point(v);
        }
    } else {
        // Nested sweep: outer = params[1], inner = params[0].
        for (double vout : outer_vals) {
            set_dc_value(src1, vout);
            for (double vin : inner_vals) {
                set_dc_value(src0, vin);
                if (!run_newton()) break;
                collect_point(vin);
            }
            if (!sweep_result.status.converged) break;
        }
    }

    auto t_end = std::chrono::steady_clock::now();
    sweep_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();

    return sweep_result;
}

} // namespace neospice
