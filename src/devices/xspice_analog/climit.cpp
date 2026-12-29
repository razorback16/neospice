// Translated from ngspice 47 src/xspice/icm/analog/climit/cfunc.mod
// (cm_climit) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: inputs `in`, `cntl_upper` and `cntl_lower`, output `out`. No
// state, no static variables. The derivatives with respect to the limits are
// the approximation of the C code (cm_smooth_discontinuity over the inner half
// of the smoothing range).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kCntlUpper = 1;
constexpr int kCntlLower = 2;
constexpr int kOut = 3;
constexpr int kInOffset = 0;
constexpr int kGain = 1;
constexpr int kUpperDelta = 2;
constexpr int kLowerDelta = 3;
constexpr int kLimitRange = 4;
constexpr int kFraction = 5;

constexpr const char* kClimitRangeError =
    "\n**** ERROR ****\n* CLIMIT function linear range less than zero. *\n";

class Climit final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double limited_out;
        double pout_pin;
        double pout_pcntl_upper;
        double pout_pcntl_lower;
        double junk;

        const double lower_delta = ctx.param_real(kLowerDelta);
        const double upper_delta = ctx.param_real(kUpperDelta);
        double limit_range = ctx.param_real(kLimitRange);
        const double gain = ctx.param_real(kGain);

        const double out_lower_limit = ctx.input(kCntlLower) + lower_delta;
        const double out_upper_limit = ctx.input(kCntlUpper) - upper_delta;

        if (ctx.param_bool(kFraction)) limit_range = limit_range * (out_upper_limit - out_lower_limit);

        const double threshold_upper = out_upper_limit - limit_range;
        const double threshold_lower = out_lower_limit + limit_range;
        const double linear_range = threshold_upper - threshold_lower;

        // No linear region: the output and the partials stay zero.
        if (linear_range < 0.0) {
            if (!ctx.init() && 0.0 != ctx.time()) ctx.message_send(kClimitRangeError);
            return;
        }

        const double out = gain * (ctx.param_real(kInOffset) + ctx.input(kIn));

        if (out < threshold_lower) {
            pout_pcntl_upper = 0.0;
            if (out > (out_lower_limit - limit_range)) {
                CallContext::smooth_corner(out, out_lower_limit, out_lower_limit, limit_range, 0.0,
                                           1.0, &limited_out, &pout_pin);
                pout_pin = gain * pout_pin;
                CallContext::smooth_discontinuity(out, out_lower_limit, 1.0, threshold_lower, 0.0,
                                                  &pout_pcntl_lower, &junk);
            } else {
                limited_out = out_lower_limit;
                pout_pin = 0.0;
                pout_pcntl_lower = 1.0;
            }
        } else {
            if (out > threshold_upper) {
                pout_pcntl_lower = 0.0;
                if (out < (out_upper_limit + limit_range)) {
                    CallContext::smooth_corner(out, out_upper_limit, out_upper_limit, limit_range,
                                               1.0, 0.0, &limited_out, &pout_pin);
                    pout_pin = gain * pout_pin;
                    CallContext::smooth_discontinuity(out, threshold_upper, 0.0, out_upper_limit,
                                                      1.0, &pout_pcntl_upper, &junk);
                } else {
                    limited_out = out_upper_limit;
                    pout_pin = 0.0;
                    pout_pcntl_upper = 1.0;
                }
            } else {
                limited_out = out;
                pout_pin = gain;
                pout_pcntl_lower = 0.0;
                pout_pcntl_upper = 0.0;
            }
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = limited_out;
            ctx.partial(kOut, 0, kIn, 0) = pout_pin;
            ctx.partial(kOut, 0, kCntlLower, 0) = pout_pcntl_lower;
            ctx.partial(kOut, 0, kCntlUpper, 0) = pout_pcntl_upper;
        } else {
            ctx.ac_gain(kOut, 0, kIn, 0) = {pout_pin, 0.0};
            ctx.ac_gain(kOut, 0, kCntlLower, 0) = {pout_pcntl_lower, 0.0};
            ctx.ac_gain(kOut, 0, kCntlUpper, 0) = {pout_pcntl_upper, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_climit() { return std::make_unique<Climit>(); }

}  // namespace neospice::xspice_analog
