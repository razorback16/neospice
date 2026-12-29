// Translated from ngspice 47 src/xspice/icm/analog/divide/cfunc.mod
// (cm_divide) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: inputs `num` and `den`, output `out`. No state, no static
// variables.
//
// Deviation from the C code: for a negative denominator inside the smoothing
// domain it calls cm_smooth_corner with the slopes 0 and 1 of the positive
// side. The limited denominator has slope 1 below -den_lower_limit and slope
// 0 above it, so the result jumps at both ends of the domain. The slopes are 1
// and 0 here, which mirrors the positive side.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kNum = 0;
constexpr int kDen = 1;
constexpr int kOut = 2;
constexpr int kNumOffset = 0;
constexpr int kNumGain = 1;
constexpr int kDenOffset = 2;
constexpr int kDenGain = 3;
constexpr int kDenLowerLimit = 4;
constexpr int kDenDomain = 5;
constexpr int kFraction = 6;
constexpr int kOutGain = 7;
constexpr int kOutOffset = 8;

class Divide final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double limited_den;
        double den_partial;

        const double den_lower_limit = ctx.param_real(kDenLowerLimit);
        double den_domain = ctx.param_real(kDenDomain);
        const double out_gain = ctx.param_real(kOutGain);
        const double num_gain = ctx.param_real(kNumGain);
        const double den_gain = ctx.param_real(kDenGain);

        if (ctx.param_bool(kFraction)) den_domain = den_domain * den_lower_limit;

        const double threshold_upper = den_lower_limit + den_domain;
        const double threshold_lower = den_lower_limit - den_domain;

        const double numerator = (ctx.input(kNum) + ctx.param_real(kNumOffset)) * num_gain;
        const double denominator = (ctx.input(kDen) + ctx.param_real(kDenOffset)) * den_gain;

        if ((denominator < threshold_upper) && (denominator >= 0)) {
            if (denominator > threshold_lower) {
                CallContext::smooth_corner(denominator, den_lower_limit, den_lower_limit,
                                           den_domain, 0.0, 1.0, &limited_den, &den_partial);
            } else {
                limited_den = den_lower_limit;
                den_partial = 0.0;
            }
        } else if ((denominator > -threshold_upper) && (denominator < 0)) {
            if (denominator < -threshold_lower) {
                CallContext::smooth_corner(denominator, -den_lower_limit, -den_lower_limit,
                                           den_domain, 1.0, 0.0, &limited_den, &den_partial);
            } else {
                limited_den = -den_lower_limit;
                den_partial = 0.0;
            }
        } else {
            limited_den = denominator;
            den_partial = 1.0;
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = ctx.param_real(kOutOffset) + out_gain * (numerator / limited_den);
            ctx.partial(kOut, 0, kNum, 0) = out_gain * num_gain / limited_den;
            ctx.partial(kOut, 0, kDen, 0) =
                -out_gain * numerator * den_gain * den_partial / (limited_den * limited_den);
        } else {
            ctx.ac_gain(kOut, 0, kNum, 0) = {out_gain * num_gain / limited_den, 0.0};
            ctx.ac_gain(kOut, 0, kDen, 0) = {
                -out_gain * numerator * den_gain * den_partial / (limited_den * limited_den), 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_divide() { return std::make_unique<Divide>(); }

}  // namespace neospice::xspice_analog
