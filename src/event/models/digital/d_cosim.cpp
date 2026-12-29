// Translated from ngspice 47 src/xspice/icm/digital/d_cosim/cfunc.mod
// (ucm_d_cosim and its helpers callback, cosim_dlopen, accept_output, output,
// advance, run and check_input) and ifspec.ifs, Copyright 2023 Giles Atkinson.
//
// Loads a shared library that holds a digital simulation (Verilator, Icarus
// Verilog, GHDL or plain C) and drives it through the interface of
// event/cosim.h. The library runs only on accepted time steps: the model
// declares itself irreversible, queues its inputs during the event phase and
// replays them in the STEP_PENDING call. When the library produces output
// inside the step, the model asks for a temporary breakpoint there, and the
// step is repeated up to that time.
//
// Differences from 47:
//   - the caller must allow the model (event/external_code.hpp);
//   - the library is unloaded at the end of each analysis. 47 keeps it loaded
//     when a deck has a second analysis and does not call its cleanup
//     function for the first;
//   - a library that sets no step or no in_fn function ends the run with an
//     error. 47 calls the null pointer.
#include "event/cosim.h"
#include "event/external_code.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace neospice::event::models::digital {

namespace {

[[maybe_unused]] constexpr bool kEventReadsAnalogState = false;

static_assert(sizeof(Digital_t) == sizeof(Digital));
static_assert(static_cast<int>(DigitalState::Unknown) == UNKNOWN);
static_assert(static_cast<int>(DigitalStrength::Undetermined) == UNDETERMINED);

// ifspec.ifs positions.
constexpr int kDIn = 0;
constexpr int kDOut = 1;
constexpr int kDInout = 2;
constexpr int kDelay = 0;
constexpr int kSimulation = 1;
constexpr int kLibArgs = 2;
constexpr int kSimArgs = 3;
constexpr int kQueueSize = 4;
constexpr int kIrreversible = 5;
constexpr int kCosimInstance = 0;  // static variable

// struct pend_in (cfunc.mod:62-66): a queued input.
struct PendIn {
    double when = 0.0;       // Due time.
    unsigned int which = 0;  // Index of input.
    Digital_t what{};        // The value.
};

// struct instance (cfunc.mod:70-83). The library gets the co_info base.
struct Instance : co_info {
    int q_index = -1;              // Queue index (last active entry).
    unsigned int q_length = 0;     // Size of input queue.
    std::vector<PendIn> q;         // The input queue.
    unsigned int in_ports = 0;     // Number of XSPICE inputs.
    unsigned int out_ports = 0;    // Number of XSPICE outputs.
    unsigned int inout_ports = 0;  // Number of XSPICE inout ports.
    unsigned int op_pending = 0;   // Output is pending.
    std::vector<Digital_t> out_vals;  // The new output values.
    double last_step = 0.0;        // Time of previous accepted step.
    double extra = 0.0;            // Margin to extend timestep.
    void* so_handle = nullptr;     // dlopen() handle to the simulation binary.
    // Not in 47: the current model call, null outside one, and the storage of
    // lib_argv and sim_argv.
    CallContext* ctx = nullptr;
    std::vector<const char*> lib_args;
    std::vector<const char*> sim_args;
};

std::string format(const char* fmt, auto... args) {
    char buf[512];
    std::snprintf(buf, sizeof buf, fmt, args...);
    return buf;
}

// callback (cfunc.mod:87-120)
void callback(MifInstance& inst, int reason) {
    if (reason != kMifCbDestroy) return;
    MifValue& v = inst.inst_var[kCosimInstance].element[0];
    auto* ip = static_cast<Instance*>(v.pvalue);
    if (!ip) return;
    v.pvalue = nullptr;
    if (ip->cleanup) (*ip->cleanup)(ip);
    if (ip->so_handle) {
        const std::string error = close_library(ip->so_handle);
        if (!error.empty())
            std::fprintf(stderr, "Error unloading co-simulation: %s\n", error.c_str());
    }
    delete ip;
}

// cosim_dlopen as the library calls it (info.dlopen_fn).
void* cosim_dlopen(const char* fn) {
    std::string error;
    void* handle = open_cosim_library(fn, error);
    if (!handle) std::fputs(error.c_str(), stderr);
    return handle;
}

// accept_output (cfunc.mod:192-216): called when a co-simulator output
// changes. Out-of-range values for bit_num must be ignored.
void accept_output(co_info* pinfo, unsigned int bit_num, Digital_t* val) {
    auto* ip = static_cast<Instance*>(pinfo);
    if (bit_num >= ip->out_ports + ip->inout_ports || ip->ctx == nullptr) return;
    const auto* out_vals = static_cast<const Digital_t*>(ip->ctx->event_get_ptr(1, 0));
    if (ip->op_pending == 0) {
        /* Prepare pending output. */
        std::copy(out_vals, out_vals + ip->out_ports, ip->out_vals.begin());
        ip->op_pending = 1;
    }
    ip->out_vals[bit_num] = *val;
}

bool differs(const Digital_t& a, const Digital_t& b) {
    return a.state != b.state || a.strength != b.strength;
}

// output (cfunc.mod:226-285): push pending outputs, usually sent back from
// the future.
void output(Instance* ip, CallContext& ctx) {
    double delay = ctx.param_real(kDelay) - (ctx.time() - ip->vtime);
    if (delay <= 0) {
        ctx.message_send(format("WARNING: output scheduled with impossible "
                                "delay (%g) at %g/%g.", delay, ctx.time(), ip->vtime));
        delay = 1e-12;
    }
    auto* out_vals = static_cast<Digital_t*>(ctx.event_get_ptr(1, 0));  // XSPICE rotating memory

    const auto drive = [&](int conn, unsigned int count, unsigned int first) {
        for (unsigned int i = 0, j = first; i < count; ++i, ++j) {
            const int port = static_cast<int>(i);
            if (differs(ip->out_vals[j], out_vals[j])) {
                out_vals[j] = ip->out_vals[j];
                ctx.output_state(conn, port) = static_cast<DigitalState>(out_vals[j].state);
                ctx.output_strength(conn, port) = static_cast<DigitalStrength>(out_vals[j].strength);
                ctx.output_delay(conn, port) = delay;
                ctx.output_changed(conn, port) = true;
            } else {
                ctx.output_changed(conn, port) = false;
            }
        }
    };
    drive(kDOut, ip->out_ports, 0);
    drive(kDInout, ip->inout_ports, ip->out_ports);
    ip->op_pending = 0;
}

// advance (cfunc.mod:289-358): run the co-simulation. Returns 1 if the
// timestep was truncated.
int advance(Instance* ip, CallContext& ctx) {
    /* The co-simulator should advance to the time in ip->info.vtime,
     * but should pause when output is generated and update vtime.
     */
    (*ip->step)(ip);

    if (!ip->op_pending) return 0;

    /* The co-simulator produced some output. */
    if (ctx.time() - ip->vtime <= ctx.param_real(kDelay)) {
        output(ip, ctx);  // Normal output, unlikely.
        return 0;
    }

    /* Something changed that may alter the future of the
     * SPICE simulation.  Truncate the current timestep so that
     * SPICE will see the pending output, which currently occurred
     * in the past.
     */
    double when = ip->vtime + ip->extra;
    if (ctx.analog_set_temp_bkpt(when)) {
        /* Failed to set breakpoint, as it was probably too early. Try and
         * recover: this may lead to a warning on output.
         */
        const double delta = (ctx.time() - ip->vtime) / 1000;
        when = ip->vtime;
        if (when < ip->last_step) {
            ctx.message_send(format("WARNING: client simulator requested "
                                    "output in the past: %.16g < %.16g", when, ip->last_step));
            when = ip->last_step - delta;
        }
        do {
            when += delta;
        } while (ctx.analog_set_temp_bkpt(when));
    }

    /* Any remaining input events are in an alternate future. */
    ip->q_index = -1;
    return 1;
}

// run (cfunc.mod:362-440): called from the main function to run the
// co-simulation.
void run(Instance* ip, CallContext& ctx) {
    if (ip->q_index < 0) {
        /* No queued input, advance to current TIME. */
        ip->vtime = ctx.time();
        if (!advance(ip, ctx)) ip->last_step = ip->vtime;
        return;
    }

    /* Scan the queue. */
    const double sim_started = ip->vtime;
    for (int i = 0; i <= ip->q_index; ++i) {
        PendIn* rp = &ip->q[static_cast<std::size_t>(i)];
        if (rp->when <= sim_started) {
            /* Not expected.  */
            ctx.message_send(format("Warning simulated event is in the past:\n"
                                    "XSPICE %.16g\nEvent  %.16g\nCosim  %.16g",
                                    ctx.time(), rp->when, ip->vtime));
            ctx.message_send(format("i=%d index=%d", i, ip->q_index));
            continue;
        }

        /* Step the simulation forward to the input event time. */
        ip->vtime = rp->when;
        if ((ip->method == Normal || ip->method == Both) && advance(ip, ctx)) {
            ip->q_index = -1;
            return;
        }

        /* Pass input change to simulation. */
        (*ip->in_fn)(ip, rp->which, &rp->what);
        while (i < ip->q_index && ip->q[static_cast<std::size_t>(i) + 1].when == rp->when) {
            /* Another change at the same time. */
            ++i;
            rp = &ip->q[static_cast<std::size_t>(i)];
            (*ip->in_fn)(ip, rp->which, &rp->what);
        }

        /* Simulator requested to run after input change. */
        if ((ip->method == After_input || ip->method == Both) && advance(ip, ctx)) {
            ip->q_index = -1;
            return;
        }
    }

    /* All input was processed.  Advance to end of the timestep. */
    ip->q_index = -1;
    if (ip->method == Normal && ctx.time() > ip->vtime) {
        ip->vtime = ctx.time();
        if (advance(ip, ctx)) return;
    }
    ip->last_step = ip->vtime;
}

// check_input (cfunc.mod:446-481): whether an input value has changed.
bool check_input(Instance* ip, CallContext& ctx, const Digital_t& ov, const PendIn& rp) {
    if (!differs(ov, rp.what)) return false;
    if (++ip->q_index < static_cast<int>(ip->q_length)) {
        /* Record this event. */
        ip->q[static_cast<std::size_t>(ip->q_index)] = rp;
        return true;
    }
    /* Queue is full.  Handle that by forcing a shorter timestep. */
    --ip->q_index;
    while (ip->q_index >= 0 && ip->q[static_cast<std::size_t>(ip->q_index)].when >= rp.when)
        --ip->q_index;
    if (ip->q_index >= 0)
        ctx.analog_set_temp_bkpt((rp.when + ip->q[static_cast<std::size_t>(ip->q_index)].when) / 2);
    else /* This should never happen. */
        ctx.message_send(format("Error: Event queue overflow at %e.", rp.when));
    return true;
}

Digital_t to_c(const Digital& d) {
    return {static_cast<Digital_State_t>(d.state), static_cast<Digital_Strength_t>(d.strength)};
}

unsigned int ports(CallContext& ctx, int conn) {
    return ctx.port_null(conn) ? 0 : static_cast<unsigned int>(ctx.port_size(conn));
}

// The null-terminated argument vector of a string array parameter.
std::vector<const char*> arguments(CallContext& ctx, int param) {
    std::vector<const char*> args;
    if (ctx.param_null(param)) return args;
    for (int i = 0; i < ctx.param_size(param); ++i)
        args.push_back(ctx.param_string(param, i).c_str());
    args.push_back(nullptr);
    return args;
}

class DCosim final : public EventModel {
public:
    // ucm_d_cosim (cfunc.mod:485-747)
    void call(CallContext& ctx) const override {
        if (ctx.init()) {
            init(ctx);
            return;
        }

        auto* ip = static_cast<Instance*>(ctx.static_var(kCosimInstance).pvalue);
        if (!ip) {
            /* Error state.  Do nothing at all. */
            for (unsigned int i = 0; i < ports(ctx, kDOut); ++i)
                ctx.output_changed(kDOut, static_cast<int>(i)) = false;
            for (unsigned int i = 0; i < ports(ctx, kDInout); ++i)
                ctx.output_changed(kDInout, static_cast<int>(i)) = false;
            return;
        }
        const InCall in_call(*ip, ctx);
        auto* in_vals = static_cast<Digital_t*>(ctx.event_get_ptr(0, 0));  // XSPICE rotating memory

        if (ctx.time() == 0.0) {
            /* Starting, so inputs may be settling. */
            for (unsigned int i = 0; i < ip->in_ports; ++i) {
                Digital_t ival = to_c(ctx.input_digital(kDIn, static_cast<int>(i)));
                (*ip->in_fn)(ip, i, &ival);
                in_vals[i] = ival;
            }
            for (unsigned int i = 0; i < ip->out_ports; ++i)
                ctx.output_changed(kDOut, static_cast<int>(i)) = false;
            for (unsigned int i = 0; i < ip->inout_ports; ++i) {
                Digital_t ival = to_c(ctx.input_digital(kDInout, static_cast<int>(i)));
                (*ip->in_fn)(ip, i + ip->in_ports, &ival);
                in_vals[i + ip->in_ports] = ival;
                ctx.output_changed(kDInout, static_cast<int>(i)) = false;
            }
            return;
        }

        if (ctx.call_type() == CallType::Analog) return;  // Belt and braces

        /* Check for pending output. */
        if (ip->op_pending) {
            output(ip, ctx);
        } else {
            for (unsigned int i = 0; i < ip->out_ports; ++i)
                ctx.output_changed(kDOut, static_cast<int>(i)) = false;
            for (unsigned int i = 0; i < ip->inout_ports; ++i)
                ctx.output_changed(kDInout, static_cast<int>(i)) = false;
        }

        /* Check TIME as it may have gone backwards after a failed time-step. */
        int index = ip->q_index;
        while (index >= 0 && ctx.time() < ip->q[static_cast<std::size_t>(index)].when) --index;
        ip->q_index = index;

        if (ctx.call_type() == CallType::EventDriven) {
            /* New input is expected here. */
            PendIn input;
            input.when = ctx.time();

            unsigned int limit = ip->in_count + ip->inout_count;
            const unsigned int max = limit < ip->in_ports ? limit : ip->in_ports;
            limit -= max;

            for (input.which = 0; input.which < max; ++input.which) {
                input.what = to_c(ctx.input_digital(kDIn, static_cast<int>(input.which)));
                if (check_input(ip, ctx, in_vals[input.which], input))
                    in_vals[input.which] = input.what;
            }

            if (limit > ip->inout_ports) limit = ip->inout_ports;
            for (unsigned int i = 0; i < limit; ++i, ++input.which) {
                input.what = to_c(ctx.input_digital(kDInout, static_cast<int>(i)));
                if (check_input(ip, ctx, in_vals[input.which], input))
                    in_vals[ip->in_ports + i] = input.what;
            }
        } else if (ctx.call_type() == CallType::StepPending) {
            /* The current timestep succeeded.  Run the co-simulator code
             * forward, replaying any saved input events.
             */
            if (ip->last_step == 0.0) {
                /* First step.  "Step" the co-simulation to time zero,
                 * as that may trigger initialisations.
                 */
                if (advance(ip, ctx)) return;
            }

            if (ctx.time() <= ip->vtime)
                ctx.message_send(format("XSPICE time is behind vtime:\n"
                                        "XSPICE %.16g\nCosim  %.16g", ctx.time(), ip->vtime));
            run(ip, ctx);
        }
    }

private:
    // Gives accept_output the current call, as g_mif_info.instance does in 47.
    struct InCall {
        Instance& ip;
        InCall(Instance& i, CallContext& ctx) : ip(i) { ip.ctx = &ctx; }
        ~InCall() { ip.ctx = nullptr; }
    };

    static void init(CallContext& ctx) {
        /* Initialise outputs. Done early in case of failure. */
        const unsigned int outs = ports(ctx, kDOut);
        const unsigned int inouts = ports(ctx, kDInout);
        const auto start = [&](int conn, unsigned int count) {
            for (int i = 0; i < static_cast<int>(count); ++i) {
                ctx.output_state(conn, i) = DigitalState::Zero;
                ctx.output_strength(conn, i) = DigitalStrength::Strong;
                ctx.output_delay(conn, i) = ctx.param_real(kDelay);
            }
        };
        start(kDOut, outs);
        start(kDInout, inouts);

        if (const std::string why =
                external_code_refusal("d_cosim", ctx.kernel().external_code_allowed());
            !why.empty()) {
            ctx.message_send("ERROR: " + why);
            ctx.cm_cexit(1);
        }

        /* Load the shared library containing the co-simulator. */
        const std::string& fn = ctx.param_string(kSimulation);
        std::string error;
        void* handle = open_cosim_library(fn.c_str(), error);
        if (!handle) {
            ctx.kernel().add_diagnostic(true, error);
            ctx.message_send("d_cosim failed to load simulation binary " + fn + ".");
            return;
        }
        auto* ip = new Instance();
        ip->so_handle = handle;
        ctx.static_var(kCosimInstance).pvalue = ip;
        ctx.callback() = callback;

        const auto setup =
            reinterpret_cast<void (*)(co_info*)>(library_symbol(handle, "Cosim_setup"));
        if (!setup) {
            ctx.message_send("ERROR: no entry function in " + fn);
            ctx.message_send(library_error());
            callback(ctx.instance(), kMifCbDestroy);
            return;
        }

        /* Get the instance data and initialise it. */
        ip->vtime = 0.0;
        ip->out_fn = accept_output;
        ip->dlopen_fn = cosim_dlopen;
        ip->lib_args = arguments(ctx, kLibArgs);
        ip->sim_args = arguments(ctx, kSimArgs);
        if (!ip->lib_args.empty()) {
            ip->lib_argc = static_cast<unsigned int>(ip->lib_args.size() - 1);
            ip->lib_argv = ip->lib_args.data();
        }
        if (!ip->sim_args.empty()) {
            ip->sim_argc = static_cast<unsigned int>(ip->sim_args.size() - 1);
            ip->sim_argv = ip->sim_args.data();
        }

        /* Get the simulation interface information. */
        (*setup)(ip);
        if (!ip->step || !ip->in_fn) {
            ctx.message_send("ERROR: Cosim_setup in " + fn + " sets no step or no in_fn function");
            ctx.cm_cexit(1);
        }

        /* Check lengths. */
        const unsigned int ins = ports(ctx, kDIn);
        const auto check = [&](const char* what, unsigned int xspice, unsigned int cosim) {
            if (xspice != cosim)
                ctx.message_send(format("Warning: mismatched XSPICE/co-simulator "
                                        "%s counts: %u/%u.", what, xspice, cosim));
        };
        check("input", ins, ip->in_count);
        check("output", outs, ip->out_count);
        check("inout", inouts, ip->inout_count);

        /* Create input queue and output buffer. */
        ip->q_index = -1;
        ip->q_length = static_cast<unsigned int>(ctx.param_int(kQueueSize));
        ip->in_ports = ins;
        ip->out_ports = outs;
        ip->inout_ports = inouts;
        if (ins + inouts > ip->q_length) {
            ctx.message_send("WARNING: Input queue size should be greater than "
                             "number of input ports. Size increased.");
            ip->q_length = ins + inouts + 16;
        }
        ip->q.resize(ip->q_length);
        ip->op_pending = 0;
        ip->out_vals.assign(outs + inouts, Digital_t{});
        ip->extra = ctx.param_real(kDelay) / 3;  // FIXME?

        /* Allocate XSPICE rotating storage to track changes. */
        ctx.event_alloc(0, static_cast<int>((ins + inouts) * sizeof(Digital_t)));
        ctx.event_alloc(1, static_cast<int>((outs + inouts) * sizeof(Digital_t)));

        /* Declare irreversible. */
        if (ctx.param_int(kIrreversible) > 0)
            ctx.irreversible(static_cast<unsigned int>(ctx.param_int(kIrreversible)));
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_cosim() { return std::make_unique<DCosim>(); }

}  // namespace neospice::event::models::digital
