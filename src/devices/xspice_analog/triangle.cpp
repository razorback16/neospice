// Translated from ngspice 47 src/xspice/icm/analog/triangle/cfunc.mod
// (cm_triangle) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `cntl_in`, output `out`. Four state blocks of one double:
// INT1 the phase in cycles, T1 the time of the high peak, T2 of the low peak
// and T3 the start of the cycle.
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
constexpr int kTranInit = 0;

constexpr int kInt1 = 1;
constexpr int kT1 = 2;
constexpr int kT2 = 3;
constexpr int kT3 = 4;

class Triangle final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kInt1, sizeof(double), {}},
                {kT1, sizeof(double), {}},
                {kT2, sizeof(double), {}},
                {kT3, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        const double output_low = ctx.param_real(kOutLow);
        const double output_hi = ctx.param_real(kOutHigh);
        const double d_cycle = ctx.param_real(kDutyCycle);

        if (ctx.param_size(kCntlArray) != ctx.param_size(kFreqArray)) {
            ctx.message_send(
                "\n**** Error ****\nTRIANGLE: Size of control array different than frequency array "
                "\n");
            return;
        }

        if (ctx.init()) {
            for (int tag : {kInt1, kT1, kT2, kT3}) ctx.analog_alloc(tag, sizeof(double));
            ctx.static_var(kTranInit).bvalue = false;
        }

        const auto state = [&](int tag, int timepoint) -> double& {
            return *static_cast<double*>(ctx.analog_get_ptr(tag, timepoint));
        };

        if (ctx.analysis() == Analysis::Dc) {
            // 47 leaves tran_init set, so a second .tran of a job starts at the
            // phase where the first one ended.
            ctx.static_var(kTranInit).bvalue = false;
            state(kT1, 0) = -1;
            state(kT2, 0) = -1;
            state(kT3, 0) = 0;
            ctx.output(kOut) = output_low;
            ctx.partial(kOut, 0, kCntlIn, 0) = 0;
        } else if (ctx.analysis() == Analysis::Tran) {
            double& phase = state(kInt1, 0);
            double& phase1 = state(kInt1, 1);
            double time1 = state(kT1, 1);
            double time2 = state(kT2, 1);
            double t_start = state(kT3, 1);

            if (!ctx.static_var(kTranInit).bvalue) {
                phase1 = 0.0;
                ctx.static_var(kTranInit).bvalue = true;
            }

            const double freq = oscillator_frequency(
                ctx, kCntlIn, kCntlArray, kFreqArray,
                "\n**** Warning ****\nTRIANGLE: Extrapolated Minimum Frequency Set to 1e-16 Hz \n");

            const double time = ctx.time();
            const double last = ctx.t(1);

            phase = phase1 + freq * (time - last);
            const int int_cycle = static_cast<int>(phase1);
            double dphase = phase1 - int_cycle;

            if ((time1 <= time) && (time <= time2)) {
                time2 = last + (1 - dphase) / freq;

                if (time < time2) ctx.analog_set_temp_bkpt(time2);

                // The start of the next cycle.
                t_start = time2;

                ctx.output(kOut) =
                    output_hi - ((time - time1) / (time2 - time1)) * (output_hi - output_low);
            } else {
                if (dphase > d_cycle) dphase = dphase - 1.0;

                time1 = last + (d_cycle - dphase) / freq;
                time2 = last + (1 - dphase) / freq;

                if ((time < time1) || (last == 0)) ctx.analog_set_temp_bkpt(time1);
                ctx.analog_set_temp_bkpt(time2);

                ctx.output(kOut) =
                    output_low + ((time - t_start) / (time1 - t_start)) * (output_hi - output_low);
            }

            ctx.partial(kOut, 0, kCntlIn, 0) = 0.0;

            state(kT1, 0) = time1;
            state(kT2, 0) = time2;
            state(kT3, 0) = t_start;
        } else {
            ctx.ac_gain(kOut, 0, kCntlIn, 0) = {0.0, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_triangle() { return std::make_unique<Triangle>(); }

}  // namespace neospice::xspice_analog
