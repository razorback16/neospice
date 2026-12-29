// Translated from ngspice 47 src/xspice/icm/tlines/mlin/cfunc.mod (cm_mlin)
// and ifspec.ifs.
// Copyright 2025 Vadim Kuznetsov (3-clause BSD, see the ngspice sources).
//
// Microstrip line: ports port1 and port2 (current in, voltage out) and the
// sensing inputs V1sens and V2sens. DC and transient (DC model or the full
// delay line, tranmodel) and AC through the Z parameters of the line.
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
constexpr int kPort1 = 0;
constexpr int kPort2 = 1;
constexpr int kV1sens = 2;
constexpr int kV2sens = 3;
constexpr int kL = 0;
constexpr int kW = 1;
constexpr int kModel = 2;
constexpr int kDisp = 3;
constexpr int kEr = 4;
constexpr int kH = 5;
constexpr int kT = 6;
constexpr int kTand = 7;
constexpr int kRho = 8;
constexpr int kD = 9;
constexpr int kTranmodel = 10;
constexpr int kSimPointsData = 0;

inline const _Complex double kI = tlines::imaginary_unit();

// The file-scope zl, alpha, beta and ereff of cfunc.mod.
struct Propagation {
    double zl, alpha, beta, ereff;
};

Propagation calcPropagation(double W, int SModel, int DModel, double er, double h, double t,
                            double tand, double rho, double D, double frequency) {
    double ac, ad;
    double ZlEff, ErEff, WEff, ZlEffFreq, ErEffFreq;

    // quasi-static effective dielectric constant of substrate + line and
    // the impedance of the microstrip line
    tlines::mslineAnalyseQuasiStatic(W, h, t, er, SModel, &ZlEff, &ErEff, &WEff);

    // analyse dispersion of Zl and Er (use WEff here?)
    tlines::mslineAnalyseDispersion(W, h, er, ZlEff, ErEff, frequency, DModel, &ZlEffFreq,
                                    &ErEffFreq);

    // analyse losses of line
    tlines::analyseLoss(W, t, er, rho, D, tand, ZlEff, ZlEff, ErEff, frequency, tlines::kHammerstad,
                        &ac, &ad);

    Propagation p;
    p.zl = ZlEffFreq;
    p.ereff = ErEffFreq;
    p.alpha = ac + ad;
    p.beta = sqrt(ErEffFreq) * 2 * M_PI * frequency / kC0;
    return p;
}

class Mlin final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double W = ctx.param_real(kW);
        const double l = ctx.param_real(kL);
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
            const Propagation p = calcPropagation(W, SModel, DModel, er, h, t, tand, rho, D, 0);
            const double V1 = ctx.input(kV1sens);
            const double V2 = ctx.input(kV2sens);
            const double I1 = ctx.input(kPort1);
            const double I2 = ctx.input(kPort2);
            const double V2out = V1 + p.zl * I1;
            const double V1out = V2 + p.zl * I2;
            ctx.output(kPort1) = V1out + I1 * p.zl;
            ctx.output(kPort2) = V2out + I2 * p.zl;

            ctx.analog_auto_partial();
        } else if (ctx.analysis() == Analysis::Ac) {
            const double frequency = ctx.rad_freq() / (2.0 * M_PI);
            const Propagation p = calcPropagation(W, SModel, DModel, er, h, t, tand, rho, D, frequency);
            const _Complex double g = p.alpha + p.beta * kI;
            const _Complex double Z11 = p.zl / ctanh(g * l);
            const _Complex double Z21 = p.zl / csinh(g * l);
            const std::complex<double> z11(__real__ Z11, __imag__ Z11);
            const std::complex<double> z21(__real__ Z21, __imag__ Z21);

            ctx.ac_gain(kPort1, 0, kPort1, 0) = z11;
            ctx.ac_gain(kPort2, 0, kPort2, 0) = z11;
            ctx.ac_gain(kPort1, 0, kPort2, 0) = z21;
            ctx.ac_gain(kPort2, 0, kPort1, 0) = z21;
        } else if (ctx.analysis() == Analysis::Tran) {
            const Propagation p = calcPropagation(W, SModel, DModel, er, h, t, tand, rho, D, 0);
            States* sim_points =
                static_cast<States*>(ctx.static_var_inst(kSimPointsData).storage.get());
            const double time = ctx.time();
            const double V1 = ctx.input(kV1sens);
            const double V2 = ctx.input(kV2sens);
            const double I1 = ctx.input(kPort1);
            const double I2 = ctx.input(kPort2);
            const double delay = l / (kC0)*sqrt(p.ereff);
            if (TModel == tlines::kTranFull) {
                const double last_time = sim_points->last_time();

                if (ctx.time() < last_time) sim_points->delete_last();
                tlines::LineState s;
                s.time = time;
                s.V[0] = V1;
                s.V[1] = V2;
                s.I[0] = I1;
                s.I[1] = I2;
                sim_points->append(s, 1.2 * delay);
            }
            if (time > delay && TModel == tlines::kTranFull) {
                const tlines::LineState* pp = sim_points->find(time - delay);
                if (pp != nullptr) {
                    const double V2out = pp->V[0] + p.zl * (pp->I[0]);
                    const double V1out = pp->V[1] + p.zl * (pp->I[1]);
                    ctx.output(kPort1) = V1out + I1 * p.zl;
                    ctx.output(kPort2) = V2out + I2 * p.zl;
                }
                ctx.analog_auto_partial();
            } else {
                const double V2out = V1 + p.zl * I1;
                const double V1out = V2 + p.zl * I2;
                ctx.output(kPort1) = V1out + I1 * p.zl;
                ctx.output(kPort2) = V2out + I2 * p.zl;
                ctx.analog_auto_partial();
            }
        }
    }

private:
    using States = tlines::History<tlines::LineState>;
};

}  // namespace

std::unique_ptr<event::EventModel> make_mlin() { return std::make_unique<Mlin>(); }

}  // namespace neospice::xspice_analog
