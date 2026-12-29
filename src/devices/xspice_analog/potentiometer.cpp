// Translated from ngspice 47 src/xspice/icm/xtradev/potentiometer/cfunc.mod
// (cm_potentiometer) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Three %g ports: the ends r0 and r1 and the wiper. No state.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kR0 = 0;
constexpr int kWiper = 1;
constexpr int kR1 = 2;
constexpr int kPosition = 0;
constexpr int kLog = 1;
constexpr int kR = 2;
constexpr int kLogMultiplier = 3;

class Potentiometer final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double r_lower;
        double r_upper;

        double position = ctx.param_real(kPosition);
        // Guard against 0 or 1.
        if (position <= 0)
            position = 1e-9;
        else if (position >= 1)
            position = 0.999999999;

        const double resistance = ctx.param_real(kR);

        const double vr0 = ctx.input(kR0);
        const double vwiper = ctx.input(kWiper);
        const double vr1 = ctx.input(kR1);

        if (!ctx.param_bool(kLog)) {
            r_lower = position * resistance;
            r_upper = resistance - r_lower;
        } else {
            r_lower = resistance / std::pow(10.0, (position * ctx.param_real(kLogMultiplier)));
            r_upper = resistance - r_lower;
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kR0) = (vr0 - vwiper) / r_lower;
            ctx.output(kR1) = (vr1 - vwiper) / r_upper;
            ctx.output(kWiper) = ((vwiper - vr0) / r_lower) + ((vwiper - vr1) / r_upper);

            ctx.partial(kR0, 0, kR0, 0) = 1.0 / r_lower;
            ctx.partial(kR0, 0, kR1, 0) = 0.0;
            ctx.partial(kR0, 0, kWiper, 0) = -1.0 / r_lower;

            ctx.partial(kR1, 0, kR0, 0) = 0.0;
            ctx.partial(kR1, 0, kR1, 0) = 1.0 / r_upper;
            ctx.partial(kR1, 0, kWiper, 0) = -1.0 / r_upper;

            ctx.partial(kWiper, 0, kR0, 0) = -1.0 / r_lower;
            ctx.partial(kWiper, 0, kR1, 0) = -1.0 / r_upper;
            ctx.partial(kWiper, 0, kWiper, 0) = (1.0 / r_lower) + (1.0 / r_upper);
        } else {
            ctx.ac_gain(kR0, 0, kR0, 0) = {1.0 / r_lower, 0.0};
            ctx.ac_gain(kR0, 0, kR1, 0) = {0.0, 0.0};
            ctx.ac_gain(kR0, 0, kWiper, 0) = {-1.0 / r_lower, 0.0};

            ctx.ac_gain(kR1, 0, kR0, 0) = {0.0, 0.0};
            ctx.ac_gain(kR1, 0, kR1, 0) = {1.0 / r_upper, 0.0};
            ctx.ac_gain(kR1, 0, kWiper, 0) = {-1.0 / r_upper, 0.0};

            ctx.ac_gain(kWiper, 0, kR0, 0) = {-1.0 / r_lower, 0.0};
            ctx.ac_gain(kWiper, 0, kR1, 0) = {-1.0 / r_upper, 0.0};
            ctx.ac_gain(kWiper, 0, kWiper, 0) = {(1.0 / r_lower) + (1.0 / r_upper), 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_potentiometer() {
    return std::make_unique<Potentiometer>();
}

}  // namespace neospice::xspice_analog
