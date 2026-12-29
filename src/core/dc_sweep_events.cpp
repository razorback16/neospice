/**********
Portions of this file are translated from ngspice 47
src/spicelib/analysis/dctrcurv.c (DCtrCurv), its XSPICE block by Georgia
Tech Research Corporation (gtri - wbk). See NOTICE and CREDITS.md for full
attribution.
**********/

// The XSPICE event DC sweep driver (plan decisions D1, D2, D4, D7): DCtrCurv
// for a circuit with event instances (dctrcurv.c:291-366). The sweep itself
// (levels, start values, stop test, next step, restore, columns) is the
// analog driver's, shared through core/dc_sweep_detail.hpp; only the work
// at each point differs:
//
//  - the first point of every inner sweep runs EVTop with first_call
//    (dctrcurv.c:335-346);
//  - every other point runs one NIiter from the predicted mode, calls every
//    hybrid and runs EVTop only when NIiter failed or an event output
//    changed (dctrcurv.c:348-364);
//  - every EVTop is followed by EVTop_save, which appends to the history
//    of each event node whose value changed (evtop.c:211-278).
//
// There is no CKTop fallback and no newcompat.hs branch: dctrcurv.c:293-316
// apply only without event instances.
#include "core/dc.hpp"
#include "core/dc_sweep_detail.hpp"

#include "core/ckt_mode.hpp"
#include "core/newton.hpp"
#include "core/solver_iface.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_op.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/trace_writer.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace neospice {

DCSweepResult solve_dc_sweep_events(Circuit& ckt, const std::vector<DCSweepParam>& params) {
    using namespace dc_sweep_detail;
    auto t_start = std::chrono::steady_clock::now();
    if (params.empty() || params.size() > 2) {
        throw std::invalid_argument("DC sweep requires one or two sweep parameters");
    }
    // Both levels may name the same source, as in ngspice 47.
    for (const auto& p : params) validate_sweep_range(p);

    event::EventKernel& kernel = *ckt.event_kernel();

    // An instance without a code model (a kernel built by hand) cannot be
    // called.
    for (int k = 0; k < kernel.counts().num_insts; ++k)
        if (kernel.instance(k).model == nullptr)
            throw UnsupportedInputError("DC sweep analysis of XSPICE instance " +
                                        kernel.instance(k).name + ": it has no code model");

    // CKTdoJob runs EVTsetup before the analysis (cktdojob.c:188-205).
    if (kernel.setup("dc") != 0)
        throw SimulationError("XSPICE event setup failed", SimStatus{false});

    std::vector<SweepLevel> levels = resolve_levels(ckt, params);
    const int nest_level = static_cast<int>(levels.size()) - 1;

    // CKTtime stays at the last sweep value when the analysis ends: an
    // analysis after it in the same run starts with it, as CKTtime is reset
    // only at job start (cktdojob.c:134-137).
    std::vector<ASRCDevice*> asources = behavioral_sources(ckt);
    SourceTime saved_time{asources, ckt.integrator_ctx.current_time};
    RestoreSweep restore{levels, saved_time, ckt, 0, false};

    // dctrcurv.c:78-86
    const int uic_bit = ckt.job_uic_bit();
    ckt.integrator_ctx.options = &ckt.options;
    set_ckt_time(ckt, asources, 0.0);
    IntegratorCtx& ctx = ckt.integrator_ctx;
    ctx.delta = levels[0].step;
    for (int j = 0; j < 7; ++j) ctx.delta_old[j] = ctx.delta;
    ctx.order = 1;
    ctx.mode = uic_bit | MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
    apply_start_values(ckt, levels, restore);
    // Invalid model expressions are input errors, not nonconvergence.
    ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);

    // dctrcurv.c:167-174: tell the code models what mode we're in.
    kernel.mif().circuit.anal_type = event::Analysis::Dc;
    kernel.mif().circuit.anal_init = true;
    event::apply_event_options(kernel, ckt.options);
    const std::size_t first_diagnostic = kernel.diagnostics().size();

    // The CKTcircuit fields the event calls read (CKTmode, CKTtime,
    // CKTdelta = TRCVvStep[0], CKTtemp), from the analog state now in ckt.
    auto publish_host = [&]() {
        event::HostState& host = kernel.host();
        host.mode = ctx.mode;
        host.time = ctx.current_time;
        host.delta = ctx.delta;
        std::copy(std::begin(ctx.delta_old), std::end(ctx.delta_old), host.delta_old);
        host.temp = ckt.options.temp;
    };
    publish_host();

    // The trace (evt_trace_analysis after dctrcurv.c:174, patched) and the
    // writer's CKTnoncon while the sweep runs (see XspiceHybridDevice::ckt_noncon).
    event::EventTraceSink* trace = kernel.trace_sink();
    auto* writer = dynamic_cast<event::EventTraceWriter*>(trace);
    struct NonconScope {
        event::EventTraceWriter* writer;
        ~NonconScope() {
            if (writer) writer->set_noncon_source(nullptr);
        }
    } noncon_scope{writer};
    if (writer) {
        writer->write_header(kernel, "dc");
        writer->set_noncon_source([&kernel, &ckt]() {
            return XspiceHybridDevice::ckt_noncon(ckt.device_load_order(), kernel.mif().instance);
        });
    }

    // Result: inner sweep variable is the x-axis (ngspice convention)
    DCSweepResult sweep_result;
    sweep_result.sweep_var = lower_name(params.front().source_name);
    sweep_result.sweep_vector = sweep_vector_name(levels[0].kind);

    auto solver = make_solver(ckt.num_vars(), ckt.is_linear());
    solver->symbolic(ckt.pattern());
    ckt.continue_job_matrix(*solver);
    NewtonWorkspace workspace(ckt.pattern());

    // CKTrhsOld at the start, as in the analog sweep.
    std::vector<double> solution = ckt.job_start_vector();
    seed_nodeset_ic(ckt, solution);

    SweepColumns columns(ckt, sweep_result);

    // The sweep point of every history entry (EventPoint::sweep_point): the
    // entries op_save appended at that point.
    const int num_nodes = kernel.counts().num_nodes;
    std::vector<std::vector<int>> entry_points(static_cast<std::size_t>(num_nodes));
    // EVTop_save (evtop.c:211-278) with the step label of the point. The
    // label is the sweep value saved before EVTop, never evt_step after it:
    // an OPtran inside EVTop overwrites evt_step (optran.c:609,698-700;
    // a proven ngspice 47 defect).
    auto op_save = [&](double step, int point) {
        kernel.op_save(false, step);
        for (int k = 0; k < num_nodes; ++k) {
            auto& points = entry_points[static_cast<std::size_t>(k)];
            const std::size_t size = kernel.node_history(k).size();
            while (points.size() < size) points.push_back(point);
        }
    };

    SimStatus op_status;
    int rc = event::kOk;
    const bool shared_target = shares_target(levels, nest_level);
    std::vector<double> outer_values;

    int i = 0;
    int point = 0;
    bool first_time = true;
    for (;;) {
        if (past_stop(ckt, levels[i])) {
            // This level is done: step the next outer one and restart the
            // inner sweep from junction initialization.
            ++i;
            first_time = true;
            ctx.mode = uic_bit | MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
            if (i > nest_level) break;
        } else {
            while (--i >= 0) set_start(ckt, levels[i]);

            ckt.rotate_state();

            // dctrcurv.c:318-333: the step of the point is the value of the
            // first (innermost) source: VSRCdcValue, ISRCdcValue, CKTtemp -
            // CONSTCtoK, and for a resistance the instance's RESresist (plan
            // D4: ngspice 47 reads the model as an instance there, a
            // reference defect).
            const double step = value_of(ckt, levels[0]);
            kernel.mif().circuit.evt_step = step;
            if (trace) trace->dc_point(first_time, step, ctx.current_time, point);

            const long firstmode = uic_bit | MODEDCTRANCURVE_BIT | MODEINITJCT_BIT;
            const long continuemode = uic_bit | MODEDCTRANCURVE_BIT | MODEINITFLOAT_BIT;
            if (first_time) {
                // dctrcurv.c:335-346
                const event::EventOpResult op =
                    event::event_op(ckt, *solver, solution, firstmode, continuemode, true,
                                    op_status, &workspace);
                if (trace) trace->dc_evtop(true, op.rc, kernel.mif().circuit.evt_step);
                op_save(step, point);
                if (op.rc != event::kOk) {
                    rc = op.rc;
                    break;
                }
            } else {
                // dctrcurv.c:351: NIiter(ckt, CKTdcTrcvMaxIter); NIiter
                // raises a limit below 100 to 100.
                SimOptions point_opts = ckt.options;
                point_opts.max_iter = std::max(ckt.options.itl2, 100);
                NewtonResult res;
                try {
                    res = newton_solve(ckt, *solver, solution, point_opts, workspace);
                } catch (const std::runtime_error&) {
                    res.converged = false;
                }
                const int converged = res.converged ? event::kOk : event::kErrIterLim;
                // dctrcurv.c:352: every hybrid, whether NIiter converged or
                // not (no early stop outside transient).
                publish_host();
                kernel.call_hybrids();
                const int num_changed = kernel.output_queue().num_changed;
                if (trace) trace->dc_niiter(converged, num_changed);
                // dctrcurv.c:353-364
                if (converged != event::kOk || num_changed != 0) {
                    const event::EventOpResult op =
                        event::event_op(ckt, *solver, solution, firstmode, continuemode, false,
                                        op_status, &workspace);
                    if (trace) trace->dc_evtop(false, op.rc, kernel.mif().circuit.evt_step);
                    op_save(step, point);
                    if (op.rc != event::kOk) {
                        rc = op.rc;
                        break;
                    }
                }
            }

            // dctrcurv.c:369-378: CKTtime becomes the point's sweep value.
            ctx.mode = uic_bit | MODEDCTRANCURVE_BIT | MODEINITPRED_BIT;
            const double sweep_x = value_of(ckt, levels[0]);
            set_ckt_time(ckt, asources, sweep_x);
            // CKTdump (dctrcurv.c:425)
            columns.collect_point(solution, sweep_x);

            if (first_time) {
                first_time = false;
                if (const int32_t ns = ckt.num_states(); ns > 0)
                    std::copy_n(ckt.state0(), ns, ckt.state1());
            }
            i = 0;
            ++point;
        }

        // nextstep
        step_level(ckt, levels, i, nest_level, shared_target, outer_values);
    }

    // DCtrCurv leaves CKTrhsOld at the last point it solved.
    ckt.set_job_rhs_old(solution);
    ckt.keep_matrix(std::move(solver));

    // The node histories of the job (the patch's history record at each
    // return of DCtrCurv) and the event result of the analysis.
    if (writer) writer->write_history(kernel, "dc", rc);
    sweep_result.events = event::make_event_result(kernel, "dc");
    sweep_result.events->rc = rc;
    for (event::EventNodeResult& node : sweep_result.events->nodes) {
        const auto& points = entry_points[static_cast<std::size_t>(node.index)];
        for (std::size_t k = 0; k < node.points.size() && k < points.size(); ++k)
            node.points[k].sweep_point = points[k];
    }

    SimStatus status = op_status;
    status.converged = rc == event::kOk;
    for (std::size_t k = first_diagnostic; k < kernel.diagnostics().size(); ++k)
        status.warnings.push_back(kernel.diagnostics()[k].text);
    auto t_end = std::chrono::steady_clock::now();
    status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
    if (rc != event::kOk && !ckt.options.no_throw) {
        // doAnalyses reports E_ITERLIM as "iteration limit reached"
        // (sperror.c:66) and an OPtran E_TIMESTEP with the errMsg OPtran
        // set, CKTtrouble(ckt, "Timestep too small") (optran.c:818).
        throw SimulationError(rc == event::kErrIterLim ? "DC sweep failed: iteration limit reached"
                              : rc == event::kErrTimestep ? "DC sweep failed: Timestep too small"
                                                          : "DC sweep failed to converge",
                              status);
    }
    sweep_result.status = status;
    return sweep_result;
}

}  // namespace neospice
