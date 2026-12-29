// Translated from ngspice 47 src/xspice/icm/tlines/cpline/cfunc.mod
// (cm_cpline) and ifspec.ifs.
// Copyright 2025 Vadim Kuznetsov (3-clause BSD, see the ngspice sources).
//
// Coupled transmission lines with even and odd mode impedances and
// permittivities: ports p1..p4 (current in, voltage out) and the sensing
// inputs p1s..p4s. DC, AC (Z parameters) and transient (a delay line of the
// stored history).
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
using tlines::kPortNum;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kP1 = 0;
constexpr int kP2 = 1;
constexpr int kP3 = 2;
constexpr int kP4 = 3;
constexpr int kP1s = 4;
constexpr int kP2s = 5;
constexpr int kP3s = 6;
constexpr int kP4s = 7;
constexpr int kL = 0;
constexpr int kZe = 1;
constexpr int kZo = 2;
constexpr int kAe = 3;
constexpr int kAo = 4;
constexpr int kEre = 5;
constexpr int kEro = 6;
constexpr int kSimPointsData = 0;

inline const _Complex double kI = tlines::imaginary_unit();

std::complex<double> to_std(_Complex double c) { return {__real__ c, __imag__ c}; }

class Cpline final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double l = ctx.param_real(kL);
        const double ze = ctx.param_real(kZe);
        const double zo = ctx.param_real(kZo);
        const double ere = ctx.param_real(kEre);
        const double ero = ctx.param_real(kEro);
        double ae = ctx.param_real(kAe);
        double ao = ctx.param_real(kAo);
        ae = pow(10, 0.05 * ae);
        ao = pow(10, 0.05 * ao);

        if (ctx.init()) ctx.static_var_inst(kSimPointsData).storage = std::make_shared<States>();

        if (ctx.analysis() == Analysis::Dc) {
            const double V1 = ctx.input(kP1s);
            const double V2 = ctx.input(kP2s);
            const double V3 = ctx.input(kP3s);
            const double V4 = ctx.input(kP4s);
            const double I1 = ctx.input(kP1);
            const double I2 = ctx.input(kP2);
            const double I3 = ctx.input(kP3);
            const double I4 = ctx.input(kP4);

            const double z = sqrt(ze * zo);

            const double V2out = V1 + z * I1;
            const double V1out = V2 + z * I2;
            ctx.output(kP1) = V1out + I1 * z;
            ctx.output(kP2) = V2out + I2 * z;

            const double V3out = V4 + z * I4;
            const double V4out = V3 + z * I3;
            ctx.output(kP3) = V3out + I3 * z;
            ctx.output(kP4) = V4out + I4 * z;

            ctx.analog_auto_partial();
        } else if (ctx.analysis() == Analysis::Ac) {
            const double o = ctx.rad_freq();

            const _Complex double arg_e = log(ae) * l / 2.0 + kI * o * l / kC0 * sqrt(ere);
            const _Complex double arg_o = log(ao) * l / 2.0 + kI * o * l / kC0 * sqrt(ero);

            const _Complex double Z11 = zo / (2 * ctanh(arg_o)) + ze / (2 * ctanh(arg_e));
            const _Complex double Z12 = zo / (2 * csinh(arg_o)) + ze / (2 * csinh(arg_e));
            const _Complex double Z13 = ze / (2 * csinh(arg_e)) - zo / (2 * csinh(arg_o));
            const _Complex double Z14 = ze / (2 * ctanh(arg_e)) - zo / (2 * ctanh(arg_o));

            const std::complex<double> z11 = to_std(Z11);
            const std::complex<double> z12 = to_std(Z12);
            const std::complex<double> z13 = to_std(Z13);
            const std::complex<double> z14 = to_std(Z14);

            ctx.ac_gain(kP1, 0, kP1, 0) = z11;
            ctx.ac_gain(kP2, 0, kP2, 0) = z11;
            ctx.ac_gain(kP3, 0, kP3, 0) = z11;
            ctx.ac_gain(kP4, 0, kP4, 0) = z11;

            ctx.ac_gain(kP1, 0, kP2, 0) = z12;
            ctx.ac_gain(kP2, 0, kP1, 0) = z12;
            ctx.ac_gain(kP3, 0, kP4, 0) = z12;
            ctx.ac_gain(kP4, 0, kP3, 0) = z12;

            ctx.ac_gain(kP1, 0, kP3, 0) = z13;
            ctx.ac_gain(kP3, 0, kP1, 0) = z13;
            ctx.ac_gain(kP2, 0, kP4, 0) = z13;
            ctx.ac_gain(kP4, 0, kP2, 0) = z13;

            ctx.ac_gain(kP1, 0, kP4, 0) = z14;
            ctx.ac_gain(kP4, 0, kP1, 0) = z14;
            ctx.ac_gain(kP2, 0, kP3, 0) = z14;
            ctx.ac_gain(kP3, 0, kP2, 0) = z14;
        } else if (ctx.analysis() == Analysis::Tran) {
            const double t = ctx.time();
            tlines::CoupledState cur;
            cur.time = t;
            double (&Vp)[kPortNum] = cur.Vp;
            double (&Ip)[kPortNum] = cur.Ip;

            Vp[0] = ctx.input(kP1s);
            Vp[1] = ctx.input(kP2s);
            Vp[2] = ctx.input(kP3s);
            Vp[3] = ctx.input(kP4s);
            Ip[0] = ctx.input(kP1);
            Ip[1] = ctx.input(kP2);
            Ip[2] = ctx.input(kP3);
            Ip[3] = ctx.input(kP4);
            const double delay = l / (kC0);

            States* sim_points =
                static_cast<States*>(ctx.static_var_inst(kSimPointsData).storage.get());

            const double last_time = sim_points->last_time();

            if (ctx.time() < last_time) sim_points->delete_last();
            sim_points->append(cur, 1.2 * delay);
            if (t > delay) {
                const tlines::CoupledState* pp = sim_points->find(t - delay);
                if (pp != nullptr) {
                    const double J1e = 0.5 * (Ip[3] + Ip[0]);
                    const double J1o = 0.5 * (Ip[0] - Ip[3]);
                    const double J2e = 0.5 * (Ip[1] + Ip[2]);
                    const double J2o = 0.5 * (Ip[1] - Ip[2]);

                    const double J1et = 0.5 * (pp->Ip[3] + pp->Ip[0]);
                    const double J1ot = 0.5 * (pp->Ip[0] - pp->Ip[3]);
                    const double J2et = 0.5 * (pp->Ip[1] + pp->Ip[2]);
                    const double J2ot = 0.5 * (pp->Ip[1] - pp->Ip[2]);

                    const double V1et = 0.5 * (pp->Vp[3] + pp->Vp[0]);
                    const double V1ot = 0.5 * (pp->Vp[0] - pp->Vp[3]);
                    const double V2et = 0.5 * (pp->Vp[1] + pp->Vp[2]);
                    const double V2ot = 0.5 * (pp->Vp[1] - pp->Vp[2]);

                    const double V1e = ze * J1e + V2et + ze * J2et;
                    const double V1o = zo * J1o + V2ot + zo * J2ot;
                    const double V2e = ze * J2e + V1et + ze * J1et;
                    const double V2o = zo * J2o + V1ot + zo * J1ot;

                    const double V1 = V1o + V1e;
                    const double V2 = V2o + V2e;
                    const double V3 = V2e - V2o;
                    const double V4 = V1e - V1o;

                    ctx.output(kP1) = V1;
                    ctx.output(kP2) = V2;
                    ctx.output(kP3) = V3;
                    ctx.output(kP4) = V4;
                }
                ctx.analog_auto_partial();
            } else {
                ctx.analog_auto_partial();
            }
        }
    }

private:
    using States = tlines::History<tlines::CoupledState>;
};

}  // namespace

std::unique_ptr<event::EventModel> make_cpline() { return std::make_unique<Cpline>(); }

}  // namespace neospice::xspice_analog
