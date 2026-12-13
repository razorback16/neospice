// Event small-signal operating point (plan decision D5): the XSPICE block of
// ACan (acan.c:64-68, 118-148, 208-216) and NOISEan (noisean.c:66-70,
// 171-218, 333-343) for a circuit with event instances.
#include "core/ac_events.hpp"

#include "core/ckt_mode.hpp"
#include "core/newton.hpp"
#include "core/neo_solver.hpp"
#include "core/solver_iface.hpp"
#include "core/topology.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_op.hpp"
#include "event/kernel.hpp"
#include "event/trace_writer.hpp"

#include <cstring>
#include <stdexcept>
#include <string>

namespace neospice {

int event_small_signal_op(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                          const char* job, SimStatus& status) {
    const bool noise = std::strcmp(job, "noise") == 0;
    event::EventKernel& kernel = *ckt.event_kernel();

    // An instance without a code model (a kernel built by hand) cannot be
    // called (as in the event transient, core/transient_events.cpp).
    for (int i = 0; i < kernel.counts().num_insts; ++i)
        if (kernel.instance(i).model == nullptr)
            throw UnsupportedInputError(std::string(noise ? "Noise" : "AC") +
                                        " analysis of XSPICE instance " +
                                        kernel.instance(i).name + ": it has no code model");

    // The analog set-up of solve_dc for the operating point: temperature,
    // the CKTic start vector with .nodeset/.ic, the topology diagnostics.
    ckt.clear_operating_point();
    ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
    solution = ckt.job_start_vector();
    seed_nodeset_ic(ckt, solution);
    ckt.integrator_ctx.options = &ckt.options;
    check_topology(ckt);

    // CKTdoJob runs EVTsetup before the analysis (cktdojob.c:188-205).
    kernel.setup(job);

    // acan.c:64-68, noisean.c:66-70: tell the code models the analysis type.
    kernel.mif().circuit.anal_type = event::Analysis::Dc;
    kernel.mif().circuit.anal_init = true;
    event::apply_event_options(kernel, ckt.options);

    // The trace patch's records of ACan/NOISEan (evt_trace_analysis before
    // EVTop, evt_trace_small_signal_op after it, evt_trace_history after
    // EVTop_save), and the writer's CKTnoncon for the analog_call records
    // while the operating point runs.
    event::EventTraceSink* trace = kernel.trace_sink();
    auto* writer = dynamic_cast<event::EventTraceWriter*>(trace);
    struct NonconScope {
        event::EventTraceWriter* writer;
        ~NonconScope() {
            if (writer) writer->set_noncon_source(nullptr);
        }
    } noncon_scope{writer};
    if (writer) {
        writer->set_noncon_source([&kernel, &ckt]() {
            return XspiceHybridDevice::ckt_noncon(ckt.device_load_order(),
                                                  kernel.mif().instance);
        });
        writer->write_header(kernel, job);
    }
    const std::size_t first_diagnostic = kernel.diagnostics().size();

    // acan.c:118-128, noisean.c:171-182: EVTop from MODEDCOP|MODEINITJCT with
    // CKTmode's MODEUIC, then EVTop_save(ckt, MIF_TRUE, 0.0). The cached
    // .op solution is never reused here: ngspice 47 always runs EVTop.
    const int uic_bit = ckt.job_uic_bit();
    status = SimStatus{};
    const event::EventOpResult evt =
        event::event_op(ckt, solver, solution, uic_bit | MODEDCOP_BIT | MODEINITJCT_BIT,
                        uic_bit | MODEDCOP_BIT | MODEINITFLOAT_BIT, true, status);
    if (trace) trace->small_signal_op(job, evt.rc);
    kernel.op_save(true, 0.0);
    if (writer) writer->write_history(kernel, job, evt.rc);
    ckt.set_job_rhs_old(solution);

    for (std::size_t i = first_diagnostic; i < kernel.diagnostics().size(); ++i)
        status.warnings.push_back(kernel.diagnostics()[i].text);

    // Plan decision U3: ngspice 47 discards the EVTop error (acan.c:122-128
    // overwritten at acan.c:148-149, noisean.c:175-181 at noisean.c:217-218)
    // and computes the small-signal analysis around the unconverged state.
    // That is a dead store (docs/evidence/mixed-signal/phase6-defects/
    // README.md section 4): the analog branch of the same statement stops
    // with these messages (acan.c:134-140, noisean.c:200-207), as do the
    // `hertz` loop, DCop and DCtrCurv. neospice stops.
    if (evt.rc != event::kOk) {
        status.converged = false;
        const std::string detail = evt.rc == event::kErrIterLim ? " iteration limit reached"
                                   : evt.rc == event::kErrTimestep ? " Timestep too small"
                                                                   : "";
        const std::string message = std::string(noise ? "NOISE" : "AC") +
                                    " operating point failed -" + detail;
        if (!ckt.options.no_throw) throw SimulationError(message, status);
        status.warnings.push_back(message);
        return evt.rc;
    }
    status.converged = true;
    if (status.neospice_only_aid)
        status.warnings.push_back(
            "operating point found only by a neospice-only convergence aid "
            "(no ngspice 47 counterpart)");
    ckt.set_operating_point(solution);
    std::vector<int32_t> rows, cols;
    if (auto* neo = dynamic_cast<NeoSolver*>(&solver); neo && neo->pivot_order(rows, cols))
        ckt.set_operating_point_pivots(std::move(rows), std::move(cols));

    // acan.c:145-148, noisean.c:215-218: CKTload in MODEDCOP|MODEINITSMSIG
    // (keeping MODEUIC) on the operating point.
    ckt.integrator_ctx.mode = uic_bit | MODEDCOP_BIT | MODEINITSMSIG_BIT;
    kernel.host().mode = ckt.integrator_ctx.mode;
    if (!event::ckt_load(ckt, solution)) {
        status.converged = false;
        const std::string message = "error: circuit reload failed.";
        if (!ckt.options.no_throw) throw SimulationError(message, status);
        status.warnings.push_back(message);
        return 1;
    }

    // acan.c:210-215, noisean.c:335-342: the code models see the AC analysis
    // type from here on. The small-signal CKTmode of the frequency loop
    // (acan.c:308 MODEAC, noisean.c:431 MODEAC|MODEACNOISE, keeping MODEUIC)
    // is the host mode XspiceHybridDevice::ac_stamp passes to MIFload.
    kernel.mif().circuit.anal_init = true;
    kernel.mif().circuit.anal_type = event::Analysis::Ac;
    ckt.integrator_ctx.mode = uic_bit | MODEAC_BIT | (noise ? MODEACNOISE_BIT : 0);
    kernel.host().mode = ckt.integrator_ctx.mode;
    return event::kOk;
}

}  // namespace neospice
