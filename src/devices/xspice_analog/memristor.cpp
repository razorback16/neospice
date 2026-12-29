// Translated from ngspice 47 src/xspice/icm/xtradev/memristor/cfunc.mod
// (cm_memristor) and ifspec.ifs.
// Copyright 2012 The ngspice team. License: BSD-3-Clause.
//
// One %gd port: voltage in, current out. One state block of one double, the
// resistance. The C code keeps alpha, beta and vt in globals that every call
// sets; here they are locals.
//
// Outside AC and transient the C code sets no partial, and in a transient the
// partial of the integral instead of dI/dV. Both only steer Newton: the
// solution is the same, but an operating point converges only when the
// resistance seen by the port is below the memristor's own. Kept as in 47
// (`.options autopartial` gives the exact partials).
//
// Deviation: the C code writes the initial resistance on the INIT call only.
// DCtrCurv rotates the state vectors at every sweep point (dctrcurv.c:285-288),
// so from the second point on 47 divides by a resistance of 0 and the sweep
// fails. Here every DC load uses `rinit`, as the operating point does.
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
constexpr int kMemris = 0;
constexpr int kRmin = 0;
constexpr int kRmax = 1;
constexpr int kRinit = 2;
constexpr int kAlpha = 3;
constexpr int kBeta = 4;
constexpr int kVt = 5;

constexpr int kRv = 0;  // RV, the state tag

// The window function f1.
double f1(double y, double alpha, double beta, double vt) {
    return (beta * y + 0.5 * (alpha - beta) * (std::fabs(y + vt) - std::fabs(y - vt)));
}

class Memristor final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kRv, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        double partial;
        double int_value;
        double* rval;

        const double alpha = ctx.param_real(kAlpha);
        const double beta = ctx.param_real(kBeta);
        const double vt = ctx.param_real(kVt);

        if (ctx.init()) {
            ctx.analog_alloc(kRv, sizeof(double));
            rval = static_cast<double*>(ctx.analog_get_ptr(kRv, 0));
            *rval = ctx.param_real(kRinit);
        } else {
            rval = static_cast<double*>(ctx.analog_get_ptr(kRv, 0));
        }

        if (ctx.analysis() == Analysis::Tran) {
            const double inpdiff = f1(ctx.input(kMemris), alpha, beta, vt);
            if ((inpdiff > 0) && (*rval < ctx.param_real(kRmax)))
                int_value = inpdiff;
            else if ((inpdiff < 0) && (*rval > ctx.param_real(kRmin)))
                int_value = inpdiff;
            else
                int_value = 0.0;
            ctx.analog_integrate(int_value, rval, &partial);

            ctx.output(kMemris) = ctx.input(kMemris) / *rval;
            ctx.partial(kMemris, 0, kMemris, 0) = partial;
        } else if (ctx.analysis() == Analysis::Ac) {
            ctx.ac_gain(kMemris, 0, kMemris, 0) = {1 / *rval, 0.0};
        } else {
            *rval = ctx.param_real(kRinit);
            ctx.output(kMemris) = ctx.input(kMemris) / *rval;
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_memristor() { return std::make_unique<Memristor>(); }

}  // namespace neospice::xspice_analog
