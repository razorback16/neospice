// Translated from ngspice 47 src/xspice/icm/analog/sine/cfunc.mod (cm_sine)
// and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `cntl_in`, output `out`. One state block of one double:
// the phase in cycles. Below the control array the extrapolated frequency is
// limited to 1e-16 Hz with a warning in every load, as in 47; above it 47
// has no limit.
#include "devices/xspice_analog/oscillator.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kCntlIn = 0;
constexpr int kOut = 1;
constexpr int kCntlArray = 0;
constexpr int kFreqArray = 1;
constexpr int kOutLow = 2;
constexpr int kOutHigh = 3;

constexpr int kInt1 = 1;

class Sine final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kInt1, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        const double output_low = ctx.param_real(kOutLow);
        const double output_hi = ctx.param_real(kOutHigh);

        if (ctx.param_size(kCntlArray) != ctx.param_size(kFreqArray)) {
            ctx.message_send(
                "\n**** Error ****\nSINE: Size of control array different than frequency array \n");
            return;
        }

        if (ctx.init()) ctx.analog_alloc(kInt1, sizeof(double));

        if (ctx.analysis() == Analysis::Dc) {
            ctx.output(kOut) = (output_hi + output_low) / 2;
            ctx.partial(kOut, 0, kCntlIn, 0) = 0;
            double* phase = static_cast<double*>(ctx.analog_get_ptr(kInt1, 0));
            *phase = 0;
        } else if (ctx.analysis() == Analysis::Tran) {
            double* phase = static_cast<double*>(ctx.analog_get_ptr(kInt1, 0));
            const double* phase1 = static_cast<double*>(ctx.analog_get_ptr(kInt1, 1));

            const double freq = oscillator_frequency(
                ctx, kCntlIn, kCntlArray, kFreqArray,
                "\n**** Warning ****\nSINE: Extrapolated frequency limited to 1e-16 Hz \n");

            const double peak = (output_hi - output_low) / 2;
            const double center = (output_hi + output_low) / 2;

            *phase = *phase1 + freq * (ctx.time() - ctx.t(1));
            const double radian = *phase * 2.0 * M_PI;

            ctx.output(kOut) = peak * std::sin(radian) + center;
            ctx.partial(kOut, 0, kCntlIn, 0) = 0;
        } else {
            ctx.ac_gain(kOut, 0, kCntlIn, 0) = {0.0, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_sine() { return std::make_unique<Sine>(); }

}  // namespace neospice::xspice_analog
