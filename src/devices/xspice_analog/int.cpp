// Translated from ngspice 47 src/xspice/icm/analog/int/cfunc.mod (cm_int)
// and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. Two state blocks of one double:
// INT1 the scaled input, INT2 the integral.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>
#include <vector>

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
constexpr int kOutIc = 5;

// int.h
constexpr int kInt1 = 1;
constexpr int kInt2 = 2;

class Int final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kInt1, sizeof(double), {}}, {kInt2, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        double pout_pin;
        double pout_gain;

        const double gain = ctx.param_real(kGain);

        if (ctx.analysis() != Analysis::Ac) {
            const double in_offset = ctx.param_real(kInOffset);
            const double out_lower_limit = ctx.param_real(kOutLowerLimit);
            const double out_upper_limit = ctx.param_real(kOutUpperLimit);
            const double limit_range = ctx.param_real(kLimitRange);
            const double out_ic = ctx.param_real(kOutIc);

            if (ctx.init()) {
                ctx.analog_alloc(kInt1, sizeof(double));
                ctx.analog_alloc(kInt2, sizeof(double));
            }
            double* in = static_cast<double*>(ctx.analog_get_ptr(kInt1, 0));
            double* out = static_cast<double*>(ctx.analog_get_ptr(kInt2, 0));

            *in = gain * (ctx.input(kIn) + in_offset);

            if (0.0 == ctx.time()) {
                *out = out_ic;
                pout_pin = 0.0;
            } else {
                ctx.analog_integrate(*in, out, &pout_pin);
            }

            if (*out < (out_lower_limit - limit_range)) {
                *out = out_lower_limit;
                pout_pin = 0.0;
            } else {
                if (*out < (out_lower_limit + limit_range)) {
                    CallContext::smooth_corner(*out, out_lower_limit, out_lower_limit, limit_range,
                                               0.0, 1.0, out, &pout_gain);
                    pout_pin = pout_pin * pout_gain;
                } else {
                    if (*out > (out_upper_limit + limit_range)) {
                        *out = out_upper_limit;
                        pout_pin = 0.0;
                    } else {
                        if (*out > (out_upper_limit - limit_range)) {
                            CallContext::smooth_corner(*out, out_upper_limit, out_upper_limit,
                                                       limit_range, 1.0, 0.0, out, &pout_gain);
                            pout_pin = pout_pin * pout_gain;
                        }
                    }
                }
            }

            ctx.output(kOut) = *out;
            ctx.partial(kOut, 0, kIn, 0) = pout_pin;
        } else {
            ctx.ac_gain(kOut, 0, kIn, 0) = {0.0, -gain / ctx.rad_freq()};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_int() { return std::make_unique<Int>(); }

}  // namespace neospice::xspice_analog
