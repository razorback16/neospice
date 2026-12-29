// Translated from ngspice 47 src/xspice/icm/analog/limit/cfunc.mod
// (cm_limit) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. No state, no static variables.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kInOffset = 0;
constexpr int kGain = 1;
constexpr int kOutLowerLimit = 2;
constexpr int kOutUpperLimit = 3;
constexpr int kLimitRange = 4;
constexpr int kFraction = 5;

class Limit final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double limited_out;
        double out_partial;

        const double out_lower_limit = ctx.param_real(kOutLowerLimit);
        const double out_upper_limit = ctx.param_real(kOutUpperLimit);
        double limit_range = ctx.param_real(kLimitRange);
        const double gain = ctx.param_real(kGain);

        if (ctx.param_bool(kFraction)) limit_range = limit_range * (out_upper_limit - out_lower_limit);

        const double threshold_upper = out_upper_limit - limit_range;
        const double threshold_lower = out_lower_limit + limit_range;

        const double out = gain * (ctx.param_real(kInOffset) + ctx.input(kIn));

        if (out < threshold_lower) {
            if (out > (out_lower_limit - limit_range)) {
                CallContext::smooth_corner(out, out_lower_limit, out_lower_limit, limit_range, 0.0,
                                           1.0, &limited_out, &out_partial);
                out_partial = gain * out_partial;
            } else {
                limited_out = out_lower_limit;
                out_partial = 0.0;
            }
        } else {
            if (out > threshold_upper) {
                if (out < (out_upper_limit + limit_range)) {
                    CallContext::smooth_corner(out, out_upper_limit, out_upper_limit, limit_range,
                                               1.0, 0.0, &limited_out, &out_partial);
                    out_partial = gain * out_partial;
                } else {
                    limited_out = out_upper_limit;
                    out_partial = 0.0;
                }
            } else {
                limited_out = out;
                out_partial = gain;
            }
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = limited_out;
            ctx.partial(kOut, 0, kIn, 0) = out_partial;
        } else {
            ctx.ac_gain(kOut, 0, kIn, 0) = {out_partial, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_limit() { return std::make_unique<Limit>(); }

}  // namespace neospice::xspice_analog
