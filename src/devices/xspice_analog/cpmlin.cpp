// Translated from ngspice 47 src/xspice/icm/tlines/cpmlin/cfunc.mod
// (cm_cpmline) and ifspec.ifs.
// Copyright 2025 Vadim Kuznetsov (3-clause BSD, see the ngspice sources).
//
// Coupled microstrip lines: ports p1..p4 (current in, voltage out) and the
// sensing inputs p1s..p4s. The even and odd mode impedances and
// permittivities come from the substrate and the strip geometry. DC, AC (Z
// parameters) and transient (the full delay line or the DC model, tranmodel).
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
constexpr int kW = 1;
constexpr int kS = 2;
constexpr int kModel = 3;
constexpr int kDisp = 4;
constexpr int kEr = 5;
constexpr int kH = 6;
constexpr int kT = 7;
constexpr int kTand = 8;
constexpr int kRho = 9;
constexpr int kD = 10;
constexpr int kTranmodel = 11;
constexpr int kSimPointsData = 0;

inline const _Complex double kI = tlines::imaginary_unit();

std::complex<double> to_std(_Complex double c) { return {__real__ c, __imag__ c}; }

// The file-scope ae, ao, be, bo, ze, zo, ee and eo of cfunc.mod.
struct Propagation {
    double ae, ao, be, bo, ze, zo, ee, eo;
};

Propagation calcPropagation(double W, double s, double er, double h, double t, double tand,
                            double rho, double D, int SModel, int DModel, double frequency) {
    // quasi-static analysis
    double Zle, ErEffe, Zlo, ErEffo;
    tlines::cpmslineAnalyseQuasiStatic(W, h, s, t, er, SModel, &Zle, &Zlo, &ErEffe, &ErEffo);

    // analyse dispersion of Zl and Er
    double ZleFreq, ErEffeFreq, ZloFreq, ErEffoFreq;
    tlines::cpmslineAnalyseDispersion(W, h, s, t, er, Zle, Zlo, ErEffe, ErEffo, frequency, DModel,
                                      &ZleFreq, &ZloFreq, &ErEffeFreq, &ErEffoFreq);

    // analyse losses of line
    double ace, aco, ade, ado;
    tlines::analyseLoss(W, t, er, rho, D, tand, Zle, Zlo, ErEffe, frequency, tlines::kHammerstad,
                        &ace, &ade);
    tlines::analyseLoss(W, t, er, rho, D, tand, Zlo, Zle, ErEffo, frequency, tlines::kHammerstad,
                        &aco, &ado);

    // compute propagation constants for even and odd mode
    const double k0 = 2 * M_PI * frequency / kC0;
    Propagation p;
    p.ae = ace + ade;
    p.ao = aco + ado;
    p.be = sqrt(ErEffeFreq) * k0;
    p.bo = sqrt(ErEffoFreq) * k0;
    p.ze = ZleFreq;
    p.zo = ZloFreq;
    p.ee = ErEffeFreq;
    p.eo = ErEffoFreq;
    return p;
}

class Cpmlin final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double W = ctx.param_real(kW);
        const double l = ctx.param_real(kL);
        const double s = ctx.param_real(kS);
        const int SModel = ctx.param_int(kModel);
        const int DModel = ctx.param_int(kDisp);
        const int TModel = ctx.param_int(kTranmodel);

        const double er = ctx.param_real(kEr);
        const double h = ctx.param_real(kH);
        const double t = ctx.param_real(kT);
        const double tand = ctx.param_real(kTand);
        const double rho = ctx.param_real(kRho);
        const double D = ctx.param_real(kD);

        if (ctx.init()) ctx.static_var_inst(kSimPointsData).storage = std::make_shared<States>();

        if (ctx.analysis() == Analysis::Dc) {
            const Propagation p = calcPropagation(W, s, er, h, t, tand, rho, D, SModel, DModel, 0);
            const double V1 = ctx.input(kP1s);
            const double V2 = ctx.input(kP2s);
            const double V3 = ctx.input(kP3s);
            const double V4 = ctx.input(kP4s);
            const double I1 = ctx.input(kP1);
            const double I2 = ctx.input(kP2);
            const double I3 = ctx.input(kP3);
            const double I4 = ctx.input(kP4);

            const double z = sqrt(p.ze * p.zo);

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
            const Propagation p =
                calcPropagation(W, s, er, h, t, tand, rho, D, SModel, DModel, o / (2 * M_PI));
            const double ze = p.ze;
            const double zo = p.zo;

            const _Complex double ge = p.ae + kI * p.be;
            const _Complex double go = p.ao + kI * p.bo;
            const _Complex double Z11 = zo / (2 * ctanh(go * l)) + ze / (2 * ctanh(ge * l));
            const _Complex double Z12 = zo / (2 * csinh(go * l)) + ze / (2 * csinh(ge * l));
            const _Complex double Z13 = ze / (2 * csinh(ge * l)) - zo / (2 * csinh(go * l));
            const _Complex double Z14 = ze / (2 * ctanh(ge * l)) - zo / (2 * ctanh(go * l));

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
            const Propagation p = calcPropagation(W, s, er, h, t, tand, rho, D, SModel, DModel, 0);
            const double ze = p.ze;
            const double zo = p.zo;
            const double time = ctx.time();
            tlines::CoupledState cur;
            cur.time = time;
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

            if (TModel == tlines::kTranFull) {
                const double last_time = sim_points->last_time();

                if (ctx.time() < last_time) sim_points->delete_last();
                sim_points->append(cur, 1.2 * delay);
            }
            if (time > delay && TModel == tlines::kTranFull) {
                const tlines::CoupledState* pp = sim_points->find(time - delay);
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
                const double z = sqrt(ze * zo);
                const double V2out = Vp[0] + z * Ip[0];
                const double V1out = Vp[1] + z * Ip[1];
                ctx.output(kP1) = V1out + Ip[0] * z;
                ctx.output(kP2) = V2out + Ip[1] * z;

                const double V3out = Vp[3] + z * Ip[3];
                const double V4out = Vp[2] + z * Ip[2];
                ctx.output(kP3) = V3out + Ip[2] * z;
                ctx.output(kP4) = V4out + Ip[3] * z;
                ctx.analog_auto_partial();
            }
        }
    }

private:
    using States = tlines::History<tlines::CoupledState>;
};

}  // namespace

std::unique_ptr<event::EventModel> make_cpmlin() { return std::make_unique<Cpmlin>(); }

}  // namespace neospice::xspice_analog
