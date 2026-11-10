/**
 * Lossy Transmission Line (LTRA) device implementation.
 *
 * Based on the ngspice LTRA device by Jaijeet S. Roychowdhury (1990).
 * Ported to the neospice C++ framework.
 *
 * Copyright 1990 Regents of the University of California.  All rights reserved.
 * Author: 1990 Jaijeet S. Roychowdhury
 */

#include "devices/ltra.hpp"
#include <span>
#include "core/circuit.hpp"   // tls_integrator_ctx
#include "core/sim_status.hpp"
#include <complex>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace neospice {

// ========================================================================
// Bessel functions and impulse response helpers (from ltramisc.c)
// ========================================================================
namespace ltra {

double bessI0(double x) {
    double ax, ans, y;
    if ((ax = std::fabs(x)) < 3.75) {
        y = x / 3.75; y *= y;
        ans = 1.0 + y * (3.5156229 + y * (3.0899424 + y * (1.2067492
            + y * (0.2659732 + y * (0.360768e-1 + y * 0.45813e-2)))));
    } else {
        y = 3.75 / ax;
        ans = (std::exp(ax) / std::sqrt(ax)) * (0.39894228 + y * (0.1328592e-1
            + y * (0.225319e-2 + y * (-0.157565e-2 + y * (0.916281e-2
            + y * (-0.2057706e-1 + y * (0.2635537e-1 + y * (-0.1647633e-1
            + y * 0.392377e-2))))))));
    }
    return ans;
}

double bessI1(double x) {
    double ax, ans, y;
    if ((ax = std::fabs(x)) < 3.75) {
        y = x / 3.75; y *= y;
        ans = ax * (0.5 + y * (0.87890594 + y * (0.51498869 + y * (0.15084934
            + y * (0.2658733e-1 + y * (0.301532e-2 + y * 0.32411e-3))))));
    } else {
        y = 3.75 / ax;
        ans = 0.2282967e-1 + y * (-0.2895312e-1 + y * (0.1787654e-1 - y * 0.420059e-2));
        ans = 0.39894228 + y * (-0.3988024e-1 + y * (-0.362018e-2
            + y * (0.163801e-2 + y * (-0.1031555e-1 + y * ans))));
        ans *= (std::exp(ax) / std::sqrt(ax));
    }
    return (x < 0.0 ? -ans : ans);
}

double bessI1xOverX(double x) {
    double ax, ans, y;
    if ((ax = std::fabs(x)) < 3.75) {
        y = x / 3.75; y *= y;
        ans = 0.5 + y * (0.87890594 + y * (0.51498869 + y * (0.15084934
            + y * (0.2658733e-1 + y * (0.301532e-2 + y * 0.32411e-3)))));
    } else {
        y = 3.75 / ax;
        ans = 0.2282967e-1 + y * (-0.2895312e-1 + y * (0.1787654e-1 - y * 0.420059e-2));
        ans = 0.39894228 + y * (-0.3988024e-1 + y * (-0.362018e-2
            + y * (0.163801e-2 + y * (-0.1031555e-1 + y * ans))));
        ans *= (std::exp(ax) / (ax * std::sqrt(ax)));
    }
    return ans;
}

double rlcH1dashFunc(double time, double /*T*/, double alpha, double beta) {
    if (alpha == 0.0) return 0.0;
    double exparg = -beta * time;
    double besselarg = alpha * time;
    return (bessI1(besselarg) - bessI0(besselarg)) * alpha * std::exp(exparg);
}

double rlcH2Func(double time, double T, double alpha, double beta) {
    if (alpha == 0.0 || time < T) return 0.0;
    double besselarg = (time != T) ? alpha * std::sqrt(time * time - T * T) : 0.0;
    double exparg = -beta * time;
    return alpha * alpha * T * std::exp(exparg) * bessI1xOverX(besselarg);
}

double rlcH3dashFunc(double time, double T, double alpha, double beta) {
    if (alpha == 0.0 || time < T) return 0.0;
    double exparg = -beta * time;
    double besselarg = (time != T) ? alpha * std::sqrt(time * time - T * T) : 0.0;
    double returnval = alpha * time * bessI1xOverX(besselarg) - bessI0(besselarg);
    returnval *= alpha * std::exp(exparg);
    return returnval;
}

double rlcH1dashTwiceIntFunc(double time, double beta) {
    if (beta == 0.0) return time;
    double arg = beta * time;
    if (arg == 0.0) return 0.0;
    return (bessI1(arg) + bessI0(arg)) * time * std::exp(-arg) - time;
}

double rlcH3dashIntFunc(double time, double T, double beta) {
    if (time <= T || beta == 0.0) return 0.0;
    double exparg = -beta * time;
    double besselarg = beta * std::sqrt(time * time - T * T);
    return std::exp(exparg) * bessI0(besselarg) - std::exp(-beta * T);
}

double rcH1dashTwiceIntFunc(double time, double cbyr) {
    return std::sqrt(4 * cbyr * time / M_PI);
}

double rcH2TwiceIntFunc(double time, double rclsqr) {
    if (time != 0.0) {
        double temp = rclsqr / (4 * time);
        return (time + rclsqr * 0.5) * std::erfc(std::sqrt(temp))
            - std::sqrt(time * rclsqr / M_PI) * std::exp(-temp);
    }
    return 0.0;
}

double rcH3dashTwiceIntFunc(double time, double cbyr, double rclsqr) {
    if (time != 0.0) {
        double temp = rclsqr / (4 * time);
        double val = 2 * std::sqrt(time / M_PI) * std::exp(-temp)
            - std::sqrt(rclsqr) * std::erfc(std::sqrt(temp));
        return std::sqrt(cbyr) * val;
    }
    return 0.0;
}

double intlinfunc(double lolimit, double hilimit,
                  double lovalue, double hivalue,
                  double t1, double t2) {
    double width = t2 - t1;
    if (width == 0.0) return 0.0;
    double m = (hivalue - lovalue) / width;
    return (hilimit - lolimit) * lovalue + 0.5 * m *
        ((hilimit - t1) * (hilimit - t1) - (lolimit - t1) * (lolimit - t1));
}

double twiceintlinfunc(double lolimit, double hilimit, double otherlolimit,
                       double lovalue, double hivalue,
                       double t1, double t2) {
    double width = t2 - t1;
    if (width == 0.0) return 0.0;
    double m = (hivalue - lovalue) / width;
    double temp1 = hilimit - t1;
    double temp2 = lolimit - t1;
    double temp3 = otherlolimit - t1;
    double dummy = lovalue * ((hilimit - otherlolimit) * (hilimit - otherlolimit) -
        (lolimit - otherlolimit) * (lolimit - otherlolimit));
    dummy += m * ((temp1 * temp1 * temp1 - temp2 * temp2 * temp2) / 3.0 -
        temp3 * temp3 * (hilimit - lolimit));
    return dummy * 0.5;
}

double thriceintlinfunc(double lolimit, double hilimit,
                        double secondlolimit, double thirdlolimit,
                        double lovalue, double hivalue,
                        double t1, double t2) {
    double width = t2 - t1;
    if (width == 0.0) return 0.0;
    double m = (hivalue - lovalue) / width;
    double temp1 = hilimit - t1;
    double temp2 = lolimit - t1;
    double temp3 = secondlolimit - t1;
    double temp4 = thirdlolimit - t1;
    double temp5 = hilimit - thirdlolimit;
    double temp6 = lolimit - thirdlolimit;
    double temp7 = secondlolimit - thirdlolimit;
    double temp8 = hilimit - lolimit;
    double temp9 = hilimit - secondlolimit;
    double temp10 = lolimit - secondlolimit;
    double dummy = lovalue * ((temp5*temp5*temp5 - temp6*temp6*temp6) / 3.0
        - temp7 * temp5 * temp8);
    dummy += m * (((temp1*temp1*temp1*temp1 - temp2*temp2*temp2*temp2) * 0.25
        - temp3*temp3*temp3 * temp8) / 3.0
        - temp4*temp4 * 0.5 * (temp9*temp9 - temp10*temp10));
    return dummy * 0.5;
}

int quadInterp(double t, double t1, double t2, double t3,
               double* c1, double* c2, double* c3) {
    if (t == t1) { *c1 = 1; *c2 = 0; *c3 = 0; return 0; }
    if (t == t2) { *c1 = 0; *c2 = 1; *c3 = 0; return 0; }
    if (t == t3) { *c1 = 0; *c2 = 0; *c3 = 1; return 0; }
    if ((t2-t1)==0 || (t3-t2)==0 || (t1-t3)==0) return 1;
    double f1 = (t-t2)*(t-t3), f2 = (t-t1)*(t-t3), f3 = (t-t1)*(t-t2);
    if ((t2-t1) != 0) { f1 /= (t1-t2); f2 /= (t2-t1); }
    else { f1 = 0; f2 = 0; }
    if ((t3-t2) != 0) { f2 /= (t2-t3); f3 /= (t2-t3); }
    else { f2 = 0; f3 = 0; }
    if ((t3-t1) != 0) { f1 /= (t1-t3); f3 /= (t1-t3); }
    else { f1 = 0; f2 = 0; }
    *c1 = f1; *c2 = f2; *c3 = f3;
    return 0;
}

int linInterp(double t, double t1, double t2, double* c1, double* c2) {
    if (t1 == t2) return 1;
    if (t == t1) { *c1 = 1; *c2 = 0; return 0; }
    if (t == t2) { *c1 = 0; *c2 = 1; return 0; }
    double temp = (t - t1) / (t2 - t1);
    *c2 = temp; *c1 = 1 - temp;
    return 0;
}

void rcCoeffsSetup(double* h1dashfirstcoeff, double* h2firstcoeff,
                   double* h3dashfirstcoeff,
                   double* h1dashcoeffs, double* h2coeffs,
                   double* h3dashcoeffs,
                   int /*listsize*/, double cbyr, double rclsqr,
                   double curtime, const double* timelist,
                   int timeindex, double reltol) {
    int auxindex = timeindex;
    double delta1 = curtime - timelist[auxindex];
    double lolimit1 = 0.0;
    double hilimit1 = delta1;

    double h1lovalue1 = 0.0;
    double h1hivalue1 = std::sqrt(4 * cbyr * hilimit1 / M_PI);
    double h1dummy1 = h1hivalue1 / delta1;
    *h1dashfirstcoeff = h1dummy1;
    double h1relval = std::fabs(h1dummy1 * reltol);

    double temp = rclsqr / (4 * hilimit1);
    double temp2 = (temp >= 100.0 ? 0.0 : std::erfc(std::sqrt(temp)));
    double temp3 = std::exp(-temp);
    double temp4 = std::sqrt(rclsqr);
    double temp5 = std::sqrt(cbyr);

    double h2lovalue1 = 0.0;
    double h2hivalue1 = (hilimit1 != 0.0) ?
        (hilimit1 + rclsqr * 0.5) * temp2 - std::sqrt(hilimit1 * rclsqr / M_PI) * temp3 : 0.0;
    double h2dummy1 = h2hivalue1 / delta1;
    *h2firstcoeff = h2dummy1;
    double h2relval = std::fabs(h2dummy1 * reltol);

    double h3lovalue1 = 0.0;
    double h3hivalue1 = (hilimit1 != 0.0) ?
        temp5 * (2 * std::sqrt(hilimit1 / M_PI) * temp3 - temp4 * temp2) : 0.0;
    double h3dummy1 = h3hivalue1 / delta1;
    *h3dashfirstcoeff = h3dummy1;
    double h3relval = std::fabs(h3dummy1 * reltol);

    int doh1 = 1, doh2 = 1, doh3 = 1;

    for (int i = auxindex; i > 0; i--) {
        double delta2 = delta1;
        (void)delta2;
        delta1 = timelist[i] - timelist[i - 1];
        lolimit1 = hilimit1;
        hilimit1 = curtime - timelist[i - 1];

        if (doh1) {
            double h1hivalue2 = h1hivalue1;
            double h1dummy2 = h1dummy1;
            h1lovalue1 = h1hivalue2;
            h1hivalue1 = std::sqrt(4 * cbyr * hilimit1 / M_PI);
            h1dummy1 = (h1hivalue1 - h1lovalue1) / delta1;
            h1dashcoeffs[i] = h1dummy1 - h1dummy2;
            if (std::fabs(h1dashcoeffs[i]) < h1relval) doh1 = 0;
        } else {
            h1dashcoeffs[i] = 0.0;
        }

        if (doh2 || doh3) {
            temp = rclsqr / (4 * hilimit1);
            temp2 = (temp >= 100.0 ? 0.0 : std::erfc(std::sqrt(temp)));
            temp3 = std::exp(-temp);
        }

        if (doh2) {
            double h2hivalue2 = h2hivalue1;
            double h2dummy2 = h2dummy1;
            h2lovalue1 = h2hivalue2;
            h2hivalue1 = (hilimit1 != 0.0) ?
                (hilimit1 + rclsqr * 0.5) * temp2 - std::sqrt(hilimit1 * rclsqr / M_PI) * temp3 : 0.0;
            h2dummy1 = (h2hivalue1 - h2lovalue1) / delta1;
            h2coeffs[i] = h2dummy1 - h2dummy2;
            if (std::fabs(h2coeffs[i]) < h2relval) doh2 = 0;
        } else {
            h2coeffs[i] = 0.0;
        }

        if (doh3) {
            double h3hivalue2 = h3hivalue1;
            double h3dummy2 = h3dummy1;
            h3lovalue1 = h3hivalue2;
            h3hivalue1 = (hilimit1 != 0.0) ?
                temp5 * (2 * std::sqrt(hilimit1 / M_PI) * temp3 - temp4 * temp2) : 0.0;
            h3dummy1 = (h3hivalue1 - h3lovalue1) / delta1;
            h3dashcoeffs[i] = h3dummy1 - h3dummy2;
            if (std::fabs(h3dashcoeffs[i]) < h3relval) doh3 = 0;
        } else {
            h3dashcoeffs[i] = 0.0;
        }
    }
}

void rlcCoeffsSetup(double* h1dashfirstcoeff, double* h2firstcoeff,
                    double* h3dashfirstcoeff,
                    double* h1dashcoeffs, double* h2coeffs,
                    double* h3dashcoeffs,
                    int /*listsize*/, double T, double alpha, double beta,
                    double curtime, const double* timelist,
                    int timeindex, double reltol, int* auxindexptr) {
    int auxindex;

    if (T == 0.0) {
        auxindex = timeindex;
    } else {
        if (curtime - T <= 0.0) {
            auxindex = 0;
        } else {
            unsigned exact = 0;
            int i;
            for (i = timeindex; i >= 0; i--) {
                if (curtime - timelist[i] == T) { exact = 1; break; }
                if (curtime - timelist[i] > T) break;
            }
            auxindex = exact ? i - 1 : i;
        }
    }

    // h2 and h3dash first coefficients
    double besselarg = 0.0, exparg, expterm, bessi1overxterm, bessi0term;
    double alphasqTterm = 0.0, expbetaTterm = 0.0;
    double h2lovalue1 = 0.0, h2hivalue1 = 0.0, h2dummy1 = 0.0;
    double h3lovalue1 = 0.0, h3hivalue1 = 0.0, h3dummy1 = 0.0;
    double h2relval = 0.0, h3relval = 0.0;
    double lolimit1, hilimit1, delta1;

    if (auxindex != 0) {
        lolimit1 = T;
        hilimit1 = curtime - timelist[auxindex];
        delta1 = hilimit1 - lolimit1;

        h2lovalue1 = rlcH2Func(T, T, alpha, beta);
        besselarg = (hilimit1 > T) ? alpha * std::sqrt(hilimit1*hilimit1 - T*T) : 0.0;
        exparg = -beta * hilimit1;
        expterm = std::exp(exparg);
        bessi1overxterm = bessI1xOverX(besselarg);
        alphasqTterm = alpha * alpha * T;
        h2hivalue1 = ((alpha == 0.0) || (hilimit1 < T)) ? 0.0 :
            alphasqTterm * expterm * bessi1overxterm;
        h2dummy1 = twiceintlinfunc(lolimit1, hilimit1, lolimit1,
            h2lovalue1, h2hivalue1, lolimit1, hilimit1) / delta1;
        *h2firstcoeff = h2dummy1;
        h2relval = std::fabs(reltol * h2dummy1);

        h3lovalue1 = 0.0;
        bessi0term = bessI0(besselarg);
        expbetaTterm = std::exp(-beta * T);
        h3hivalue1 = ((hilimit1 <= T) || (beta == 0.0)) ? 0.0 :
            expterm * bessi0term - expbetaTterm;
        h3dummy1 = intlinfunc(lolimit1, hilimit1, h3lovalue1,
            h3hivalue1, lolimit1, hilimit1) / delta1;
        *h3dashfirstcoeff = h3dummy1;
        h3relval = std::fabs(h3dummy1 * reltol);
    } else {
        *h2firstcoeff = *h3dashfirstcoeff = 0.0;
    }

    // h1dash first coefficient
    lolimit1 = 0.0;
    hilimit1 = curtime - timelist[timeindex];
    delta1 = hilimit1 - lolimit1;
    exparg = -beta * hilimit1;
    expterm = std::exp(exparg);

    double h1lovalue1 = 0.0;
    double h1hivalue1 = (beta == 0.0) ? hilimit1 :
        ((hilimit1 == 0.0) ? 0.0 :
        (bessI1(-exparg) + bessI0(-exparg)) * hilimit1 * expterm - hilimit1);
    double h1dummy1 = h1hivalue1 / delta1;
    *h1dashfirstcoeff = h1dummy1;
    double h1relval = std::fabs(h1dummy1 * reltol);

    int doh1 = 1, doh2 = 1, doh3 = 1;
    double lolimit2, hilimit2, delta2;

    for (int i = timeindex; i > 0; i--) {
        if (doh1 || doh2 || doh3) {
            lolimit2 = lolimit1;
            hilimit2 = hilimit1;
            delta2 = delta1;
            (void)delta2;

            lolimit1 = hilimit2;
            hilimit1 = curtime - timelist[i - 1];
            delta1 = timelist[i] - timelist[i - 1];

            exparg = -beta * hilimit1;
            expterm = std::exp(exparg);
        }

        if (doh1) {
            double h1hivalue2 = h1hivalue1;
            double h1dummy2 = h1dummy1;
            h1lovalue1 = h1hivalue2;
            h1hivalue1 = (beta == 0.0) ? hilimit1 :
                ((hilimit1 == 0.0) ? 0.0 :
                (bessI1(-exparg) + bessI0(-exparg)) * hilimit1 * expterm - hilimit1);
            h1dummy1 = (h1hivalue1 - h1lovalue1) / delta1;
            h1dashcoeffs[i] = h1dummy1 - h1dummy2;
            if (std::fabs(h1dashcoeffs[i]) <= h1relval) doh1 = 0;
        } else {
            h1dashcoeffs[i] = 0.0;
        }

        if (i <= auxindex) {
            if (doh2 || doh3)
                besselarg = (hilimit1 > T) ? alpha * std::sqrt(hilimit1*hilimit1 - T*T) : 0.0;

            if (doh2) {
                double h2lovalue2 = h2lovalue1;  // previous lovalue1
                double h2hivalue2 = h2hivalue1;  // previous hivalue1
                double h2dummy2 = h2dummy1;
                h2lovalue1 = h2hivalue2;
                bessi1overxterm = bessI1xOverX(besselarg);
                h2hivalue1 = ((alpha == 0.0) || (hilimit1 < T)) ? 0.0 :
                    alphasqTterm * expterm * bessi1overxterm;
                h2dummy1 = twiceintlinfunc(lolimit1, hilimit1, lolimit1,
                    h2lovalue1, h2hivalue1, lolimit1, hilimit1) / delta1;
                h2coeffs[i] = h2dummy1 - h2dummy2 +
                    intlinfunc(lolimit2, hilimit2, h2lovalue2, h2hivalue2,
                               lolimit2, hilimit2);
                if (std::fabs(h2coeffs[i]) <= h2relval) doh2 = 0;
            } else {
                h2coeffs[i] = 0.0;
            }

            if (doh3) {
                double h3hivalue2 = h3hivalue1;
                double h3dummy2 = h3dummy1;
                h3lovalue1 = h3hivalue2;
                bessi0term = bessI0(besselarg);
                h3hivalue1 = ((hilimit1 <= T) || (beta == 0.0)) ? 0.0 :
                    expterm * bessi0term - expbetaTterm;
                h3dummy1 = intlinfunc(lolimit1, hilimit1, h3lovalue1,
                    h3hivalue1, lolimit1, hilimit1) / delta1;
                h3dashcoeffs[i] = h3dummy1 - h3dummy2;
                if (std::fabs(h3dashcoeffs[i]) <= h3relval) doh3 = 0;
            } else {
                h3dashcoeffs[i] = 0.0;
            }
        }
    }
    *auxindexptr = auxindex;
}

int straightLineCheck(double x1, double y1, double x2, double y2,
                      double x3, double y3, double reltol, double abstol) {
    double QUADarea1 = (std::fabs(y2) + std::fabs(y1)) * 0.5 * std::fabs(x2 - x1);
    double QUADarea2 = (std::fabs(y3) + std::fabs(y2)) * 0.5 * std::fabs(x3 - x2);
    double QUADarea3 = (std::fabs(y3) + std::fabs(y1)) * 0.5 * std::fabs(x3 - x1);
    double TRarea = std::fabs(QUADarea3 - QUADarea1 - QUADarea2);
    double area = QUADarea1 + QUADarea2;
    return (area * reltol + abstol > TRarea) ? 1 : 0;
}

// LTE calculation (from ltramisc.c LTRAlteCalculate)
// Returns sum of absolute values of local truncation error for both equations.
double lteCalculate(double curtime,
                    const LTRAModel& model,
                    const LossyTransmissionLine& inst,
                    const std::vector<double>& timePoints,
                    int timeIndex,
                    const std::vector<double>& /*rhsOld*/) {
    // Helper: second derivative estimate using divided differences.
    // idx is the index of the latest value (c).  a,b,c are values at
    // t_{idx-2}, t_{idx-1}, t_{idx}.  For idx == timeIndex+1, t_{idx} = curtime.
    auto secondDeriv = [&](int idx, double a, double b, double c) -> double {
        double t_i = (idx == timeIndex + 1) ? curtime : timePoints[idx];
        double t_im1 = timePoints[idx - 1];
        double t_im2 = timePoints[idx - 2];
        double denom = t_i - t_im2;
        if (std::fabs(denom) < 1e-30) return 0.0;
        double d_im1 = t_im1 - t_im2;
        double d_i   = t_i - t_im1;
        if (std::fabs(d_im1) < 1e-30 || std::fabs(d_i) < 1e-30) return 0.0;
        return ((c - b) / d_i - (b - a) / d_im1) / denom;
    };

    switch (model.specialCase) {
    case LTRA_CASE_LC:
    case LTRA_CASE_RG:
        return 0.0;

    case LTRA_CASE_RLC: {
        if (timeIndex < 2) return 0.0;

        const auto& v1 = inst.hist_v1();
        const auto& v2 = inst.hist_v2();
        const auto& i1 = inst.hist_i1();
        const auto& i2 = inst.hist_i2();

        double eq1LTE = 0.0, eq2LTE = 0.0;
        double dashdash;

        // Determine if delay has been exceeded
        bool tdover = (curtime > model.td);
        int auxindex = 0;

        if (tdover) {
            int exact = 0;
            int i;
            for (i = timeIndex; i >= 0; i--) {
                if (curtime - timePoints[i] == model.td) { exact = 1; break; }
                if (curtime - timePoints[i] > model.td) break;
            }
            auxindex = exact ? i - 1 : i;
            if (auxindex < 2) tdover = false;  // not enough points for 2nd deriv
        }

        // h1dash truncation coefficient
        double hilimit1 = curtime - timePoints[timeIndex];
        double lolimit1 = 0.0;
        double hivalue1 = rlcH1dashTwiceIntFunc(hilimit1, model.beta);
        double lovalue1 = 0.0;
        double f1i = hivalue1;
        double g1i = intlinfunc(lolimit1, hilimit1, lovalue1, hivalue1,
                                lolimit1, hilimit1);
        double h1dashTfirstCoeff = 0.5 * f1i * (curtime - timePoints[timeIndex]) - g1i;

        // h2 and h3dash truncation coefficients (only if tdover)
        double h2TfirstCoeff = 0.0, h3dashTfirstCoeff = 0.0;
        if (tdover) {
            double hi = curtime - timePoints[auxindex];
            double lo = std::max(model.td,
                                 timePoints[timeIndex] - timePoints[auxindex]);

            double hiv = rlcH2Func(hi, model.td, model.alpha, model.beta);
            double lov = rlcH2Func(lo, model.td, model.alpha, model.beta);
            f1i = twiceintlinfunc(lo, hi, lo, lov, hiv, lo, hi);
            g1i = thriceintlinfunc(lo, hi, lo, lo, lov, hiv, lo, hi);
            h2TfirstCoeff = 0.5 * f1i * (curtime - model.td - timePoints[auxindex]) - g1i;

            hiv = rlcH3dashIntFunc(hi, model.td, model.beta);
            lov = rlcH3dashIntFunc(lo, model.td, model.beta);
            f1i = intlinfunc(lo, hi, lov, hiv, lo, hi);
            g1i = twiceintlinfunc(lo, hi, lo, lov, hiv, lo, hi);
            h3dashTfirstCoeff = 0.5 * f1i * (curtime - model.td - timePoints[auxindex]) - g1i;
        }

        // LTE for convolution with v1 (2nd derivative estimate)
        // Use current v1 value from history (latest accepted + current)
        double v1_cur = (timeIndex < (int)v1.size()) ? v1[timeIndex] : 0.0;
        if (timeIndex >= 2) {
            dashdash = secondDeriv(timeIndex, v1[timeIndex - 2], v1[timeIndex - 1], v1_cur);
            eq1LTE += model.Y0 * std::fabs(dashdash * h1dashTfirstCoeff);
        }

        if (tdover && auxindex >= 2 && auxindex + 1 < (int)v1.size()) {
            dashdash = secondDeriv(auxindex + 1, v1[auxindex - 1], v1[auxindex], v1[auxindex + 1]);
            eq2LTE += model.Y0 * std::fabs(dashdash * h3dashTfirstCoeff);
        }

        // LTE for convolution with v2
        double v2_cur = (timeIndex < (int)v2.size()) ? v2[timeIndex] : 0.0;
        if (timeIndex >= 2) {
            dashdash = secondDeriv(timeIndex, v2[timeIndex - 2], v2[timeIndex - 1], v2_cur);
            eq2LTE += model.Y0 * std::fabs(dashdash * h1dashTfirstCoeff);
        }

        if (tdover && auxindex >= 2 && auxindex + 1 < (int)v2.size()) {
            dashdash = secondDeriv(auxindex + 1, v2[auxindex - 1], v2[auxindex], v2[auxindex + 1]);
            eq1LTE += model.Y0 * std::fabs(dashdash * h3dashTfirstCoeff);
        }

        // LTE for convolution with i1
        if (tdover && auxindex >= 2 && auxindex + 1 < (int)i1.size()) {
            dashdash = secondDeriv(auxindex + 1, i1[auxindex - 1], i1[auxindex], i1[auxindex + 1]);
            eq2LTE += std::fabs(dashdash * h2TfirstCoeff);
        }

        // LTE for convolution with i2
        if (tdover && auxindex >= 2 && auxindex + 1 < (int)i2.size()) {
            dashdash = secondDeriv(auxindex + 1, i2[auxindex - 1], i2[auxindex], i2[auxindex + 1]);
            eq1LTE += std::fabs(dashdash * h2TfirstCoeff);
        }

        return eq1LTE + eq2LTE;
    }

    case LTRA_CASE_RC: {
        // RC case: LTE based on h1dash, h2, h3dash truncation coefficients
        if (timeIndex < 2) return 0.0;

        const auto& v1 = inst.hist_v1();
        const auto& v2 = inst.hist_v2();
        const auto& i1 = inst.hist_i1();
        const auto& i2 = inst.hist_i2();

        double eq1LTE = 0.0, eq2LTE = 0.0;
        double dashdash;

        double hilimit1 = curtime - timePoints[timeIndex];
        double lolimit1 = 0.0;

        // h1dash coefficient
        double hivalue1 = rcH1dashTwiceIntFunc(hilimit1, model.cByR);
        double lovalue1 = 0.0;
        double f1i = hivalue1;
        double g1i = intlinfunc(lolimit1, hilimit1, lovalue1, hivalue1,
                                lolimit1, hilimit1);
        double h1dashTfirstCoeff = 0.5 * f1i * (curtime - timePoints[timeIndex]) - g1i;

        // h2 coefficient
        hivalue1 = rcH2TwiceIntFunc(hilimit1, model.rclsqr);
        lovalue1 = 0.0;
        f1i = hivalue1;
        g1i = intlinfunc(lolimit1, hilimit1, lovalue1, hivalue1,
                         lolimit1, hilimit1);
        double h2TfirstCoeff = 0.5 * f1i * (curtime - timePoints[timeIndex]) - g1i;

        // h3dash coefficient
        hivalue1 = rcH3dashTwiceIntFunc(hilimit1, model.cByR, model.rclsqr);
        lovalue1 = 0.0;
        f1i = hivalue1;
        g1i = intlinfunc(lolimit1, hilimit1, lovalue1, hivalue1,
                         lolimit1, hilimit1);
        double h3dashTfirstCoeff = 0.5 * f1i * (curtime - timePoints[timeIndex]) - g1i;

        // LTE from v1 second derivative
        double v1_cur = (timeIndex < (int)v1.size()) ? v1[timeIndex] : 0.0;
        if (timeIndex >= 2) {
            dashdash = secondDeriv(timeIndex, v1[timeIndex - 2], v1[timeIndex - 1], v1_cur);
            eq1LTE += std::fabs(dashdash * h1dashTfirstCoeff);
            eq2LTE += std::fabs(dashdash * h3dashTfirstCoeff);
        }

        // LTE from v2 second derivative
        double v2_cur = (timeIndex < (int)v2.size()) ? v2[timeIndex] : 0.0;
        if (timeIndex >= 2) {
            dashdash = secondDeriv(timeIndex, v2[timeIndex - 2], v2[timeIndex - 1], v2_cur);
            eq2LTE += std::fabs(dashdash * h1dashTfirstCoeff);
            eq1LTE += std::fabs(dashdash * h3dashTfirstCoeff);
        }

        // LTE from i1 second derivative
        double i1_cur = (timeIndex < (int)i1.size()) ? i1[timeIndex] : 0.0;
        if (timeIndex >= 2) {
            dashdash = secondDeriv(timeIndex, i1[timeIndex - 2], i1[timeIndex - 1], i1_cur);
            eq2LTE += std::fabs(dashdash * h2TfirstCoeff);
        }

        // LTE from i2 second derivative
        double i2_cur = (timeIndex < (int)i2.size()) ? i2[timeIndex] : 0.0;
        if (timeIndex >= 2) {
            dashdash = secondDeriv(timeIndex, i2[timeIndex - 2], i2[timeIndex - 1], i2_cur);
            eq1LTE += std::fabs(dashdash * h2TfirstCoeff);
        }

        return eq1LTE + eq2LTE;
    }

    default:
        return 0.0;
    }
}

} // namespace ltra

// ========================================================================
// LTRAModel::setup()
// ========================================================================

bool LTRAModel::setup(double ckt_reltol, double ckt_abstol, bool try_to_compact) {
    if (stLineReltol == 0.0) stLineReltol = ckt_reltol;
    if (stLineAbstol == 0.0) stLineAbstol = ckt_abstol;

    if (!len_given) return false; // length required

    // Classify line type
    bool hasR = (R != 0.0);
    bool hasG = (G != 0.0);
    bool hasL = (L != 0.0);
    bool hasC = (C != 0.0);

    int paramCount = (hasR?1:0) + (hasG?1:0) + (hasL?1:0) + (hasC?1:0);
    if (paramCount <= 1) return false; // need at least 2 params

    if (!hasR && !hasG && hasC && hasL) {
        specialCase = LTRA_CASE_LC;
    } else if (hasR && !hasG && hasC && hasL) {
        specialCase = LTRA_CASE_RLC;
    } else if (hasR && !hasG && hasC && !hasL) {
        specialCase = LTRA_CASE_RC;
    } else if (hasR && !hasG && !hasC && hasL) {
        return false; // RL not supported
    } else if (hasR && hasG && !hasC && !hasL) {
        specialCase = LTRA_CASE_RG;
    } else if (hasG && (hasC || hasL)) {
        return false; // nonzero G (except RG) not supported
    } else {
        return false;
    }

    // Set interpolation defaults (ltraset.c)
    if (howToInterp != LTRA_INTERP_LIN &&
        howToInterp != LTRA_INTERP_QUAD &&
        howToInterp != LTRA_INTERP_MIXED) {
        if (try_to_compact) {
            howToInterp = LTRA_INTERP_LIN;
            std::fprintf(stderr, "Warning: using linear interpolation because "
                                 "trytocompact option specified\n");
        } else {
            howToInterp = LTRA_INTERP_QUAD;
        }
    }

    // Compute derived parameters
    switch (specialCase) {
    case LTRA_CASE_LC:
        Z0 = std::sqrt(L / C);
        Y0 = 1.0 / Z0;
        td = std::sqrt(L * C) * len;
        attenuation = 1.0;
        break;

    case LTRA_CASE_RLC:
        Z0 = std::sqrt(L / C);
        Y0 = 1.0 / Z0;
        td = std::sqrt(L * C) * len;
        alpha = 0.5 * (R / L);
        beta = alpha;
        attenuation = std::exp(-beta * td);
        if (alpha > 0.0) {
            intH1dash = -1.0;
            intH2 = 1.0 - attenuation;
            intH3dash = -attenuation;
        } else {
            intH1dash = intH2 = intH3dash = 0.0;
        }

        if (!truncDontCut) {
            // Find maximum safe step for impulse response accuracy
            double xbig = td + 9 * td;  // td + large margin
            double xsmall = td;
            double xmid = 0.5 * (xbig + xsmall);
            int maxiter = 50, iters = 0;
            for (;;) {
                iters++;
                double y1big = ltra::rlcH2Func(xbig, td, alpha, beta);
                double y1mid = ltra::rlcH2Func(xmid, td, alpha, beta);
                double y1small = ltra::rlcH2Func(xsmall, td, alpha, beta);
                // ltratemp.c:113-118 evaluates the h2 check twice; its h3dash
                // samples (y2) are computed but never tested.
                int done = ltra::straightLineCheck(xbig, y1big, xmid, y1mid, xsmall,
                    y1small, stLineReltol, stLineAbstol) +
                    ltra::straightLineCheck(xbig, y1big, xmid, y1mid, xsmall,
                    y1small, stLineReltol, stLineAbstol);
                if (done == 2 || iters > maxiter) break;
                xbig = xmid;
                xmid = 0.5 * (xbig + xsmall);
            }
            maxSafeStep = xbig - td;
        }
        break;

    case LTRA_CASE_RC:
        cByR = C / R;
        rclsqr = R * C * len * len;
        intH1dash = 0.0;
        intH2 = 1.0;
        intH3dash = 0.0;
        break;

    case LTRA_CASE_RG:
        // DC parameters computed in load
        break;

    default:
        return false;
    }

    return true;
}

// ========================================================================
// LossyTransmissionLine implementation
// ========================================================================

LossyTransmissionLine::LossyTransmissionLine(
    std::string name,
    int32_t p1_pos, int32_t p1_neg,
    int32_t p2_pos, int32_t p2_neg,
    std::shared_ptr<LTRAModel> model)
    : Device(std::move(name)),
      p1p_(p1_pos), p1n_(p1_neg),
      p2p_(p2_pos), p2n_(p2_neg),
      model_(std::move(model))
{
}

void LossyTransmissionLine::declare_internal_nodes(Circuit& /*ckt*/) {
    // Branch equations are handled via extra_vars() + assign_branch_index()
}

void LossyTransmissionLine::assign_branch_index(int32_t& next) {
    br1_ = next++;
    br2_ = next++;
}

std::vector<std::string> LossyTransmissionLine::output_currents() const {
    return { name() + "#i1", name() + "#i2" };
}

void LossyTransmissionLine::stamp_pattern(SparsityBuilder& builder) const {
    // Stamp all 20 matrix entries for the 6-variable MNA formulation
    // ibr1 row: pos1, neg1, pos2, neg2, ibr1, ibr2
    stamp_if_not_ground(builder, br1_, p1p_);
    stamp_if_not_ground(builder, br1_, p1n_);
    stamp_if_not_ground(builder, br1_, p2p_);
    stamp_if_not_ground(builder, br1_, p2n_);
    builder.add(br1_, br1_);
    builder.add(br1_, br2_);

    // ibr2 row: pos1, neg1, pos2, neg2, ibr1, ibr2
    stamp_if_not_ground(builder, br2_, p1p_);
    stamp_if_not_ground(builder, br2_, p1n_);
    stamp_if_not_ground(builder, br2_, p2p_);
    stamp_if_not_ground(builder, br2_, p2n_);
    builder.add(br2_, br1_);
    builder.add(br2_, br2_);

    // pos1 row: ibr1
    stamp_if_not_ground(builder, p1p_, br1_);
    // neg1 row: ibr1
    stamp_if_not_ground(builder, p1n_, br1_);
    // pos2 row: ibr2
    stamp_if_not_ground(builder, p2p_, br2_);
    // neg2 row: ibr2
    stamp_if_not_ground(builder, p2n_, br2_);

    // Diagonal entries for pos1, neg1, pos2, neg2 (for preordering)
    stamp_if_not_ground(builder, p1p_, p1p_);
    stamp_if_not_ground(builder, p1n_, p1n_);
    stamp_if_not_ground(builder, p2p_, p2p_);
    stamp_if_not_ground(builder, p2n_, p2n_);
}

void LossyTransmissionLine::assign_offsets(const SparsityPattern& pattern) {
    off_ibr1_pos1_ = offset_if_not_ground(pattern, br1_, p1p_);
    off_ibr1_neg1_ = offset_if_not_ground(pattern, br1_, p1n_);
    off_ibr1_pos2_ = offset_if_not_ground(pattern, br1_, p2p_);
    off_ibr1_neg2_ = offset_if_not_ground(pattern, br1_, p2n_);
    off_ibr1_ibr1_ = pattern.offset(br1_, br1_);
    off_ibr1_ibr2_ = pattern.offset(br1_, br2_);

    off_ibr2_pos1_ = offset_if_not_ground(pattern, br2_, p1p_);
    off_ibr2_neg1_ = offset_if_not_ground(pattern, br2_, p1n_);
    off_ibr2_pos2_ = offset_if_not_ground(pattern, br2_, p2p_);
    off_ibr2_neg2_ = offset_if_not_ground(pattern, br2_, p2n_);
    off_ibr2_ibr1_ = pattern.offset(br2_, br1_);
    off_ibr2_ibr2_ = pattern.offset(br2_, br2_);

    off_pos1_ibr1_ = offset_if_not_ground(pattern, p1p_, br1_);
    off_neg1_ibr1_ = offset_if_not_ground(pattern, p1n_, br1_);
    off_pos2_ibr2_ = offset_if_not_ground(pattern, p2p_, br2_);
    off_neg2_ibr2_ = offset_if_not_ground(pattern, p2n_, br2_);

    off_pos1_pos1_ = offset_if_not_ground(pattern, p1p_, p1p_);
    off_neg1_neg1_ = offset_if_not_ground(pattern, p1n_, p1n_);
    off_pos2_pos2_ = offset_if_not_ground(pattern, p2p_, p2p_);
    off_neg2_neg2_ = offset_if_not_ground(pattern, p2n_, p2n_);
}

// ---------------------------------------------------------------------------
// evaluate — the main load function
// ---------------------------------------------------------------------------
void LossyTransmissionLine::evaluate(
    const std::vector<double>& voltages,
    NumericMatrix& mat, std::span<double> rhs)
{
    auto& m = *model_;  // non-const: coefficients are updated each step
    if (tls_integrator_ctx && tls_integrator_ctx->options)
        gmin_ = tls_integrator_ctx->options->gmin;

    bool is_dc = !transient_;
    bool is_tran = transient_ && tls_integrator_ctx != nullptr;

    if (is_dc || m.specialCase == LTRA_CASE_RG) {
        // --- DC stamping ---
        switch (m.specialCase) {
        case LTRA_CASE_RG: {
            // Compute DC parameters for RG case
            double dummy1_val = m.len * std::sqrt(m.R * m.G);
            double dummy2_val = std::exp(-dummy1_val);
            dummy1_val = std::exp(dummy1_val);
            double coshlrootGR = 0.5 * (dummy1_val + dummy2_val);
            double rRsLrGRorG = (m.G <= 1.0e-10) ? m.len * m.R :
                0.5 * (dummy1_val - dummy2_val) * std::sqrt(m.R / m.G);
            double rGsLrGRorR = (m.R <= 1.0e-10) ? m.len * m.G :
                0.5 * (dummy1_val - dummy2_val) * std::sqrt(m.G / m.R);

            const double gmin = gmin_;

            add_if_valid(mat, off_ibr1_pos1_,  1.0);
            add_if_valid(mat, off_ibr1_neg1_, -1.0);
            add_if_valid(mat, off_ibr1_pos2_, -coshlrootGR);
            add_if_valid(mat, off_ibr1_neg2_,  coshlrootGR);
            add_if_valid(mat, off_ibr1_ibr2_,  (1.0 + gmin) * rRsLrGRorG);

            add_if_valid(mat, off_ibr2_ibr2_,  coshlrootGR);
            add_if_valid(mat, off_ibr2_pos2_, -(1.0 + gmin) * rGsLrGRorR);
            add_if_valid(mat, off_ibr2_neg2_,  (1.0 + gmin) * rGsLrGRorR);
            add_if_valid(mat, off_ibr2_ibr1_,  1.0);

            add_if_valid(mat, off_pos1_ibr1_,  1.0);
            add_if_valid(mat, off_neg1_ibr1_, -1.0);
            add_if_valid(mat, off_pos2_ibr2_,  1.0);
            add_if_valid(mat, off_neg2_ibr2_, -1.0);

            input1_ = input2_ = 0.0;
            break;
        }

        case LTRA_CASE_LC:
        case LTRA_CASE_RLC:
        case LTRA_CASE_RC: {
            // Simple resistive model for DC
            add_if_valid(mat, off_pos1_ibr1_,  1.0);
            add_if_valid(mat, off_neg1_ibr1_, -1.0);
            add_if_valid(mat, off_pos2_ibr2_,  1.0);
            add_if_valid(mat, off_neg2_ibr2_, -1.0);

            add_if_valid(mat, off_ibr1_ibr1_,  1.0);
            add_if_valid(mat, off_ibr1_ibr2_,  1.0);
            add_if_valid(mat, off_ibr2_pos1_,  1.0);
            add_if_valid(mat, off_ibr2_pos2_, -1.0);
            add_if_valid(mat, off_ibr2_ibr1_, -m.R * m.len);

            input1_ = input2_ = 0.0;
            break;
        }

        default:
            break;
        }
        return;
    }

    // --- Transient stamping ---
    if (!is_tran) return;

    const auto& ctx = *tls_integrator_ctx;
    double currentTime = ctx.current_time;

    // timeIndex refers to the last accepted time step (stored in history)
    int timeIndex = static_cast<int>(v1_.size()) - 1;
    if (timeIndex < 0) timeIndex = 0;

    bool initTran = (ctx.mode & 0x1000) != 0;  // MODEINITTRAN
    bool initPred = (ctx.mode & 0x2000) != 0;  // MODEINITPRED

    // Save initial conditions at start of transient
    if (initTran) {
        // ltraload.c: without UIC the initial values always come from
        // CKTrhsOld; the instance IC values are used only under UIC.
        if (!(ctx.mode & 0x10000)) { // !MODEUIC — use DC OP values
            double vp1p = (p1p_ >= 0) ? voltages[p1p_] : 0.0;
            double vp1n = (p1n_ >= 0) ? voltages[p1n_] : 0.0;
            initVolt1_ = vp1p - vp1n;
            double vp2p = (p2p_ >= 0) ? voltages[p2p_] : 0.0;
            double vp2n = (p2n_ >= 0) ? voltages[p2n_] : 0.0;
            initVolt2_ = vp2p - vp2n;
            initCur1_ = (br1_ >= 0 && br1_ < (int32_t)voltages.size()) ? voltages[br1_] : 0.0;
            initCur2_ = (br2_ >= 0 && br2_ < (int32_t)voltages.size()) ? voltages[br2_] : 0.0;
        }
    }

    // -----------------------------------------------------------
    // Coefficient setup (called on first NR iteration of each step)
    // Must be done BEFORE matrix and RHS loading.
    // Preserve chopReltol == 0: ngspice ltraset.c defaults it to zero,
    // retaining convolution history unless the model requests truncation.
    // -----------------------------------------------------------
    if ((initPred || initTran) && timeIndex >= 0 && !times_.empty()) {
        switch (m.specialCase) {
        case LTRA_CASE_RLC:
            ltra::rlcCoeffsSetup(
                &m.h1dashFirstCoeff, &m.h2FirstCoeff, &m.h3dashFirstCoeff,
                m.h1dashCoeffs.data(), m.h2Coeffs.data(), m.h3dashCoeffs.data(),
                static_cast<int>(m.h1dashCoeffs.size()),
                m.td, m.alpha, m.beta,
                currentTime, times_.data(), timeIndex,
                m.chopReltol, &m.auxIndex);
            break;

        case LTRA_CASE_RC:
            ltra::rcCoeffsSetup(
                &m.h1dashFirstCoeff, &m.h2FirstCoeff, &m.h3dashFirstCoeff,
                m.h1dashCoeffs.data(), m.h2Coeffs.data(), m.h3dashCoeffs.data(),
                static_cast<int>(m.h1dashCoeffs.size()),
                m.cByR, m.rclsqr,
                currentTime, times_.data(), timeIndex,
                m.chopReltol);
            break;

        default:
            break;
        }
    }

    // -----------------------------------------------------------
    // Delayed-value interpolation for LC/RLC cases
    // -----------------------------------------------------------
    bool tdover = false;
    double v1d = 0.0, v2d = 0.0, i1d = 0.0, i2d = 0.0;
    int isaved = -1;
    double qf1 = 0.0, qf2 = 0.0, qf3 = 0.0;
    double lf2 = 0.0, lf3 = 0.0;

    if ((m.specialCase == LTRA_CASE_LC || m.specialCase == LTRA_CASE_RLC)
        && (initPred || initTran)) {
        if (currentTime > m.td) {
            tdover = true;
        }

        if (tdover && !times_.empty()) {
            // Search backwards through time points for bracket containing
            // (currentTime - td)
            double delayed_t = currentTime - m.td;
            int i;
            for (i = timeIndex; i >= 0; i--) {
                if (times_[i] < delayed_t) break;
            }
            // Clamp: if timestep > delay, i might equal timeIndex
            if (i == timeIndex) i--;
            if (i < 0) {
                // ltraload.c: "cannot find delayed timepoint" returns
                // E_INTERN, which ends NIiter; dctran cuts the timestep.
                tls_device_load_error = true;
                return;
            } else {
                isaved = i;
                double t2 = times_[i];
                double t3 = times_[i + 1];

                // Quadratic interpolation with 3 points (if available)
                if (i != 0 && (m.howToInterp == LTRA_INTERP_QUAD ||
                               m.howToInterp == LTRA_INTERP_MIXED)) {
                    double t1 = times_[i - 1];
                    ltra::quadInterp(delayed_t, t1, t2, t3, &qf1, &qf2, &qf3);
                }
                // Linear interpolation (used if i==0, or LININTERP, or MIXED fallback)
                if (i == 0 || m.howToInterp == LTRA_INTERP_MIXED ||
                    m.howToInterp == LTRA_INTERP_LIN) {
                    ltra::linInterp(delayed_t, t2, t3, &lf2, &lf3);
                }
            }
        }
    }

    // Matrix stamps (depend on model type)
    switch (m.specialCase) {
    case LTRA_CASE_RLC: {
        // Convolution terms first coefficients
        double d1 = m.Y0 * m.h1dashFirstCoeff;
        add_if_valid(mat, off_ibr1_pos1_,  d1);
        add_if_valid(mat, off_ibr1_neg1_, -d1);
        add_if_valid(mat, off_ibr2_pos2_,  d1);
        add_if_valid(mat, off_ibr2_neg2_, -d1);
    }
    // Fall through to LC (lossless-like parts)
    [[fallthrough]];
    case LTRA_CASE_LC:
        add_if_valid(mat, off_ibr1_pos1_,  m.Y0);
        add_if_valid(mat, off_ibr1_neg1_, -m.Y0);
        add_if_valid(mat, off_ibr1_ibr1_, -1.0);
        add_if_valid(mat, off_pos1_ibr1_,  1.0);
        add_if_valid(mat, off_neg1_ibr1_, -1.0);

        add_if_valid(mat, off_ibr2_pos2_,  m.Y0);
        add_if_valid(mat, off_ibr2_neg2_, -m.Y0);
        add_if_valid(mat, off_ibr2_ibr2_, -1.0);
        add_if_valid(mat, off_pos2_ibr2_,  1.0);
        add_if_valid(mat, off_neg2_ibr2_, -1.0);
        break;

    case LTRA_CASE_RC: {
        // Non-convolution parts
        add_if_valid(mat, off_ibr1_ibr1_, -1.0);
        add_if_valid(mat, off_pos1_ibr1_,  1.0);
        add_if_valid(mat, off_neg1_ibr1_, -1.0);

        add_if_valid(mat, off_ibr2_ibr2_, -1.0);
        add_if_valid(mat, off_pos2_ibr2_,  1.0);
        add_if_valid(mat, off_neg2_ibr2_, -1.0);

        // Convolution first terms
        double d1 = m.h1dashFirstCoeff;
        add_if_valid(mat, off_ibr1_pos1_,  d1);
        add_if_valid(mat, off_ibr1_neg1_, -d1);
        add_if_valid(mat, off_ibr2_pos2_,  d1);
        add_if_valid(mat, off_ibr2_neg2_, -d1);

        d1 = m.h2FirstCoeff;
        add_if_valid(mat, off_ibr1_ibr2_, -d1);
        add_if_valid(mat, off_ibr2_ibr1_, -d1);

        d1 = m.h3dashFirstCoeff;
        add_if_valid(mat, off_ibr1_pos2_, -d1);
        add_if_valid(mat, off_ibr1_neg2_,  d1);
        add_if_valid(mat, off_ibr2_pos1_, -d1);
        add_if_valid(mat, off_ibr2_neg1_,  d1);
        break;
    }
    default:
        break;
    }

    // RHS loading (only on INITPRED or INITRAN, i.e., first NR iteration)
    if (initPred || initTran) {
        input1_ = input2_ = 0.0;

        // -----------------------------------------------------------
        // Perform delayed-value interpolation for LC/RLC
        // -----------------------------------------------------------
        if ((m.specialCase == LTRA_CASE_LC || m.specialCase == LTRA_CASE_RLC) && tdover && isaved >= 0) {
            // Helper lambda: interpolate a history vector at the delayed time.
            // Uses quadratic first, falls back to linear if out of range or LININTERP.
            auto interp_value = [&](const std::vector<double>& hist) -> double {
                double val = 0.0;
                double max_v, min_v;
                bool use_quad = (isaved != 0) &&
                    (m.howToInterp == LTRA_INTERP_QUAD || m.howToInterp == LTRA_INTERP_MIXED);
                bool use_linear = false;

                if (use_quad) {
                    val = hist[isaved - 1] * qf1 + hist[isaved] * qf2 + hist[isaved + 1] * qf3;
                    max_v = std::max({hist[isaved - 1], hist[isaved], hist[isaved + 1]});
                    min_v = std::min({hist[isaved - 1], hist[isaved], hist[isaved + 1]});
                    // Fall back to linear if interpolated value is out of range
                    if (val > max_v || val < min_v) {
                        if (m.howToInterp == LTRA_INTERP_QUAD) {
                            // Pure quad mode: keep out-of-range value (ngspice behavior)
                        } else {
                            use_linear = true;
                        }
                    }
                }

                if (!use_quad || use_linear ||
                    m.howToInterp == LTRA_INTERP_LIN || isaved == 0) {
                    val = hist[isaved] * lf2 + hist[isaved + 1] * lf3;
                }
                return val;
            };

            v1d = interp_value(v1_);
            i1d = interp_value(i1_);
            v2d = interp_value(v2_);
            i2d = interp_value(i2_);
        }

        // -----------------------------------------------------------
        // RLC convolution
        // -----------------------------------------------------------
        if (m.specialCase == LTRA_CASE_RLC) {
            // Convolution of h1dash with v1 and v2
            double d1 = 0.0, d2 = 0.0;
            for (int i = timeIndex; i > 0; i--) {
                if (i < (int)m.h1dashCoeffs.size() && m.h1dashCoeffs[i] != 0.0) {
                    d1 += m.h1dashCoeffs[i] * (v1_[i] - initVolt1_);
                    d2 += m.h1dashCoeffs[i] * (v2_[i] - initVolt2_);
                }
            }
            d1 += initVolt1_ * m.intH1dash;
            d2 += initVolt2_ * m.intH1dash;
            d1 -= initVolt1_ * m.h1dashFirstCoeff;
            d2 -= initVolt2_ * m.h1dashFirstCoeff;
            input1_ -= d1 * m.Y0;
            input2_ -= d2 * m.Y0;

            // Convolution of h2 with i2 and i1
            d1 = d2 = 0.0;
            if (tdover) {
                d1 = (i2d - initCur2_) * m.h2FirstCoeff;
                d2 = (i1d - initCur1_) * m.h2FirstCoeff;
                for (int i = m.auxIndex; i > 0; i--) {
                    if (i < (int)m.h2Coeffs.size() && m.h2Coeffs[i] != 0.0) {
                        d1 += m.h2Coeffs[i] * (i2_[i] - initCur2_);
                        d2 += m.h2Coeffs[i] * (i1_[i] - initCur1_);
                    }
                }
            }
            d1 += initCur2_ * m.intH2;
            d2 += initCur1_ * m.intH2;
            input1_ += d1;
            input2_ += d2;

            // Convolution of h3dash with v2 and v1
            d1 = d2 = 0.0;
            if (tdover) {
                d1 = (v2d - initVolt2_) * m.h3dashFirstCoeff;
                d2 = (v1d - initVolt1_) * m.h3dashFirstCoeff;
                for (int i = m.auxIndex; i > 0; i--) {
                    if (i < (int)m.h3dashCoeffs.size() && m.h3dashCoeffs[i] != 0.0) {
                        d1 += m.h3dashCoeffs[i] * (v2_[i] - initVolt2_);
                        d2 += m.h3dashCoeffs[i] * (v1_[i] - initVolt1_);
                    }
                }
            }
            d1 += initVolt2_ * m.intH3dash;
            d2 += initVolt1_ * m.intH3dash;
            input1_ += m.Y0 * d1;
            input2_ += m.Y0 * d2;
        }

        // Lossless-like parts for LC and RLC
        if (m.specialCase == LTRA_CASE_LC || m.specialCase == LTRA_CASE_RLC) {
            if (!tdover) {
                input1_ += m.attenuation * (initVolt2_ * m.Y0 + initCur2_);
                input2_ += m.attenuation * (initVolt1_ * m.Y0 + initCur1_);
            } else {
                input1_ += m.attenuation * (v2d * m.Y0 + i2d);
                input2_ += m.attenuation * (v1d * m.Y0 + i1d);
            }
        }

        // -----------------------------------------------------------
        // RC convolution
        // -----------------------------------------------------------
        if (m.specialCase == LTRA_CASE_RC) {
            // h1dash convolution with v1 and v2
            double d1 = 0.0, d2 = 0.0;
            for (int i = timeIndex; i > 0; i--) {
                if (i < (int)m.h1dashCoeffs.size() && m.h1dashCoeffs[i] != 0.0) {
                    d1 += m.h1dashCoeffs[i] * (v1_[i] - initVolt1_);
                    d2 += m.h1dashCoeffs[i] * (v2_[i] - initVolt2_);
                }
            }
            d1 += initVolt1_ * m.intH1dash;
            d2 += initVolt2_ * m.intH1dash;
            d1 -= initVolt1_ * m.h1dashFirstCoeff;
            d2 -= initVolt2_ * m.h1dashFirstCoeff;
            input1_ -= d1;
            input2_ -= d2;

            // h2 convolution with i2 and i1
            d1 = d2 = 0.0;
            for (int i = timeIndex; i > 0; i--) {
                if (i < (int)m.h2Coeffs.size() && m.h2Coeffs[i] != 0.0) {
                    d1 += m.h2Coeffs[i] * (i2_[i] - initCur2_);
                    d2 += m.h2Coeffs[i] * (i1_[i] - initCur1_);
                }
            }
            d1 += initCur2_ * m.intH2;
            d2 += initCur1_ * m.intH2;
            d1 -= initCur2_ * m.h2FirstCoeff;
            d2 -= initCur1_ * m.h2FirstCoeff;
            input1_ += d1;
            input2_ += d2;

            // h3dash convolution with v2 and v1
            d1 = d2 = 0.0;
            for (int i = timeIndex; i > 0; i--) {
                if (i < (int)m.h3dashCoeffs.size() && m.h3dashCoeffs[i] != 0.0) {
                    d1 += m.h3dashCoeffs[i] * (v2_[i] - initVolt2_);
                    d2 += m.h3dashCoeffs[i] * (v1_[i] - initVolt1_);
                }
            }
            d1 += initVolt2_ * m.intH3dash;
            d2 += initVolt1_ * m.intH3dash;
            d1 -= initVolt2_ * m.h3dashFirstCoeff;
            d2 -= initVolt1_ * m.h3dashFirstCoeff;
            input1_ += d1;
            input2_ += d2;
        }
    }

    // Load RHS
    if (br1_ >= 0) rhs[br1_] += input1_;
    if (br2_ >= 0) rhs[br2_] += input2_;
}

// ---------------------------------------------------------------------------
// ac_stamp — frequency-domain analysis using exact propagation function
// ---------------------------------------------------------------------------
void LossyTransmissionLine::ac_stamp(
    const std::vector<double>& /*voltages*/,
    NumericMatrix& G, NumericMatrix& C)
{
    const auto& m = *model_;

    // RG is frequency independent. The other supported types require the
    // complex propagation equations from ngspice ltraacld.c, supplied below.
    switch (m.specialCase) {
    case LTRA_CASE_RG: {
        // DC model is exact - stamp the same as DC
        double dummy1 = m.len * std::sqrt(m.R * m.G);
        double dummy2 = std::exp(-dummy1);
        dummy1 = std::exp(dummy1);
        double coshlrootGR = 0.5 * (dummy1 + dummy2);
        const double gmin = gmin_;
        double rRsLrGRorG = (m.G <= 1e-10) ? m.len * m.R :
            0.5 * (dummy1 - dummy2) * std::sqrt(m.R / m.G);
        double rGsLrGRorR = (m.R <= 1e-10) ? m.len * m.G :
            0.5 * (dummy1 - dummy2) * std::sqrt(m.G / m.R);

        add_if_valid(G, off_ibr1_pos1_,  1.0);
        add_if_valid(G, off_ibr1_neg1_, -1.0);
        add_if_valid(G, off_ibr1_pos2_, -coshlrootGR);
        add_if_valid(G, off_ibr1_neg2_,  coshlrootGR);
        add_if_valid(G, off_ibr1_ibr2_,  (1.0 + gmin) * rRsLrGRorG);

        add_if_valid(G, off_ibr2_ibr2_,  coshlrootGR);
        add_if_valid(G, off_ibr2_pos2_, -(1.0 + gmin) * rGsLrGRorR);
        add_if_valid(G, off_ibr2_neg2_,  (1.0 + gmin) * rGsLrGRorR);
        add_if_valid(G, off_ibr2_ibr1_,  1.0);

        add_if_valid(G, off_pos1_ibr1_,  1.0);
        add_if_valid(G, off_neg1_ibr1_, -1.0);
        add_if_valid(G, off_pos2_ibr2_,  1.0);
        add_if_valid(G, off_neg2_ibr2_, -1.0);
        break;
    }

    case LTRA_CASE_LC:
    case LTRA_CASE_RC:
    case LTRA_CASE_RLC:
        add_if_valid(G, off_pos1_ibr1_,  1.0);
        add_if_valid(G, off_neg1_ibr1_, -1.0);
        add_if_valid(G, off_pos2_ibr2_,  1.0);
        add_if_valid(G, off_neg2_ibr2_, -1.0);
        break;
    default:
        throw SimulationError("LTRA '" + name() + "': unsupported AC line type",
                              SimStatus{.converged = false});
    }
}

bool LossyTransmissionLine::ac_stamp_freq(double omega, std::vector<double>& ax,
        int32_t /*nnz*/, std::vector<std::complex<double>>& /*ac_rhs*/) {
    const auto& m = *model_;
    if (m.specialCase == LTRA_CASE_RG) return false;
    if (!std::isfinite(omega) || omega < 0.0 ||
        (omega == 0.0 && m.specialCase != LTRA_CASE_LC))
        throw SimulationError("LTRA '" + name() + "': invalid AC frequency",
                              SimStatus{.converged = false});
    std::complex<double> y0, propagation;
    if (m.specialCase == LTRA_CASE_LC) {
        y0 = m.Y0;
        propagation = {0.0, omega * std::sqrt(m.L * m.C)};
    } else if (m.specialCase == LTRA_CASE_RC || m.specialCase == LTRA_CASE_RLC) {
        const std::complex<double> series(m.R, omega * m.L);
        const std::complex<double> shunt(0.0, omega * m.C);
        y0 = std::sqrt(shunt / series);
        propagation = std::sqrt(shunt * series);
    } else {
        throw SimulationError("LTRA '" + name() + "': unsupported AC line type",
                              SimStatus{.converged = false});
    }
    const auto delay = std::exp(-propagation * m.len);
    const auto coupled = y0 * delay;
    const auto stamp = [&](MatrixOffset offset, std::complex<double> value) {
        if (offset >= 0) {
            ax[2 * offset] += value.real();
            ax[2 * offset + 1] += value.imag();
        }
    };
    // Y0*V1-I1 = exp(-gamma*len)*(Y0*V2+I2), and the symmetric
    // equation. This form avoids coth/csch singularities at LC resonances.
    stamp(off_ibr1_pos1_, y0);       stamp(off_ibr1_neg1_, -y0);
    stamp(off_ibr1_ibr1_, -1.0);     stamp(off_ibr1_ibr2_, -delay);
    stamp(off_ibr1_pos2_, -coupled); stamp(off_ibr1_neg2_, coupled);
    stamp(off_ibr2_pos2_, y0);       stamp(off_ibr2_neg2_, -y0);
    stamp(off_ibr2_ibr2_, -1.0);     stamp(off_ibr2_ibr1_, -delay);
    stamp(off_ibr2_pos1_, -coupled); stamp(off_ibr2_neg1_, coupled);
    return true;
}

// ---------------------------------------------------------------------------
// Transient helpers
// ---------------------------------------------------------------------------

std::optional<double> LossyTransmissionLine::accept_step(double time,
        const std::vector<double>& solution, double ckt_reltol, double ckt_abstol) {
    double vp1p = (p1p_ >= 0) ? solution[p1p_] : 0.0;
    double vp1n = (p1n_ >= 0) ? solution[p1n_] : 0.0;
    double vp2p = (p2p_ >= 0) ? solution[p2p_] : 0.0;
    double vp2n = (p2n_ >= 0) ? solution[p2n_] : 0.0;

    double v1 = vp1p - vp1n;
    double v2 = vp2p - vp2n;
    double cur1 = (br1_ >= 0 && br1_ < (int32_t)solution.size()) ? solution[br1_] : 0.0;
    double cur2 = (br2_ >= 0 && br2_ < (int32_t)solution.size()) ? solution[br2_] : 0.0;

    v1_.push_back(v1);
    i1_.push_back(cur1);
    v2_.push_back(v2);
    i2_.push_back(cur2);
    times_.push_back(time);

    // Update model coefficient arrays if needed
    auto& m = *model_;
    int timeIndex = static_cast<int>(v1_.size()) - 1;

    if (timeIndex >= (int)m.h1dashCoeffs.size()) {
        size_t newSize = m.h1dashCoeffs.size() + 100;
        m.h1dashCoeffs.resize(newSize, 0.0);
        m.h2Coeffs.resize(newSize, 0.0);
        m.h3dashCoeffs.resize(newSize, 0.0);
    }

    if (timeIndex <= 0) return std::nullopt;

    // LTRAaccept's breakpoint test (the non-NOTDEF branch of ltraacct.c).
    // LTRAtemp sets LTRAimped, LTRAattenuation and LTRAtd only for the LC and
    // RLC cases; for RC and RG they stay zero, so every total input below is
    // zero and CHECK can never pass (the ngspice abstol term is positive).
    double imped = 0.0, atten = 0.0, td = 0.0;
    if (m.specialCase == LTRA_CASE_LC || m.specialCase == LTRA_CASE_RLC) {
        imped = m.Z0;
        atten = m.attenuation;
        td = m.td;
    }
    const int k = timeIndex;
    const auto total = [&](const std::vector<double>& v, const std::vector<double>& i,
                           int idx) { return (v[idx] + i[idx] * imped) * atten; };
    const double w1 = total(v1_, i1_, k);
    const double w2 = total(v1_, i1_, k - 1);
    const double w3 = k < 2 ? w2 : total(v1_, i1_, k - 2);
    const double w4 = total(v2_, i2_, k);
    const double w5 = total(v2_, i2_, k - 1);
    const double w6 = k < 2 ? w5 : total(v2_, i2_, k - 2);
    const double h1 = times_[k] - times_[k - 1];
    const double h2 = k < 2 ? 0.0 : times_[k - 1] - times_[k - 2];
    const double d1 = (w1 - w2) / h1;
    const double d2 = k < 2 ? 0.0 : (w2 - w3) / h2;
    const double d3 = (w4 - w5) / h1;
    const double d4 = k < 2 ? 0.0 : (w5 - w6) / h2;
    const auto check = [&](double a, double b, double c) {
        return std::max(std::max(a, b), c) - std::min(std::min(a, b), c) >=
               std::fabs(50.0 * (ckt_reltol / 3.0 * (a + b + c) + ckt_abstol));
    };
    const bool port1 = std::fabs(d1 - d2) >=
                           m.reltol * std::max(std::fabs(d1), std::fabs(d2)) + m.abstol &&
                       check(w1, w2, w3);
    const bool port2 = std::fabs(d3 - d4) >=
                           m.reltol * std::max(std::fabs(d3), std::fabs(d4)) + m.abstol &&
                       check(w4, w5, w6);
    if (port1 || port2) return times_[k - 1] + td;
    return std::nullopt;
}

void LossyTransmissionLine::init_dc_state(const std::vector<double>& solution) {
    // Seed history with DC operating point at t=0.
    // This ensures we have at least one time point for the first transient step.
    double vp1p = (p1p_ >= 0) ? solution[p1p_] : 0.0;
    double vp1n = (p1n_ >= 0) ? solution[p1n_] : 0.0;
    double vp2p = (p2p_ >= 0) ? solution[p2p_] : 0.0;
    double vp2n = (p2n_ >= 0) ? solution[p2n_] : 0.0;
    double v1 = vp1p - vp1n;
    double v2 = vp2p - vp2n;
    double cur1 = (br1_ >= 0 && br1_ < (int32_t)solution.size()) ? solution[br1_] : 0.0;
    double cur2 = (br2_ >= 0 && br2_ < (int32_t)solution.size()) ? solution[br2_] : 0.0;

    // The initial values (LTRAinitVolt1/2, LTRAinitCur1/2) are set by the
    // MODEINITTRAN load: from CKTrhsOld without UIC, else from the instance
    // values. LTRAaccept at time 0 stores CKTrhsOld as timepoint 0.
    if (times_.empty()) {
        v1_.push_back(v1);
        i1_.push_back(cur1);
        v2_.push_back(v2);
        i2_.push_back(cur2);
        times_.push_back(0.0);

        // Ensure coefficient arrays are large enough
        auto& m = *model_;
        if (m.h1dashCoeffs.size() < 100) {
            m.h1dashCoeffs.resize(100, 0.0);
            m.h2Coeffs.resize(100, 0.0);
            m.h3dashCoeffs.resize(100, 0.0);
        }
    }
}

void LossyTransmissionLine::set_transient(bool enable) {
    transient_ = enable;
    if (!enable) {
        v1_.clear(); i1_.clear();
        v2_.clear(); i2_.clear();
        times_.clear();
        input1_ = input2_ = 0.0;
    }
}

double LossyTransmissionLine::compute_trunc(const IntegratorCtx& ctx,
                                              const SimOptions& opts) const {
    double currentTime = ctx.current_time;
    double timestep = ctx.delta;
    if (timestep <= 0.0) return 1e30;

    // Start with delay-based limits
    double result = compute_trunc_ltra(currentTime, timestep);

    // LTE-based timestep control (only for RLC with sufficient history and
    // explicit LTE control enabled)
    const auto& m = *model_;
    if (m.specialCase == LTRA_CASE_RLC
        && m.lteConType != LTRA_CTRL_NONE
        && !times_.empty() && times_.size() >= 4) {
        int timeIndex = static_cast<int>(times_.size()) - 1;
        double lte = ltra::lteCalculate(currentTime, m, *this, times_,
                                         timeIndex, {});
        if (lte > 0.0) {
            // tolerance: chgtol-like tolerance for LTRA
            double tol = opts.chgtol;
            if (m.lteConType == LTRA_CTRL_HALF) tol *= 0.5;
            double new_dt = timestep * std::sqrt(std::max(tol, 1e-30) / lte);
            new_dt = std::max(new_dt, 1e-18);  // floor
            result = std::min(result, new_dt);
        }
    }

    return result;
}

double LossyTransmissionLine::trunc_timestep(const IntegratorCtx& ctx,
        const std::vector<double>& solution) const {
    const auto& m = *model_;
    double time_step = 1e30;
    if (!transient_ || times_.size() < 2) return time_step;
    if ((m.specialCase != LTRA_CASE_LC && m.specialCase != LTRA_CASE_RLC) ||
        m.stepLimit == LTRA_STEP_LIMIT)
        return time_step;
    const auto x = [&](int32_t index) { return index >= 0 ? solution[index] : 0.0; };
    const int k = static_cast<int>(times_.size()) - 1;   // CKTtimeIndex
    const double i1 = ((x(p2p_) - x(p2n_)) * m.Y0 + x(br2_)) * m.attenuation;
    const double i2 = (v2_[k] * m.Y0 + i2_[k]) * m.attenuation;
    const double i3 = (v2_[k - 1] * m.Y0 + i2_[k - 1]) * m.attenuation;
    const double i4 = ((x(p1p_) - x(p1n_)) * m.Y0 + x(br1_)) * m.attenuation;
    const double i5 = (v1_[k] * m.Y0 + i1_[k]) * m.attenuation;
    const double i6 = (v1_[k - 1] * m.Y0 + i1_[k - 1]) * m.attenuation;
    const double d1 = (i1 - i2) / (ctx.current_time - times_[k]);
    const double d2 = (i2 - i3) / (times_[k] - times_[k - 1]);
    const double d3 = (i4 - i5) / (ctx.current_time - times_[k]);
    const double d4 = (i5 - i6) / (times_[k] - times_[k - 1]);
    if ((std::fabs(d1 - d2) >= m.reltol * std::max(std::fabs(d1), std::fabs(d2)) + m.abstol) ||
        (std::fabs(d3 - d4) >= m.reltol * std::max(std::fabs(d3), std::fabs(d4)) + m.abstol))
        time_step = std::min(time_step, m.td);
    return time_step;
}

bool LossyTransmissionLine::history_on_straight_line() const {
    const int k = static_cast<int>(times_.size()) - 1;   // CKTtimeIndex
    if (k < 2) return false;
    const auto& m = *model_;
    const double t1 = times_[k - 2], t2 = times_[k - 1], t3 = times_[k];
    for (const auto* hist : {&v1_, &v2_, &i1_, &i2_}) {
        const auto& h = *hist;
        if (!ltra::straightLineCheck(t1, h[k - 2], t2, h[k - 1], t3, h[k],
                                     m.stLineReltol, m.stLineAbstol))
            return false;
    }
    return true;
}

void LossyTransmissionLine::compact_history() {
    const size_t k = times_.size() - 1;
    for (auto* hist : {&v1_, &v2_, &i1_, &i2_, &times_}) {
        (*hist)[k - 1] = (*hist)[k];
        hist->pop_back();
    }
}

double LossyTransmissionLine::compute_trunc_ltra(double /*currentTime*/,
                                                   double /*timestep*/) const {
    const auto& m = *model_;
    double result = 1e30;  // no constraint by default

    switch (m.specialCase) {
    case LTRA_CASE_LC:
    case LTRA_CASE_RLC:
        if (m.stepLimit == LTRA_STEP_LIMIT) {
            result = std::min(result, m.td);
        }
        if (m.specialCase == LTRA_CASE_RLC && !m.truncDontCut) {
            result = std::min(result, m.maxSafeStep);
        }
        break;
    case LTRA_CASE_RC:
    case LTRA_CASE_RG:
        break;
    default:
        break;
    }
    return result;
}

std::optional<double> LossyTransmissionLine::query_param(const std::string& name) const {
    auto ci_eq = [](const std::string& a, const char* b) {
        if (a.size() != std::strlen(b)) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (std::tolower(a[i]) != std::tolower(b[i])) return false;
        return true;
    };

    const auto& m = *model_;
    if (ci_eq(name, "r"))   return m.R;
    if (ci_eq(name, "l"))   return m.L;
    if (ci_eq(name, "g"))   return m.G;
    if (ci_eq(name, "c"))   return m.C;
    if (ci_eq(name, "len")) return m.len;
    if (ci_eq(name, "z0"))  return m.Z0;
    if (ci_eq(name, "td"))  return m.td;
    if (ci_eq(name, "y0"))  return m.Y0;

    return std::nullopt;
}

} // namespace neospice
