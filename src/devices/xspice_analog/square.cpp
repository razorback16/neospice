// Translated from ngspice 47 src/xspice/icm/analog/square/cfunc.mod
// (cm_square) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `cntl_in`, output `out`. Five state blocks of one double:
// INT1 the phase in cycles, T1 to T4 the start and end of the rising edge and
// of the falling edge.
#include "devices/xspice_analog/oscillator.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kCntlIn = 0;
constexpr int kOut = 1;
constexpr int kCntlArray = 0;
constexpr int kFreqArray = 1;
constexpr int kOutLow = 2;
constexpr int kOutHigh = 3;
constexpr int kDutyCycle = 4;
constexpr int kRiseTime = 5;
constexpr int kFallTime = 6;
constexpr int kTranInit = 0;

constexpr int kInt1 = 1;
constexpr int kT1 = 2;
constexpr int kT2 = 3;
constexpr int kT3 = 4;
constexpr int kT4 = 5;

class Square final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kInt1, sizeof(double), {}},
                {kT1, sizeof(double), {}},
                {kT2, sizeof(double), {}},
                {kT3, sizeof(double), {}},
                {kT4, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        const double output_low = ctx.param_real(kOutLow);
        const double output_hi = ctx.param_real(kOutHigh);
        const double d_cycle = ctx.param_real(kDutyCycle);
        const double t_rise = ctx.param_real(kRiseTime);
        const double t_fall = ctx.param_real(kFallTime);

        if (ctx.param_size(kCntlArray) != ctx.param_size(kFreqArray)) {
            ctx.message_send(
                "\n**** Error ****\nSQUARE: Size of control array different than frequency array \n");
            return;
        }

        if (ctx.init()) {
            for (int tag : {kInt1, kT1, kT2, kT3, kT4}) ctx.analog_alloc(tag, sizeof(double));
            ctx.static_var(kTranInit).bvalue = false;
        }

        const auto state = [&](int tag, int timepoint) -> double& {
            return *static_cast<double*>(ctx.analog_get_ptr(tag, timepoint));
        };

        if (ctx.analysis() == Analysis::Dc) {
            // 47 leaves tran_init set, so a second .tran of a job starts at the
            // phase where the first one ended.
            ctx.static_var(kTranInit).bvalue = false;
            for (int tag : {kT1, kT2, kT3, kT4}) state(tag, 0) = -1;
            ctx.output(kOut) = output_low;
            ctx.partial(kOut, 0, kCntlIn, 0) = 0;
        } else if (ctx.analysis() == Analysis::Tran) {
            double& phase = state(kInt1, 0);
            double& phase1 = state(kInt1, 1);
            double time1 = state(kT1, 1);
            double time2 = state(kT2, 1);
            double time3 = state(kT3, 1);
            double time4 = state(kT4, 1);

            if (!ctx.static_var(kTranInit).bvalue) {
                phase1 = 0.0;
                ctx.static_var(kTranInit).bvalue = true;
            }

            const double freq = oscillator_frequency(
                ctx, kCntlIn, kCntlArray, kFreqArray,
                "\n**** WARNING  ****\nSQUARE: Frequency extrapolation limited to 1e-16 \n");

            const double time = ctx.time();
            const double last = ctx.t(1);

            phase = phase1 + freq * (time - last);
            const int int_cycle = static_cast<int>(phase1);
            double dphase = phase1 - int_cycle;

            if ((time1 <= time) && (time <= time2)) {
                time3 = last + (1 - dphase) / freq;
                time4 = time3 + t_fall;

                if (time < time2) ctx.analog_set_temp_bkpt(time2);
                ctx.analog_set_temp_bkpt(time3);
                ctx.analog_set_temp_bkpt(time4);

                ctx.output(kOut) =
                    output_low + ((time - time1) / (time2 - time1)) * (output_hi - output_low);
            } else if ((time2 <= time) && (time <= time3)) {
                time3 = last + (1.0 - dphase) / freq;
                time4 = time3 + t_fall;

                if (time < time3) ctx.analog_set_temp_bkpt(time3);
                ctx.analog_set_temp_bkpt(time4);

                ctx.output(kOut) = output_hi;
            } else if ((time3 <= time) && (time <= time4)) {
                if (dphase > 1 - d_cycle) dphase = dphase - 1.0;

                // The part of the cycle with a low output is 1 - duty_cycle.
                time1 = last + ((1 - d_cycle) - dphase) / freq;
                time2 = time1 + t_rise;

                if (time < time4) ctx.analog_set_temp_bkpt(time4);
                ctx.analog_set_temp_bkpt(time1);
                ctx.analog_set_temp_bkpt(time2);

                ctx.output(kOut) =
                    output_hi + ((time - time3) / (time4 - time3)) * (output_low - output_hi);
            } else {
                if (dphase > 1 - d_cycle) dphase = dphase - 1.0;

                time1 = last + ((1 - d_cycle) - dphase) / freq;
                time2 = time1 + t_rise;

                if ((time < time1) || (last == 0)) ctx.analog_set_temp_bkpt(time1);
                ctx.analog_set_temp_bkpt(time2);

                ctx.output(kOut) = output_low;
            }

            ctx.partial(kOut, 0, kCntlIn, 0) = 0.0;

            state(kT1, 0) = time1;
            state(kT2, 0) = time2;
            state(kT3, 0) = time3;
            state(kT4, 0) = time4;
        } else {
            ctx.ac_gain(kOut, 0, kCntlIn, 0) = {0.0, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_square() { return std::make_unique<Square>(); }

}  // namespace neospice::xspice_analog
