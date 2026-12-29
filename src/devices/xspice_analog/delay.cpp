// Translated from ngspice 47 src/xspice/icm/analog/delay/cfunc.mod
// (cm_delay) and ifspec.ifs.
// 3-clause BSD, Copyright 2021 The ngspice team.
//
// Analog only: inputs `in` and `cntrl`, output `out`. The input is sampled
// every TSTEP into a circular buffer, which is not part of the state vectors:
// a rejected time point stays in it, as in 47. The model sets no partial
// derivative and no AC gain, so its AC output is 0. A sample is the input of
// the first load of its time point; that of time 0 is always 0.
//
// Three defects of 47 are not copied:
//   - 47 sizes the buffer and takes TSTEP and TSTOP at the first call of the
//     job. When a .op, .dc or .ac runs before the .tran, both are 0 there: the
//     transient divides by TSTEP = 0 and reads far outside the buffer. When
//     that call belongs to OPtran, TSTEP is the opstepsize. A transient with
//     another TSTEP sets the delay line up again here.
//   - 47 never empties the buffer, so a second .tran of a job puts out samples
//     of the first one. Every transient starts with an empty buffer here.
//   - A delay of more steps than `buffer_size` makes 47 read in front of the
//     buffer. That ends the run here with a message.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kCntrl = 2;
constexpr int kDelay = 0;
constexpr int kBufferSize = 1;
constexpr int kHasDelayCnt = 2;
constexpr int kDelmin = 3;
constexpr int kDelmax = 4;
constexpr int kLocdata = 0;

// mLocal_Data_t, the members 47 reads again.
struct LocalData {
    std::vector<double> buffer;
    int buff_write = 0;
    int buff_del = 0;  // -1: the delay does not fit in the buffer
    int step_count = 0;
    double tdelmin = 0.0;
    double tdelmax = 0.0;
    double tdelay = 0.0;
    double tstep = 0.0;
    double start_val = 0.0;
};

// Above this the C code's conversions to int overflow.
constexpr double kIntLimit = 2147483000.0;

class Delay final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        if (ctx.analysis() == Analysis::Ac) return;

        if (ctx.init()) setup(ctx);
        LocalData* loc = static_cast<LocalData*>(ctx.static_var(kLocdata).pvalue);
        if (ctx.analysis() == Analysis::Tran && ctx.tstep() != loc->tstep) {
            const double start_val = loc->start_val;
            loc = setup(ctx);
            // As after the operating point of this transient: its first load
            // stored one sample, the input 0 of MODEINITJCT.
            loc->start_val = start_val;
            loc->buff_write = 1 % static_cast<int>(loc->buffer.size());
            loc->step_count = 1;
        }
        // The operating point of a transient takes the first sample only.
        if (ctx.analysis() == Analysis::Dc && loc->tstep > 0.0 && loc->step_count > 1)
            loc = setup(ctx);
        const int buffer_size = static_cast<int>(loc->buffer.size());
        const bool controlled = ctx.param_bool(kHasDelayCnt);

        double delay = loc->tdelay;
        if (delay == 0.0 && !controlled) {
            ctx.output(kOut) = ctx.input(kIn);
            return;
        }

        if (delay < loc->tstep) delay = 0.;

        const double time = ctx.time();
        if (time == 0.0) loc->start_val = ctx.input(kIn);

        const double tacct = loc->step_count * loc->tstep;
        if (time >= tacct) {
            loc->buffer[static_cast<std::size_t>(loc->buff_write)] = ctx.input(kIn);
            loc->buff_write = (loc->buff_write + 1) % buffer_size;
            loc->step_count++;
        }

        if (controlled) {
            double lcntrl = 0;
            if (!ctx.port_null(kCntrl)) {
                lcntrl = ctx.input(kCntrl);
                if (lcntrl < 0)
                    lcntrl = 0.;
                else if (lcntrl > 1.)
                    lcntrl = 1.;
            }
            delay = (loc->tdelmax - loc->tdelmin) * lcntrl + loc->tdelmin;
        }

        if (time < delay) {
            ctx.output(kOut) = loc->start_val;
        } else if (delay == 0) {
            ctx.output(kOut) = ctx.input(kIn);
        } else {
            if (loc->buff_del < 0) {
                ctx.message_send("the delay has more time steps than the delay buffer (buffer_size=" +
                                 std::to_string(buffer_size) + ") of a delay code model");
                ctx.cm_cexit(1);
            }
            ctx.output(kOut) = loc->buffer[static_cast<std::size_t>(loc->buff_del)];
        }

        // Without TSTEP (.op, .dc) TIME is 0 and the buffer is never read.
        if (loc->tstep == 0.0) return;

        delay += 0.5 * loc->tstep;
        const double steps = delay / loc->tstep;
        const int delay_step = steps < kIntLimit ? static_cast<int>(steps) : buffer_size + 1;
        if (delay_step > buffer_size)
            loc->buff_del = -1;
        else if ((loc->buff_write - delay_step) >= 0)
            loc->buff_del = loc->buff_write - delay_step;
        else
            loc->buff_del = loc->buff_write - delay_step + buffer_size;
    }

private:
    // The INIT section.
    static LocalData* setup(CallContext& ctx) {
        const double tstep = ctx.tstep();
        const double tstop = ctx.tstop();
        int size = 1;
        if (!ctx.param_null(kBufferSize)) {
            size = ctx.param_int(kBufferSize);  // the interface limits it to 1 and more
        } else if (tstep > 0) {
            if (!(tstop / tstep < kIntLimit)) {
                ctx.message_send("Unable to allocate delay buffer in cm_delay()");
                ctx.cm_cexit(1);
            }
            size = static_cast<int>(tstop / tstep) + 1;
        }

        double delay = ctx.param_real(kDelay);
        if (delay < 0.0) {
            delay = 0.0;
            ctx.message_send("Negative delay not allowed, set to 0");
        }

        auto owned = std::make_shared<LocalData>();
        LocalData* loc = owned.get();
        ctx.static_var_inst(kLocdata).storage = owned;
        ctx.static_var(kLocdata).pvalue = loc;
        loc->buffer.assign(static_cast<std::size_t>(size), 0.0);

        if (ctx.param_bool(kHasDelayCnt)) {
            // The interface limits delmin and delmax to 0 and more.
            loc->tdelmin = ctx.param_null(kDelmin) ? 0.0 : ctx.param_real(kDelmin);
            if (loc->tdelmin > tstop) {
                loc->tdelmin = tstop;
                ctx.message_send(
                    "min delay greater than final sim time not allowed, set to final time");
            }
            loc->tdelmax = ctx.param_null(kDelmax) ? tstop : ctx.param_real(kDelmax);
            if (loc->tdelmax > tstop) {
                loc->tdelmax = tstop;
                ctx.message_send(
                    "max delay greater than final sim time not allowed, set to final time");
            }
            if (loc->tdelmax < loc->tdelmin) {
                loc->tdelmax = loc->tdelmin;
                ctx.message_send("max delay smaller than min delay, set to min delay");
            }
        }

        loc->tdelay = delay;
        loc->tstep = tstep;
        return loc;
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_delay() { return std::make_unique<Delay>(); }

}  // namespace neospice::xspice_analog
