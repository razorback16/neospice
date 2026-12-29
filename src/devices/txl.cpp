// Single lossy transmission line, from ngspice 47 spicelib/devices/txl.
#include "devices/txl.hpp"

#include "core/circuit.hpp"
#include "core/ckt_mode.hpp"
#include "core/types.hpp"
#include "devices/model_card_utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <utility>

namespace neospice {

namespace {

struct IfParm {
    const char* keyword;
    int id;
    int dataType;
    const char* description;
};
union IfValue {
    int iValue;
    double rValue;
    const char* sValue;
};

enum { kR = 101, kC, kG, kL, kLength, kTxl };

// TXLmPTable (txl.c).
const IfParm kTxlModelTable[] = {
    {"r", kR, ucb_if::REAL, "resistance per length"},
    {"l", kL, ucb_if::REAL, "inductance per length"},
    {"c", kC, ucb_if::REAL, "capacitance per length"},
    {"g", kG, ucb_if::REAL, "conductance per length"},
    {"length", kLength, ucb_if::REAL, "length"},
    {"txl", kTxl, ucb_if::FLAG, "Device is a txl model"},
};

// TXLmParam (txlmpar.c).
int txl_mparam(int id, IfValue* value, TxlModel* model) {
    switch (id) {
    case kR: model->r = value->rValue; model->r_given = true; break;
    case kL: model->l = value->rValue; model->l_given = true; break;
    case kG: model->g = value->rValue; model->g_given = true; break;
    case kC: model->c = value->rValue; model->c_given = true; break;
    case kLength: model->length = value->rValue; model->length_given = true; break;
    default: break;
    }
    return ucb_if::OK;
}

void div_c(double ar, double ai, double br, double bi, double* cr, double* ci) {
    *cr = ar * br + ai * bi;
    *ci = -ar * bi + ai * br;
    *cr = *cr / (br * br + bi * bi);
    *ci = *ci / (br * br + bi * bi);
}

void exp_c(double ar, double ai, double h, double* cr, double* ci) {
    const double e = std::exp(ar * h);
    const double cs = std::cos(ai * h);
    const double si = std::sin(ai * h);
    *cr = e * cs;
    *ci = e * si;
}

void mult_c(double ar, double ai, double br, double bi, double* cr, double* ci) {
    const double tp = ar * br - ai * bi;
    *ci = ar * bi + ai * br;
    *cr = tp;
}

double eval2(double a, double b, double c, double x) { return (a * x * x + b * x + c); }

double root3(double a1, double a2, double a3, double x) {
    const double t1 = x * x * x + a1 * x * x + a2 * x + a3;
    const double t2 = 3.0 * x * x + 2.0 * a1 * x + a2;
    return (x - t1 / t2);
}

// The real root find_roots and exp_find_roots start from: Cardano's formula,
// refined by at most 31 Newton steps.
double first_root(double a1, double a2, double a3) {
    double x, t;
    const double q = (a1 * a1 - 3.0 * a2) / 9.0;
    const double p = (2.0 * a1 * a1 * a1 - 9.0 * a1 * a2 + 27.0 * a3) / 54.0;
    t = q * q * q - p * p;
    if (t >= 0.0) {
        t = std::acos(p / (q * std::sqrt(q)));
        x = -2.0 * std::sqrt(q) * std::cos(t / 3.0) - a1 / 3.0;
    } else if (p > 0.0) {
        t = std::pow(std::sqrt(-t) + p, 1.0 / 3.0);
        x = -(t + q / t) - a1 / 3.0;
    } else if (p == 0.0) {
        x = -a1 / 3.0;
    } else {
        t = std::pow(std::sqrt(-t) - p, 1.0 / 3.0);
        x = (t + q / t) - a1 / 3.0;
    }
    const double start = x;
    int i = 0;
    for (t = root3(a1, a2, a3, x); std::abs(t - x) > 5.0e-4; t = root3(a1, a2, a3, x)) {
        if (++i == 32) {
            x = start;
            break;
        }
        x = t;
    }
    return x;
}

// Gaussian_Elimination1 and Gaussian_Elimination2 (3 equations), which differ
// in the smallest pivot they accept.
void gaussian_elimination(double (&a)[3][4], double smallest, const std::string& name) {
    constexpr int dim = 3;
    for (int i = 0; i < dim; i++) {
        int imax = i;
        double max = std::abs(a[i][i]);
        for (int j = i + 1; j < dim; j++)
            if (std::abs(a[j][i]) > max) {
                imax = j;
                max = std::abs(a[j][i]);
            }
        if (max < smallest) {
            char text[32];
            std::snprintf(text, sizeof text, "%e", smallest);
            throw ParseError(name + ": Gaussian elimination fails during setup of TXL: all matrix "
                                    "elements are less than " +
                             text + ", check the model parameters");
        }
        if (imax != i)
            for (int k = i; k <= dim; k++) std::swap(a[i][k], a[imax][k]);

        double f = 1.0 / a[i][i];
        a[i][i] = 1.0;
        for (int j = i + 1; j <= dim; j++) a[i][j] *= f;
        for (int j = 0; j < dim; j++) {
            if (i == j) continue;
            f = a[j][i];
            a[j][i] = 0.0;
            for (int k = i + 1; k <= dim; k++) a[j][k] -= f * a[i][k];
        }
    }
}

} // namespace

TxlModel to_txl_model(const ModelCard& card) {
    // TXLsetup reads the model once, when the line is set up.
    if (!card.temperature_expressions.empty())
        throw UnsupportedInputError("Model '" + card.name +
                                    "': temperature expressions on TXL models are not implemented");
    TxlModel model;
    model.name = card.name;
    convert_model_card_params<IfParm, IfValue>(card, model, kTxlModelTable,
                                               static_cast<int>(std::size(kTxlModelTable)),
                                               txl_mparam, "TXL");
    return model;
}

// ---------------------------------------------------------------------------
// TXLsetup (txlsetup.c): the Pade approximations of the line. The file-scope
// variables of the C code are members or locals here.
// ---------------------------------------------------------------------------

struct TxlLine::Setup {
    const std::string& name;
    Line& h;

    // main_pade
    void run(double R, double L, double G, double C, double l) {
        y_pade(R, L, G, C);
        exp_pade(R, L, G, C, l);
        get_h3();
        h.taul *= 1.0e12;
        update_h1C_c();
    }

    // The characteristic admittance. mac() expands sqrt((1+az)/(1+bz)).
    void y_pade(double R, double L, double G, double C) {
        const double sqtCdL = std::sqrt(C / L);
        const double RdL = R / L;
        const double GdC = G / C;

        const double a = GdC, b = RdL;
        const double y1 = 0.5 * (a - b);
        const double y2 = 0.5 * (3.0 * b * b - 2.0 * a * b - a * a) * y1 / (a - b);
        const double y3 = ((3.0 * b * b + a * a) * y1 * y1 +
                           0.5 * (3.0 * b * b - 2.0 * a * b - a * a) * y2) /
                          (a - b);
        const double y4 = ((3.0 * b * b - 3.0 * a * a) * y1 * y1 * y1 +
                           (9.0 * b * b + 3.0 * a * a) * y1 * y2 +
                           0.5 * (3.0 * b * b - 2.0 * a * b - a * a) * y3) /
                          (a - b);
        const double y5 = (12.0 * a * a * y1 * y1 * y1 * y1 +
                           y1 * y1 * y2 * (18.0 * b * b - 18.0 * a * a) +
                           (9.0 * b * b + 3.0 * a * a) * (y2 * y2 + y1 * y3) +
                           (3.0 * b * b + a * a) * y1 * y3 +
                           0.5 * (3.0 * b * b - 2.0 * a * b - a * a) * y4) /
                          (a - b);
        const double b1 = y1;
        const double b2 = y2 / 2.0;
        const double b3 = y3 / 6.0;
        const double b4 = y4 / 24.0;
        const double b5 = y5 / 120.0;

        double A[3][4];
        A[0][0] = 1.0 - std::sqrt(GdC / RdL);
        A[0][1] = b1;
        A[0][2] = b2;
        A[0][3] = -b3;

        A[1][0] = b1;
        A[1][1] = b2;
        A[1][2] = b3;
        A[1][3] = -b4;

        A[2][0] = b2;
        A[2][1] = b3;
        A[2][2] = b4;
        A[2][3] = -b5;

        gaussian_elimination(A, 1.0e-16, name);

        const double p3 = A[0][3];
        const double p2 = A[1][3];
        const double p1 = A[2][3];

        const double q1 = p1 + b1;
        const double q2 = b1 * p1 + p2 + b2;
        const double q3 = p3 * std::sqrt(GdC / RdL);

        // find_roots
        const double x1 = first_root(p1, p2, p3);
        const double d1 = p1 + x1;
        const double d2 = -p3 / x1;
        double t = d1 * d1 - 4.0 * d2;
        if (t < 0)
            throw ParseError(name + ": two imaginary roots in the characteristic admittance of the "
                                    "TXL line");
        t *= 1.0e-18;
        t = std::sqrt(t) * 1.0e9;
        const double x2 = t = d1 >= 0.0 ? -0.5 * (d1 + t) : -0.5 * (d1 - t);
        const double x3 = d2 / t;

        h.sqtCdL = sqtCdL;
        const double x[3] = {x1, x2, x3};
        for (int i = 0; i < 3; i++) {
            h.h1_term[i].c = eval2(q1 - p1, q2 - p2, q3 - p3, x[i]) / eval2(3.0, 2.0 * p1, p2, x[i]);
            h.h1_term[i].x = x[i];
        }
    }

    // The propagation function.
    void exp_pade(double R, double L, double G, double C, double l) {
        const double tau = std::sqrt(L * C);
        const double RG = R * G;
        double a0, a1, a2, a3, a4, a5;
        {
            const double a = R / L;
            const double b = G / C;
            const double t = tau;
            const double y1 = 0.5 * (a + b);
            const double y2 = a * b - y1 * y1;
            const double y3 = -3.0 * y1 * y2;
            const double y4 = -3.0 * y2 * y2 - 4.0 * y1 * y3;
            const double y5 = -5.0 * y1 * y4 - 10.0 * y2 * y3;
            const double y6 = -10.0 * y3 * y3 - 15.0 * y2 * y4 - 6.0 * y1 * y5;

            a0 = y1 * t;
            a1 = y2 * t * t / 2.0;
            a2 = y3 * t * t * t / 6.0;
            a3 = y4 * t * t * t * t / 24.0;
            a4 = y5 * t * t * t * t * t / 120.0;
            a5 = y6 * t * t * t * t * t * t / 720.0;
        }
        a0 *= l;
        a1 *= l;
        a2 *= l;
        a3 *= l;
        a4 *= l;
        a5 *= l;

        // pade
        double a[6];
        double b[6];
        a[1] = -a1;
        a[2] = -a2;
        a[3] = -a3;
        a[4] = -a4;
        a[5] = -a5;

        b[0] = 1.0;
        b[1] = a[1];
        for (int i = 2; i <= 5; i++) {
            b[i] = 0.0;
            for (int j = 1; j <= i; j++) b[i] += j * a[j] * b[i - j];
            b[i] = b[i] / static_cast<double>(i);
        }

        double AA[3][4];
        AA[0][0] = 1.0 - std::exp(a0 - l * std::sqrt(RG));
        AA[0][1] = b[1];
        AA[0][2] = b[2];
        AA[0][3] = -b[3];

        AA[1][0] = b[1];
        AA[1][1] = b[2];
        AA[1][2] = b[3];
        AA[1][3] = -b[4];

        AA[2][0] = b[2];
        AA[2][1] = b[3];
        AA[2][2] = b[4];
        AA[2][3] = -b[5];

        gaussian_elimination(AA, 1.0e-28, name);

        double ep3 = AA[0][3];
        double ep2 = AA[1][3];
        double ep1 = AA[2][3];

        double eq1 = ep1 + b[1];
        double eq2 = b[1] * ep1 + ep2 + b[2];
        double eq3 = ep3 * std::exp(a0 - l * std::sqrt(RG));

        ep3 = ep3 / (tau * tau * tau);
        ep2 = ep2 / (tau * tau);
        ep1 = ep1 / tau;
        eq3 = eq3 / (tau * tau * tau);
        eq2 = eq2 / (tau * tau);
        eq1 = eq1 / tau;

        // exp_find_roots
        double ex2, ex3;
        const double ex1 = first_root(ep1, ep2, ep3);
        const double d1 = ep1 + ex1;
        const double d2 = -ep3 / ex1;
        double t = d1 * d1 - 4.0 * d2;
        if (t < 0) {
            h.ifImg = true;
            ex3 = 0.5 * std::sqrt(-t);
            ex2 = -0.5 * d1;
        } else {
            h.ifImg = false;
            t *= 1.0e-16;
            t = std::sqrt(t) * 1.0e8;
            ex2 = t = d1 >= 0.0 ? -0.5 * (d1 + t) : -0.5 * (d1 - t);
            ex3 = d2 / t;
        }

        double ec2, ec3;
        const double ec1 = eval2(eq1 - ep1, eq2 - ep2, eq3 - ep3, ex1) /
                           eval2(3.0, 2.0 * ep1, ep2, ex1);
        if (h.ifImg) {
            get_c(eq1 - ep1, eq2 - ep2, eq3 - ep3, ep1, ep2, ex2, ex3, &ec2, &ec3);
        } else {
            ec2 = eval2(eq1 - ep1, eq2 - ep2, eq3 - ep3, ex2) / eval2(3.0, 2.0 * ep1, ep2, ex2);
            ec3 = eval2(eq1 - ep1, eq2 - ep2, eq3 - ep3, ex3) / eval2(3.0, 2.0 * ep1, ep2, ex3);
        }

        h.taul = tau * l;
        h.h2_aten = std::exp(-a0);
        h.h2_term[0].c = ec1;
        h.h2_term[1].c = ec2;
        h.h2_term[2].c = ec3;
        h.h2_term[0].x = ex1;
        h.h2_term[1].x = ex2;
        h.h2_term[2].x = ex3;
    }

    static void get_c(double eq1, double eq2, double eq3, double ep1, double ep2, double a,
                      double b, double* cr, double* ci) {
        double d, n;
        d = (3.0 * (a * a - b * b) + 2.0 * ep1 * a + ep2) *
            (3.0 * (a * a - b * b) + 2.0 * ep1 * a + ep2);
        d += (6.0 * a * b + 2.0 * ep1 * b) * (6.0 * a * b + 2.0 * ep1 * b);
        n = -(eq1 * (a * a - b * b) + eq2 * a + eq3) * (6.0 * a * b + 2.0 * ep1 * b);
        n += (2.0 * eq1 * a * b + eq2 * b) * (3.0 * (a * a - b * b) + 2.0 * ep1 * a + ep2);
        *ci = n / d;
        n = (3.0 * (a * a - b * b) + 2.0 * ep1 * a + ep2) * (eq1 * (a * a - b * b) + eq2 * a + eq3);
        n += (6.0 * a * b + 2.0 * ep1 * b) * (2.0 * eq1 * a * b + eq2 * b);
        *cr = n / d;
    }

    void get_h3() {
        h.h3_aten = h.h2_aten * h.sqtCdL;
        const double xx1 = h.h3_term[0].x = h.h1_term[0].x;
        const double xx2 = h.h3_term[1].x = h.h1_term[1].x;
        const double xx3 = h.h3_term[2].x = h.h1_term[2].x;
        const double xx4 = h.h3_term[3].x = h.h2_term[0].x;
        const double xx5 = h.h3_term[4].x = h.h2_term[1].x;
        const double xx6 = h.h3_term[5].x = h.h2_term[2].x;
        const double cc1 = h.h1_term[0].c;
        const double cc2 = h.h1_term[1].c;
        const double cc3 = h.h1_term[2].c;
        const double cc4 = h.h2_term[0].c;
        const double cc5 = h.h2_term[1].c;
        const double cc6 = h.h2_term[2].c;

        if (h.ifImg) {
            double r, i;
            h.h3_term[0].c = cc1 + cc1 * (cc4 / (xx1 - xx4) +
                2.0 * (cc5 * xx1 - xx6 * cc6 - xx5 * cc5) /
                (xx1 * xx1 - 2.0 * xx5 * xx1 + xx5 * xx5 + xx6 * xx6));
            h.h3_term[1].c = cc2 + cc2 * (cc4 / (xx2 - xx4) +
                2.0 * (cc5 * xx2 - xx6 * cc6 - xx5 * cc5) /
                (xx2 * xx2 - 2.0 * xx5 * xx2 + xx5 * xx5 + xx6 * xx6));
            h.h3_term[2].c = cc3 + cc3 * (cc4 / (xx3 - xx4) +
                2.0 * (cc5 * xx3 - xx6 * cc6 - xx5 * cc5) /
                (xx3 * xx3 - 2.0 * xx5 * xx3 + xx5 * xx5 + xx6 * xx6));

            h.h3_term[3].c =
                cc4 + cc4 * (cc1 / (xx4 - xx1) + cc2 / (xx4 - xx2) + cc3 / (xx4 - xx3));

            h.h3_term[4].c = cc5;
            h.h3_term[5].c = cc6;
            div_c(cc5, cc6, xx5 - xx1, xx6, &r, &i);
            h.h3_term[4].c += r * cc1;
            h.h3_term[5].c += i * cc1;
            div_c(cc5, cc6, xx5 - xx2, xx6, &r, &i);
            h.h3_term[4].c += r * cc2;
            h.h3_term[5].c += i * cc2;
            div_c(cc5, cc6, xx5 - xx3, xx6, &r, &i);
            h.h3_term[4].c += r * cc3;
            h.h3_term[5].c += i * cc3;
        } else {
            h.h3_term[0].c =
                cc1 + cc1 * (cc4 / (xx1 - xx4) + cc5 / (xx1 - xx5) + cc6 / (xx1 - xx6));
            h.h3_term[1].c =
                cc2 + cc2 * (cc4 / (xx2 - xx4) + cc5 / (xx2 - xx5) + cc6 / (xx2 - xx6));
            h.h3_term[2].c =
                cc3 + cc3 * (cc4 / (xx3 - xx4) + cc5 / (xx3 - xx5) + cc6 / (xx3 - xx6));

            h.h3_term[3].c =
                cc4 + cc4 * (cc1 / (xx4 - xx1) + cc2 / (xx4 - xx2) + cc3 / (xx4 - xx3));
            h.h3_term[4].c =
                cc5 + cc5 * (cc1 / (xx5 - xx1) + cc2 / (xx5 - xx2) + cc3 / (xx5 - xx3));
            h.h3_term[5].c =
                cc6 + cc6 * (cc1 / (xx6 - xx1) + cc2 / (xx6 - xx2) + cc3 / (xx6 - xx3));
        }
    }

    void update_h1C_c() {
        double d = 0;
        for (int i = 0; i < 3; i++) {
            h.h1_term[i].c *= h.sqtCdL;
            d += h.h1_term[i].c;
        }
        h.h1C = d;
        for (int i = 0; i < 3; i++) h.h2_term[i].c *= h.h2_aten;
        for (int i = 0; i < 6; i++) h.h3_term[i].c *= h.h3_aten;
    }
};

TxlLine::TxlLine(std::string name, int32_t pos, int32_t neg, bool length_given, double length,
                 std::shared_ptr<const TxlModel> model)
    : Device(std::move(name)), pos_(pos), neg_(neg), length_(length), model_(std::move(model)) {
    const auto missing = [&](const char* what) {
        throw ParseError("model " + model_->name + ": lossy line " + what);
    };
    if (!model_->r_given) missing("series resistance not given");
    if (!model_->g_given) missing("parallel conductance not given");
    if (!model_->l_given) missing("series inductance not given");
    if (!model_->c_given) missing("parallel capacitance not given");
    if (!model_->length_given) missing("length must be given");
    if (!length_given) length_ = model_->length;

    // ReadTxL
    const double R = model_->r;
    const double L = std::max(model_->l, 1e-12);
    const double C = model_->c;
    const double G = model_->g;
    const double l = length_;
    if (l == 0.0) throw ParseError(this->name() + ": transmission line of zero length");
    if (R / L < 5.0e+5 && G < 1.0e-2) {
        setup_.lsl = true;
        setup_.taul = std::sqrt(C * L) * l * 1.0e12;
        setup_.h3_aten = setup_.sqtCdL = std::sqrt(C / L);
        setup_.h2_aten = 1.0;
        setup_.h1C = 0.0;
    }
    if (!setup_.lsl) Setup{this->name(), setup_}.run(R, L, G, C, l);
    start_transient();
}

void TxlLine::start_transient() {
    tx_ = tx2_ = setup_;
    dc1_ = dc2_ = dc_i1_ = dc_i2_ = 0.0;
    node_v_i_ = node_v_o_ = node_dv_i_ = node_dv_o_ = 0.0;
    history_.clear();
    base_ = 0;
}

const char* TxlLine::no_ac_load_reason() const {
    return "a TXL line has no small-signal model: ngspice 47 stamps its transient "
           "companion model into the AC matrix";
}

void TxlLine::assign_branch_index(int32_t& next) {
    ibr1_ = next++;
    ibr2_ = next++;
}

std::vector<std::string> TxlLine::output_currents() const {
    return {branch_current_key("#branch1"), branch_current_key("#branch2")};
}

void TxlLine::stamp_pattern(SparsityBuilder& builder) const {
    stamp_if_not_ground(builder, pos_, pos_);
    stamp_if_not_ground(builder, pos_, neg_);
    stamp_if_not_ground(builder, neg_, pos_);
    stamp_if_not_ground(builder, neg_, neg_);
    stamp_if_not_ground(builder, ibr1_, pos_);
    stamp_if_not_ground(builder, ibr2_, neg_);
    stamp_if_not_ground(builder, neg_, ibr2_);
    stamp_if_not_ground(builder, pos_, ibr1_);
    stamp_if_not_ground(builder, ibr1_, ibr1_);
    stamp_if_not_ground(builder, ibr2_, ibr2_);
    stamp_if_not_ground(builder, ibr1_, neg_);
    stamp_if_not_ground(builder, ibr2_, pos_);
    stamp_if_not_ground(builder, ibr1_, ibr2_);
    stamp_if_not_ground(builder, ibr2_, ibr1_);
}

void TxlLine::assign_offsets(const SparsityPattern& pattern) {
    pos_pos_ = offset_if_not_ground(pattern, pos_, pos_);
    pos_neg_ = offset_if_not_ground(pattern, pos_, neg_);
    neg_pos_ = offset_if_not_ground(pattern, neg_, pos_);
    neg_neg_ = offset_if_not_ground(pattern, neg_, neg_);
    ibr1_pos_ = offset_if_not_ground(pattern, ibr1_, pos_);
    ibr2_neg_ = offset_if_not_ground(pattern, ibr2_, neg_);
    neg_ibr2_ = offset_if_not_ground(pattern, neg_, ibr2_);
    pos_ibr1_ = offset_if_not_ground(pattern, pos_, ibr1_);
    ibr1_ibr1_ = offset_if_not_ground(pattern, ibr1_, ibr1_);
    ibr2_ibr2_ = offset_if_not_ground(pattern, ibr2_, ibr2_);
    ibr1_neg_ = offset_if_not_ground(pattern, ibr1_, neg_);
    ibr2_pos_ = offset_if_not_ground(pattern, ibr2_, pos_);
    ibr1_ibr2_ = offset_if_not_ground(pattern, ibr1_, ibr2_);
    ibr2_ibr1_ = offset_if_not_ground(pattern, ibr2_, ibr1_);
}

// ---------------------------------------------------------------------------
// TXLload (txlload.c). It runs two loops over the instances: the first adds
// the last accepted point to the history, the second stamps the line. Both
// only touch entries of the line, so one evaluate() does both.
// ---------------------------------------------------------------------------

void TxlLine::evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                       std::span<double> rhs) {
    const IntegratorCtx& ctx = *tls_integrator_ctx;
    const double h = ctx.delta;
    const double h1 = 0.5 * h;
    const double hf = h * 1e12;
    const bool dc = (ctx.mode & MODEDC_BIT) != 0;
    const double gmin = 0.1 * ctx.options->gmin;
    // 47 keeps the time in an int, which overflows after 2.1 ms.
    const auto time2 = static_cast<int64_t>(ctx.current_time * 1e12);
    auto time = static_cast<int64_t>((ctx.current_time - ctx.delta) * 1e12);

    add_if_valid(mat, pos_pos_, gmin);
    add_if_valid(mat, neg_neg_, gmin);
    add_if_valid(mat, neg_pos_, gmin);
    add_if_valid(mat, pos_neg_, gmin);

    if (dc) {
        const double g = model_->r * length_;
        add_if_valid(mat, pos_ibr1_, 1.0);
        add_if_valid(mat, neg_ibr2_, 1.0);
        add_if_valid(mat, ibr1_ibr1_, 1.0);
        add_if_valid(mat, ibr1_ibr2_, 1.0);
        add_if_valid(mat, ibr2_pos_, 1.0);
        add_if_valid(mat, ibr2_neg_, -1.0);
        add_if_valid(mat, ibr2_ibr1_, -g);
        return;
    }

    const auto at = [&](int32_t i) { return i >= 0 ? voltages[static_cast<std::size_t>(i)] : 0.0; };
    if (!history_.empty()) {
        const Point before = history_.back();
        time = std::max(time, before.time);
        if (time > before.time) {
            copy_line(tx_, tx2_);
            append_point(voltages, time);
            const auto delta = static_cast<double>(time - before.time);
            node_v_i_ = history_.back().v_i;
            node_dv_i_ = (node_v_i_ - before.v_i) / delta;
            node_v_o_ = history_.back().v_o;
            node_dv_o_ = (node_v_o_ - before.v_o) / delta;
            if (!tx_.lsl) {
                update_cnv(delta);
                if (tx_.ext) update_delayed_cnv(delta);
            }
        }
    }

    if (!tx_.lsl && hf > tx_.taul) ctx.max_step = 0.9 * tx_.taul * 1e-12;

    if (history_.empty()) {
        // The start of the run.
        node_v_i_ = dc1_ = at(pos_);
        node_v_o_ = dc2_ = at(neg_);
        dc_i1_ = at(ibr1_);
        dc_i2_ = at(ibr2_);
        history_.push_back({0, dc1_, dc2_, dc_i1_, dc_i2_});
        // 47 starts the h2 convolution, and the currents before time 0, at
        // zero, so a line that carries a DC current leaves the operating
        // point without any change of its sources. It also treats a pair of
        // conjugate poles in h3 as two real poles. Neither is copied.
        const auto start = [](Term* t, int count, bool pair, double dc_i, double dc_o) {
            const int real = pair ? count - 2 : count;
            for (int i = 0; i < real; i++) {
                t[i].cnv_i = -dc_i * t[i].c / t[i].x;
                t[i].cnv_o = -dc_o * t[i].c / t[i].x;
            }
            if (!pair) return;
            double re, im;
            div_c(t[real].c, t[real + 1].c, t[real].x, t[real + 1].x, &re, &im);
            t[real].cnv_i = -dc_i * re;
            t[real + 1].cnv_i = -dc_i * im;
            t[real].cnv_o = -dc_o * re;
            t[real + 1].cnv_o = -dc_o * im;
        };
        start(tx_.h1_term.data(), 3, false, dc1_, dc2_);
        start(tx_.h2_term.data(), 3, tx_.ifImg, dc_i1_, dc_i2_);
        start(tx_.h3_term.data(), 6, tx_.ifImg, dc1_, dc2_);
    }

    // 47 assigns these entries. No other device stamps them, but with both
    // ends on one node two of them are the same entry and the last one counts.
    const auto put = [&](MatrixOffset offset, double value) {
        if (offset >= 0) mat.data()[offset] = value;
    };
    put(ibr1_ibr1_, -1.0);
    put(ibr2_ibr2_, -1.0);
    put(pos_ibr1_, 1.0);
    put(neg_ibr2_, 1.0);
    put(ibr1_pos_, tx_.sqtCdL + h1 * tx_.h1C);
    put(ibr2_neg_, tx_.sqtCdL + h1 * tx_.h1C);

    copy_line(tx2_, tx_);
    double ratio = 0.0;
    double ff = 0.0, gg = 0.0;
    const bool ext = right_consts(tx2_, time, time2, h, h1, ff, gg, ratio);
    rhs[static_cast<std::size_t>(ibr1_)] = ff;
    rhs[static_cast<std::size_t>(ibr2_)] = gg;
    if (!ext) {
        tx_.ext = false;
        return;
    }
    if (tx_.lsl) {
        double f = ratio * tx_.h3_aten;
        put(ibr1_neg_, -f);
        put(ibr2_pos_, -f);
        f = ratio * tx_.h2_aten;
        put(ibr1_ibr2_, -f);
        put(ibr2_ibr1_, -f);
        return;
    }
    tx_.ext = true;
    tx_.ratio = ratio;
    if (ratio > 0.0) {
        double f = ratio * (h1 * (tx_.h3_term[0].c + tx_.h3_term[1].c + tx_.h3_term[2].c +
                                  tx_.h3_term[3].c + tx_.h3_term[4].c + tx_.h3_term[5].c) +
                            tx_.h3_aten);
        put(ibr1_neg_, -f);
        put(ibr2_pos_, -f);
        f = ratio * (h1 * (tx_.h2_term[0].c + tx_.h2_term[1].c + tx_.h2_term[2].c) + tx_.h2_aten);
        put(ibr1_ibr2_, -f);
        put(ibr2_ibr1_, -f);
    }
}

// copy_tx
void TxlLine::copy_line(Line& to, const Line& from) {
    int64_t head = to.vi_head;
    while (point(head).time < point(from.vi_head).time) ++head;
    to = from;
    to.vi_head = head;
    while (base_ < std::min(tx_.vi_head, tx2_.vi_head)) {
        history_.pop_front();
        ++base_;
    }
}

// add_new_vi_txl
void TxlLine::append_point(const std::vector<double>& voltages, int64_t time) {
    const auto at = [&](int32_t i) { return i >= 0 ? voltages[static_cast<std::size_t>(i)] : 0.0; };
    history_.push_back({time, at(pos_), at(neg_), at(ibr1_), at(ibr2_)});
}

// update_cnv_txl
void TxlLine::update_cnv(double h) {
    const double ai = node_v_i_;
    const double ao = node_v_o_;
    double bi = node_dv_i_;
    double bo = node_dv_o_;
    for (int i = 0; i < 3; i++) {
        Term& tm = tx_.h1_term[i];
        const double e = tx_.h1e[i];
        const double t = tm.c / tm.x;
        bi *= t;
        bo *= t;
        tm.cnv_i = (tm.cnv_i - bi * h) * e + (e - 1.0) * (ai * t + 1.0e+12 * bi / tm.x);
        tm.cnv_o = (tm.cnv_o - bo * h) * e + (e - 1.0) * (ao * t + 1.0e+12 * bo / tm.x);
    }
}

// update_delayed_cnv_txl
void TxlLine::update_delayed_cnv(double h) {
    h *= 0.5e-12;
    const double ratio = tx_.ratio;
    if (!(ratio > 0.0)) return;
    const Point& vi = history_.back();
    double f = h * ratio * vi.v_i;
    for (Term& t : tx_.h3_term) t.cnv_i += f * t.c;
    f = h * ratio * vi.v_o;
    for (Term& t : tx_.h3_term) t.cnv_o += f * t.c;
    f = h * ratio * vi.i_i;
    for (Term& t : tx_.h2_term) t.cnv_i += f * t.c;
    f = h * ratio * vi.i_o;
    for (Term& t : tx_.h2_term) t.cnv_o += f * t.c;
}

// get_pvs_vi_txl: the history one delay before t1 and t2. `v` receives v1_i,
// v2_i, i1_i, i2_i, v1_o, v2_o, i1_o, i2_o. Returns true when the second
// point lies after t1; `ratio` is then its position in the step, and the part
// that depends on the solution at t2 goes into the matrix.
bool TxlLine::delayed_values(int64_t t1, int64_t t2, Line& tx, double (&v)[8],
                             double& ratio) const {
    double &v1_i = v[0], &v2_i = v[1], &i1_i = v[2], &i2_i = v[3];
    double &v1_o = v[4], &v2_o = v[5], &i1_o = v[6], &i2_o = v[7];
    const double ta = static_cast<double>(t1) - tx.taul;
    const double tb = static_cast<double>(t2) - tx.taul;
    if (tb <= 0) {
        v1_i = v2_i = dc1_;
        v2_o = v1_o = dc2_;
        i1_i = i2_i = dc_i1_;
        i2_o = i1_o = dc_i2_;
        return false;
    }

    // Past the last point, which only a delay that is not a number asks for,
    // 47 follows a null pointer. The values become NaN here.
    const Point none{0, NAN, NAN, NAN, NAN};
    const auto item = [&](int64_t k) -> const Point& { return k > tail() ? none : point(k); };
    int64_t before, after;
    double f;
    if (ta <= 0) {
        i1_i = dc_i1_;
        i1_o = dc_i2_;
        v1_i = dc1_;
        v1_o = dc2_;
        before = tx.vi_head;
        after = before + 1;
    } else {
        before = tx.vi_head;
        for (after = before + 1; after <= tail() && static_cast<double>(point(after).time) < ta;
             ++after)
            before = after;
        const Point& p = item(before);
        const Point& q = item(after);
        f = (ta - static_cast<double>(p.time)) / static_cast<double>(q.time - p.time);
        v1_i = p.v_i + f * (q.v_i - p.v_i);
        v1_o = p.v_o + f * (q.v_o - p.v_o);
        i1_i = p.i_i + f * (q.i_i - p.i_i);
        i1_o = p.i_o + f * (q.i_o - p.i_o);
        tx.vi_head = before;
    }

    if (tb > static_cast<double>(t1)) {
        ratio = f = (tb - static_cast<double>(t1)) / static_cast<double>(t2 - t1);
        const Point& p = history_.back();  // the point at t1
        f = 1 - f;
        v2_i = p.v_i * f;
        v2_o = p.v_o * f;
        i2_i = p.i_i * f;
        i2_o = p.i_o * f;
        return true;
    }
    for (; after <= tail() && static_cast<double>(point(after).time) < tb; ++after) before = after;
    const Point& p = item(before);
    const Point& q = item(after);
    f = (tb - static_cast<double>(p.time)) / static_cast<double>(q.time - p.time);
    v2_i = p.v_i + f * (q.v_i - p.v_i);
    v2_o = p.v_o + f * (q.v_o - p.v_o);
    i2_i = p.i_i + f * (q.i_i - p.i_i);
    i2_o = p.i_o + f * (q.i_o - p.i_o);
    return false;
}

// right_consts_txl
bool TxlLine::right_consts(Line& tx, int64_t t, int64_t time, double h, double h1, double& ff,
                           double& gg, double& ratio) {
    double e;
    ff = 0.0;
    gg = 0.0;
    if (!tx.lsl) {
        double ff1 = 0.0;
        for (int i = 0; i < 3; i++) {
            tx.h1e[i] = e = std::exp(tx.h1_term[i].x * h);
            ff1 -= tx.h1_term[i].c * e;
            ff -= tx.h1_term[i].cnv_i * e;
            gg -= tx.h1_term[i].cnv_o * e;
        }
        ff += ff1 * h1 * node_v_i_;
        gg += ff1 * h1 * node_v_o_;
    }

    double v[8];
    const bool ext = delayed_values(t, time, tx, v, ratio);
    const double v1_i = v[0], v2_i = v[1], i1_i = v[2], i2_i = v[3];
    const double v1_o = v[4], v2_o = v[5], i1_o = v[6], i2_o = v[7];

    if (tx.lsl) {
        ff = tx.h3_aten * v2_o + tx.h2_aten * i2_o;
        gg = tx.h3_aten * v2_i + tx.h2_aten * i2_i;
        return ext;
    }

    // A real pole, and the pair of conjugate poles (c, x) = (re.c + i im.c,
    // re.x + i im.x) of the ifImg case.
    const auto real_pole = [&](Term& tm, double s1_i, double s2_i, double s1_o, double s2_o) {
        const double ex = std::exp(tm.x * h);
        tm.cnv_i = tm.cnv_i * ex + h1 * tm.c * (s1_i * ex + s2_i);
        tm.cnv_o = tm.cnv_o * ex + h1 * tm.c * (s1_o * ex + s2_o);
    };
    const auto pole_pair = [&](Term& re, Term& im, double s1_i, double s2_i, double s1_o,
                               double s2_o) {
        double er, ei, a1, b1;
        exp_c(re.x, im.x, h, &er, &ei);
        const double a2 = h1 * re.c;
        const double b2 = h1 * im.c;

        double a = re.cnv_i;
        double b = im.cnv_i;
        mult_c(a, b, er, ei, &a, &b);
        mult_c(a2, b2, s1_i * er + s2_i, s1_i * ei, &a1, &b1);
        re.cnv_i = a + a1;
        im.cnv_i = b + b1;

        a = re.cnv_o;
        b = im.cnv_o;
        mult_c(a, b, er, ei, &a, &b);
        mult_c(a2, b2, s1_o * er + s2_o, s1_o * ei, &a1, &b1);
        re.cnv_o = a + a1;
        im.cnv_o = b + b1;
    };

    if (tx.ifImg) {
        for (int i = 0; i < 4; i++) real_pole(tx.h3_term[i], v1_i, v2_i, v1_o, v2_o);
        pole_pair(tx.h3_term[4], tx.h3_term[5], v1_i, v2_i, v1_o, v2_o);
        ff += tx.h3_aten * v2_o;
        gg += tx.h3_aten * v2_i;
        for (int i = 0; i < 5; i++) {
            ff += tx.h3_term[i].cnv_o;
            gg += tx.h3_term[i].cnv_i;
        }
        ff += tx.h3_term[4].cnv_o;
        gg += tx.h3_term[4].cnv_i;

        real_pole(tx.h2_term[0], i1_i, i2_i, i1_o, i2_o);
        pole_pair(tx.h2_term[1], tx.h2_term[2], i1_i, i2_i, i1_o, i2_o);
        ff += tx.h2_aten * i2_o + tx.h2_term[0].cnv_o + 2.0 * tx.h2_term[1].cnv_o;
        gg += tx.h2_aten * i2_i + tx.h2_term[0].cnv_i + 2.0 * tx.h2_term[1].cnv_i;
    } else {
        for (int i = 0; i < 6; i++) real_pole(tx.h3_term[i], v1_i, v2_i, v1_o, v2_o);
        ff += tx.h3_aten * v2_o;
        gg += tx.h3_aten * v2_i;
        for (int i = 0; i < 6; i++) {
            ff += tx.h3_term[i].cnv_o;
            gg += tx.h3_term[i].cnv_i;
        }
        for (int i = 0; i < 3; i++) real_pole(tx.h2_term[i], i1_i, i2_i, i1_o, i2_o);
        ff += tx.h2_aten * i2_o;
        gg += tx.h2_aten * i2_i;
        for (int i = 0; i < 3; i++) {
            ff += tx.h2_term[i].cnv_o;
            gg += tx.h2_term[i].cnv_i;
        }
    }
    return ext;
}

} // namespace neospice
