// Translated from ngspice 47 src/xspice/icm/analog/d_dt/cfunc.mod (cm_d_dt)
// and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. One state block of one double: the
// input of the time point.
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
constexpr int kOutOffset = 0;
constexpr int kGain = 1;
constexpr int kOutLowerLimit = 2;
constexpr int kOutUpperLimit = 3;
constexpr int kLimitRange = 4;

// cm_analog_alloc(TRUE, ...)
constexpr int kTag = 1;

class DDt final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kTag, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        double out;
        double dum = 0.0;
        double pout_pin;
        double dumpout_pin;
        double pout_gain;

        const double gain = ctx.param_real(kGain);

        if (ctx.analysis() != Analysis::Ac) {
            const double out_offset = ctx.param_real(kOutOffset);
            const double out_lower_limit = ctx.param_real(kOutLowerLimit);
            const double out_upper_limit = ctx.param_real(kOutUpperLimit);
            const double limit_range = ctx.param_real(kLimitRange);

            if (ctx.init()) ctx.analog_alloc(kTag, sizeof(double));

            double* in = static_cast<double*>(ctx.analog_get_ptr(kTag, 0));
            double* in_old = static_cast<double*>(ctx.analog_get_ptr(kTag, 1));

            if (0.0 == ctx.time()) {
                *in_old = *in = ctx.input(kIn);
                out = 0.0;
                pout_pin = 0.0;
            } else {
                const double delta = ctx.time() - ctx.t(1);
                *in = ctx.input(kIn);
                out = gain * (*in - *in_old) / delta + out_offset;
                pout_pin = gain / delta;
            }

            if (out < (out_lower_limit - limit_range)) {
                out = out_lower_limit;
                pout_pin = 0.0;
            } else {
                if (out < (out_lower_limit + limit_range)) {
                    CallContext::smooth_corner(out, out_lower_limit, out_lower_limit, limit_range,
                                               0.0, 1.0, &out, &pout_gain);
                    pout_pin = pout_pin * pout_gain;
                } else {
                    if (out > (out_upper_limit + limit_range)) {
                        out = out_upper_limit;
                        pout_pin = 0.0;
                    } else {
                        if (out > (out_upper_limit - limit_range)) {
                            CallContext::smooth_corner(out, out_upper_limit, out_upper_limit,
                                                       limit_range, 1.0, 0.0, &out, &pout_gain);
                            pout_pin = pout_pin * pout_gain;
                        }
                    }
                }
            }

            ctx.output(kOut) = out;
            ctx.partial(kOut, 0, kIn, 0) = pout_pin;

            // `dum` is a local variable, not a state of cm_analog_alloc, so
            // cm_analog_integrate refuses it in every analysis: the call only
            // sets the error message and no truncation error is evaluated.
            ctx.analog_integrate(out, &dum, &dumpout_pin);
        } else {
            ctx.ac_gain(kOut, 0, kIn, 0) = {0.0, gain * ctx.rad_freq()};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_d_dt() { return std::make_unique<DDt>(); }

}  // namespace neospice::xspice_analog
