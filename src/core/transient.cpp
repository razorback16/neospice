/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(dctran.c) and derive from the earlier SPICE2G6 (1983) Fortran,
tracing to L. Nagel's SPICE, UC Berkeley ERL Memorandum M382 (1973).
The CKTmode MODE/INITF state machine and LTE timestep control follow
the SPICE3 transient analysis algorithm.

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/transient.hpp"
#include "core/transient_detail.hpp"
#include "event/event_op.hpp"
#include "core/newton.hpp"
#include "core/convergence.hpp"
#include "core/dc.hpp"
#include "core/neo_solver.hpp"
#include "core/solver_iface.hpp"
#include "core/timestep.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/capacitor.hpp"
#include "devices/inductor.hpp"
#include "devices/vcvs.hpp"
#include "devices/ccvs.hpp"
#include "devices/vcvs_nonlinear.hpp"
#include "devices/xspice_pwl.hpp"
#include "devices/xspice_xfer.hpp"
#include "devices/tline.hpp"
#include "devices/ltra.hpp"
#include "devices/asrc/asrc_device.hpp"
#include "core/ckt_mode.hpp"
#include "core/ngspice_vectors.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iostream>
#include <limits>

namespace neospice {

using namespace tran_detail;

// ===================================================================
// Helper: Compute DC operating point
// ===================================================================
// dctran.c:237: CKTop(ckt, (mode & MODEUIC) | MODETRANOP | MODEINITJCT,
// (mode & MODEUIC) | MODETRANOP | MODEINITFLOAT, CKTdcMaxIter), the same
// sequence as .op.  Returns the converged solution in `solution` and the
// stage in `op_status`; throws SimulationError on failure.
static void compute_dc_operating_point(Circuit& ckt, ISolver& solver,
                                       std::vector<double>& solution,
                                       int& total_newton_iters, bool uic,
                                       SimStatus& op_status) {
    // ngspice 47 CKTic (cktic.c): CKTrhs holds zeros, then each node's
    // .nodeset value, then its .ic value, which wins on a node with both.
    // Without UIC, newton_solve then enforces the nodesets in MODEINITJCT
    // and MODEINITFIX and the .ic values in every MODETRANOP iteration, as
    // CKTload does, so the operating point holds the .ic values. Under
    // MODEUIC it then calls DEVsetic for every device, before the one UIC
    // load below, so device initial conditions not given on the card take
    // their values from these node voltages.
    const int32_t n = ckt.num_vars();
    seed_nodeset_ic(ckt, solution);
    if (uic) {
        std::vector<double> ckt_rhs(static_cast<std::size_t>(n) + 1, 0.0);
        std::copy(solution.begin(), solution.begin() + n, ckt_rhs.begin() + 1);
        for (auto& dev : ckt.devices())
            dev->set_uic_initial_conditions(ckt_rhs.data());
    }

    // The transient initial operating point uses MODETRANOP (0x20), NOT the
    // full MODEDC mask (0x70) or MODEDCOP (0x10).
    const int uic_bit = uic ? MODEUIC_BIT : 0;
    const auto result = ckt_op(ckt, solver, solution,
                               uic_bit | MODETRANOP_BIT | MODEINITJCT_BIT,
                               uic_bit | MODETRANOP_BIT | MODEINITFLOAT_BIT, op_status);
    if (result.converged) {
        total_newton_iters += result.iterations;
        return;
    }
    throw SimulationError("DC operating point failed to converge", op_status);
}


// ===================================================================
// Main entry point: solve_transient
// ===================================================================
double transient_max_step(double tstep, double tstop, double tstart, double tmax,
                          bool nostepsizelimit) {
    // traninit.c:29-34. A TMAX of 0 means it was not given.
    if (tmax != 0.0) return tmax;
    const double span = (tstop - tstart) / 50.0;
    if (tstep < span && !nostepsizelimit) return tstep;
    return span;
}

TransientResult solve_transient(Circuit& ckt, double tstep, double tstop,
                                bool uic, double tstart, double tmax) {
    // A circuit with XSPICE event instances or code-model devices runs the
    // transient with DCtran's XSPICE blocks (core/transient_events.cpp); the
    // loop below is the analog one.
    if (ckt.runs_xspice_blocks())
        return solve_transient_events(ckt, tstep, tstop, uic, tstart, tmax);
    auto t_start = std::chrono::steady_clock::now();
    int total_newton_iters = 0;
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();

    // Publish SimOptions so BSIM4v7Device can read user-configured values.
    ckt.integrator_ctx.options = &ckt.options;
    ckt.integrator_ctx.current_time = 0.0;
    ckt.integrator_ctx.delta = 0.0;
    // dctran.c:317 clears CKTag before the transient operating point.
    ckt.integrator_ctx.ag[0] = ckt.integrator_ctx.ag[1] = 0.0;
    const bool use_gear = (ckt.options.method == "gear");

    // ---------------------------------------------------------------
    // 1. DC operating point
    // ---------------------------------------------------------------
    // Under UIC, ngspice NIiter performs one initial device load and skips
    // the DC solve. Otherwise establish the transient operating point.
    update_source_time(ckt, 0.0);
    ckt.setup_random_sources();
    ckt.optran_breaks.clear();
    ckt.integrator_ctx.ckt_break = true;  // CKTbreak (dctran.c:195)
    ckt.set_job_uic(uic);
    // The operating point starts from the CKTrhsOld the previous analysis of
    // the job left.  Under UIC, NIiter swaps in CKTrhs instead, which CKTic
    // zeroed before seeding the .nodeset and .ic values (cktic.c:22-24,
    // niiter.c:40-46), so that start is zero.
    std::vector<double> solution =
        uic ? std::vector<double>(static_cast<std::size_t>(n), 0.0) : ckt.job_start_vector();
    SimStatus op_status;
    auto dc_solver = make_solver(ckt.num_vars(), ckt.is_linear());
    dc_solver->symbolic(ckt.pattern());
    ckt.continue_job_matrix(*dc_solver);
    // TRANinit (traninit.c:36) sets CKTdelmin = 1e-11 * CKTmaxStep before
    // DCtran calls CKTop, so an OPtran in this operating point stops at that
    // step. Every other analysis runs CKTop with CKTdelmin = 0.
    struct DelminScope {
        IntegratorCtx& ctx;
        ~DelminScope() { ctx.delmin = 0.0; }
    } delmin_scope{ckt.integrator_ctx};
    ckt.integrator_ctx.delmin =
        transient_max_step(tstep, tstop, tstart, tmax, ckt.options.nostepsizelimit) *
        kMinTimeStepRatio;
    try {
        compute_dc_operating_point(ckt, *dc_solver, solution, total_newton_iters, uic,
                                   op_status);
        ckt.integrator_ctx.delmin = 0.0;
    } catch (const SimulationError& e) {
        if (!ckt.options.no_throw) throw;
        TransientResult fail_result;
        fail_result.status = e.status();
        auto t_end = std::chrono::steady_clock::now();
        fail_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
        return fail_result;
    }

    auto solver = make_transient_solver(ckt.num_vars(), ckt.is_linear());
    solver->symbolic(ckt.pattern());
    // DCtran goes on with the matrix the operating point left.
    if (auto* neo = dynamic_cast<NeoSolver*>(solver.get()))
        if (const auto* op_neo = dynamic_cast<const NeoSolver*>(dc_solver.get()))
            neo->continue_from(*op_neo);
    NewtonWorkspace newton_workspace(ckt.pattern());
    newton_workspace.track_residual = false;

    // Cache typed device pointers (one-time cost, eliminates per-step dynamic_cast)
    CachedDevicePtrs cached;
    cached.build(ckt);

    if (ckt.options.verbose) {
        std::cerr << "[tran] DC OP done" << (uic ? " (UIC)" : "") << ". Checking for large values:\n";
        for (int32_t i = 0; i < num_nodes; ++i) {
            if (std::abs(solution[i]) > 100.0)
                std::cerr << "  " << ckt.node_name(i) << " = " << solution[i] << "\n";
        }
    }

    // ---------------------------------------------------------------
    // 2. Prepare result storage
    // ---------------------------------------------------------------
    TransientResult tran_result;
    // The operating-point stage and its notes lead the run's status.
    tran_result.status.convergence_method = op_status.convergence_method;
    tran_result.status.gmin_steps = op_status.gmin_steps;
    tran_result.status.source_steps = op_status.source_steps;
    tran_result.status.warnings = op_status.warnings;
    auto slots = build_extraction_slots(ckt, num_nodes, n);
    // Circuits with XSPICE MIF devices: the ngspice 47 vector list (raw-file
    // order and spelling, core/ngspice_vectors.hpp).
    std::vector<NgspiceVector> vectors;
    if (uses_ngspice_vectors(ckt)) {
        tran_result.ngspice_columns = true;
        vectors = ngspice_vectors(ckt);
        for (const NgspiceVector& v : vectors) tran_result.columns.push_back({v.name, v.current, {}});
    }

    std::vector<std::vector<double>*> v_ptrs, c_ptrs;
    for (auto& s : slots.v_slots)
        v_ptrs.push_back(&tran_result.voltages[s.key]);
    for (auto& s : slots.c_slots)
        c_ptrs.push_back(&tran_result.currents[s.key]);

    // Initialize dense arrays for handle-based access
    tran_result.voltages_dense.resize(num_nodes);
    tran_result.currents_dense.resize(ckt.devices().size());

    // Branch indices are fixed once the circuit is set up.
    std::vector<int32_t> dense_branch(ckt.devices().size());
    for (std::size_t d = 0; d < dense_branch.size(); ++d) {
        int32_t br = ckt.devices()[d]->branch_index();
        dense_branch[d] = (br >= 0 && br < n) ? br : -1;
    }

    // Accepted points are buffered row-major, one solution vector per point,
    // and copied into the per-signal result vectors by flush_points(), which
    // runs once before solve_transient() returns. Appending a row per point
    // is much cheaper than one push_back into every signal vector.
    std::vector<double> point_rows;
    auto store_point = [&](double t, const std::vector<double>& sol) {
        if (t < tstart - 1e-18) return;  // skip points before tstart
        tran_result.time.push_back(t);
        point_rows.insert(point_rows.end(), sol.begin(), sol.begin() + n);
    };
    auto flush_points = [&]() {
        const std::size_t npts = n > 0 ? point_rows.size() / n : 0;
        // Transpose in column blocks: each row read stays within a few lines.
        std::vector<std::vector<double>> columns(n, std::vector<double>(npts));
        constexpr int32_t kBlock = 8;
        for (int32_t j0 = 0; j0 < n; j0 += kBlock) {
            const int32_t j1 = std::min(n, j0 + kBlock);
            for (std::size_t k = 0; k < npts; ++k) {
                const double* row = point_rows.data() + k * n;
                for (int32_t j = j0; j < j1; ++j)
                    columns[j][k] = row[j];
            }
        }
        std::vector<double>().swap(point_rows);
        for (std::size_t k = 0; k < vectors.size(); ++k)
            tran_result.columns[k].values = columns[vectors[k].equation];
        // Named slots normally have distinct keys. If two share a vector, keep
        // the point-major interleaving of a per-point push_back.
        std::vector<std::vector<double>*> named(v_ptrs);
        named.insert(named.end(), c_ptrs.begin(), c_ptrs.end());
        std::sort(named.begin(), named.end());
        if (std::adjacent_find(named.begin(), named.end()) == named.end()) {
            for (std::size_t k = 0; k < slots.v_slots.size(); ++k)
                *v_ptrs[k] = columns[slots.v_slots[k].idx];
            for (std::size_t k = 0; k < slots.c_slots.size(); ++k)
                *c_ptrs[k] = columns[slots.c_slots[k].idx];
        } else {
            for (std::size_t p = 0; p < npts; ++p) {
                for (std::size_t k = 0; k < slots.v_slots.size(); ++k)
                    v_ptrs[k]->push_back(columns[slots.v_slots[k].idx][p]);
                for (std::size_t k = 0; k < slots.c_slots.size(); ++k)
                    c_ptrs[k]->push_back(columns[slots.c_slots[k].idx][p]);
            }
        }
        // Dense branch current array (indexed by device ordinal)
        for (std::size_t d = 0; d < dense_branch.size(); ++d) {
            if (dense_branch[d] >= 0)
                tran_result.currents_dense[d] = columns[dense_branch[d]];
            else
                tran_result.currents_dense[d].assign(npts, 0.0);
        }
        // Dense node voltage array (ALL nodes, including internal)
        for (int32_t i = 0; i < num_nodes; ++i)
            tran_result.voltages_dense[i] = std::move(columns[i]);
    };

    // ---------------------------------------------------------------
    // 3. Initialize transient state
    // ---------------------------------------------------------------
    enable_transient_on_devices(ckt, tstep, use_gear);
    initialize_device_dc_state(ckt, solution, uic);

    // Seed state history from DC operating point.
    // ngspice bcopy's state0→state1 (dctran.c:343), then at the start of
    // each step it rotates: state0→state1→state2→…  After the first
    // rotation, state1=DC and state2=DC, so the MODEINITTRAN predictor
    // computes  v = (1+xfact)*state1 − xfact*state2 = DC  (perfect).
    // We don't rotate before solving, so seed state2 too.
    {
        const int32_t ns = ckt.num_states();
        if (ns > 0) {
            std::copy_n(ckt.state0(), ns, ckt.state1());
            std::copy_n(ckt.state0(), ns, ckt.state2());
            std::copy_n(ckt.state0(), ns, ckt.state3());
        }
    }

    // Resolve PULSE/SIN default parameters before the first source accept.
    resolve_source_defaults(ckt, tstep, tstop);

    // ---------------------------------------------------------------
    // 4. Transient start: ngspice 47 DCtran (dctran.c:126-336) as built
    //    with XSPICE, the configuration of both reference builds
    // ---------------------------------------------------------------
    // traninit.c: CKTmaxStep from TMAX, TSTEP or (TSTOP-TSTART)/50, then
    // CKTdelmin = 1e-11 * CKTmaxStep.
    const double max_step = transient_max_step(tstep, tstop, tstart, tmax,
                                               ckt.options.nostepsizelimit);
    ckt.integrator_ctx.max_step = max_step;
    const double delmin = max_step * kMinTimeStepRatio;
    // CKTminBreak is `.options minbreak` (cktdojob.c). When it is zero the
    // XSPICE build sets it to 10*delmin (dctran.c:161-164).
    const double min_break = ckt.options.minbreak != 0.0 ? ckt.options.minbreak
                                                         : 10.0 * delmin;

    double delta = std::min(tstop / 100.0, tstep) / 10.0;  // CKTdelta (dctran.c:134)
    BreakpointTable breaks;
    breaks.init(tstop, min_break);  // {0, final time} (dctran.c:146-153)
    double time = 0.0;              // CKTtime
    // CKTbreak: true, unless an OPtran with random sources has cleared it.
    bool ckt_break = ckt.integrator_ctx.ckt_break;
    ckt.integrator_ctx.ckt_break = false;
    // dctran.c:217-221, for every circuit. 47 is built without XSPICE_EXP, so
    // the V, I and B sources are not ramped.
    if (ckt.options.ramptime > 0.0) breaks.set_break(ckt.options.ramptime, time);
    for (const double next : ckt.optran_breaks) breaks.set_break(next, time);
    bool firsttime = true;
    int order = 1;                  // CKTorder (dctran.c:304)
    // CKTdeltaOld starts at CKTmaxStep (dctran.c:306-308).
    double delta_old[7];
    std::fill(std::begin(delta_old), std::end(delta_old), max_step);
    double save_delta = tstop / 50.0;  // CKTsaveDelta (dctran.c:313)
    int rejected = 0;                  // STATrejected
    const int max_order = ckt.options.maxord;  // CKTmaxOrder
    ckt.integrator_ctx.integrate_method = use_gear ? 1 : 0;

    const bool interp = ckt.options.interp;
    // Like ngspice outitf.c, interpolation changes output only. It must not
    // add solver breakpoints or implicitly enable a different LTE controller.

    std::vector<double> sol_prev = solution;  // the last accepted point
    size_t next_output_index = 1;  // only used in interp mode
    // Throttle: one SOA warning per device per simulation.
    std::vector<char> soa_warned(ckt.devices().size(), 0);

    // Ends the analysis without reaching the final time: the accepted points
    // so far are kept, as ngspice keeps the plot up to the failure.
    auto fail = [&](const std::string& warning, const std::string& message,
                    double last_delta) {
        cleanup_transient_devices(ckt);
        SimStatus failure;
        failure.converged = false;
        failure.iterations = total_newton_iters;
        failure.min_timestep = last_delta;
        failure.elapsed_seconds = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - t_start).count();
        failure.warnings.push_back(warning);
        ckt.set_job_rhs_old(solution);
        if (!ckt.options.no_throw)
            throw SimulationError(message, failure);
        flush_points();
        tran_result.status = failure;
        tran_result.rejected_steps = rejected;
        return tran_result;
    };

    // The t = 0 point enters nextTime (dctran.c:355-447) like any accepted
    // point: CKTaccept schedules the first source corners with CKTbreak set,
    // then CKTbreak is cleared and the point is written. UIC has no solved
    // operating point and writes no t = 0 point.
    const auto fail_past_break = [&] {
        return fail("breakpoint in the past",
                    "a random source requests a breakpoint in the past, which also ends the "
                    "ngspice 47 run",
                    delta);
    };
    if (!accept_pulse_breakpoints(cached, time, breaks, min_break, ckt_break))
        return fail_past_break();
    if (time > breaks[0]) breaks.clr_break();
    ckt_break = false;
    if (!uic && time >= tstart) store_point(time, solution);
    bool finished = almost_equal_ulps(time, tstop, 100);

    // ---------------------------------------------------------------
    // 5. Time stepping
    // ---------------------------------------------------------------
    while (!finished) {
        // resume (dctran.c:536-659): limit the next delta once per accepted
        // point. The retry loop below never clamps again.
        delta = std::min(delta, ckt.integrator_ctx.max_step);

        // At a breakpoint, or indistinguishably close: cut the order and
        // limit delta to 0.1 times the smaller of the step saved before the
        // breakpoint and the distance to the next one.
        if (almost_equal_ulps(time, breaks[0], 100) || breaks[0] - time <= delmin) {
            order = 1;
            delta = std::min(delta, 0.1 * std::min(save_delta, breaks[1] - breaks[0]));
            if (firsttime) {
                // A breakpoint to reduce ringing of current in devices.
                if (uic) breaks.set_break(tstep, time);
                delta /= 10;
            }
            // The XSPICE build has no 2*delmin floor here (dctran.c:522-524).
        }

        // Throw out every breakpoint at or within CKTminBreak of the current
        // time, unless it is the final stop break.
        while ((breaks[0] <= time + min_break || almost_equal_ulps(breaks[0], time, 100)) &&
               breaks[0] < tstop)
            breaks.clr_break();

        if (time + delta > breaks[0]) {
            // Force the breakpoint.
            ckt_break = true;
            save_delta = delta;
            delta = breaks[0] - time;
        } else if (!almost_equal_ulps(time + delta, tstop, 100) &&
                   time + 1.9 * delta > breaks[0]) {
            // Equalise the last two steps before the breakpoint.
            save_delta = delta;
            delta = (breaks[0] - time) / 2.0;
        }

        for (int i = 5; i >= 0; --i) delta_old[i + 1] = delta_old[i];
        delta_old[0] = delta;

        // Retry loop (dctran.c:668-912).
        for (;;) {
            // ngspice has no guard here and would loop forever on a
            // non-finite delta, which only an interval it rejects when
            // parsing .tran can produce.
            if (!std::isfinite(delta)) {
                return fail("Transient timestep cannot advance time",
                            "Transient timestep cannot advance time", delta);
            }
            const double olddelta = delta;
            time += delta;
            delta_old[0] = delta;

            update_device_timestep(cached, delta, order);
            update_source_time(cached, time);
            fill_integrator_context(ckt, time, delta_old, order, firsttime);

            SimOptions tran_opts = ckt.options;
            // dctran.c passes CKTtranMaxIter (ITL4) to NIiter, and ngspice 47
            // NIiter raises any budget below 100 to 100 (niiter.c:38).
            tran_opts.max_iter = std::max(ckt.options.itl4, 100);
            auto nr = newton_solve(ckt, *solver, solution, tran_opts, newton_workspace);
            if (firsttime && ckt.num_states() > 0) {
                // MODEINITTRAN initializes charge/current history in state1.
                // Seed deeper history after each first-point load, as
                // dctran.c:712-717 does.
                const auto ns = ckt.num_states();
                std::copy_n(ckt.state1(), ns, ckt.state2());
                std::copy_n(ckt.state1(), ns, ckt.state3());
            }

            if (!nr.converged) {
                // No convergence: back out the time, cut delta by 8 and the
                // order to 1 (dctran.c:723-740).
                if (ckt.options.verbose)
                    std::cerr << "[tran] NEWTON FAIL t=" << time << " delta=" << delta << "\n";
                time = time - delta;
                ++rejected;
                delta = delta / 8;
                order = 1;
            } else {
                total_newton_iters += nr.iterations;
                // No truncation check on the first time point.
                if (firsttime) {
                    firsttime = false;
                    break;
                }
                double newdelta = ckt_trunc(ckt, cached, solution, delta);
                if (newdelta > .9 * delta) {
                    // Accepted. At order 1 try order 2: its proposal becomes
                    // the next delta even when it is too small to keep the
                    // higher order (dctran.c:817-835).
                    if (order == 1 && max_order > 1) {
                        order = 2;
                        ckt.integrator_ctx.order = order;
                        newdelta = ckt_trunc(ckt, cached, solution, delta);
                        if (newdelta <= 1.05 * delta) order = 1;
                        ckt.integrator_ctx.order = order;
                    }
                    delta = newdelta;
                    break;
                }
                // Truncation error too large: redo the step with the new delta.
                if (ckt.options.verbose)
                    std::cerr << "[tran] LTE REJECT t=" << time << " delta=" << delta
                              << " newdelta=" << newdelta << "\n";
                time = time - delta;
                ++rejected;
                delta = newdelta;
            }

            // Neither failure restores the solution: dctran.c leaves
            // CKTrhsOld as NIiter left it, so the retry's first load reads
            // the last iterate of the failed or rejected attempt, not the
            // last accepted point. newton_solve leaves that iterate in
            // `solution` on every return.

            // Newton and truncation failures alike: the first delta at or
            // below delmin is raised to delmin; a second one ends the run.
            if (delta <= delmin) {
                if (olddelta > delmin) {
                    delta = delmin;
                } else {
                    char message[160];
                    std::snprintf(message, sizeof message,
                                  "Timestep too small at t=%.17g, timestep = %.17g",
                                  time, delta);
                    return fail("Timestep too small", message, delta);
                }
            }
        }

        // nextTime (dctran.c:355-447): accept the point.
        const double accepted_delta = delta_old[0];
        ckt.rotate_state();
        if (!accept_pulse_breakpoints(cached, time, breaks, min_break, ckt_break))
            return fail_past_break();
        // traacct.c spaces the delay history by CKTminBreak.
        accept_step_on_devices(cached, time, solution, ckt.integrator_ctx, breaks, min_break);
        // A breakpoint the accepted time has passed is outdated.
        if (time > breaks[0]) breaks.clr_break();

        // SOA (Safe Operating Area) checking — informational, once per device
        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            if (soa_warned[d]) continue;
            const auto& dev = ckt.devices()[d];
            auto soa = dev->check_soa(solution);
            if (!soa.ok) {
                std::fprintf(stderr, "Warning: SOA violation in %s: %s = %g (limit %g)\n",
                             dev->name().c_str(), soa.param_name,
                             soa.value, soa.limit);
                soa_warned[d] = 1;
            }
        }
        ckt_break = false;

        if (interp) {
            // Interpolated uniform grid output (.option interp)
            interpolate_and_store_outputs(time, accepted_delta, tstep, tstop,
                                          n, solution, sol_prev,
                                          next_output_index, store_point);
            // outitf.c InterpPlotAdd also writes a point that is exactly the
            // final time.
            if (time == tstop &&
                (tran_result.time.empty() || tran_result.time.back() < tstop))
                store_point(tstop, solution);
        } else if (time >= tstart) {
            // Raw adaptive timestep output (default), CKTdump at CKTtime.
            store_point(time, solution);
        }
        sol_prev = solution;

        // The run ends when CKTtime is within 100 ULPs of the final time.
        finished = almost_equal_ulps(time, tstop, 100);
    }

    // ---------------------------------------------------------------
    // 6. Clean up
    // ---------------------------------------------------------------
    cleanup_transient_devices(ckt);
    flush_points();
    // DCtran leaves CKTrhsOld at the last accepted point.
    ckt.set_job_rhs_old(solution);
    ckt.keep_matrix(std::move(solver));

    tran_result.rejected_steps = rejected;

    auto t_end = std::chrono::steady_clock::now();
    tran_result.status.converged = true;
    tran_result.status.iterations = total_newton_iters;
    tran_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();

    return tran_result;
}

TransientResult solve_transient(Circuit& ckt, double tstep, double tstop,
                                const TransientOptions& opts) {
    if (opts.ic_from) {
        for (const auto& [key, val] : opts.ic_from->node_voltages) {
            if (key.size() > 3 && key.front() == 'v' && key[1] == '(') {
                std::string node_name = key.substr(2, key.size() - 3);
                int32_t idx = ckt.node_index(node_name);
                if (idx >= 0) {
                    ckt.ic[NodeId{idx}] = val;
                }
            }
        }
    }
    return solve_transient(ckt, tstep, tstop, opts.uic, opts.tstart, opts.tmax);
}

} // namespace neospice
