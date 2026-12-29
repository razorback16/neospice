// Translated from ngspice 47 src/xspice/icm/tlines/msopen/cfunc.mod
// (cm_msopen) and ifspec.ifs.
// Copyright 2025 Vadim Kuznetsov (3-clause BSD, see the ngspice sources).
//
// Open end of a microstrip line: one port p1 (voltage in, conductance out)
// with an AC admittance only; DC and transient leave the port alone.
#include "devices/xspice_analog/tline_support.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <cstdio>
#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;
using tlines::kC0;

// ifspec.ifs: connection and parameter positions.
constexpr int kP1 = 0;
constexpr int kW = 0;
constexpr int kModel = 1;
constexpr int kDisp = 2;
constexpr int kMsopenModel = 3;
constexpr int kEr = 4;
constexpr int kH = 5;
constexpr int kT = 6;

constexpr int kMsopenKirschning = 0;
constexpr int kMsopenHammerstad = 1;
constexpr int kMsopenAlexopoulos = 2;

inline const _Complex double kI = tlines::imaginary_unit();

// Returns the microstrip open end capacitance.
double calcCend(double frequency, double W, double h, double t, double er, int SModel, int DModel,
                int Model) {
    double ZlEff, ErEff, WEff, ZlEffFreq, ErEffFreq;
    tlines::mslineAnalyseQuasiStatic(W, h, t, er, SModel, &ZlEff, &ErEff, &WEff);
    tlines::mslineAnalyseDispersion(WEff, h, er, ZlEff, ErEff, frequency, DModel, &ZlEffFreq,
                                    &ErEffFreq);

    W /= h;
    double dl = 0;
    /* Kirschning, Jansen and Koster */
    if (Model == kMsopenKirschning) {
        const double Q6 = pow(ErEffFreq, 0.81);
        const double Q7 = pow(W, 0.8544);
        const double Q1 = 0.434907 * (Q6 + 0.26) / (Q6 - 0.189) * (Q7 + 0.236) / (Q7 + 0.87);
        const double Q2 = pow(W, 0.371) / (2.358 * er + 1.0) + 1.0;
        const double Q3 = atan(0.084 * pow(W, 1.9413 / Q2)) * 0.5274 / pow(ErEffFreq, 0.9236) + 1.0;
        const double Q4 =
            0.0377 * (6.0 - 5.0 * exp(0.036 * (1.0 - er))) * atan(0.067 * pow(W, 1.456)) + 1.0;
        const double Q5 = 1.0 - 0.218 * exp(-7.5 * W);
        dl = Q1 * Q3 * Q5 / Q4;
    }
    /* Hammerstad */
    else if (Model == kMsopenHammerstad) {
        dl = 0.102 * (W + 0.106) / (W + 0.264) *
             (1.166 + (er + 1) / er * (0.9 + log(W + 2.475)));
    }
    return dl * h * sqrt(ErEffFreq) / kC0 / ZlEffFreq;
}

class Msopen final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double W = ctx.param_real(kW);
        const int SModel = ctx.param_int(kModel);
        const int DModel = ctx.param_int(kDisp);
        const int Model = ctx.param_int(kMsopenModel);

        const double er = ctx.param_real(kEr);
        const double h = ctx.param_real(kH);
        const double t = ctx.param_real(kT);

        /* Compute the output */
        if (ctx.analysis() == Analysis::Ac) {
            if (Model == kMsopenAlexopoulos) {
                double ZlEff, ErEff, WEff, ZlEffFreq, ErEffFreq;
                tlines::mslineAnalyseQuasiStatic(W, h, t, er, SModel, &ZlEff, &ErEff, &WEff);
                tlines::mslineAnalyseDispersion(WEff, h, er, ZlEff, ErEff,
                                                ctx.rad_freq() / (2 * M_PI), DModel, &ZlEffFreq,
                                                &ErEffFreq);

                if (fabs(er - 9.9) > 0.2) {
                    fprintf(stderr,
                            "WARNING: Model for microstrip open end defined "
                            "for er = 9.9 (er = %g)\n",
                            er);
                }

                double c1, c2, l2, r2;
                c1 = (1.125 * tanh(1.358 * W / h) - 0.315) * h / 2.54e-5 / 25 / ZlEffFreq * 1e-12;
                c2 = (6.832 * tanh(0.0109 * W / h) + 0.919) * h / 2.54e-5 / 25 / ZlEffFreq * 1e-12;
                l2 = (0.008285 * tanh(0.5665 * W / h) + 0.0103) * h / 2.54e-5 / 25 * ZlEffFreq *
                     1e-9;
                r2 = (1.024 * tanh(2.025 * W / h)) * ZlEffFreq;
                const _Complex double d1 = 0 + kI * c1 * ctx.rad_freq();
                const _Complex double d2 =
                    r2 + kI * (l2 * ctx.rad_freq() - 1.0 / c2 / ctx.rad_freq());
                const _Complex double y = d1 + 1.0 / d2;
                ctx.ac_gain(kP1, 0, kP1, 0) = std::complex<double>(__real__ y, __imag__ y);
            } else {
                const double Ce =
                    calcCend(ctx.rad_freq() / (2 * M_PI), W, h, t, er, SModel, DModel, Model);
                ctx.ac_gain(kP1, 0, kP1, 0) = std::complex<double>(0.0, ctx.rad_freq() * Ce);
            }
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_msopen() { return std::make_unique<Msopen>(); }

}  // namespace neospice::xspice_analog
