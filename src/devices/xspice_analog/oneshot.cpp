// Translated from ngspice 47 src/xspice/icm/analog/oneshot/cfunc.mod
// (cm_oneshot), oneshot.h and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: inputs `clk`, `cntl_in` and `clear`, output `out`. The state
// blocks hold the four corner times of the pulse, the trigger flags, the
// clock and the previous output. Breakpoints are permanent, as in 47: a
// retriggered pulse keeps the breakpoints of the pulse it replaces.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kClk = 0;
constexpr int kCntlIn = 1;
constexpr int kClear = 2;
constexpr int kOut = 3;
constexpr int kCntlArray = 0;
constexpr int kPwArray = 1;
constexpr int kClkTrig = 2;
constexpr int kPosEdgeTrig = 3;
constexpr int kOutLow = 4;
constexpr int kOutHigh = 5;
constexpr int kRiseTime = 6;
constexpr int kRiseDelay = 7;
constexpr int kFallDelay = 8;
constexpr int kFallTime = 9;
constexpr int kRetrig = 10;
constexpr int kLocdata = 0;

// oneshot.h
constexpr int kT1 = 1;
constexpr int kT2 = 2;
constexpr int kT3 = 3;
constexpr int kT4 = 4;
constexpr int kSet = 5;
constexpr int kState = 6;
constexpr int kClock = 7;
constexpr int kOutputOld = 8;
constexpr int kLocked = 9;

class Oneshot final : public event::EventModel {
public:
    // In the order of the cm_analog_alloc calls; the flags are ints.
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kT1, sizeof(double), {}},      {kT2, sizeof(double), {}},
                {kT3, sizeof(double), {}},      {kT4, sizeof(double), {}},
                {kSet, sizeof(int), {0}},       {kState, sizeof(int), {0}},
                {kClock, sizeof(double), {}},   {kLocked, sizeof(int), {0}},
                {kOutputOld, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        const int cntl_size = ctx.param_size(kCntlArray);
        const double trig_clk = ctx.param_real(kClkTrig);
        const bool trig_pos_edge = ctx.param_bool(kPosEdgeTrig);
        const double output_low = ctx.param_real(kOutLow);
        const double output_hi = ctx.param_real(kOutHigh);
        const double del_rise = ctx.param_real(kRiseDelay);
        const double del_fall = ctx.param_real(kFallDelay);
        double t_rise = ctx.param_real(kRiseTime);
        double t_fall = ctx.param_real(kFallTime);
        const bool retrig = ctx.param_bool(kRetrig);

        if (t_rise < 1e-12) t_rise = 1e-12;
        if (t_fall < 1e-12) t_fall = 1e-12;

        if (cntl_size != ctx.param_size(kPwArray)) {
            ctx.message_send(
                "\n**** Error ****\nONESHOT: Size of control array different than pulse-width "
                "array \n");
            return;
        }

        if (ctx.init()) {
            for (const event::AnalogStateBlock& b : analog_state_layout(ctx.instance()))
                ctx.analog_alloc(b.tag, b.bytes);
            // Local_Data_t.tran_init; 47's copies of the two arrays are not needed.
            ctx.static_var(kLocdata).bvalue = false;
        }

        const auto real = [&](int tag, int timepoint) -> double& {
            return *static_cast<double*>(ctx.analog_get_ptr(tag, timepoint));
        };
        const auto flag = [&](int tag, int timepoint) -> int& {
            return *static_cast<int*>(ctx.analog_get_ptr(tag, timepoint));
        };

        if (ctx.analysis() == Analysis::Dc) {
            // 47 leaves tran_init set, so a second .tran of a job starts with
            // the clock value where the first one ended.
            ctx.static_var(kLocdata).bvalue = false;
            for (int tag : {kT1, kT2, kT3, kT4}) real(tag, 0) = -1;
            flag(kSet, 0) = 0;
            flag(kLocked, 0) = 0;
            flag(kState, 0) = 0;
            real(kOutputOld, 0) = output_low;

            ctx.output(kOut) = output_low;
            zero_partials(ctx);
        } else if (ctx.analysis() == Analysis::Tran) {
            double time1 = real(kT1, 1);
            double time2 = real(kT2, 1);
            double time3 = real(kT3, 1);
            double time4 = real(kT4, 1);
            int set1 = flag(kSet, 1);
            int state1 = flag(kState, 1);
            int locked1 = flag(kLocked, 1);
            double& clock = real(kClock, 0);
            double& old_clock = real(kClock, 1);
            const double output_old = real(kOutputOld, 1);
            const double time = ctx.time();

            if (!ctx.port_null(kClear) && (ctx.input(kClear) > trig_clk)) {
                time1 = -1;
                time2 = -1;
                time3 = -1;
                time4 = -1;
                set1 = 0;
                locked1 = 0;
                state1 = 0;

                ctx.output(kOut) = output_low;
            } else {
                if (!ctx.static_var(kLocdata).bvalue) {
                    old_clock = 0.0;
                    ctx.static_var(kLocdata).bvalue = true;
                }

                const double pw = pulse_width(ctx, cntl_size);

                clock = ctx.input(kClk);

                const bool rising = (clock > old_clock) && (clock > trig_clk);
                const bool falling = (clock < old_clock) && (clock < trig_clk);
                if (!set1) {
                    if (trig_pos_edge ? rising : falling) {
                        state1 = 1;
                        set1 = 1;
                    }
                } else if (trig_pos_edge ? falling : rising) {
                    // The opposite edge arms the trigger again.
                    set1 = 0;
                }

                if (state1 && (output_old - output_low < 1e-20) && (!locked1)) {
                    time1 = time + del_rise;
                    time2 = time1 + t_rise;
                    time3 = time2 + pw + del_fall;
                    time4 = time3 + t_fall;

                    if (!retrig) locked1 = 1;

                    if ((time < time1) || (ctx.t(1) == 0)) ctx.analog_set_perm_bkpt(time1);
                    ctx.analog_set_perm_bkpt(time2);
                    ctx.analog_set_perm_bkpt(time3);
                    ctx.analog_set_perm_bkpt(time4);

                    state1 = 0;
                    ctx.output(kOut) = output_low;
                } else if (state1 && (output_old - output_hi < 1e-20) && (!locked1)) {
                    // Retriggered while the output is not low.
                    time3 = time + pw + del_rise + del_fall + t_rise;
                    time4 = time3 + t_fall;

                    ctx.analog_set_perm_bkpt(time3);
                    ctx.analog_set_perm_bkpt(time4);

                    ctx.output(kOut) = output_hi;
                    state1 = 0;
                }

                // A trigger during a pulse without retrig is dropped.
                if (state1 && locked1) state1 = 0;

                if (time < time1) {
                    ctx.output(kOut) = output_low;
                } else if ((time1 <= time) && (time < time2)) {
                    ctx.output(kOut) =
                        output_low + ((time - time1) / (time2 - time1)) * (output_hi - output_low);
                } else if ((time2 <= time) && (time < time3)) {
                    ctx.output(kOut) = output_hi;
                } else if ((time3 <= time) && (time < time4)) {
                    ctx.output(kOut) =
                        output_hi + ((time - time3) / (time4 - time3)) * (output_low - output_hi);
                } else {
                    ctx.output(kOut) = output_low;
                    if (!retrig) locked1 = 0;
                }
            }

            real(kT1, 0) = time1;
            real(kT2, 0) = time2;
            real(kT3, 0) = time3;
            real(kT4, 0) = time4;
            flag(kSet, 0) = set1;
            flag(kState, 0) = state1;
            real(kOutputOld, 0) = ctx.output(kOut);
            flag(kLocked, 0) = locked1;

            zero_partials(ctx);
        } else {
            ctx.ac_gain(kOut, 0, kClk, 0) = {0.0, 0.0};
        }
    }

private:
    static void zero_partials(CallContext& ctx) {
        if (!ctx.port_null(kCntlIn)) ctx.partial(kOut, 0, kCntlIn, 0) = 0;
        if (!ctx.port_null(kClear)) ctx.partial(kOut, 0, kClear, 0) = 0;
        ctx.partial(kOut, 0, kClk, 0) = 0;
    }

    // The pulse width at the control input, limited to 0 below the control
    // array.
    static double pulse_width(CallContext& ctx, int cntl_size) {
        const auto x = [&](int i) { return ctx.param_real(kCntlArray, i); };
        const auto y = [&](int i) { return ctx.param_real(kPwArray, i); };
        const double cntl_input = ctx.port_null(kCntlIn) ? 0.0 : ctx.input(kCntlIn);
        double pw = 0.0;

        if (cntl_input <= x(0)) {
            const double dout_din = (y(1) - y(0)) / (x(1) - x(0));
            pw = y(0) + (cntl_input - x(0)) * dout_din;
            if (pw < 0) {
                ctx.message_send(
                    "\n**** Warning ****\nONESHOT: Extrapolated Pulse-Width Limited to zero \n");
                pw = 0;
            }
        } else if (cntl_input >= x(cntl_size - 1)) {
            const double dout_din =
                (y(cntl_size - 1) - y(cntl_size - 2)) / (x(cntl_size - 1) - x(cntl_size - 2));
            pw = y(cntl_size - 1) + (cntl_input - x(cntl_size - 1)) * dout_din;
        } else {
            for (int i = 0; i < cntl_size - 1; i++)
                if ((cntl_input < x(i + 1)) && (cntl_input >= x(i)))
                    pw = ((cntl_input - x(i)) / (x(i + 1) - x(i))) * (y(i + 1) - y(i)) + y(i);
        }
        return pw;
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_oneshot() { return std::make_unique<Oneshot>(); }

}  // namespace neospice::xspice_analog
