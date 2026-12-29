/**********
Portions of this file are translated from UC Berkeley SPICE3F5 and
ngspice 47 (spicelib/analysis/dctran.c, with its XSPICE blocks by the
Georgia Tech Research Institute).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

// The event transient: ngspice 47 DCtran (spicelib/analysis/dctran.c) for a
// circuit with XSPICE event instances or analog code models. Without event
// instances the operating point is CKTop and the event calls find an empty
// kernel; what remains is the breakpoints the code models set. It is the analog loop of
// core/transient.cpp (solve_transient) with the XSPICE blocks of dctran.c
// added at their sites through TranEventHooks (core/tran_event_hooks.hpp):
//
//   - the operating point is EVTop with first_call set, then EVTop_save
//     (dctran.c:224-233), between begin_op and end_op (dctran.c:171-176,
//     217-221, 270-281);
//   - every point is accepted with EVTaccept after the dump
//     (dctran.c:413-425);
//   - resume cuts the order after a temporary breakpoint (483-485), forces
//     the temporary breakpoint (551-561) and runs the event solution
//     (607-645) after the permanent-breakpoint handling;
//   - each attempt starts with the temporary breakpoint at infinity and
//     evt_step at the attempt's time (691-706), returns to the temporary
//     breakpoint when a code model asked for an earlier time (745-762),
//     calls the hybrids when the truncation test accepts the point
//     (801-819), and backs the event queues up after every rejected attempt
//     (930-934, the executable's branch);
//   - every CKTsetBreak / CKTclrBreak goes through the hooks, so the code
//     models see CKTbreaks[0..1] as ngspice's do and the trace has the
//     set_break / clr_break records.
//
// The analog work of each step is the analog loop's, statement for
// statement; neospice rotates the state vectors at accept (design D4, the
// refusal of hybrids whose EVENT branch reads analog state below).
//
// Trace records (ngspice 47 event-trace patch, scripts/ngspice47-evt-trace.patch
// on dctran.c): the analysis header, tran_plan after the permanent
// breakpoints (dctran.c:625 patched), tran_step for each attempt's outcome,
// trunc after each CKTtrunc and the history at every return of DCtran after
// the analysis record.
#include "core/neo_solver.hpp"
#include "core/transient.hpp"
#include "core/transient_detail.hpp"

#include "core/ngspice_vectors.hpp"
#include "core/newton.hpp"
#include "core/dc.hpp"
#include "core/solver_iface.hpp"
#include "core/timestep.hpp"
#include "core/tran_event_hooks.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_op.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/trace_writer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace neospice {

using namespace tran_detail;

namespace {

namespace cm = event::ckt_mode;

// The devices with a DEVaccept that requests breakpoints (VSRCaccept,
// ISRCaccept, TRAaccept, LTRAaccept), in CKTaccept's order: device types in
// DEVices[] order, then models and instances as CKTload visits them
// (cktaccept.c:24-35), which is Circuit::device_load_order(). The order
// decides the order of the CKTsetBreak calls.
struct AcceptDevice {
    VSource* vsrc = nullptr;
    ISource* isrc = nullptr;
    TransmissionLine* tline = nullptr;
    LossyTransmissionLine* ltline = nullptr;
};

std::vector<AcceptDevice> accept_devices(const Circuit& ckt) {
    std::vector<AcceptDevice> out;
    for (Device* dev : ckt.device_load_order()) {
        if (auto* p = dynamic_cast<VSource*>(dev)) out.push_back({p, nullptr, nullptr, nullptr});
        else if (auto* p = dynamic_cast<ISource*>(dev)) out.push_back({nullptr, p, nullptr, nullptr});
        else if (auto* p = dynamic_cast<TransmissionLine*>(dev))
            out.push_back({nullptr, nullptr, p, nullptr});
        else if (auto* p = dynamic_cast<LossyTransmissionLine*>(dev))
            out.push_back({nullptr, nullptr, nullptr, p});
    }
    return out;
}

// CKTaccept's source breakpoint requests (accept_pulse_breakpoints), each
// through CKTsetBreak at the accepted time, which the hooks publish as
// CKTtime.
// Returns the CKTsetBreak error of a random source, else 0.
int accept_pulse_breakpoints_evt(const std::vector<AcceptDevice>& devs, double t,
                                 TranEventHooks& hooks, double min_break, bool at_break) {
    const RandomWaveform::SetBreak set_break = [&](double next) { return hooks.set_break(next); };
    for (const AcceptDevice& d : devs) {
        if (d.vsrc) {
            if (const int rc = d.vsrc->accept_random(t, min_break, set_break)) return rc;
            if (const auto next = d.vsrc->accept_pulse_breakpoint(t, min_break))
                hooks.set_break(*next);
        } else if (d.isrc) {
            if (const int rc = d.isrc->accept_random(t, at_break, set_break)) return rc;
            if (const auto next = d.isrc->accept_pulse_breakpoint(t, min_break, at_break))
                hooks.set_break(*next);
        }
    }
    return 0;
}

// CKTaccept at an accepted point after t = 0: accept_pulse_breakpoints and
// accept_step_on_devices in CKTaccept's order, every breakpoint through the
// hooks. Returns the CKTsetBreak error of a random source, else 0.
int accept_step_evt(const std::vector<AcceptDevice>& devs, const CachedDevicePtrs& c, double t,
                    const std::vector<double>& solution, const IntegratorCtx& ctx,
                    TranEventHooks& hooks, double min_break, bool at_break) {
    for (auto* cap : c.caps) cap->accept_step_from_solution(solution);
    for (auto* ind : c.inds) ind->accept_step_from_solution(solution);
    const RandomWaveform::SetBreak set_break = [&](double next) { return hooks.set_break(next); };
    for (const AcceptDevice& d : devs) {
        if (d.vsrc) {
            if (const int rc = d.vsrc->accept_random(t, min_break, set_break)) return rc;
            if (const auto next = d.vsrc->accept_pulse_breakpoint(t, min_break))
                hooks.set_break(*next);
        } else if (d.isrc) {
            if (const int rc = d.isrc->accept_random(t, at_break, set_break)) return rc;
            if (const auto next = d.isrc->accept_pulse_breakpoint(t, min_break, at_break))
                hooks.set_break(*next);
        } else if (d.tline) {
            if (const auto bp = d.tline->accept_step(t, solution, ctx, min_break))
                hooks.set_break(*bp);
        } else if (d.ltline) {
            if (const auto bp = d.ltline->accept_step(t, solution, ctx.options->reltol,
                                                      ctx.options->abstol))
                hooks.set_break(*bp);
        }
    }
    // ltraacct.c with trytocompact, after every LTRA instance has accepted.
    if (ctx.options->trytocompact && !c.ltline.empty()) {
        bool compact = true;
        for (auto* ltl : c.ltline)
            if (compact) compact = ltl->history_on_straight_line();
        if (compact)
            for (auto* ltl : c.ltline) ltl->compact_history();
    }
    for (auto* asrc : c.asrc) asrc->expression().accept_idt();
    return 0;
}

// The trace writer's CKTnoncon while it is attached to this run: the
// CKTnoncon increments of the devices loaded so far in the current CKTload
// (CKTnoncon is zeroed before each CKTload, niiter.c:71), up to the instance
// whose MIFload is now running (g_mif_info.instance, mifload.c:247); see
// XspiceHybridDevice::ckt_noncon.
struct NonconScope {
    event::EventTraceWriter* writer = nullptr;
    ~NonconScope() {
        if (writer) writer->set_noncon_source(nullptr);
    }
};

}  // namespace

TransientResult solve_transient_events(Circuit& ckt, double tstep, double tstop, bool uic,
                                       double tstart, double tmax) {
    auto t_start = std::chrono::steady_clock::now();
    int total_newton_iters = 0;
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();
    event::EventKernel& evt = *ckt.event_kernel();

    // An instance without a code model (a kernel built by hand) cannot be
    // called.
    for (int i = 0; i < evt.counts().num_insts; ++i)
        if (evt.instance(i).model == nullptr)
            throw UnsupportedInputError("Transient analysis of XSPICE instance " +
                                        evt.instance(i).name + ": it has no code model");
    // Design D4: neospice rotates the state vectors at accept, ngspice 47
    // after the event phase (dctran.c:661-665). The orders agree only when
    // no hybrid's EVENT call reads its analog state.
    for (const event::MifInstance* inst : evt.hybrids())
        if (inst->model && inst->model->event_reads_analog_state(*inst))
            throw UnsupportedInputError(
                "Transient analysis of XSPICE instance " + inst->name +
                ": its code model reads analog state in EVENT calls, which the event "
                "transient does not support");

    ckt.integrator_ctx.options = &ckt.options;
    ckt.integrator_ctx.current_time = 0.0;
    ckt.integrator_ctx.delta = 0.0;
    // dctran.c:317 clears CKTag before the transient operating point.
    ckt.integrator_ctx.ag[0] = ckt.integrator_ctx.ag[1] = 0.0;
    const bool use_gear = (ckt.options.method == "gear");

    // CKTdoJob runs EVTsetup before the analysis (cktdojob.c:188-205).
    if (evt.setup("tran") != 0)
        throw SimulationError("XSPICE event setup failed", SimStatus{false});
    event::apply_event_options(evt, ckt.options);
    const std::size_t first_diagnostic = evt.diagnostics().size();

    // traninit.c: CKTmaxStep, CKTdelmin = 1e-11 * CKTmaxStep; the XSPICE
    // CKTminBreak (dctran.c:161-164).
    const double max_step = transient_max_step(tstep, tstop, tstart, tmax,
                                               ckt.options.nostepsizelimit);
    ckt.integrator_ctx.max_step = max_step;
    const double delmin = max_step * kMinTimeStepRatio;
    const double min_break = ckt.options.minbreak != 0.0 ? ckt.options.minbreak
                                                         : 10.0 * delmin;

    // The trace (evt_trace_analysis, dctran.c:214-217 patched) and the
    // writer's CKTnoncon source.
    event::EventTraceSink* trace = evt.trace_sink();
    auto* writer = dynamic_cast<event::EventTraceWriter*>(trace);
    NonconScope noncon_scope;
    if (writer) {
        writer->write_header(evt, "tran");
        noncon_scope.writer = writer;
        writer->set_noncon_source([&evt, &ckt]() {
            return XspiceHybridDevice::ckt_noncon(ckt.device_load_order(), evt.mif().instance);
        });
    }
    auto write_history = [&](int rc) {
        if (writer) writer->write_history(evt, "tran", rc);
    };

    // dctran.c:146-153: the breakpoint table {0, final time}.
    BreakpointTable breaks;
    breaks.init(tstop, min_break);
    TranHostConfig config;
    config.min_break = min_break;
    config.init_time = tstart;
    config.step = tstep;
    config.final_time = tstop;
    config.temp = ckt.options.temp;
    config.ramptime = ckt.options.ramptime;
    TranEventHooks hooks(evt, breaks, config);

    // ---------------------------------------------------------------
    // 1. Operating point: EVTop (dctran.c:224-233)
    // ---------------------------------------------------------------
    // The sources' TR/TF/PW/PER defaults (CKTstep, CKTfinalTime) and their
    // next-request times are set up before the operating point: an OPtran
    // inside it runs VSRCaccept / ISRCaccept (optran.c:449), whose
    // breakpoints and next-request times carry into the transient
    // (vsrcacct.c:136-145, VSRCbreak_time).
    resolve_source_defaults(ckt, tstep, tstop);
    ckt.setup_random_sources();
    update_source_time(ckt, 0.0);
    ckt.set_job_uic(uic);
    std::vector<double> solution =
        uic ? std::vector<double>(static_cast<std::size_t>(n), 0.0) : ckt.job_start_vector();
    SimStatus op_status;
    auto dc_solver = make_solver(ckt.num_vars(), ckt.is_linear());
    dc_solver->symbolic(ckt.pattern());
    ckt.continue_job_matrix(*dc_solver);
    struct DelminScope {
        IntegratorCtx& ctx;
        ~DelminScope() { ctx.delmin = 0.0; }
    } delmin_scope{ckt.integrator_ctx};
    ckt.integrator_ctx.delmin = delmin;

    // dctran.c:171-176, 193-195, 217-221. CKTbreak = 1 (dctran.c:195) is
    // shared with an OPtran inside the operating point, which leaves it as
    // it ends (optran.c:466, 582-586).
    ckt.integrator_ctx.ckt_break = true;
    hooks.begin_op();
    // CKTic and DEVsetic, as compute_dc_operating_point does.
    seed_nodeset_ic(ckt, solution);
    if (uic) {
        std::vector<double> ckt_rhs(static_cast<std::size_t>(n) + 1, 0.0);
        std::copy(solution.begin(), solution.begin() + n, ckt_rhs.begin() + 1);
        for (auto& dev : ckt.devices()) dev->set_uic_initial_conditions(ckt_rhs.data());
    }
    const int uic_bit = uic ? MODEUIC_BIT : 0;
    // dctran.c:223-240: EVTop with event instances, else CKTop.
    const bool has_events = ckt.has_event_instances();
    event::EventOpResult op;
    if (has_events) {
        op = event::event_op(ckt, *dc_solver, solution,
                             uic_bit | MODETRANOP_BIT | MODEINITJCT_BIT,
                             uic_bit | MODETRANOP_BIT | MODEINITFLOAT_BIT, true, op_status);
        evt.op_save(false, 0.0);
    } else {
        op.analog = ckt_op(ckt, *dc_solver, solution,
                           uic_bit | MODETRANOP_BIT | MODEINITJCT_BIT,
                           uic_bit | MODETRANOP_BIT | MODEINITFLOAT_BIT, op_status, nullptr, -1,
                           &op.rc);
        if (!op.analog.converged && op.rc == event::kOk) op.rc = event::kErrIterLim;
    }
    ckt.integrator_ctx.delmin = 0.0;
    if (op.rc == event::kOk) total_newton_iters += op.analog.iterations;

    // Every point the run accepted, as rows of the solution vector.
    TransientResult tran_result;
    const std::vector<NgspiceVector> vectors = ngspice_vectors(ckt);
    tran_result.ngspice_columns = true;
    for (const NgspiceVector& v : vectors) tran_result.columns.push_back({v.name, v.current, {}});
    auto add_diagnostics = [&](SimStatus& status) {
        for (std::size_t i = first_diagnostic; i < evt.diagnostics().size(); ++i)
            status.warnings.push_back(evt.diagnostics()[i].text);
    };
    auto set_events = [&](int rc) {
        if (!has_events) return;
        tran_result.events = event::make_event_result(evt, "tran");
        tran_result.events->rc = rc;
    };

    if (op.rc != event::kOk) {
        // dctran.c:242-246, 284-289
        SimStatus failure = op_status;
        failure.converged = false;
        failure.elapsed_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t_start).count();
        add_diagnostics(failure);
        failure.warnings.push_back(
            "Error: Finding the operating point for transient simulation failed");
        ckt.set_job_rhs_old(solution);
        write_history(op.rc);
        if (!ckt.options.no_throw)
            // doAnalyses reports E_ITERLIM as "iteration limit reached"
            // (sperror.c:66) and an OPtran E_TIMESTEP with the errMsg OPtran
            // set, CKTtrouble(ckt, "Timestep too small") (optran.c:818).
            throw SimulationError(op.rc == event::kErrIterLim
                                      ? "Transient operating point failed: iteration limit reached"
                                  : op.rc == event::kErrTimestep
                                      ? "Transient operating point failed: Timestep too small"
                                      : "Transient operating point failed to converge",
                                  failure);
        tran_result.status = failure;
        set_events(op.rc);
        return tran_result;
    }

    auto solver = make_transient_solver(ckt.num_vars(), ckt.is_linear());
    solver->symbolic(ckt.pattern());
    // DCtran goes on with the matrix the operating point left.
    if (auto* neo = dynamic_cast<NeoSolver*>(solver.get()))
        if (const auto* op_neo = dynamic_cast<const NeoSolver*>(dc_solver.get()))
            neo->continue_from(*op_neo);
    NewtonWorkspace newton_workspace(ckt.pattern());
    newton_workspace.track_residual = false;

    CachedDevicePtrs cached;
    cached.build(ckt);
    const std::vector<AcceptDevice> accept_list = accept_devices(ckt);

    // ---------------------------------------------------------------
    // 2. Result storage
    // ---------------------------------------------------------------
    tran_result.status.convergence_method = op_status.convergence_method;
    tran_result.status.gmin_steps = op_status.gmin_steps;
    tran_result.status.source_steps = op_status.source_steps;
    tran_result.status.warnings = op_status.warnings;
    if (op_status.neospice_only_aid)
        tran_result.status.warnings.push_back(
            "operating point found only by a neospice-only convergence aid "
            "(no ngspice 47 counterpart)");
    auto slots = build_extraction_slots(ckt, num_nodes, n);

    std::vector<std::vector<double>*> v_ptrs, c_ptrs;
    for (auto& s : slots.v_slots) v_ptrs.push_back(&tran_result.voltages[s.key]);
    for (auto& s : slots.c_slots) c_ptrs.push_back(&tran_result.currents[s.key]);
    tran_result.voltages_dense.resize(num_nodes);
    tran_result.currents_dense.resize(ckt.devices().size());
    std::vector<int32_t> dense_branch(ckt.devices().size());
    for (std::size_t d = 0; d < dense_branch.size(); ++d) {
        int32_t br = ckt.devices()[d]->branch_index();
        dense_branch[d] = (br >= 0 && br < n) ? br : -1;
    }

    std::vector<double> point_rows;
    auto store_point = [&](double t, const std::vector<double>& sol) {
        if (t < tstart - 1e-18) return;  // skip points before tstart
        tran_result.time.push_back(t);
        point_rows.insert(point_rows.end(), sol.begin(), sol.begin() + n);
    };
    auto flush_points = [&]() {
        const std::size_t npts = n > 0 ? point_rows.size() / n : 0;
        std::vector<std::vector<double>> columns(n, std::vector<double>(npts));
        for (std::size_t k = 0; k < npts; ++k) {
            const double* row = point_rows.data() + k * n;
            for (int32_t j = 0; j < n; ++j) columns[j][k] = row[j];
        }
        std::vector<double>().swap(point_rows);
        for (std::size_t k = 0; k < vectors.size(); ++k)
            tran_result.columns[k].values = columns[vectors[k].equation];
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
        for (std::size_t d = 0; d < dense_branch.size(); ++d) {
            if (dense_branch[d] >= 0)
                tran_result.currents_dense[d] = columns[dense_branch[d]];
            else
                tran_result.currents_dense[d].assign(npts, 0.0);
        }
        for (int32_t i = 0; i < num_nodes; ++i)
            tran_result.voltages_dense[i] = std::move(columns[i]);
    };

    // ---------------------------------------------------------------
    // 3. Transient state (dctran.c:270-336)
    // ---------------------------------------------------------------
    // dctran.c:270-281
    hooks.end_op();
    enable_transient_on_devices(ckt, tstep, use_gear);
    initialize_device_dc_state(ckt, solution, uic);
    {
        const int32_t ns = ckt.num_states();
        if (ns > 0) {
            std::copy_n(ckt.state0(), ns, ckt.state1());
            std::copy_n(ckt.state0(), ns, ckt.state2());
            std::copy_n(ckt.state0(), ns, ckt.state3());
        }
    }

    double delta = std::min(tstop / 100.0, tstep) / 10.0;  // CKTdelta (dctran.c:134)
    double time = 0.0;              // CKTtime
    bool ckt_break = ckt.integrator_ctx.ckt_break;  // CKTbreak (dctran.c:195, OPtran)
    bool firsttime = true;
    int order = 1;                  // CKTorder (dctran.c:304)
    double delta_old[7];            // CKTdeltaOld (dctran.c:306-308)
    std::fill(std::begin(delta_old), std::end(delta_old), max_step);
    double save_delta = tstop / 50.0;  // CKTsaveDelta (dctran.c:313)
    int rejected = 0;                  // STATrejected
    const int max_order = ckt.options.maxord;
    ckt.integrator_ctx.integrate_method = use_gear ? 1 : 0;
    // CKTmode (dctran.c:315): the attempts' MODEINITTRAN / MODEINITPRED
    // follow firsttime, as fill_integrator_context sets them.
    long ckt_mode = (uic ? cm::kUic : 0) | cm::kTran | cm::kInitTran;
    ckt.integrator_ctx.mode = static_cast<int>(ckt_mode);

    const bool interp = ckt.options.interp;
    std::vector<double> sol_prev = solution;
    size_t next_output_index = 1;
    std::vector<char> soa_warned(ckt.devices().size(), 0);

    auto fail = [&](const std::string& warning, const std::string& message, double last_delta,
                    int rc) {
        cleanup_transient_devices(ckt);
        SimStatus failure;
        failure.converged = false;
        failure.iterations = total_newton_iters;
        failure.min_timestep = last_delta;
        failure.elapsed_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t_start).count();
        failure.warnings = tran_result.status.warnings;
        add_diagnostics(failure);
        failure.warnings.push_back(warning);
        ckt.set_job_rhs_old(solution);
        write_history(rc);
        if (!ckt.options.no_throw) throw SimulationError(message, failure);
        flush_points();
        tran_result.status = failure;
        tran_result.rejected_steps = rejected;
        set_events(rc);
        return tran_result;
    };

    // Each attempt's CKTtime, CKTdelta and CKTmode for its tran_step record
    // (evt_trace_step_attempt, dctran.c:704-706 patched).
    double attempt_time = 0.0, attempt_delta = 0.0;
    long attempt_mode = 0;
    auto outcome = [&](const char* what, int conv) {
        if (trace)
            trace->step_outcome(evt, "tran", attempt_time, attempt_delta, attempt_mode, conv, what,
                                time, delta, order);
    };

    // nextTime at t = 0 (dctran.c:355-425): CKTaccept, the outdated
    // breakpoint, the dump and EVTaccept.
    evt.host().time = time;
    const auto fail_past_break = [&](int rc) {
        return fail("breakpoint in the past",
                    "a random source requests a breakpoint in the past, which also ends the "
                    "ngspice 47 run",
                    delta, rc);
    };
    if (const int rc = accept_pulse_breakpoints_evt(accept_list, time, hooks, min_break, ckt_break))
        return fail_past_break(rc);
    if (time > breaks[0]) hooks.clr_break();
    ckt_break = false;
    if (!uic && time >= tstart) store_point(time, solution);
    hooks.accept(time, ckt_mode);
    bool finished = almost_equal_ulps(time, tstop, 100);

    // ---------------------------------------------------------------
    // 4. Time stepping
    // ---------------------------------------------------------------
    while (!finished) {
        // CKTtime for the breakpoint calls of resume (the UIC breakpoint and
        // the throw-out loop), which TranBreakServices reads from the host.
        evt.host().time = time;
        // resume (dctran.c:480)
        delta = std::min(delta, ckt.integrator_ctx.max_step);
        // dctran.c:483-485
        order = hooks.order_after_temp_break(time, order);

        // dctran.c:488-525 (XSPICE: no 2*delmin floor)
        if (almost_equal_ulps(time, breaks[0], 100) || breaks[0] - time <= delmin) {
            order = 1;
            delta = std::min(delta, 0.1 * std::min(save_delta, breaks[1] - breaks[0]));
            if (firsttime) {
                if (uic) hooks.set_break(tstep);
                delta /= 10;
            }
        }

        // dctran.c:551-561
        hooks.force_temp_break(time, delta, save_delta);

        // dctran.c:568-581: throw out permanent breakpoints at or within
        // CKTminBreak of now, unless it is the final stop break.
        while ((breaks[0] <= time + min_break || almost_equal_ulps(breaks[0], time, 100)) &&
               breaks[0] < tstop)
            hooks.clr_break();

        // dctran.c:583-596
        if (time + delta > breaks[0]) {
            ckt_break = true;
            save_delta = delta;
            delta = breaks[0] - time;
        } else if (!almost_equal_ulps(time + delta, tstop, 100) &&
                   time + 1.9 * delta > breaks[0]) {
            save_delta = delta;
            delta = (breaks[0] - time) / 2.0;
        }
        hooks.sync_breaks();

        if (trace)
            trace->step_plan(evt, "tran", time, delta, order, breaks[0], breaks[1], save_delta,
                             ckt_break ? 1 : 0);

        // dctran.c:607-645
        hooks.event_phase(time, delta, save_delta, ckt_mode);

        // dctran.c:656-659
        for (int i = 5; i >= 0; --i) delta_old[i + 1] = delta_old[i];
        delta_old[0] = delta;

        // Retry loop (dctran.c:668-935).
        for (;;) {
            if (!std::isfinite(delta)) {
                return fail("Transient timestep cannot advance time",
                            "Transient timestep cannot advance time", delta, event::kErrTimestep);
            }
            const double olddelta = delta;
            time += delta;
            delta_old[0] = delta;

            update_device_timestep(cached, delta, order);
            update_source_time(cached, time);
            fill_integrator_context(ckt, time, delta_old, order, firsttime);

            // dctran.c:691-706
            hooks.begin_attempt(time, delta, delta_old, ckt_mode);
            attempt_time = time;
            attempt_delta = delta;
            attempt_mode = ckt_mode;

            SimOptions tran_opts = ckt.options;
            tran_opts.max_iter = std::max(ckt.options.itl4, 100);
            auto nr = newton_solve(ckt, *solver, solution, tran_opts, newton_workspace);
            // dctran.c:712
            ckt_mode = (ckt_mode & cm::kUic) | cm::kTran | cm::kInitPred;
            if (firsttime && ckt.num_states() > 0) {
                const auto ns = ckt.num_states();
                std::copy_n(ckt.state1(), ns, ckt.state2());
                std::copy_n(ckt.state1(), ns, ckt.state3());
            }

            bool past_breakpoint = false;
            if (!nr.converged) {
                // dctran.c:723-740
                if (ckt.options.verbose)
                    std::cerr << "[tran] NEWTON FAIL t=" << time << " delta=" << delta << "\n";
                time = time - delta;
                ++rejected;
                delta = delta / 8;
                if (firsttime) ckt_mode = (ckt_mode & cm::kUic) | cm::kTran | cm::kInitTran;
                order = 1;
                outcome("nonconv", event::kErrIterLim);
            } else if (hooks.past_breakpoint(time)) {
                // dctran.c:743-762
                total_newton_iters += nr.iterations;
                past_breakpoint = true;
            } else {
                total_newton_iters += nr.iterations;
                // dctran.c:769-790: no truncation check on the first point.
                if (firsttime) {
                    firsttime = false;
                    outcome("first", 0);
                    break;
                }
                double newdelta = ckt_trunc(ckt, cached, solution, delta);
                if (trace) trace->trunc(order, delta, newdelta);
                if (newdelta > .9 * delta) {
                    // dctran.c:801-819: the hybrids' EVENT call on the
                    // accepted point.
                    if (hooks.call_hybrids(time, delta, delta_old, ckt_mode)) {
                        past_breakpoint = true;
                    } else {
                        // dctran.c:821-835
                        if (order == 1 && max_order > 1) {
                            order = 2;
                            ckt.integrator_ctx.order = order;
                            newdelta = ckt_trunc(ckt, cached, solution, delta);
                            if (trace) trace->trunc(order, delta, newdelta);
                            if (newdelta <= 1.05 * delta) order = 1;
                            ckt.integrator_ctx.order = order;
                        }
                        delta = newdelta;
                        outcome("accept", 0);
                        break;
                    }
                } else {
                    // dctran.c:880-893
                    if (ckt.options.verbose)
                        std::cerr << "[tran] LTE REJECT t=" << time << " delta=" << delta
                                  << " newdelta=" << newdelta << "\n";
                    time = time - delta;
                    ++rejected;
                    delta = newdelta;
                    outcome("trunc_reject", 0);
                }
            }
            if (past_breakpoint) {
                // dctran.c:751-762 (label past_breakpoint); no rejected count.
                hooks.retreat_to_breakpoint(time, delta, save_delta, order, firsttime, ckt_mode);
                outcome("past_breakpoint", 0);
            }

            // dctran.c:897-914
            if (delta <= delmin) {
                if (olddelta > delmin) {
                    delta = delmin;
                    outcome("delmin", nr.converged ? 0 : event::kErrIterLim);
                } else {
                    outcome("too_small", nr.converged ? 0 : event::kErrIterLim);
                    char message[160];
                    std::snprintf(message, sizeof message,
                                  "Timestep too small at t=%.17g, timestep = %.17g", time, delta);
                    return fail("Timestep too small", message, delta, event::kErrTimestep);
                }
            }

            // dctran.c:930-934: EVTbackup to the next attempt's time.
            hooks.backup(time, delta, ckt_mode);
        }

        // nextTime (dctran.c:355-425): accept the point.
        const double accepted_delta = delta_old[0];
        ckt.rotate_state();
        evt.host().time = time;
        if (const int rc = accept_step_evt(accept_list, cached, time, solution, ckt.integrator_ctx,
                                           hooks, min_break, ckt_break))
            return fail_past_break(rc);
        if (time > breaks[0]) hooks.clr_break();

        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            if (soa_warned[d]) continue;
            const auto& dev = ckt.devices()[d];
            auto soa = dev->check_soa(solution);
            if (!soa.ok) {
                std::fprintf(stderr, "Warning: SOA violation in %s: %s = %g (limit %g)\n",
                             dev->name().c_str(), soa.param_name, soa.value, soa.limit);
                soa_warned[d] = 1;
            }
        }
        ckt_break = false;

        if (interp) {
            interpolate_and_store_outputs(time, accepted_delta, tstep, tstop, n, solution,
                                          sol_prev, next_output_index, store_point);
            if (time == tstop &&
                (tran_result.time.empty() || tran_result.time.back() < tstop))
                store_point(tstop, solution);
        } else if (time >= tstart) {
            store_point(time, solution);
        }
        sol_prev = solution;
        // dctran.c:420-425: EVTaccept after the dump.
        hooks.accept(time, ckt_mode);

        finished = almost_equal_ulps(time, tstop, 100);
    }

    // ---------------------------------------------------------------
    // 5. Clean up (dctran.c:452-474)
    // ---------------------------------------------------------------
    cleanup_transient_devices(ckt);
    flush_points();
    ckt.set_job_rhs_old(solution);
    ckt.keep_matrix(std::move(solver));
    write_history(event::kOk);

    tran_result.rejected_steps = rejected;
    add_diagnostics(tran_result.status);
    set_events(event::kOk);
    tran_result.status.converged = true;
    tran_result.status.iterations = total_newton_iters;
    tran_result.status.elapsed_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - t_start).count();
    return tran_result;
}

}  // namespace neospice
