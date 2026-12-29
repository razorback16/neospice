// Translated from ngspice 47 src/xspice/icm/analog/hyst/cfunc.mod
// (cm_hyst) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. One state block, an int: whether the
// input is on the rising leg.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cstring>
#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kInLow = 0;
constexpr int kInHigh = 1;
constexpr int kHyst = 2;
constexpr int kOutLowerLimit = 3;
constexpr int kOutUpperLimit = 4;
constexpr int kInputDomain = 5;
constexpr int kFraction = 6;

// The C code allocates the block with the tag TRUE.
constexpr int kStateTag = 1;
// cm_hyst.h
constexpr int kXRising = 1;
constexpr int kXFalling = 0;

class Hyst final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kStateTag, sizeof(int), {0}}};
    }

    void call(CallContext& ctx) const override {
        double out;
        double pout_pin;

        const double in_low = ctx.param_real(kInLow);
        const double in_high = ctx.param_real(kInHigh);
        const double hyst = ctx.param_real(kHyst);
        const double out_lower_limit = ctx.param_real(kOutLowerLimit);
        const double out_upper_limit = ctx.param_real(kOutUpperLimit);
        double input_domain = ctx.param_real(kInputDomain);

        const double slope = (out_upper_limit - out_lower_limit) / (in_high - in_low);

        const double x_rise_linear = in_low + hyst;
        const double x_rise_zero = in_high + hyst;
        const double x_fall_linear = in_high - hyst;
        const double x_fall_zero = in_low - hyst;

        if (ctx.param_bool(kFraction)) input_domain = input_domain * (in_high - in_low);

        const double in = ctx.input(kIn);

        if (ctx.init()) {
            ctx.analog_alloc(kStateTag, sizeof(int));
            const int state = in < x_rise_zero + input_domain ? kXRising : kXFalling;
            std::memcpy(ctx.analog_get_ptr(kStateTag, 1), &state, sizeof(int));
        }
        int old_hyst_state;
        std::memcpy(&old_hyst_state, ctx.analog_get_ptr(kStateTag, 1), sizeof(int));
        int hyst_state = old_hyst_state;

        if (old_hyst_state == kXRising) {
            if (in <= x_rise_linear - input_domain) {
                out = out_lower_limit;
                pout_pin = 0.0;
            } else if (in <= x_rise_linear + input_domain) {
                CallContext::smooth_corner(in, x_rise_linear, out_lower_limit, input_domain, 0.0,
                                           slope, &out, &pout_pin);
            } else if (in <= x_rise_zero - input_domain) {
                out = (in - x_rise_linear) * slope + out_lower_limit;
                pout_pin = slope;
            } else if (in <= x_rise_zero + input_domain) {
                CallContext::smooth_corner(in, x_rise_zero, out_upper_limit, input_domain, slope,
                                           0.0, &out, &pout_pin);
            } else {
                out = out_upper_limit;
                pout_pin = 0.0;
                hyst_state = kXFalling;
            }
        } else {
            if (in >= x_fall_linear + input_domain) {
                out = out_upper_limit;
                pout_pin = 0.0;
            } else if (in >= x_fall_linear - input_domain) {
                CallContext::smooth_corner(in, x_fall_linear, out_upper_limit, input_domain, slope,
                                           0.0, &out, &pout_pin);
            } else if (in >= x_fall_zero + input_domain) {
                out = (in - x_fall_zero) * slope + out_lower_limit;
                pout_pin = slope;
            } else if (in >= x_fall_zero - input_domain) {
                CallContext::smooth_corner(in, x_fall_zero, out_lower_limit, input_domain, 0.0,
                                           slope, &out, &pout_pin);
            } else {
                out = out_lower_limit;
                pout_pin = 0.0;
                hyst_state = kXRising;
            }
        }
        std::memcpy(ctx.analog_get_ptr(kStateTag, 0), &hyst_state, sizeof(int));

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = out;
            ctx.partial(kOut, 0, kIn, 0) = pout_pin;
        } else {
            ctx.ac_gain(kOut, 0, kIn, 0) = {pout_pin, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_hyst() { return std::make_unique<Hyst>(); }

}  // namespace neospice::xspice_analog
