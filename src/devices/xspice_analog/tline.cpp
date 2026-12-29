// Translated from ngspice 47 src/xspice/icm/tlines/tline/cfunc.mod (cm_tline)
// and ifspec.ifs.
// Copyright 2025 Vadim Kuznetsov (3-clause BSD, see the ngspice sources).
//
// Lossy transmission line: ports `in` and `out` (current in, voltage out) and
// the sensing inputs V1sens and V2sens. DC, AC (Z parameters) and transient
// (a delay line of the stored history).
#include "devices/xspice_analog/tline_support.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>

extern "C" {
_Complex double ctanh(_Complex double);
_Complex double csinh(_Complex double);
}

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;
using tlines::kC0;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kV1sens = 2;
constexpr int kV2sens = 3;
constexpr int kL = 0;
constexpr int kZ = 1;
constexpr int kA = 2;
constexpr int kSimPointsData = 0;

inline const _Complex double kI = tlines::imaginary_unit();

class Tline final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double z = ctx.param_real(kZ);
        const double l = ctx.param_real(kL);
        const double a = ctx.param_real(kA);

        double alpha = pow(10, 0.05 * a);
        alpha = log(alpha) / 2.0;

        if (ctx.init()) ctx.static_var_inst(kSimPointsData).storage = std::make_shared<States>();

        if (ctx.analysis() == Analysis::Dc) {
            const double V1 = ctx.input(kV1sens);
            const double V2 = ctx.input(kV2sens);
            const double I1 = ctx.input(kIn);
            const double I2 = ctx.input(kOut);
            const double V2out = V1 + z * I1;
            const double V1out = V2 + z * I2;
            ctx.output(kIn) = V1out + I1 * z;
            ctx.output(kOut) = V2out + I2 * z;

            ctx.analog_auto_partial();
        } else if (ctx.analysis() == Analysis::Ac) {
            const double beta = ctx.rad_freq() / kC0;
            const _Complex double g = alpha + beta * kI;
            const _Complex double Z11 = z / ctanh(g * l);
            const _Complex double Z21 = z / csinh(g * l);

            const std::complex<double> z11(__real__ Z11, __imag__ Z11);
            const std::complex<double> z21(__real__ Z21, __imag__ Z21);

            ctx.ac_gain(kIn, 0, kIn, 0) = z11;
            ctx.ac_gain(kOut, 0, kOut, 0) = z11;
            ctx.ac_gain(kIn, 0, kOut, 0) = z21;
            ctx.ac_gain(kOut, 0, kIn, 0) = z21;
        } else if (ctx.analysis() == Analysis::Tran) {
            States* sim_points =
                static_cast<States*>(ctx.static_var_inst(kSimPointsData).storage.get());
            const double t = ctx.time();
            const double V1 = ctx.input(kV1sens);
            const double V2 = ctx.input(kV2sens);
            const double I1 = ctx.input(kIn);
            const double I2 = ctx.input(kOut);
            const double delay = l / (kC0);

            const double last_time = sim_points->last_time();

            if (ctx.time() < last_time) sim_points->delete_last();

            tlines::LineState s;
            s.time = t;
            s.V[0] = V1;
            s.V[1] = V2;
            s.I[0] = I1;
            s.I[1] = I2;
            sim_points->append(s, 1.2 * delay);
            if (t > delay) {
                const tlines::LineState* pp = sim_points->find(t - delay);
                if (pp != nullptr) {
                    const double V2out = pp->V[0] + z * (pp->I[0]);
                    const double V1out = pp->V[1] + z * (pp->I[1]);
                    ctx.output(kIn) = V1out + I1 * z;
                    ctx.output(kOut) = V2out + I2 * z;
                }
                ctx.analog_auto_partial();
            } else {
                const double V2out = V1 + z * I1;
                const double V1out = V2 + z * I2;
                ctx.output(kIn) = V1out + I1 * z;
                ctx.output(kOut) = V2out + I2 * z;
                ctx.analog_auto_partial();
            }
        }
    }

private:
    using States = tlines::History<tlines::LineState>;
};

}  // namespace

std::unique_ptr<event::EventModel> make_tline() { return std::make_unique<Tline>(); }

}  // namespace neospice::xspice_analog
