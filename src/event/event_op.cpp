// EVTop, the XSPICE branch of DCop and CKTload for neospice circuits with
// event instances. See event_op.hpp.
#include "event/event_op.hpp"

#include "core/circuit.hpp"
#include "core/ckt_mode.hpp"
#include "core/dc.hpp"
#include "core/solver_iface.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace neospice::event {

void apply_event_options(EventKernel& kernel, const SimOptions& opts) {
    // cktsopt.c:210-220
    if (opts.maxopalter) kernel.limits().max_op_alternations = *opts.maxopalter;
    if (opts.maxevtiter) kernel.limits().max_event_passes = *opts.maxevtiter;
    if (opts.noopalter) kernel.options().op_alternate = false;
    // cktsopt.c:240-242: the flag is only ever set.
    if (opts.autopartial) kernel.mif().auto_partial.global = true;
}

EnhConvLimit conv_limit_from_options(const SimOptions& opts) {
    EnhConvLimit limit;
    limit.enabled = opts.convlimit;
    limit.step = opts.convstep;
    limit.abs_step = opts.convabsstep;
    return limit;
}

void refuse_event_analysis(const Circuit& ckt, const char* analysis) {
    if (!ckt.has_event_instances()) return;
    throw UnsupportedInputError(std::string(analysis) +
                                " of a circuit with XSPICE event-driven instances is not "
                                "supported yet");
}

bool ckt_load(Circuit& ckt, const std::vector<double>& rhs_old) {
    const int32_t n = ckt.num_vars();
    NumericMatrix mat(ckt.pattern());
    mat.clear();
    // The one-based arrays the translated loads read and write, as in
    // newton_solve.
    std::vector<double> one_based_solution(static_cast<std::size_t>(n) + 1, 0.0);
    std::vector<double> one_based_rhs(static_cast<std::size_t>(n) + 1, 0.0);
    std::copy(rhs_old.begin(), rhs_old.begin() + n, one_based_solution.begin() + 1);
    OneBasedEvalArrays arrays{one_based_solution.data(), one_based_rhs.data(),
                              static_cast<int32_t>(one_based_solution.size())};
    struct Guard {
        Guard(const IntegratorCtx& c, OneBasedEvalArrays& a) {
            tls_integrator_ctx = &c;
            tls_one_based_eval_arrays = &a;
        }
        ~Guard() {
            tls_one_based_eval_arrays = nullptr;
            tls_integrator_ctx = nullptr;
        }
    } guard(ckt.integrator_ctx, arrays);
    tls_device_load_error = false;
    for (Device* dev : ckt.device_load_order())
        dev->evaluate(rhs_old, mat, std::span<double>(one_based_rhs.data() + 1, n));
    const bool failed = tls_device_load_error;
    tls_device_load_error = false;
    return !failed;
}

namespace {

// The kernel of a circuit whose only MIF instances are analog.
EventKernel* analog_only_kernel(const Circuit& ckt) {
    return ckt.has_code_model_devices() && !ckt.has_event_instances() ? ckt.event_kernel()
                                                                      : nullptr;
}

}  // namespace

void publish_small_signal(Circuit& ckt, bool noise) {
    EventKernel* kernel = analog_only_kernel(ckt);
    if (!kernel) return;
    kernel->mif().circuit.anal_init = true;
    kernel->mif().circuit.anal_type = Analysis::Ac;
    kernel->host().mode = ckt.job_uic_bit() | MODEAC_BIT | (noise ? MODEACNOISE_BIT : 0);
    kernel->host().temp = ckt.options.temp;
}

std::size_t message_count(const Circuit& ckt) {
    const EventKernel* kernel = analog_only_kernel(ckt);
    return kernel ? kernel->diagnostics().size() : 0;
}

void append_messages(const Circuit& ckt, std::size_t first, SimStatus& status) {
    const EventKernel* kernel = analog_only_kernel(ckt);
    if (!kernel) return;
    for (std::size_t i = first; i < kernel->diagnostics().size(); ++i)
        status.warnings.push_back(kernel->diagnostics()[i].text);
}

namespace {

// The CKTcircuit fields the event calls of EVTop read, from the analog
// state now in ckt.
void publish_host(EventKernel& kernel, const Circuit& ckt) {
    HostState& host = kernel.host();
    host.mode = ckt.integrator_ctx.mode;
    host.time = ckt.integrator_ctx.current_time;
    host.temp = ckt.options.temp;
}

}  // namespace

// EVTop (evtop.c:71-197)
EventOpResult event_op(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                       long firstmode, long continuemode, bool first_call, SimStatus& status,
                       NewtonWorkspace* workspace) {
    EventKernel& kernel = *ckt.event_kernel();
    EventTraceSink* trace = kernel.trace_sink();
    EventOpResult out;

    // evtop.c:103-113
    if (first_call) kernel.op_mark_first_call();
    if (trace) trace->op_begin(kernel, firstmode, continuemode, first_call);

    // A full CKTop (ckt_op); `status` keeps the last one's statistics.
    // It returns CKTop's code: OPtran's E_TIMESTEP passes through
    // (cktop.c:93-104, evtop.c:136-144).
    auto full_op = [&]() {
        status.neospice_only_aid = false;
        int rc = kOk;
        out.analog = ckt_op(ckt, solver, solution, static_cast<int>(firstmode),
                            static_cast<int>(continuemode), status, workspace, -1, &rc);
        return rc;
    };

    bool firstime = true;
    for (;;) {
        // evtop.c:125-131
        ckt.integrator_ctx.mode = static_cast<int>(firstmode);
        publish_host(kernel, ckt);
        int converged = kernel.iterate();
        if (converged != 0) {
            if (trace) trace->op_alter(kernel, "evtiter_fail", converged);
            out.rc = converged;
            return out;
        }

        if (firstime) {
            // evtop.c:136-144
            firstime = false;
            converged = full_op();
            if (trace) trace->op_solve(kernel, "CKTop", converged, ckt.integrator_ctx.mode);
            if (converged != 0) {
                if (trace) trace->op_alter(kernel, "solve_fail", converged);
                out.rc = converged;
                return out;
            }
        } else {
            // evtop.c:147-157: NIiter(ckt, max_iter) in the continue mode,
            // CKTop when it fails. NIiter raises a limit below 100 to 100.
            ckt.integrator_ctx.mode = static_cast<int>(continuemode);
            SimOptions niiter_opts = ckt.options;
            niiter_opts.max_iter = std::max(ckt.options.itl1, 100);
            try {
                out.analog = workspace ? newton_solve(ckt, solver, solution, niiter_opts, *workspace)
                                       : newton_solve(ckt, solver, solution, niiter_opts);
            } catch (const std::runtime_error&) {
                out.analog.converged = false;
            }
            converged = out.analog.converged ? kOk : kErrIterLim;
            if (trace) trace->op_solve(kernel, "NIiter", converged, ckt.integrator_ctx.mode);
            if (converged != 0) {
                converged = full_op();
                if (trace)
                    trace->op_solve(kernel, "CKTop_fallback", converged, ckt.integrator_ctx.mode);
                if (converged != 0) {
                    if (trace) trace->op_alter(kernel, "solve_fail", converged);
                    out.rc = converged;
                    return out;
                }
            } else {
                status.converged = true;
                status.iterations = out.analog.iterations;
                status.residual = out.analog.residual;
                status.worst_node_idx = out.analog.worst_node_idx;
                status.neospice_only_aid = false;
            }
        }

        // evtop.c:161-162
        publish_host(kernel, ckt);
        kernel.call_hybrids();

        // evtop.c:165
        (kernel.statistics().op_alternations)++;

        // evtop.c:169-170
        if (!kernel.options().op_alternate) {
            if (trace) trace->op_alter(kernel, "noopalter", 0);
            return out;
        }

        // evtop.c:174-175
        const EventKernel::OutputQueue& output_queue = kernel.output_queue();
        if (output_queue.num_changed == 0) {
            if (trace) trace->op_alter(kernel, "nochange", 0);
            return out;
        }

        // evtop.c:178-197
        if (kernel.statistics().op_alternations >= kernel.limits().max_op_alternations) {
            // SPfrontEnd->IFerrorf(ERR_WARNING, ...) (frontend/outitf.c:1474-1493)
            kernel.add_diagnostic(true, "Warning: Too many analog/event-driven solution alternations\n");
            for (int i = 0; i < output_queue.num_changed; i++) {
                int output_index = output_queue.changed_index[static_cast<std::size_t>(i)];
                int port_index = kernel.output_info(output_index).port_index;
                const EventKernel::PortInfo& port = kernel.port_info(port_index);
                char buf[512];
                std::snprintf(buf, sizeof buf, "\n    Instance: %s\n    Connection: %s\n    Port: %d",
                              port.inst_name.c_str(), port.conn_name.c_str(), port.port_num);
                // ENHreport_conv_prob(ENH_EVENT_NODE, ...) prints to stdout
                // (xspice/enh/enh.c:96-97).
                kernel.add_diagnostic(false, "\nWARNING: Convergence problems at node (" +
                                                 port.node_name + ").  " + buf + "\n");
            }
            if (trace) trace->op_alter(kernel, "maxopalter", kErrIterLim);
            out.rc = kErrIterLim;
            return out;
        }

        if (trace) trace->op_alter(kernel, "continue", 0);
    }
}

// DCop with event instances (dcop.c:60-124)
EventOpResult event_dcop(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                         int uic_bit, SimStatus& status, NewtonWorkspace* workspace) {
    EventKernel& kernel = *ckt.event_kernel();

    // dcop.c:36-41: tell the code models the analysis type.
    kernel.mif().circuit.anal_type = Analysis::Dc;
    kernel.mif().circuit.anal_init = true;
    apply_event_options(kernel, ckt.options);
    const std::size_t first_diagnostic = kernel.diagnostics().size();

    // dcop.c:64-73
    EventOpResult out = event_op(ckt, solver, solution, uic_bit | MODEDCOP_BIT | MODEINITJCT_BIT,
                                 uic_bit | MODEDCOP_BIT | MODEINITFLOAT_BIT, true, status,
                                 workspace);
    kernel.op_save(true, 0.0);

    status.converged = out.rc == kOk;
    if (status.neospice_only_aid && out.rc == kOk)
        status.warnings.push_back(
            "operating point found only by a neospice-only convergence aid "
            "(no ngspice 47 counterpart)");
    for (std::size_t i = first_diagnostic; i < kernel.diagnostics().size(); ++i)
        status.warnings.push_back(kernel.diagnostics()[i].text);
    if (out.rc != kOk) return out;

    // dcop.c:89, 113-121: CKTload in MODEINITSMSIG before the dump.
    ckt.integrator_ctx.mode = uic_bit | MODEDCOP_BIT | MODEINITSMSIG_BIT;
    publish_host(kernel, ckt);
    if (!ckt_load(ckt, solution)) {
        status.converged = false;
        status.warnings.push_back("error: circuit reload failed.");
        out.rc = 1;
    }
    return out;
}

}  // namespace neospice::event
