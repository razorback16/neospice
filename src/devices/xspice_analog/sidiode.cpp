// Translated from ngspice 47 src/xspice/icm/xtradev/sidiode/cfunc.mod
// (cm_sidiode) and ifspec.ifs.
// Copyright 2012 The ngspice team. License: BSD-3-Clause.
//
// One %gd port: voltage in, current out. The constants computed in the INIT
// call live in the static variable `locdata`.
//
// Deviation: with a current limit the C code reports gon * (1 - tanh^2) as
// dI/dV, but the current (Ilimit - id) * tanh(b2 * (V - Vd)) + id, with
// b2 = gon / Ilimit, has the slope gon * (1 - id / Ilimit) * (1 - tanh^2);
// the breakdown side is alike. The partial of the DC and transient branches
// only steers Newton and is kept. The AC gain is the small-signal result, so
// there the exact slope is used.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kDs = 0;
constexpr int kRon = 0;
constexpr int kRoff = 1;
constexpr int kVfwd = 2;
constexpr int kVrev = 3;
constexpr int kIlimit = 4;
constexpr int kRevilimit = 5;
constexpr int kEpsilon = 6;
constexpr int kRevepsilon = 7;
constexpr int kRrev = 8;
constexpr int kLocdata = 0;

// Local_Data_t, without the two half widths that nothing reads.
struct LocalData {
    double a1 = 0.0;  // parameter of first quadratic equation
    double a2 = 0.0;  // parameter of first tanh equation
    double b1 = 0.0;  // parameter of second quadratic equation
    double b2 = 0.0;  // parameter of second tanh equation
    double va = 0.0;  // voltage limits of the quadratic regions
    double vb = 0.0;
    double vc = 0.0;
    double vd = 0.0;
    double grev = 0.0;  // conductance in all three regions
    double goff = 0.0;
    double gon = 0.0;
    bool ili = false;  // true if current limits are given
    bool revili = false;
    bool epsi = false;  // true if quadratic overlap
    bool revepsi = false;
};

class Sidiode final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double idd, deriv;
        double slope_ratio = 1.0;  // exact slope / deriv, for AC

        const double vrev = -ctx.param_real(kVrev);
        const double vfwd = ctx.param_real(kVfwd);
        const double ilimit = ctx.param_real(kIlimit);
        const double revilimit = -ctx.param_real(kRevilimit);

        if (ctx.init()) {
            double grev;
            const double lepsilon = ctx.param_real(kEpsilon);
            const double lrevepsilon = ctx.param_real(kRevepsilon);

            // CALLBACK = cm_sidiode_callback: freed with the instance.
            auto data = std::make_shared<LocalData>();
            ctx.static_var_inst(kLocdata).storage = data;
            LocalData* loc = data.get();

            const double goff = 1. / ctx.param_real(kRoff);
            const double gon = 1. / ctx.param_real(kRon);
            if (ctx.param_real(kRrev) == 0.)
                grev = gon;
            else
                grev = 1. / ctx.param_real(kRrev);

            loc->va = vrev - lrevepsilon;
            loc->vb = vrev;
            loc->a2 = grev / revilimit;
            if (lrevepsilon > 0.0) {
                loc->a1 = (goff - grev) / lrevepsilon;
                loc->revepsi = true;
            } else {
                loc->revepsi = false;
            }

            loc->vc = vfwd;
            loc->vd = vfwd + lepsilon;
            loc->b2 = gon / ilimit;
            if (lepsilon > 0.0) {
                loc->b1 = (gon - goff) / lepsilon;
                loc->epsi = true;
            } else {
                loc->epsi = false;
            }

            loc->ili = ilimit < 1e29;
            loc->revili = revilimit > -1e29;
            loc->grev = grev;
            loc->goff = goff;
            loc->gon = gon;
        }
        const LocalData* loc =
            static_cast<const LocalData*>(ctx.static_var_inst(kLocdata).storage.get());

        const double vin = ctx.input(kDs);

        if (vin < loc->va) {
            if (loc->revili) {
                const double tmp = std::tanh(loc->a2 * (vin - loc->va));
                const double ia = loc->goff * loc->va +
                                  0.5 * (loc->va - loc->vb) * (loc->va - loc->vb) * loc->a1;
                idd = (revilimit - ia) * tmp + ia;
                deriv = loc->grev * (1. - tmp * tmp);
                slope_ratio = (revilimit - ia) / revilimit;
            } else {
                idd = vrev * loc->goff + (vin - vrev) * loc->grev;
                deriv = loc->grev;
            }
        } else if (loc->revepsi && vin >= loc->va && vin < loc->vb) {
            idd = 0.5 * (vin - loc->vb) * (vin - loc->vb) * loc->a1 + vin * loc->goff;
            deriv = (vin - loc->vb) * loc->a1 + loc->goff;
        } else if (vin >= loc->vb && vin < loc->vc) {
            idd = vin * loc->goff;
            deriv = loc->goff;
        } else if (loc->epsi && vin >= loc->vc && vin < loc->vd) {
            idd = 0.5 * (vin - loc->vc) * (vin - loc->vc) * loc->b1 + vin * loc->goff;
            deriv = (vin - loc->vc) * loc->b1 + loc->goff;
        } else {
            if (loc->ili) {
                const double tmp = std::tanh(loc->b2 * (vin - loc->vd));
                const double id = loc->goff * loc->vd +
                                  0.5 * (loc->vd - loc->vc) * (loc->vd - loc->vc) * loc->b1;
                idd = (ilimit - id) * tmp + id;
                deriv = loc->gon * (1. - tmp * tmp);
                slope_ratio = (ilimit - id) / ilimit;
            } else {
                idd = vfwd * loc->goff + (vin - vfwd) * loc->gon;
                deriv = loc->gon;
            }
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kDs) = idd;
            ctx.partial(kDs, 0, kDs, 0) = deriv;
        } else {
            // 47: {deriv, 0.0} (see the file header).
            ctx.ac_gain(kDs, 0, kDs, 0) = {deriv * slope_ratio, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_sidiode() { return std::make_unique<Sidiode>(); }

}  // namespace neospice::xspice_analog
