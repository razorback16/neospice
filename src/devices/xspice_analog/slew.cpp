// Translated from ngspice 47 src/xspice/icm/analog/slew/cfunc.mod
// (cm_slew) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. State blocks of one double: INT1 the
// input, INT4 the output; the C code allocates INT2 and INT3 and does not use
// them.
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
constexpr int kRiseSlope = 0;
constexpr int kFallSlope = 1;

// slew.h
constexpr int kInt1 = 1;
constexpr int kInt2 = 2;
constexpr int kInt3 = 3;
constexpr int kInt4 = 4;

class Slew final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kInt1, sizeof(double), {}},
                {kInt4, sizeof(double), {}},
                {kInt2, sizeof(double), {}},
                {kInt3, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        if (ctx.init()) {
            ctx.analog_alloc(kInt1, sizeof(double));
            ctx.analog_alloc(kInt4, sizeof(double));
            ctx.analog_alloc(kInt2, sizeof(double));
            ctx.analog_alloc(kInt3, sizeof(double));
        }

        if (ctx.analysis() == Analysis::Dc) {
            *static_cast<double*>(ctx.analog_get_ptr(kInt1, 0)) = ctx.input(kIn);
            *static_cast<double*>(ctx.analog_get_ptr(kInt4, 0)) = ctx.input(kIn);
            ctx.output(kOut) = ctx.input(kIn);
            ctx.partial(kOut, 0, kIn, 0) = 1;
        } else if (ctx.analysis() == Analysis::Tran) {
            double pout_pin;
            const double slope_rise = ctx.param_real(kRiseSlope);
            const double slope_fall = ctx.param_real(kFallSlope);

            double* ins = static_cast<double*>(ctx.analog_get_ptr(kInt1, 0));
            double* in_old = static_cast<double*>(ctx.analog_get_ptr(kInt1, 1));
            double* outs = static_cast<double*>(ctx.analog_get_ptr(kInt4, 0));
            double* out_old = static_cast<double*>(ctx.analog_get_ptr(kInt4, 1));

            if (ctx.time() == 0.0) {
                *ins = *in_old = ctx.input(kIn);
                *outs = *out_old = *ins;
                pout_pin = 1.0;
            } else {
                const double delta = ctx.time() - ctx.t(1);
                *ins = ctx.input(kIn);
                const double slope = (*ins - *in_old) / delta;

                if (slope >= 0) {
                    const double out_slew = *out_old + slope_rise * delta;
                    if (*ins < (*out_old - slope_fall * delta)) {
                        // The output is still falling towards a rising input.
                        *outs = *out_old - slope_fall * delta;
                        pout_pin = 0;
                    } else if ((slope > slope_rise) ||
                               ((slope < slope_rise) && (out_slew <= *ins))) {
                        *outs = out_slew;
                        pout_pin = 0;
                    } else {
                        *outs = *ins;
                        pout_pin = 1;
                    }
                } else {
                    const double out_slew = *out_old - slope_fall * delta;
                    if (*ins > (*out_old + slope_rise * delta)) {
                        // The output is still rising towards a falling input.
                        *outs = *out_old + slope_rise * delta;
                        pout_pin = 0;
                    } else if ((-slope > slope_fall) ||
                               ((-slope < slope_fall) && (out_slew > *ins))) {
                        *outs = out_slew;
                        pout_pin = 0;
                    } else {
                        *outs = *ins;
                        pout_pin = 1;
                    }
                }
            }
            ctx.output(kOut) = *outs;
            ctx.partial(kOut, 0, kIn, 0) = pout_pin;
        } else {
            ctx.ac_gain(kOut, 0, kIn, 0) = {1.0, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_slew() { return std::make_unique<Slew>(); }

}  // namespace neospice::xspice_analog
