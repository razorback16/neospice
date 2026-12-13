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
#include "event/event_op.hpp"
#include "core/analysis_cache.hpp"
#include <cstdlib>
#include "core/newton.hpp"
#include "core/convergence.hpp"
#include "core/neo_solver.hpp"
#include "core/ngspice_vectors.hpp"
#include "core/node_classify.hpp"
#include "core/solver_iface.hpp"
#include "core/topology.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/ltra.hpp"
#include "devices/resistor.hpp"
#include "devices/asrc/asrc_device.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_result.hpp"
#include "event/trace_writer.hpp"
#include "core/ckt_mode.hpp"
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace neospice {

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

static SimOptions direct_attempt_options(const SimOptions& opts) {
    SimOptions direct_opts = opts;
    // NIiter raises any iteration limit below 100 to 100 (niiter.c).
    direct_opts.max_iter = std::max(opts.itl1, 100);
    return direct_opts;
}

// ngspice 47 CKTop (cktop.c:25-110).  `result` and `status` take the last
// attempt; the stage that converged is recorded in `status`.
NewtonResult ckt_op(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                    int firstmode, int continuemode, SimStatus& sim_status,
                    NewtonWorkspace* workspace, int first_iter_mode, int* rc) {
    const int32_t n = ckt.num_vars();
    const int base_mode = firstmode & ~INITF_MASK;
    const SimOptions& o = ckt.options;
    ckt.integrator_ctx.options = &ckt.options;
    NewtonResult result;
    // CKTop's `converged` before OPtran: 1 when no stage ran (cktop.c:47),
    // else the failed stage's error. OPtran replaces it when it runs.
    const bool no_stage = o.noopiter && o.gminsteps < 1 && o.srcsteps < 1;
    int fail_rc = no_stage ? 1 : 103 /* E_ITERLIM */;
    struct RcOut {
        int* out;
        const NewtonResult& result;
        const int& fail_rc;
        ~RcOut() { if (out) *out = result.converged ? 0 : fail_rc; }
    } rc_out{rc, result, fail_rc};

    auto record = [&](ConvergenceMethod method, const char* warning) {
        sim_status.converged = true;
        sim_status.iterations = result.iterations;
        sim_status.convergence_method = method;
        sim_status.residual = result.residual;
        sim_status.worst_node_idx = result.worst_node_idx;
        if (method == ConvergenceMethod::GMIN_STEPPING) sim_status.gmin_steps = 1;
        if (method == ConvergenceMethod::SOURCE_STEPPING) sim_status.source_steps = 1;
        if (warning) sim_status.warnings.push_back(warning);
    };
    // One stage: a numerical exception is a failed stage, as a nonzero
    // return is in CKTop.
    auto attempt = [&](const char* label, auto&& run) {
        try {
            result = run();
        } catch (const std::runtime_error& e) {
            result.converged = false;
            if (o.verbose)
                std::cerr << "[dc] " << label << " threw: " << e.what() << "\n";
        }
        if (o.verbose)
            std::cerr << "[dc] " << label << ": converged=" << result.converged
                      << " iters=" << result.iterations
                      << " residual=" << result.residual << "\n";
        return result.converged;
    };

    // The first NIiter(ckt, iterlim), unless .options noopiter goes
    // directly to gmin stepping.
    ckt.integrator_ctx.mode = firstmode;
    if (!o.noopiter) {
        if (first_iter_mode != -1) ckt.integrator_ctx.mode = first_iter_mode;
        const bool ok = attempt("direct Newton", [&] {
            return workspace
                ? newton_solve(ckt, solver, solution, direct_attempt_options(ckt.options),
                               *workspace)
                : newton_solve(ckt, solver, solution, direct_attempt_options(ckt.options));
        });
        if (ok) {
            record(ConvergenceMethod::DIRECT, nullptr);
            return result;
        }
    } else {
        result = NewtonResult{};
    }

    // Gmin stepping: gminsteps 1 runs dynamic gmin and then, unless the
    // dyngmin variable is set, true gmin; a larger count runs spice3 gmin.
    if (o.gminsteps >= 1) {
        if (o.gminsteps == 1) {
            const bool dynamic_ok = attempt("dynamic gmin stepping", [&] {
                return gmin_stepping(ckt, solver, solution, ckt.options,
                                     firstmode, continuemode);
            });
            // dynamic_gmin leaves CKTdiagGmin = CKTgshunt on every exit
            // (cktop.c:252), and new_gmin runs with it.
            ckt.options.diag_gmin = std::max(ckt.options.gshunt, 0.0);
            if (dynamic_ok) {
                record(ConvergenceMethod::GMIN_STEPPING, "dynamic gmin stepping used");
                return result;
            }
            if (!o.dyngmin && attempt("true gmin stepping", [&] {
                    return true_gmin_stepping(ckt, solver, solution, ckt.options,
                                              firstmode, continuemode);
                })) {
                record(ConvergenceMethod::GMIN_STEPPING, "true gmin stepping used");
                return result;
            }
        } else {
            const bool spice3_ok = attempt("spice3 gmin stepping", [&] {
                return spice3_gmin_stepping(ckt, solver, solution, ckt.options,
                                            firstmode, continuemode);
            });
            // spice3_gmin leaves CKTdiagGmin = CKTgshunt (cktop.c:324).
            ckt.options.diag_gmin = ckt.options.gshunt;
            if (spice3_ok) {
                record(ConvergenceMethod::GMIN_STEPPING, "spice3 gmin stepping used");
                return result;
            }
        }
    }

    // Source stepping: srcsteps 1 runs Gillespie's, a larger count spice3's.
    if (o.srcsteps >= 1) {
        if (o.srcsteps == 1) {
            ckt.integrator_ctx.mode = firstmode;
            if (attempt("source stepping", [&] {
                    return source_stepping(ckt, solver, solution, ckt.options);
                })) {
                record(ConvergenceMethod::SOURCE_STEPPING, "source stepping used");
                return result;
            }
        } else if (attempt("spice3 source stepping", [&] {
                       return spice3_source_stepping(ckt, solver, solution, ckt.options,
                                                     firstmode, continuemode);
                   })) {
            record(ConvergenceMethod::SOURCE_STEPPING, "spice3 source stepping used");
            return result;
        }
    }

    // OPtran; it returns at once when 'optran' has deselected it.  ngspice
    // returns the final accepted transient point directly; a following DC
    // solve could select another basin and so is not inserted here.
    ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
    // A failed OPtran restores the solution and the device states, but not
    // the matrix it factored at every delta down to CKTdelmin (with
    // CKTdelmin = 0, down to a denormal delta and an infinite ag[0]) or the
    // integrator coefficients of its last delta. Keep both as the reference
    // stages before OPtran left them, for the neospice-only aids below.
    // Copying reads the solver only, so OPtran runs exactly as before.
    const IntegratorCtx ctx_before_optran = ckt.integrator_ctx;
    auto* neo_solver = dynamic_cast<NeoSolver*>(&solver);
    std::unique_ptr<NeoSolver> solver_before_optran;
    if (neo_solver && o.optran) solver_before_optran = neo_solver->clone();
    if (attempt("op-transient (OPtran)", [&] {
            return transient_operating_point(ckt, solver, solution, ckt.options, fail_rc);
        })) {
        record(ConvergenceMethod::OP_TRANSIENT, "op-transient (OPtran) used");
        return result;
    }
    // cktop.c:96-99. A selected OPtran fails only with E_TIMESTEP
    // (optran.c:814-821; its CKTtrunc errors and the txl/cpl code 1111 have
    // no neospice counterpart, and its CKTaccept asks for no breakpoint
    // before CKTtime), so the "cause unrecorded"
    // branch (cktop.c:100-101) is not reached; a deselected OPtran returns
    // CKTop's earlier result and prints nothing. Only event runs report
    // ngspice's messages (cli/main.cpp prints their warnings); an analog
    // circuit's status keeps the neospice stages only.
    if (o.optran) {
        fail_rc = 106;  // E_TIMESTEP
        if (ckt.has_event_instances())
            sim_status.warnings.push_back("Error: Transient op failed, timestep too small");
    }

    // Here ngspice 47 reports that the operating point could not be found.
    // The neospice-only aids below are deliberate exceptions to 47: they run
    // only after the whole reference sequence has failed, so a circuit that
    // any reference stage solves never reaches them. They start from the
    // state the reference stages left before OPtran.
    const int optran_fail_mode = ckt.integrator_ctx.mode;
    ckt.integrator_ctx = ctx_before_optran;
    if (solver_before_optran) *neo_solver = std::move(*solver_before_optran);
    std::vector<char> pinned(n, 0);
    for (auto& [node_id, value] : ckt.nodeset) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n) pinned[node_idx] = 1;
    }
    if (!result.converged) {
        if (ckt.options.verbose)
            std::cerr << "[dc] trying gain stepping\n";
        // 5b. Try gain stepping (scales dependent source gains from 0 to 1)
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        try {
            result = gain_stepping(ckt, solver, solution, ckt.options);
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
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        try {
            result = pseudo_transient(ckt, solver, solution, ckt.options);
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
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        try {
            result = transient_operating_point(ckt, solver, solution, ckt.options);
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
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        NewtonResult nc_result;
        try {
            nc_result = newton_solve(ckt, solver, guess,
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
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        try {
            result = variable_gain_homotopy(ckt, solver, solution, ckt.options);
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
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        solver.set_equilibrate(true);
        try {
            result = newton_solve(ckt, solver, solution,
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
        solver.set_equilibrate(false);
        if (result.converged) {
            sim_status.iterations = result.iterations;
            sim_status.residual = result.residual;
            sim_status.worst_node_idx = result.worst_node_idx;
            sim_status.warnings.push_back("matrix equilibration used");
        }
    }
    // Every reference stage returned above when it converged.
    sim_status.neospice_only_aid = result.converged;
    // When the aids fail too, an event circuit's CKTmode is the one 47's
    // failed OPtran left (optran.c:714, 738), which EVTop's trace records.
    if (!result.converged && o.optran && ckt.has_event_instances())
        ckt.integrator_ctx.mode = optran_fail_mode;
    if (!result.converged) {
        sim_status.converged = false;
        sim_status.iterations = result.iterations;
        sim_status.residual = result.residual;
        sim_status.worst_node_idx = result.worst_node_idx;
    }
    return result;
}

// `event_op`: the analysis is .op (DCop), which runs EVTop for a circuit
// with event instances. .sens calls CKTop directly (cktsens.c:174).
static DCResult solve_dc_impl(Circuit& ckt, AnalysisCache* reuse, bool event_op = true) {
    auto t_start = std::chrono::steady_clock::now();
    ckt.clear_operating_point();
    // Invalid model expressions are input errors, not Newton nonconvergence.
    // Evaluate them outside the numerical fallback exception handlers.
    ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();

    // 1. Initial guess: the CKTic start vector (the CKTrhsOld the previous
    // analysis of the job left, zeros for the first, then .nodeset, then
    // .ic, which wins on a node that has both).  newton_solve enforces the
    // nodesets in MODEINITJCT and MODEINITFIX as CKTload does.
    std::vector<double> solution = ckt.job_start_vector();
    seed_nodeset_ic(ckt, solution);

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

    // 3. CKTop(ckt, MODEDCOP|MODEINITJCT, MODEDCOP|MODEINITFLOAT,
    // CKTdcMaxIter) (dcop.c).  A re-solve of a linear circuit whose previous
    // solve converged starts its first NIiter from MODEINITFLOAT.
    const int first_iter_mode =
        (reuse && reuse->dc_ready && ckt.is_linear()) ? (MODEDCOP_BIT | MODEINITFLOAT_BIT) : -1;
    // dcop.c:77 passes CKTmode's MODEUIC on, which a uic transient earlier
    // in the job leaves set.
    const int uic_bit = ckt.job_uic_bit();
    NewtonResult result;
    int event_rc = 0;
    if (event_op && ckt.has_event_instances()) {
        // CKTdoJob runs EVTsetup before the analysis (cktdojob.c:188-205),
        // then DCop's XSPICE branch (dcop.c:60-124).
        event::EventKernel& kernel = *ckt.event_kernel();
        kernel.setup("op");
        // The trace writer's CKTnoncon for the analog_call records (see
        // XspiceHybridDevice::ckt_noncon), while DCop runs.
        auto* writer = dynamic_cast<event::EventTraceWriter*>(kernel.trace_sink());
        struct NonconScope {
            event::EventTraceWriter* writer;
            ~NonconScope() {
                if (writer) writer->set_noncon_source(nullptr);
            }
        } noncon_scope{writer};
        if (writer)
            writer->set_noncon_source([&kernel, &ckt]() {
                return XspiceHybridDevice::ckt_noncon(ckt.device_load_order(),
                                                      kernel.mif().instance);
            });
        const event::EventOpResult evt = event::event_dcop(
            ckt, *solver, solution, uic_bit, sim_status,
            reuse ? reuse->dc_workspace.get() : nullptr);
        result = evt.analog;
        result.converged = evt.rc == event::kOk;
        event_rc = evt.rc;
        ckt.set_job_rhs_old(solution);
        if (!result.converged && !ckt.options.no_throw) {
            // doAnalyses reports E_ITERLIM as "iteration limit reached"
            // (sperror.c:66) and an OPtran E_TIMESTEP with the errMsg OPtran
            // set, CKTtrouble(ckt, "Timestep too small") (optran.c:818).
            throw SimulationError(evt.rc == event::kErrIterLim
                                      ? "DC operating point failed: iteration limit reached"
                                  : evt.rc == event::kErrTimestep
                                      ? "DC operating point failed: Timestep too small"
                                      : "DC operating point failed to converge",
                                  sim_status);
        }
    } else {
        result = ckt_op(ckt, *solver, solution, uic_bit | MODEDCOP_BIT | MODEINITJCT_BIT,
                        uic_bit | MODEDCOP_BIT | MODEINITFLOAT_BIT, sim_status,
                        reuse ? reuse->dc_workspace.get() : nullptr, first_iter_mode);
        ckt.set_job_rhs_old(solution);
        if (!result.converged && !ckt.options.no_throw)
            throw SimulationError("DC operating point failed to converge", sim_status);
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
    auto add_dc_current = [&](int32_t br, const std::string& key) {
        if (br >= 0 && br < n)
            dc_result.branch_currents[key] = solution[br];
    };
    for (const auto& dev : ckt.devices()) {
        if (auto* hybrid = dynamic_cast<const XspiceHybridDevice*>(dev.get())) {
            // Every branch under its full ngspice name, i(auto_dac3#branch_1_0).
            const std::vector<std::string> names = hybrid->branch_vector_names();
            const std::vector<int32_t>& brs = hybrid->adapter().branches();
            for (std::size_t k = 0; k < brs.size() && k < names.size(); ++k)
                add_dc_current(brs[k], "i(" + names[k] + ")");
            continue;
        }
        add_dc_current(dev->branch_index(), dev->branch_current_key());
        if (auto* ltra = dynamic_cast<const LossyTransmissionLine*>(dev.get()))
            for (const auto& [suffix, br] : ltra->published_port_currents())
                add_dc_current(br, ltra->branch_current_key(suffix));
    }

    // Circuits with event instances or XSPICE MIF devices: the ngspice 47
    // vector list in equation order (CKTnodes: the node equations, then the
    // current equations in the order CKTsetup made them, cktmkcur.c/
    // CKTlinkEq), which is the order of the raw file (outitf.c beginPlot/
    // fileInit_pass2). With event instances also the event node values
    // EVTop_save left (evtop.c:211-278).
    if (uses_ngspice_vectors(ckt)) {
        dc_result.ngspice_columns = true;
        for (const NgspiceVector& v : ngspice_vectors(ckt))
            dc_result.columns.push_back({v.name, v.current, solution[v.equation]});
    }
    if (ckt.has_event_instances()) {
        if (event_op) {
            dc_result.events = event::make_event_result(*ckt.event_kernel(), "dcop");
            dc_result.events->rc = event_rc;
        }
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

DCResult solve_dc_without_event_op(Circuit& ckt) { return solve_dc_impl(ckt, nullptr, false); }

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
//
// A translation of DCtrCurv (ngspice 47 src/spicelib/analysis/dctrcurv.c).
// The order of operations matters to devices that keep state:
//
//  - CKTdelta and CKTdeltaOld[0..6] are set to the inner step, CKTorder to 1
//    and CKTtime to 0, so DEVpred's extrapolation factor is 1.
//  - The state vectors are rotated before every point.
//  - The first point, and the first point after an outer source steps, is
//    solved from MODEINITJCT; every later point starts from MODEINITPRED.
//  - Each point gets one NIiter with the ITL2 limit (floored at 100, as
//    NIiter does).  Only if it fails does the full CKTop sequence run, from
//    MODEINITJCT with the ITL1 limit.
//  - After the first point of each inner sweep, state 0 is copied to state 1.
//  - After each point CKTtime becomes the inner sweep value; devices see it
//    while the next point is solved.
//
// Voltage sources, current sources, resistors and the circuit temperature
// can be swept, as in 47.  The sweep coordinate of each point is CKTtime as
// CKTdump writes it: the inner value, in degrees Celsius for TEMP.
// ---------------------------------------------------------------------------

namespace {

constexpr double kCelsiusToKelvin = 273.15;  // CONSTCtoK

enum class SweepKind { Vsource, Isource, Resistor, Temperature };

struct SweepLevel {
    SweepKind kind = SweepKind::Vsource;
    std::string name;
    Device* device = nullptr;
    double start = 0.0;
    double stop = 0.0;
    double step = 0.0;
    double saved = 0.0;        // TRCVvSave
    bool saved_given = false;  // TRCVgSave
};

// inp2dot.c rejects only a zero step.  A step that points away from stop is
// accepted: dctrcurv.c's stop test ends that level before its first point.
void validate_sweep_range(const DCSweepParam& p) {
    if (!std::isfinite(p.start) || !std::isfinite(p.stop) || !std::isfinite(p.step) ||
        p.step == 0.0)
        throw std::invalid_argument("DC sweep requires finite endpoints and a finite nonzero step");
    // ngspice would loop forever on this sweep; neospice rejects it.
    if (p.start + p.step == p.start)
        throw std::invalid_argument("DC sweep step is too small to advance the source value");
}

} // namespace

DCSweepResult solve_dc_sweep(Circuit& ckt, const std::vector<DCSweepParam>& params) {
    event::refuse_event_analysis(ckt, "DC sweep analysis");
    auto t_start = std::chrono::steady_clock::now();
    if (params.empty() || params.size() > 2) {
        throw std::invalid_argument("DC sweep requires one or two sweep parameters");
    }
    // Both levels may name the same source, as in ngspice 47.
    for (const auto& p : params) validate_sweep_range(p);

    const int32_t n         = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();

    // Look the names up in dctrcurv.c's order: resistor, voltage source,
    // current source, then the reserved name TEMP.  params[0] is the inner
    // (fastest) sweep, as TRCVvName[0] is in ngspice.
    std::vector<SweepLevel> levels;
    for (const auto& p : params) {
        SweepLevel level;
        level.name = to_lower(p.source_name);
        level.start = p.start;
        level.stop = p.stop;
        level.step = p.step;
        for (auto& dev : ckt.devices()) {
            if (to_lower(dev->name()) != level.name) continue;
            if (dynamic_cast<Resistor*>(dev.get())) {
                level.kind = SweepKind::Resistor;
                level.device = dev.get();
                break;
            }
        }
        if (!level.device) {
            for (auto& dev : ckt.devices()) {
                if (to_lower(dev->name()) != level.name) continue;
                if (dynamic_cast<VSource*>(dev.get())) {
                    level.kind = SweepKind::Vsource;
                    level.device = dev.get();
                    break;
                }
                if (dynamic_cast<ISource*>(dev.get())) {
                    level.kind = SweepKind::Isource;
                    level.device = dev.get();
                    break;
                }
            }
        }
        if (!level.device) {
            if (level.name != "temp")
                throw std::invalid_argument("DC sweep: source '" + p.source_name + "' not found");
            level.kind = SweepKind::Temperature;
        }
        levels.push_back(level);
    }
    const int nest_level = static_cast<int>(levels.size()) - 1;

    // Swept values live where dctrcurv.c keeps them: VSRCdcValue,
    // ISRCdcValue, RESresist (the nominal resistance) and CKTtemp (kelvin).
    auto value_of = [&](const SweepLevel& level) -> double {
        switch (level.kind) {
        case SweepKind::Vsource:  return static_cast<VSource*>(level.device)->dc_value();
        case SweepKind::Isource:  return static_cast<ISource*>(level.device)->dc_value();
        case SweepKind::Resistor: return static_cast<Resistor*>(level.device)->resistance_nom();
        case SweepKind::Temperature: return ckt.options.temp - kCelsiusToKelvin;
        }
        return 0.0;
    };
    // RESupdate_conduct: the conductance follows the new nominal resistance
    // at the present temperature.
    auto set_resistance = [&](Resistor* r, double value) {
        r->set_value(value);
        r->process_temperature(ckt.options.temp, ckt.options.tnom);
    };
    // CKTtemp (and inp_evaluate_temper) at the new circuit temperature.
    auto set_temperature = [&](double kelvin) {
        ckt.options.temp = kelvin;
        ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
    };
    auto set_start = [&](SweepLevel& level) {
        switch (level.kind) {
        case SweepKind::Vsource:
            static_cast<VSource*>(level.device)->set_dc_value(level.start);
            break;
        case SweepKind::Isource:
            static_cast<ISource*>(level.device)->set_dc_value(level.start);
            break;
        case SweepKind::Resistor:
            set_resistance(static_cast<Resistor*>(level.device), level.start);
            break;
        case SweepKind::Temperature:
            set_temperature(level.start + kCelsiusToKelvin);
            break;
        }
    };

    // CKTtime is what behavioral sources read as TIME (ifeval.c).  Voltage
    // and current sources do not see it: in MODEDC their waveforms are
    // evaluated at time 0 (vsrcload.c, isrcload.c).
    std::vector<ASRCDevice*> asources;
    for (auto& dev : ckt.devices())
        if (auto* bs = dynamic_cast<ASRCDevice*>(dev.get())) asources.push_back(bs);
    struct SourceTime {
        std::vector<ASRCDevice*>& b;
        double saved;
    } saved_time{asources, ckt.integrator_ctx.current_time};
    auto set_ckt_time = [&](double t) {
        ckt.integrator_ctx.current_time = t;
        for (auto* bs : asources) bs->set_time(t);
    };

    // Save the swept quantities and put them back however the sweep ends,
    // as the "all done, lets put everything back" block does.  dctrcurv.c
    // saves each level just before it applies that level's start value, so
    // when both levels name one source the outer level saves the inner start
    // value, and the restore (inner level first) leaves the source there.
    auto save_level = [&](SweepLevel& level) {
        switch (level.kind) {
        case SweepKind::Vsource: {
            auto* vs = static_cast<VSource*>(level.device);
            level.saved = vs->dc_value();
            level.saved_given = vs->dc_given();
            break;
        }
        case SweepKind::Isource: {
            auto* is = static_cast<ISource*>(level.device);
            level.saved = is->dc_value();
            level.saved_given = is->dc_given();
            break;
        }
        case SweepKind::Resistor:
            level.saved = static_cast<Resistor*>(level.device)->resistance_nom();
            break;
        case SweepKind::Temperature:
            level.saved = ckt.options.temp;
            break;
        }
    };
    struct RestoreSweep {
        std::vector<SweepLevel>& levels;
        SourceTime& times;
        Circuit& ckt;
        std::size_t saved_count = 0;  // levels whose value has been saved
        ~RestoreSweep() {
            for (std::size_t k = 0; k < saved_count; ++k) {
                auto& level = levels[k];
                switch (level.kind) {
                case SweepKind::Vsource: {
                    auto* vs = static_cast<VSource*>(level.device);
                    vs->set_dc_value(level.saved);
                    vs->set_dc_given(level.saved_given);
                    break;
                }
                case SweepKind::Isource: {
                    auto* is = static_cast<ISource*>(level.device);
                    is->set_dc_value(level.saved);
                    is->set_dc_given(level.saved_given);
                    break;
                }
                case SweepKind::Resistor: {
                    auto* r = static_cast<Resistor*>(level.device);
                    r->set_value(level.saved);
                    r->process_temperature(ckt.options.temp, ckt.options.tnom);
                    break;
                }
                case SweepKind::Temperature:
                    ckt.options.temp = level.saved;
                    break;
                }
            }
            // ngspice leaves CKTtime at the last sweep value.  neospice's
            // other analyses do not reset source time themselves, so the
            // sweep does not leak its pseudo-time into them.
            ckt.integrator_ctx.current_time = times.saved;
            for (auto* bs : times.b) bs->set_time(times.saved);
            try {
                ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
            } catch (...) {
                // A restore must not throw from a destructor; the next
                // analysis re-applies the temperature and reports errors.
            }
        }
    };
    // Every level was resolved before the first modification (dctrcurv.c's
    // "found" loop); now save each level and apply its start value.
    RestoreSweep restore{levels, saved_time, ckt};

    ckt.integrator_ctx.options = &ckt.options;
    set_ckt_time(0.0);
    IntegratorCtx& ctx = ckt.integrator_ctx;
    ctx.delta = levels[0].step;
    for (int j = 0; j < 7; ++j) ctx.delta_old[j] = ctx.delta;
    ctx.order = 1;
    ctx.mode = MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
    for (auto& level : levels) {
        save_level(level);
        ++restore.saved_count;
        if (level.kind == SweepKind::Vsource)
            static_cast<VSource*>(level.device)->set_dc_given(true);
        else if (level.kind == SweepKind::Isource)
            static_cast<ISource*>(level.device)->set_dc_given(true);
        set_start(level);
    }
    // Invalid model expressions are input errors, not nonconvergence.
    ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);

    // Result: inner sweep variable is the x-axis (ngspice convention)
    DCSweepResult sweep_result;
    sweep_result.sweep_var = to_lower(params.front().source_name);

    auto solver = make_solver(ckt.num_vars(), ckt.is_linear());
    solver->symbolic(ckt.pattern());
    NewtonWorkspace workspace(ckt.pattern());

    // CKTrhsOld at the start: the vector the previous analysis of the job
    // left (zeros for the first).  DC sweep has do_ic set, so CKTic seeds the
    // .nodeset and then the .ic values.  newton_solve enforces the nodesets
    // in MODEINITJCT and MODEINITFIX as CKTload does; .ic is enforced only
    // in MODETRANOP, so here it is a start value only.
    std::vector<double> solution = ckt.job_start_vector();
    seed_nodeset_ic(ckt, solution);

    // Pre-compute extraction slots once (outside sweep loop)
    struct SweepSlot { std::string key; int32_t idx; };
    std::vector<SweepSlot> sv_slots, sc_slots;

    for (int32_t i = 0; i < num_nodes; ++i) {
        if (ckt.is_internal_node(i)) continue;
        sv_slots.push_back({"v(" + to_lower(ckt.node_name(i)) + ")", i});
    }
    auto add_sweep_slot = [&](int32_t br, const std::string& key) {
        if (br >= 0 && br < n)
            sc_slots.push_back({key, br});
    };
    for (const auto& dev : ckt.devices()) {
        if (dynamic_cast<const XspiceHybridDevice*>(dev.get())) continue;
        add_sweep_slot(dev->branch_index(), dev->branch_current_key());
        if (auto* ltra = dynamic_cast<const LossyTransmissionLine*>(dev.get()))
            for (const auto& [suffix, br] : ltra->published_port_currents())
                add_sweep_slot(br, ltra->branch_current_key(suffix));
    }
    // The MIFsetup branches of the XSPICE MIF devices under their raw-file
    // labels: i(<name>), v(<name>#ibranch_<c>_<p>).
    for (const HybridResultVector& hv : hybrid_result_vectors(ckt)) {
        if (hv.voltage)
            sv_slots.push_back({hv.key, hv.equation});
        else
            add_sweep_slot(hv.equation, hv.key);
    }
    // The ngspice 47 vector list (raw-file order and spelling).
    std::vector<NgspiceVector> sweep_vectors;
    if (uses_ngspice_vectors(ckt)) {
        sweep_result.ngspice_columns = true;
        sweep_vectors = ngspice_vectors(ckt);
        for (const NgspiceVector& v : sweep_vectors)
            sweep_result.columns.push_back({v.name, v.current, {}});
    }

    std::vector<std::vector<double>*> sv_ptrs, sc_ptrs;
    for (auto& s : sv_slots)
        sv_ptrs.push_back(&sweep_result.voltages[s.key]);
    for (auto& s : sc_slots)
        sc_ptrs.push_back(&sweep_result.currents[s.key]);

    // Initialize dense arrays for handle-based access
    sweep_result.voltages_dense.resize(num_nodes);
    sweep_result.currents_dense.resize(ckt.devices().size());

    // CKTdump writes CKTrhsOld, the iterate NIiter converged against.
    auto collect_point = [&](double sweep_x) {
        sweep_result.sweep_values.push_back(sweep_x);
        for (std::size_t k = 0; k < sv_slots.size(); ++k)
            sv_ptrs[k]->push_back(solution[sv_slots[k].idx]);
        for (std::size_t k = 0; k < sc_slots.size(); ++k)
            sc_ptrs[k]->push_back(solution[sc_slots[k].idx]);
        for (std::size_t k = 0; k < sweep_vectors.size(); ++k)
            sweep_result.columns[k].values.push_back(solution[sweep_vectors[k].equation]);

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

    // One sweep point: NIiter(ckt, CKTdcTrcvMaxIter), then CKTop on failure.
    auto solve_point = [&]() -> bool {
        SimOptions point_opts = ckt.options;
        point_opts.max_iter = std::max(ckt.options.itl2, 100);
        NewtonResult res;
        try {
            res = newton_solve(ckt, *solver, solution, point_opts, workspace);
        } catch (const std::runtime_error& e) {
            res.converged = false;
            if (ckt.options.verbose)
                std::cerr << "[dc-sweep] Newton threw: " << e.what() << "\n";
        }
        if (res.converged) return true;

        // CKTop(ckt, MODEDCTRANCURVE|MODEINITJCT, MODEDCTRANCURVE|MODEINITFLOAT,
        //       CKTdcMaxIter): a first NIiter from junction initialization,
        // then the gmin, source-stepping and OPtran fallbacks.
        if (ckt.options.verbose)
            std::cerr << "[dc-sweep] ITL2 Newton failed (iters=" << res.iterations
                      << "), running the operating-point sequence\n";
        SimStatus point_status;
        res = ckt_op(ckt, *solver, solution, MODEDCTRANCURVE_BIT | MODEINITJCT_BIT,
                     MODEDCTRANCURVE_BIT | MODEINITFLOAT_BIT, point_status, &workspace);
        if (res.converged) return true;

        SimStatus sweep_fail_status;
        sweep_fail_status.converged = false;
        sweep_fail_status.iterations = res.iterations;
        sweep_fail_status.residual = res.residual;
        sweep_fail_status.worst_node_idx = res.worst_node_idx;
        if (!ckt.options.no_throw) {
            throw SimulationError("DC sweep: convergence failed", sweep_fail_status);
        }
        sweep_result.status = sweep_fail_status;
        return false;
    };

    // dctrcurv.c's stop test: the swept value has passed TRCVvStop by more
    // than 1e3 * DBL_EPSILON (absolute) in the direction of the step.
    auto past_stop = [&](const SweepLevel& level) {
        return std::copysign(1.0, level.step) * (value_of(level) - level.stop) >
               DBL_EPSILON * 1e+03;
    };

    // When both levels name one source, the inner sweep resets the value the
    // outer level steps.  The outer stop test then sees the same value after
    // every inner sweep but the first, unless it ends the sweep at once, and
    // ngspice loops forever.  A repeated value at that test is such a cycle.
    const bool shared_target =
        nest_level == 1 &&
        (levels[0].kind == SweepKind::Temperature
             ? levels[1].kind == SweepKind::Temperature
             : levels[0].device == levels[1].device);
    std::vector<double> outer_values;

    int i = 0;
    bool first_time = true;
    for (;;) {
        if (past_stop(levels[i])) {
            // This level is done: step the next outer one and restart the
            // inner sweep from junction initialization.
            ++i;
            first_time = true;
            ctx.mode = MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
            if (i > nest_level) break;
        } else {
            while (--i >= 0) set_start(levels[i]);

            ckt.rotate_state();

            if (!solve_point()) break;

            ctx.mode = MODEDCTRANCURVE_BIT | MODEINITPRED_BIT;
            const double sweep_x = value_of(levels[0]);
            set_ckt_time(sweep_x);
            collect_point(sweep_x);

            if (first_time) {
                first_time = false;
                if (const int32_t ns = ckt.num_states(); ns > 0)
                    std::copy_n(ckt.state0(), ns, ckt.state1());
            }
            i = 0;
        }

        // nextstep
        SweepLevel& level = levels[i];
        const double before = value_of(level);
        switch (level.kind) {
        case SweepKind::Vsource: {
            auto* vs = static_cast<VSource*>(level.device);
            vs->set_dc_value(vs->dc_value() + level.step);
            break;
        }
        case SweepKind::Isource: {
            auto* is = static_cast<ISource*>(level.device);
            is->set_dc_value(is->dc_value() + level.step);
            break;
        }
        case SweepKind::Resistor: {
            auto* r = static_cast<Resistor*>(level.device);
            set_resistance(r, r->resistance_nom() + level.step);
            break;
        }
        case SweepKind::Temperature:
            ckt.options.temp += level.step;
            break;
        }
        // ngspice would loop forever here; neospice rejects the sweep.
        if (value_of(level) == before)
            throw std::invalid_argument("DC sweep step is too small to advance the source value");
        if (shared_target && i == nest_level && !past_stop(level)) {
            const double value = value_of(level);
            if (std::find(outer_values.begin(), outer_values.end(), value) != outer_values.end())
                throw std::invalid_argument(
                    "DC sweep: both levels sweep '" + level.name +
                    "' and the outer level never reaches its stop value");
            outer_values.push_back(value);
        }
        if (level.kind == SweepKind::Temperature) {
            // The stop test comes first so CKTtemp never sees the step past
            // the end of the sweep.
            if (past_stop(level)) continue;
            set_temperature(ckt.options.temp);
        }
    }

    // DCtrCurv leaves CKTrhsOld at the last point it solved.
    ckt.set_job_rhs_old(solution);

    auto t_end = std::chrono::steady_clock::now();
    sweep_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();

    return sweep_result;
}

} // namespace neospice
