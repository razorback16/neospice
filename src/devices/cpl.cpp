// Coupled lossy transmission lines, from ngspice 47 spicelib/devices/cpl.
#include "devices/cpl.hpp"

#include "core/circuit.hpp"
#include "core/ckt_mode.hpp"
#include "core/types.hpp"
#include "devices/model_card_utils.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <iterator>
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

enum { kR = 101, kC, kG, kL, kLength, kModR };
constexpr int kRealVector = 0x10;

// CPLmPTable (cpl.c). to_cpl_model reads the vectors.
const IfParm kCplModelTable[] = {
    {"r", kR, kRealVector, "resistance per length"},
    {"l", kL, kRealVector, "inductance per length"},
    {"c", kC, kRealVector, "capacitance per length"},
    {"g", kG, kRealVector, "conductance per length"},
    {"length", kLength, ucb_if::REAL, "length"},
    {"cpl", kModR, ucb_if::FLAG, "Device is a cpl model"},
    {"txl", kModR, ucb_if::FLAG, "Device is a cpl model"},
};

// CPLmParam (cplmpar.c).
int cpl_mparam(int id, IfValue* value, CplModel* model) {
    if (id == kLength) {
        model->length = value->rValue;
        model->length_given = true;
    }
    return ucb_if::OK;
}

// cplload.c divides both parts at the end; txlload.c divides twice.
void div_c(double ar, double ai, double br, double bi, double* cr, double* ci) {
    const double t = br * br + bi * bi;
    *cr = (ar * br + ai * bi) / t;
    *ci = (ai * br - ar * bi) / t;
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

} // namespace

CplModel to_cpl_model(const ModelCard& card) {
    // CPLsetup reads the model once, when the lines are set up.
    if (!card.temperature_expressions.empty())
        throw UnsupportedInputError("Model '" + card.name +
                                    "': temperature expressions on CPL models are not implemented");
    CplModel model;
    model.name = card.name;
    convert_model_card_params<IfParm, IfValue>(card, model, kCplModelTable,
                                               static_cast<int>(std::size(kCplModelTable)),
                                               cpl_mparam, "CPL");
    // INPgetValue, IF_REALVEC: every number up to the first other token. A
    // `.param` can have the name of a model parameter, which then reads as a
    // number too.
    const auto is_keyword = [](const std::string& text) {
        return std::any_of(std::begin(kCplModelTable), std::end(kCplModelTable),
                           [&](const auto& parm) { return text == parm.keyword; });
    };
    const auto& tokens = card.tokens;
    for (std::size_t i = 0; i < tokens.size();) {
        const std::string& name = tokens[i++].text;
        std::vector<double>* values = name == "r"   ? &model.r
                                      : name == "l" ? &model.l
                                      : name == "g" ? &model.g
                                      : name == "c" ? &model.c
                                                    : nullptr;
        if (values == nullptr) continue;
        values->clear();
        while (i < tokens.size() && tokens[i].number && !is_keyword(tokens[i].text)) values->push_back(*tokens[i++].number);
    }
    return model;
}

// ---------------------------------------------------------------------------
// CPLsetup (cplsetup.c): the modes of the lines and the Pade approximations of
// their transfer functions. The file-scope variables of the C code are members
// here, and its lists of rows are a local vector.
// ---------------------------------------------------------------------------

struct CplLine::Setup {
    static constexpr int deg_o = 7;  // Left_deg
    using Poly = std::array<double, deg_o + 1>;
    template <typename T>
    using Matrix = std::array<std::array<T, max_dimension>, max_dimension>;
    struct Mult_Out {
        std::array<Poly, max_dimension> poly{};
        Row C_0{};
    };
    struct Single_Out {
        Poly poly{};
        double C_0 = 0.0;
    };

    const std::string& name;
    int dim;
    double length;

    Square R_m{}, G_m{}, L_m{}, C_m{};
    Square ZY{}, Sv{}, Y5{}, Y5_1{}, Sv_1{}, Si{}, Si_1{};
    Row D{}, TAU{};
    std::array<std::array<double, 2 * max_dimension>, max_dimension> A{};
    Poly frequency{};
    double Scaling_F = 1.0, Scaling_F2 = 1.0;

    Matrix<Poly> SiSv_1{}, Sip{}, Si_1p{}, Sv_1p{};
    std::array<Poly, max_dimension> W{};
    Matrix<Mult_Out> IWI{}, IWV{};
    Matrix<Single_Out> SIV{};

    [[noreturn]] void fail(const std::string& what) const {
        throw ParseError(name + ": " + what);
    }

    // coupled
    void run() {
        loop_ZY(0.0);
        eval_frequency();
        eval_Si_Si_1(0.0);
        store_SiSv_1(0);
        store(0);
        for (int i = 1; i <= deg_o; i++) {
            loop_ZY(frequency[idx(i)]);
            eval_Si_Si_1(frequency[idx(i)]);
            store_SiSv_1(i);
            store(i);
        }
        poly_matrix(Sip);
        poly_matrix(Si_1p);
        poly_matrix(Sv_1p);
        for (int i = 0; i < dim; i++) {
            W[idx(i)] = match(W[idx(i)]);
            TAU[idx(i)] = approx_mode(W[idx(i)]);
        }
        matrix_p_mult(Si_1p, IWI);
        matrix_p_mult(Sv_1p, IWV);
        poly_matrix(SiSv_1);
        generate_out();
    }

    static std::size_t idx(int i) { return static_cast<std::size_t>(i); }

    // polint: the value at x of the polynomial through xa[0..n-1], ya[0..n-1].
    double polint(const double* xa, const double* ya, int n, double x) const {
        int ns = 0;
        std::array<double, deg_o + 1> c{}, d{};
        double dif = std::abs(x - xa[0]);
        for (int i = 0; i < n; i++) {
            const double dift = std::abs(x - xa[i]);
            if (dift < dif) {
                ns = i;
                dif = dift;
            }
            c[idx(i)] = ya[i];
            d[idx(i)] = ya[i];
        }
        double y = ya[ns];
        // The C code counts from 1; ns is one less here.
        for (int m = 1; m < n; m++) {
            for (int i = 0; i < n - m; i++) {
                const double ho = xa[i] - x;
                const double hp = xa[i + m] - x;
                const double w = c[idx(i + 1)] - d[idx(i)];
                double den = ho - hp;
                if (den == 0.0) fail("error in routine POLINT during setup of CPL");
                den = w / den;
                d[idx(i)] = hp * den;
                c[idx(i)] = ho * den;
            }
            y += (2 * ns < (n - m)) ? c[idx(ns)] : d[idx(--ns)];
        }
        return y;
    }

    // match: the coefficients of the polynomial through ya at `frequency`.
    Poly match(const Poly& ya) const {
        Poly cof{}, x = frequency, y = ya;
        for (int j = 0; j <= deg_o; j++) {
            cof[idx(j)] = polint(x.data(), y.data(), deg_o + 1 - j, 0.0);
            double xmin = 1.0e38;
            int k = -1;
            for (int i = 0; i <= deg_o - j; i++) {
                if (std::abs(x[idx(i)]) < xmin) {
                    xmin = std::abs(x[idx(i)]);
                    k = i;
                }
                if (x[idx(i)] != 0.0) y[idx(i)] = (y[idx(i)] - cof[idx(j)]) / x[idx(i)];
            }
            for (int i = k + 1; i <= deg_o - j; i++) {
                if (i == 0) continue;
                y[idx(i - 1)] = y[idx(i)];
                x[idx(i - 1)] = x[idx(i)];
            }
        }
        return cof;
    }

    void poly_matrix(Matrix<Poly>& m) const {
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) m[idx(i)][idx(j)] = match(m[idx(i)][idx(j)]);
    }

    [[noreturn]] void no_pivot(double smallest) const {
        char text[32];
        std::snprintf(text, sizeof text, "%e", smallest);
        fail(std::string("Gaussian elimination fails during setup of CPL: all matrix elements are "
                         "less than ") +
             text + ", check the model parameters");
    }

    // Gaussian_Elimination2 of misc.c, type -1: inverts the left half of A.
    // 47 looks for a pivot in 2 dim rows of its file-scope array. The rows
    // past dim are zero, unless a device of higher dimension was set up before.
    void invert() {
        const int cols = 2 * dim;
        for (int i = 0; i < dim; i++) {
            int imax = i;
            double max = std::abs(A[idx(i)][idx(i)]);
            for (int j = i + 1; j < dim; j++)
                if (std::abs(A[idx(j)][idx(i)]) > max) {
                    imax = j;
                    max = std::abs(A[idx(j)][idx(i)]);
                }
            if (max < 1.0e-88) no_pivot(1.0e-88);
            if (imax != i)
                for (int k = i; k < cols; k++) std::swap(A[idx(i)][idx(k)], A[idx(imax)][idx(k)]);

            double f = 1.0 / A[idx(i)][idx(i)];
            A[idx(i)][idx(i)] = 1.0;
            for (int j = i + 1; j < cols; j++) A[idx(i)][idx(j)] *= f;
            for (int j = 0; j < dim; j++) {
                if (i == j) continue;
                f = A[idx(j)][idx(i)];
                A[idx(j)][idx(i)] = 0.0;
                for (int k = i + 1; k < cols; k++) A[idx(j)][idx(k)] -= f * A[idx(i)][idx(k)];
            }
        }
    }

    void eval_Si_Si_1(double y) {
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) {
                double& s = Si_1[idx(i)][idx(j)];
                s = 0.0;
                for (int k = 0; k < dim; k++)
                    s += Sv_1[idx(i)][idx(k)] *
                         (y * R_m[idx(k)][idx(j)] + Scaling_F * L_m[idx(k)][idx(j)]);
            }
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) Si_1[idx(i)][idx(j)] /= std::sqrt(D[idx(i)]);

        for (int i = 0; i < dim; i++) {
            for (int j = 0; j < dim; j++) A[idx(i)][idx(j)] = Si_1[idx(i)][idx(j)];
            for (int j = dim; j < 2 * dim; j++) A[idx(i)][idx(j)] = 0.0;
            A[idx(i)][idx(i + dim)] = 1.0;
        }
        invert();
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) Si[idx(i)][idx(j)] = A[idx(i)][idx(j + dim)];
    }

    // out = a * b
    void multiply(const Square& a, const Square& b, Square& out) const {
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) {
                double s = 0.0;
                for (int k = 0; k < dim; k++) s += a[idx(i)][idx(k)] * b[idx(k)][idx(j)];
                out[idx(i)][idx(j)] = s;
            }
    }

    void loop_ZY(double y) {
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++)
                ZY[idx(i)][idx(j)] = Scaling_F * C_m[idx(i)][idx(j)] + G_m[idx(i)][idx(j)] * y;
        diag();
        double fmin = D[0];
        for (int i = 1; i < dim; i++)
            if (D[idx(i)] < fmin) fmin = D[idx(i)];
        if (fmin < 0)
            fail("The capacitance matrix of the multiconductor system is not positive definite.");
        fmin = std::sqrt(fmin);
        const double fmin1 = 1 / fmin;
        for (int i = 0; i < dim; i++) D[idx(i)] = std::sqrt(D[idx(i)]);
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) {
                Y5[idx(i)][idx(j)] = D[idx(i)] * Sv[idx(j)][idx(i)];
                Y5_1[idx(i)][idx(j)] = Sv[idx(j)][idx(i)] / D[idx(i)];
            }
        multiply(Sv, Y5, Sv_1);
        Y5 = Sv_1;
        multiply(Sv, Y5_1, Sv_1);
        Y5_1 = Sv_1;

        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) {
                double s = 0.0;
                for (int k = 0; k < dim; k++)
                    s += (Scaling_F * L_m[idx(i)][idx(k)] + R_m[idx(i)][idx(k)] * y) *
                         Y5[idx(k)][idx(j)];
                ZY[idx(i)][idx(j)] = s;
            }
        multiply(Y5, ZY, Sv_1);
        ZY = Sv_1;
        diag();

        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) {
                double s = 0.0;
                for (int k = 0; k < dim; k++) s += Sv[idx(k)][idx(i)] * Y5[idx(k)][idx(j)];
                Sv_1[idx(i)][idx(j)] = s * fmin1;
            }
        multiply(Y5_1, Sv, ZY);
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) Sv[idx(i)][idx(j)] = ZY[idx(i)][idx(j)] *= fmin;
    }

    void eval_frequency() {
        double min = D[0];
        for (int i = 1; i < dim; i++)
            if (D[idx(i)] < min) min = D[idx(i)];
        if (min <= 0) fail("A mode frequency is not positive.");
        Scaling_F2 = 1.0 / min;
        Scaling_F = std::sqrt(Scaling_F2);
        min = length * 8.0;
        frequency[0] = 0.0;
        for (int i = 1; i <= deg_o; i++) frequency[idx(i)] = frequency[idx(i - 1)] + min;
        for (int i = 0; i < dim; i++) D[idx(i)] *= Scaling_F2;
    }

    void store(int ind) {
        for (int i = 0; i < dim; i++) {
            for (int j = 0; j < dim; j++) {
                Sip[idx(i)][idx(j)][idx(ind)] = Si[idx(i)][idx(j)];
                Si_1p[idx(i)][idx(j)][idx(ind)] = Si_1[idx(i)][idx(j)];
                Sv_1p[idx(i)][idx(j)][idx(ind)] = Sv_1[idx(i)][idx(j)];
            }
            W[idx(i)][idx(ind)] = D[idx(i)];
        }
    }

    void store_SiSv_1(int ind) {
        Square product;
        multiply(Si, Sv_1, product);
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) SiSv_1[idx(i)][idx(j)][idx(ind)] = product[idx(i)][idx(j)];
    }

    // Replaces the approximation `p` = 1 + b1 y + ... by its poles and
    // residues: c1..c3, x1..x3, and 2 for a conjugate pair or 1.
    void pade_out(double a_b, Poly& p) const {
        double c1, c2, c3, x1, x2, x3;
        const int rtv = Pade_apx(a_b, p, &c1, &c2, &c3, &x1, &x2, &x3);
        p[0] = c1;
        p[1] = c2;
        p[2] = c3;
        p[3] = x1;
        p[4] = x2;
        p[5] = x3;
        p[6] = rtv;
    }

    void generate_out() {
        const auto g = [&](int i) { return G_m[idx(i)][idx(i)]; };
        const auto r = [&](int i) { return R_m[idx(i)][idx(i)]; };
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) {
                Poly& p = SiSv_1[idx(i)][idx(j)];
                Single_Out& out = SIV[idx(i)][idx(j)];
                const double C = out.C_0 = p[0];
                if (C == 0.0) continue;
                for (double& b : p) b /= C;
                pade_out(i == j ? std::sqrt(g(i) / r(i)) / C : 0.0, p);
                out.poly = p;
            }
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++)
                for (int k = 0; k < dim; k++) {
                    const double C = IWI[idx(i)][idx(j)].C_0[idx(k)];
                    if (C == 0.0) continue;
                    pade_out(i == j && k == i ? std::exp(-std::sqrt(g(i) * r(i)) * length) / C
                                              : 0.0,
                             IWI[idx(i)][idx(j)].poly[idx(k)]);
                }
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++)
                for (int k = 0; k < dim; k++) {
                    const double C = IWV[idx(i)][idx(j)].C_0[idx(k)];
                    if (C == 0.0) continue;
                    pade_out(i == j && k == i ? std::sqrt(g(i) / r(i)) *
                                                    std::exp(-std::sqrt(g(i) * r(i)) * length) / C
                                              : 0.0,
                             IWV[idx(i)][idx(j)].poly[idx(k)]);
                }
    }

    // mult_p: p1 * p2 up to the power deg_o.
    static Poly mult_p(const Poly& p1, const Poly& p2) {
        Poly p3{};
        for (int i = 0; i <= deg_o; i++)
            for (int j = i, k = 0; k <= deg_o; j++, k++) {
                if (j > deg_o) break;
                p3[idx(j)] += p1[idx(i)] * p2[idx(k)];
            }
        return p3;
    }

    // matrix_p_mult: Sip * W * b, one polynomial for each mode.
    void matrix_p_mult(const Matrix<Poly>& b, Matrix<Mult_Out>& x) const {
        Matrix<Poly> t;
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++)
                t[idx(i)][idx(j)] = mult_p(b[idx(i)][idx(j)], W[idx(i)]);
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++)
                for (int k = 0; k < dim; k++) {
                    Poly& p = x[idx(i)][idx(j)].poly[idx(k)];
                    p = mult_p(Sip[idx(i)][idx(k)], t[idx(k)][idx(j)]);
                    const double t1 = x[idx(i)][idx(j)].C_0[idx(k)] = p[0];
                    if (t1 != 0.0) {
                        p[0] = 1.0;
                        for (int l = 1; l <= deg_o; l++) p[idx(l)] /= t1;
                    }
                }
    }

    // approx_mode: replaces the square of the propagation constant by the
    // attenuation and returns the delay. Elements 6 and 7 of `b` stay.
    double approx_mode(Poly& b) const {
        std::array<double, 6> a{};
        const double w0 = b[0];
        const double w1 = b[1] / w0;
        const double w2 = b[2] / w0;
        const double w3 = b[3] / w0;
        const double w4 = b[4] / w0;
        const double w5 = b[5] / w0;

        const double y1 = 0.5 * w1;
        const double y2 = w2 - y1 * y1;
        const double y3 = 3 * w3 - 3.0 * y1 * y2;
        const double y4 = 12.0 * w4 - 3.0 * y2 * y2 - 4.0 * y1 * y3;
        const double y5 = 60.0 * w5 - 5.0 * y1 * y4 - 10.0 * y2 * y3;
        const double y6 = -10.0 * y3 * y3 - 15.0 * y2 * y4 - 6.0 * y1 * y5;

        const double delay = std::sqrt(w0) * length / Scaling_F;
        const double atten = std::exp(-delay * y1);

        a[1] = y2 / 2.0;
        a[2] = y3 / 6.0;
        a[3] = y4 / 24.0;
        a[4] = y5 / 120.0;
        a[5] = y6 / 720.0;
        for (int i = 1; i <= 5; i++) a[idx(i)] *= -delay;

        b[0] = 1.0;
        b[1] = a[1];
        for (int i = 2; i <= 5; i++) {
            b[idx(i)] = 0.0;
            for (int j = 1; j <= i; j++) b[idx(i)] += j * a[idx(j)] * b[idx(i - j)];
            b[idx(i)] = b[idx(i)] / static_cast<double>(i);
        }
        for (int i = 0; i <= 5; i++) b[idx(i)] *= atten;
        return delay;
    }

    static void get_c(double q1, double q2, double q3, double p1, double p2, double a, double b,
                      double* cr, double* ci) {
        double d, n;
        d = (3.0 * (a * a - b * b) + 2.0 * p1 * a + p2) *
            (3.0 * (a * a - b * b) + 2.0 * p1 * a + p2);
        d += (6.0 * a * b + 2.0 * p1 * b) * (6.0 * a * b + 2.0 * p1 * b);
        n = -(q1 * (a * a - b * b) + q2 * a + q3) * (6.0 * a * b + 2.0 * p1 * b);
        n += (2.0 * q1 * a * b + q2 * b) * (3.0 * (a * a - b * b) + 2.0 * p1 * a + p2);
        *ci = n / d;
        n = (3.0 * (a * a - b * b) + 2.0 * p1 * a + p2) * (q1 * (a * a - b * b) + q2 * a + q3);
        n += (6.0 * a * b + 2.0 * p1 * b) * (2.0 * q1 * a * b + q2 * b);
        *cr = n / d;
    }

    // Pade_apx: b0 + b1 y + ... = 1 + c1/(s - x1) + c2/(s - x2) + c3/(s - x3)
    // with y = 1/s and b0 = 1.
    int Pade_apx(double a_b, const Poly& b, double* c1, double* c2, double* c3, double* x1,
                 double* x2, double* x3) const {
        double at[3][4] = {{1.0 - a_b, b[1], b[2], -b[3]},
                           {b[1], b[2], b[3], -b[4]},
                           {b[2], b[3], b[4], -b[5]}};
        solve3(at);
        const double p3 = at[0][3];
        const double p2 = at[1][3];
        const double p1 = at[2][3];
        const double q1 = p1 + b[1];
        const double q2 = b[1] * p1 + p2 + b[2];
        const double q3 = p3 * a_b;

        const bool pair = find_roots(p1, p2, p3, x1, x2, x3);
        *c1 = eval2(q1 - p1, q2 - p2, q3 - p3, *x1) / eval2(3.0, 2.0 * p1, p2, *x1);
        if (pair) {
            get_c(q1 - p1, q2 - p2, q3 - p3, p1, p2, *x2, *x3, c2, c3);
            return 2;
        }
        *c2 = eval2(q1 - p1, q2 - p2, q3 - p3, *x2) / eval2(3.0, 2.0 * p1, p2, *x2);
        *c3 = eval2(q1 - p1, q2 - p2, q3 - p3, *x3) / eval2(3.0, 2.0 * p1, p2, *x3);
        return 1;
    }

    // Gaussian_Elimination of mult.c
    void solve3(double (&at)[3][4]) const {
        constexpr int n = 3;
        for (int i = 0; i < n; i++) {
            int imax = i;
            double max = std::abs(at[i][i]);
            for (int j = i + 1; j < n; j++)
                if (std::abs(at[j][i]) > max) {
                    imax = j;
                    max = std::abs(at[j][i]);
                }
            if (max < 1e-28) no_pivot(1e-28);
            if (imax != i)
                for (int k = i; k <= n; k++) std::swap(at[i][k], at[imax][k]);
            double f = 1.0 / at[i][i];
            at[i][i] = 1.0;
            for (int j = i + 1; j <= n; j++) at[i][j] *= f;
            for (int j = 0; j < n; j++) {
                if (i == j) continue;
                f = at[j][i];
                at[j][i] = 0.0;
                for (int k = i + 1; k <= n; k++) at[j][k] -= f * at[i][k];
            }
        }
    }

    static double root3(double a1, double a2, double a3, double x) {
        const double t1 = x * (x * (x + a1) + a2) + a3;
        const double t2 = x * (2.0 * a1 + 3.0 * x) + a2;
        return (x - t1 / t2);
    }

    // The roots of x^3 + a1 x^2 + a2 x + a3. Returns true for a conjugate
    // pair x2 +- j x3.
    static bool find_roots(double a1, double a2, double a3, double* x1, double* x2, double* x3) {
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

        *x1 = x;
        const double b = a1 + x;
        const double c = -a3 / x;
        t = b * b - 4.0 * c;
        if (t < 0) {
            *x3 = 0.5 * std::sqrt(-t);
            *x2 = -0.5 * b;
            return true;
        }
        t = std::sqrt(t);
        *x2 = t = b >= 0.0 ? -0.5 * (b + t) : -0.5 * (b - t);
        *x3 = c / t;
        return false;
    }

    // ---- diag.c: Jacobi's method for the eigenvalues D and the vectors Sv
    // of the symmetric matrix in the upper triangle of ZY ----

    struct Max {
        int row, col;
        double value;
    };
    std::vector<Max> rows;  // the largest entry of each row, largest first

    static int scaled(double v) {
        v *= 1e7;
        return v >= INT_MIN && v <= INT_MAX ? static_cast<int>(v) : INT_MIN;
    }

    // The largest entry of row i to the right of the diagonal.
    Max row_max(int i) const {
        int m = i + 1;
        double mv = std::abs(ZY[idx(i)][idx(m)]);
        for (int j = m + 1; j < dim; j++)
            if (scaled(std::abs(ZY[idx(i)][idx(j)])) > scaled(mv)) {
                mv = std::abs(ZY[idx(i)][idx(j)]);
                m = j;
            }
        return {i, m, mv};
    }
    void insert(const Max& e) {
        auto it = rows.begin();
        while (it != rows.end() && !(it->value < e.value)) ++it;
        rows.insert(it, e);
    }
    void replace_row(int i) {
        const Max e = row_max(i);
        rows.erase(std::find_if(rows.begin(), rows.end(), [&](const Max& r) { return r.row == i; }));
        insert(e);
    }

    void diag() {
        double fmin, fmax;
        fmin = fmax = std::abs(ZY[0][0]);
        for (int i = 0; i < dim; i++)
            for (int j = i; j < dim; j++) {
                const double v = std::abs(ZY[idx(i)][idx(j)]);
                if (v > fmax)
                    fmax = v;
                else if (v < fmin)
                    fmin = v;
            }
        fmin = 2.0 / (fmin + fmax);
        for (int i = 0; i < dim; i++)
            for (int j = i; j < dim; j++) ZY[idx(i)][idx(j)] *= fmin;
        for (int i = 0; i < dim; i++)
            for (int j = 0; j < dim; j++) Sv[idx(i)][idx(j)] = i == j ? 1.0 : 0.0;

        rows.clear();
        for (int i = 0; i < dim - 1; i++) insert(row_max(i));
        while (!rows.empty() && rows.front().value > 1.0e-8) {
            const int p = rows.front().row;
            const int q = rows.front().col;
            rotate(p, q);
            replace_row(p);
            if (q + 1 != dim) replace_row(q);
        }
        for (int i = 0; i < dim; i++) D[idx(i)] = ZY[idx(i)][idx(i)] / fmin;
    }

    void rotate(int p, int q) {
        Row t{}, r{};
        const auto z = [&](int i, int j) -> double& { return ZY[idx(i)][idx(j)]; };
        const double ld = -z(p, q);
        const double mu = 0.5 * (z(p, p) - z(q, q));
        const double ve = std::sqrt(ld * ld + mu * mu);
        const double co = std::sqrt((ve + std::abs(mu)) / (2.0 * ve));
        const double si = std::copysign(1.0, mu) * ld / (2.0 * ve * co);

        for (int j = p + 1; j < dim; j++) t[idx(j)] = z(p, j);
        for (int j = 0; j < p; j++) t[idx(j)] = z(j, p);
        for (int j = p + 1; j < dim; j++) {
            if (j == q) continue;
            z(p, j) = t[idx(j)] * co - (j > q ? z(q, j) : z(j, q)) * si;
        }
        for (int j = q + 1; j < dim; j++) {
            if (j == p) continue;
            z(q, j) = t[idx(j)] * si + z(q, j) * co;
        }
        for (int j = 0; j < p; j++) {
            if (j == q) continue;
            z(j, p) = t[idx(j)] * co - z(j, q) * si;
        }
        for (int j = 0; j < q; j++) {
            if (j == p) continue;
            z(j, q) = t[idx(j)] * si + z(j, q) * co;
        }
        const double pp = z(p, p);
        z(p, p) = pp * co * co + z(q, q) * si * si - 2.0 * z(p, q) * si * co;
        z(q, q) = pp * si * si + z(q, q) * co * co + 2.0 * z(p, q) * si * co;
        z(p, q) = 0.0;

        for (int j = 0; j < dim; j++) {
            t[idx(j)] = Sv[idx(j)][idx(p)];
            r[idx(j)] = Sv[idx(j)][idx(q)];
        }
        for (int j = 0; j < dim; j++) {
            Sv[idx(j)][idx(p)] = t[idx(j)] * co - r[idx(j)] * si;
            Sv[idx(j)][idx(q)] = t[idx(j)] * si + r[idx(j)] * co;
        }
    }
};

CplLine::CplLine(std::string name, std::vector<int32_t> pos, std::vector<int32_t> neg,
                 bool length_given, double length, std::shared_ptr<const CplModel> model)
    : Device(std::move(name)), dim_(static_cast<int>(pos.size())), pos_(std::move(pos)),
      neg_(std::move(neg)), length_(length), model_(std::move(model)) {
    const auto missing = [&](const char* what) {
        throw ParseError("model " + model_->name + ": lossy line " + what);
    };
    if (model_->r.empty()) missing("series resistance not given");
    if (model_->g.empty()) missing("parallel conductance not given");
    if (model_->l.empty()) missing("series inductance not given");
    if (model_->c.empty()) missing("parallel capacitance not given");
    if (!model_->length_given) missing("length must be given");
    if (!length_given) length_ = model_->length;

    // 47 indexes past the end of its arrays in these cases.
    if (dim_ < 1 || dim_ > max_dimension || neg_.size() != pos_.size())
        throw ParseError(this->name() + ": a CPL device has 1 to " +
                         std::to_string(max_dimension) + " lines");
    const auto entries = static_cast<std::size_t>(dim_ * (dim_ + 1) / 2);
    const auto check = [&](const std::vector<double>& values, const char* what) {
        if (values.size() < entries)
            throw ParseError(this->name() + ": model " + model_->name + ": " + what + " has " +
                             std::to_string(values.size()) + " values, " + std::to_string(dim_) +
                             " lines need " + std::to_string(entries));
    };
    check(model_->r, "R");
    check(model_->l, "L");
    check(model_->g, "G");
    check(model_->c, "C");

    // ReadCpL
    auto setup = std::make_unique<Setup>(Setup{this->name(), dim_, length_});
    std::size_t counter = 0;
    for (std::size_t i = 0; i < pos_.size(); i++)
        for (std::size_t j = i; j < pos_.size(); j++, counter++) {
            const double f = model_->r[counter];
            setup->R_m[i][j] = setup->R_m[j][i] = f > 1.0e-4 ? f : 1.0e-4;
            setup->G_m[i][j] = setup->G_m[j][i] = model_->g[counter];
            setup->L_m[i][j] = setup->L_m[j][i] = model_->l[counter];
            setup->C_m[i][j] = setup->C_m[j][i] = model_->c[counter];
        }
    setup->run();

    const auto transfer = [&](double c_0, const Setup::Poly& p) {
        Transfer t;
        if (c_0 == 0.0) {
            complete_ = false;
            return t;
        }
        t.aten = c_0;
        t.pair = static_cast<int>(p[6] - 1.0) != 0;
        for (std::size_t k = 0; k < 3; k++) {
            t.c[k] = p[k] * c_0;
            t.x[k] = p[3 + k];
        }
        t.sum = t.pair ? t.c[0] + 2.0 * t.c[1] : t.c[0] + t.c[1] + t.c[2];
        return t;
    };
    for (std::size_t i = 0; i < pos_.size(); i++) {
        dc_resistance_[i] = setup->R_m[i][i] * length_;
        taul_[i] = setup->TAU[i] * 1.0e+12;
        for (std::size_t j = 0; j < pos_.size(); j++) {
            h1_.push_back(transfer(setup->SIV[i][j].C_0, setup->SIV[i][j].poly));
            for (std::size_t k = 0; k < pos_.size(); k++) {
                h2_.push_back(transfer(setup->IWI[i][j].C_0[k], setup->IWI[i][j].poly[k]));
                h3_.push_back(transfer(setup->IWV[i][j].C_0[k], setup->IWV[i][j].poly[k]));
            }
        }
    }
    reset();
}

std::vector<int32_t> CplLine::external_nodes() const {
    std::vector<int32_t> nodes = pos_;
    nodes.insert(nodes.end(), neg_.begin(), neg_.end());
    return nodes;
}

void CplLine::reset() {
    State s;
    s.h1.resize(h1_.size());
    s.h2.resize(h2_.size());
    s.h3.resize(h3_.size());
    s.h1e.resize(h1_.size());
    cp_ = cp2_ = s;
    dc1_ = dc2_ = dc_i1_ = dc_i2_ = Row{};
    node_v_i_ = node_v_o_ = node_dv_i_ = node_dv_o_ = Row{};
    history_.clear();
    base_ = 0;
}

void CplLine::start_transient() {
    if (!complete_)
        throw ParseError("Error in CPL " + name() +
                         ": Forbidden combination of model parameters! A pair of lines without any "
                         "coupling has no transfer function");
    for (int m = 0; m < dim_; m++)
        if (taul_[static_cast<std::size_t>(m)] < 0.0)
            throw ParseError(name() + ": a CPL line needs a positive length");
    reset();
}

const char* CplLine::no_ac_load_reason() const {
    return "a CPL line has no small-signal model: ngspice 47 has no AC load for it";
}

void CplLine::assign_branch_index(int32_t& next) {
    ibr1_.clear();
    ibr2_.clear();
    for (int m = 0; m < dim_; m++) ibr1_.push_back(next++);
    for (int m = 0; m < dim_; m++) ibr2_.push_back(next++);
}

std::vector<std::pair<std::string, int32_t>> CplLine::published_port_currents() const {
    std::vector<std::pair<std::string, int32_t>> ports;
    for (std::size_t m = 0; m < ibr1_.size(); m++)
        ports.emplace_back("#branch1_" + std::to_string(m), ibr1_[m]);
    for (std::size_t m = 0; m < ibr2_.size(); m++)
        ports.emplace_back("#branch2_" + std::to_string(m), ibr2_[m]);
    return ports;
}

std::vector<std::string> CplLine::output_currents() const {
    std::vector<std::string> names;
    for (const char* end : {"#branch1_", "#branch2_"})
        for (int m = 0; m < dim_; m++) names.push_back(branch_current_key(end + std::to_string(m)));
    return names;
}

void CplLine::stamp_pattern(SparsityBuilder& builder) const {
    for (std::size_t m = 0; m < pos_.size(); m++) {
        stamp_if_not_ground(builder, ibr1_[m], ibr1_[m]);
        stamp_if_not_ground(builder, ibr2_[m], ibr2_[m]);
        stamp_if_not_ground(builder, pos_[m], ibr1_[m]);
        stamp_if_not_ground(builder, neg_[m], ibr2_[m]);
        stamp_if_not_ground(builder, pos_[m], pos_[m]);
        stamp_if_not_ground(builder, neg_[m], neg_[m]);
        stamp_if_not_ground(builder, neg_[m], pos_[m]);
        stamp_if_not_ground(builder, pos_[m], neg_[m]);
        for (std::size_t p = 0; p < pos_.size(); p++) {
            stamp_if_not_ground(builder, ibr1_[m], pos_[p]);
            stamp_if_not_ground(builder, ibr2_[m], neg_[p]);
            stamp_if_not_ground(builder, ibr1_[m], neg_[p]);
            stamp_if_not_ground(builder, ibr2_[m], pos_[p]);
            stamp_if_not_ground(builder, ibr1_[m], ibr2_[p]);
            stamp_if_not_ground(builder, ibr2_[m], ibr1_[p]);
        }
    }
}

void CplLine::assign_offsets(const SparsityPattern& pattern) {
    const auto line = [&](std::vector<MatrixOffset>& out, const std::vector<int32_t>& row,
                          const std::vector<int32_t>& col) {
        out.clear();
        for (std::size_t m = 0; m < row.size(); m++)
            out.push_back(offset_if_not_ground(pattern, row[m], col[m]));
    };
    const auto all = [&](std::vector<MatrixOffset>& out, const std::vector<int32_t>& row,
                         const std::vector<int32_t>& col) {
        out.clear();
        for (const int32_t r : row)
            for (const int32_t c : col) out.push_back(offset_if_not_ground(pattern, r, c));
    };
    line(ibr1_ibr1_, ibr1_, ibr1_);
    line(ibr2_ibr2_, ibr2_, ibr2_);
    line(pos_ibr1_, pos_, ibr1_);
    line(neg_ibr2_, neg_, ibr2_);
    line(pos_pos_, pos_, pos_);
    line(neg_neg_, neg_, neg_);
    line(neg_pos_, neg_, pos_);
    line(pos_neg_, pos_, neg_);
    all(ibr1_pos_, ibr1_, pos_);
    all(ibr2_neg_, ibr2_, neg_);
    all(ibr1_neg_, ibr1_, neg_);
    all(ibr2_pos_, ibr2_, pos_);
    all(ibr1_ibr2_, ibr1_, ibr2_);
    all(ibr2_ibr1_, ibr2_, ibr1_);
}

// ---------------------------------------------------------------------------
// CPLload (cplload.c). It runs two loops over the instances: the first adds
// the last accepted point to the history, the second stamps the lines. Both
// only touch entries of the device, so one evaluate() does both.
// ---------------------------------------------------------------------------

void CplLine::evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                       std::span<double> rhs) {
    const IntegratorCtx& ctx = *tls_integrator_ctx;
    const double h = ctx.delta;
    const double h1 = 0.5 * h;
    const double hf = h * 1e12;
    const auto n = static_cast<std::size_t>(dim_);
    const double gmin = 0.1 * ctx.options->gmin;

    for (std::size_t m = 0; m < n; m++) {
        add_if_valid(mat, pos_pos_[m], gmin);
        add_if_valid(mat, neg_neg_[m], gmin);
        add_if_valid(mat, neg_pos_[m], gmin);
        add_if_valid(mat, pos_neg_[m], gmin);
    }

    if ((ctx.mode & MODEDC_BIT) != 0) {
        for (std::size_t m = 0; m < n; m++) {
            const std::size_t mm = m * n + m;
            add_if_valid(mat, pos_ibr1_[m], 1.0);
            add_if_valid(mat, neg_ibr2_[m], 1.0);
            add_if_valid(mat, ibr1_ibr1_[m], 1.0);
            add_if_valid(mat, ibr1_ibr2_[mm], 1.0);
            add_if_valid(mat, ibr2_pos_[mm], 1.0);
            add_if_valid(mat, ibr2_neg_[mm], -1.0);
            add_if_valid(mat, ibr2_ibr1_[mm], -dc_resistance_[m]);
        }
        return;
    }

    double mintaul = 123456789.0;
    for (std::size_t m = 0; m < n; m++)
        if (mintaul > taul_[m]) mintaul = taul_[m];
    if (mintaul < hf) ctx.max_step = 0.9 * mintaul * 1e-12;

    // 47 keeps the time in an int, which overflows after 2.1 ms.
    const auto time2 = static_cast<int64_t>(ctx.current_time * 1e12);
    auto time = static_cast<int64_t>((ctx.current_time - ctx.delta) * 1e12);
    const auto at = [&](int32_t i) { return i >= 0 ? voltages[static_cast<std::size_t>(i)] : 0.0; };

    if (history_.empty()) {
        start(voltages);
    } else {
        const Point before = history_.back();
        time = std::max(time, before.time);
        if (time > before.time) {
            copy_state(cp_, cp2_);
            Point& now = history_.emplace_back();
            now.time = time;
            const auto delta = static_cast<double>(time - before.time);
            for (std::size_t m = 0; m < n; m++) {
                now.v_i[m] = at(pos_[m]);
                now.v_o[m] = at(neg_[m]);
                now.i_i[m] = at(ibr1_[m]);
                now.i_o[m] = at(ibr2_[m]);
                node_v_i_[m] = now.v_i[m];
                node_dv_i_[m] = (now.v_i[m] - before.v_i[m]) / delta;
                node_v_o_[m] = now.v_o[m];
                node_dv_o_[m] = (now.v_o[m] - before.v_o[m]) / delta;
            }
            update_cnv(delta);
            if (cp_.ext) update_delayed_cnv(delta);
        }
    }

    // 47 assigns these entries. No other device stamps them, but with two ends
    // on one node some of them are the same entry and the last one counts.
    const auto put = [&](MatrixOffset offset, double value) {
        if (offset >= 0) mat.data()[offset] = value;
    };
    for (std::size_t m = 0; m < n; m++) {
        put(ibr1_ibr1_[m], -1.0);
        put(ibr2_ibr2_[m], -1.0);
    }
    for (std::size_t m = 0; m < n; m++) {
        put(pos_ibr1_[m], 1.0);
        put(neg_ibr2_[m], 1.0);
    }
    for (std::size_t mp = 0; mp < n * n; mp++) {
        put(ibr1_pos_[mp], h1_[mp].aten + h1 * h1_[mp].sum);
        put(ibr2_neg_[mp], h1_[mp].aten + h1 * h1_[mp].sum);
    }

    copy_state(cp2_, cp_);
    Row ff{}, gg{}, ratio{};
    const bool ext = right_consts(cp2_, time, time2, h, h1, ff, gg, ratio);
    for (std::size_t m = 0; m < n; m++) {
        rhs[static_cast<std::size_t>(ibr1_[m])] = ff[m];
        rhs[static_cast<std::size_t>(ibr2_[m])] = gg[m];
    }
    if (!ext) {
        cp_.ext = false;
        return;
    }
    cp2_.ext = true;
    for (std::size_t q = 0; q < n; q++) {
        cp_.ratio[q] = ratio[q];
        if (!(ratio[q] > 0.0)) continue;
        // 47 assigns, so of several delays shorter than the step only the
        // last mode reaches the matrix.
        for (std::size_t mp = 0; mp < n * n; mp++) {
            const Transfer& h3 = h3_[mp * n + q];
            double f = ratio[q] * (h1 * h3.sum + h3.aten);
            put(ibr1_neg_[mp], -f);
            put(ibr2_pos_[mp], -f);
            const Transfer& h2 = h2_[mp * n + q];
            f = ratio[q] * (h1 * h2.sum + h2.aten);
            put(ibr1_ibr2_[mp], -f);
            put(ibr2_ibr1_[mp], -f);
        }
    }
}

// The dc setup of CPLload, at the start of the run.
void CplLine::start(const std::vector<double>& voltages) {
    const auto at = [&](int32_t i) { return i >= 0 ? voltages[static_cast<std::size_t>(i)] : 0.0; };
    for (std::size_t m = 0; m < pos_.size(); m++) {
        node_v_i_[m] = dc1_[m] = at(pos_[m]);
        node_v_o_[m] = dc2_[m] = at(neg_[m]);
        dc_i1_[m] = at(ibr1_[m]);
        dc_i2_[m] = at(ibr2_[m]);
    }
    history_.push_back({0, dc1_, dc2_, dc_i1_, dc_i2_});

    const auto begin = [](Convolution& cnv, const Transfer& h, double dc_i, double dc_o) {
        for (std::size_t k = 0; k < (h.pair ? 1U : 3U); k++) {
            cnv.i[k] = -dc_i * h.c[k] / h.x[k];
            cnv.o[k] = -dc_o * h.c[k] / h.x[k];
        }
        if (!h.pair) return;
        double a, b;
        div_c(h.c[1], h.c[2], h.x[1], h.x[2], &a, &b);
        cnv.i[1] = -dc_i * a;
        cnv.o[1] = -dc_o * a;
        cnv.i[2] = -dc_i * b;
        cnv.o[2] = -dc_o * b;
    };
    // 47 starts the h2 convolutions, and the currents before time 0, at zero,
    // so lines that carry a DC current leave the operating point without any
    // change of their sources. This is not copied.
    for (int i = 0; i < dim_; i++)
        for (int j = 0; j < dim_; j++) {
            const auto jj = static_cast<std::size_t>(j);
            begin(cp_.h1[at2(i, j)], h1_[at2(i, j)], dc1_[jj], dc2_[jj]);
            for (int l = 0; l < dim_; l++) {
                begin(cp_.h2[at3(i, j, l)], h2_[at3(i, j, l)], dc_i1_[jj], dc_i2_[jj]);
                begin(cp_.h3[at3(i, j, l)], h3_[at3(i, j, l)], dc1_[jj], dc2_[jj]);
            }
        }
}

// copy_cp
void CplLine::copy_state(State& to, const State& from) {
    int64_t head = to.vi_head;
    while (point(head).time < point(from.vi_head).time) ++head;
    to = from;
    to.vi_head = head;
    while (base_ < std::min(cp_.vi_head, cp2_.vi_head)) {
        history_.pop_front();
        ++base_;
    }
}

void CplLine::update_cnv(double h) {
    for (int j = 0; j < dim_; j++)
        for (int k = 0; k < dim_; k++) {
            const auto kk = static_cast<std::size_t>(k);
            const double ai = node_v_i_[kk];
            const double ao = node_v_o_[kk];
            double bi = node_dv_i_[kk];
            double bo = node_dv_o_[kk];
            const Transfer& tms = h1_[at2(j, k)];
            Convolution& cnv = cp_.h1[at2(j, k)];
            const std::array<double, 3>& h1e = cp_.h1e[at2(j, k)];
            const auto real_pole = [&](std::size_t i) {
                const double e = h1e[i];
                const double t = tms.c[i] / tms.x[i];
                bi *= t;
                bo *= t;
                cnv.i[i] = (cnv.i[i] - bi * h) * e + (e - 1.0) * (ai * t + 1.0e+12 * bi / tms.x[i]);
                cnv.o[i] = (cnv.o[i] - bo * h) * e + (e - 1.0) * (ao * t + 1.0e+12 * bo / tms.x[i]);
            };
            if (!tms.pair) {
                for (std::size_t i = 0; i < 3; i++) real_pole(i);
                continue;
            }
            // update_cnv_a
            const double hs = h * 0.5e-12;
            const double pi = ai - bi * h;
            const double po = ao - bo * h;
            double a, b, a1, b1;
            mult_c(tms.c[1], tms.c[2], h1e[1], h1e[2], &a1, &b1);
            mult_c(cnv.i[1], cnv.i[2], h1e[1], h1e[2], &a, &b);
            cnv.i[1] = a + hs * (a1 * pi + ai * tms.c[1]);
            cnv.i[2] = b + hs * (b1 * pi + ai * tms.c[2]);
            mult_c(cnv.o[1], cnv.o[2], h1e[1], h1e[2], &a, &b);
            cnv.o[1] = a + hs * (a1 * po + ao * tms.c[1]);
            cnv.o[2] = b + hs * (b1 * po + ao * tms.c[2]);
            real_pole(0);
        }
}

void CplLine::update_delayed_cnv(double h) {
    h *= 0.5e-12;
    const Point& vi = history_.back();
    for (int k = 0; k < dim_; k++) {
        const double ratio = cp_.ratio[static_cast<std::size_t>(k)];
        if (!(ratio > 0.0)) continue;
        for (int i = 0; i < dim_; i++)
            for (int j = 0; j < dim_; j++) {
                const auto jj = static_cast<std::size_t>(j);
                const auto add = [&](Convolution& cnv, const Transfer& tms, double in, double out) {
                    double f = h * ratio * in;
                    for (std::size_t p = 0; p < 3; p++) cnv.i[p] += f * tms.c[p];
                    f = h * ratio * out;
                    for (std::size_t p = 0; p < 3; p++) cnv.o[p] += f * tms.c[p];
                };
                add(cp_.h3[at3(i, j, k)], h3_[at3(i, j, k)], vi.v_i[jj], vi.v_o[jj]);
                add(cp_.h2[at3(i, j, k)], h2_[at3(i, j, k)], vi.i_i[jj], vi.i_o[jj]);
            }
    }
}

// get_pvs_vi: the history one delay of each mode before t1 and t2. Returns
// true when a second point lies after t1; ratio is then its position in the
// step, and the part that depends on the solution at t2 goes into the matrix.
bool CplLine::delayed_values(int64_t t1, int64_t t2, State& cp, Delayed& d, Row& ratio) const {
    const auto n = static_cast<std::size_t>(dim_);
    const auto start_time = static_cast<double>(t1);
    Row ta{}, tb{};
    std::size_t mini = n;
    double minta = HUGE_VAL;
    for (std::size_t i = 0; i < n; i++) {
        ta[i] = static_cast<double>(t1) - taul_[i];
        tb[i] = static_cast<double>(t2) - taul_[i];
        if (ta[i] < minta) {
            minta = ta[i];
            mini = i;
        }
    }

    // Past the last point, which only a delay that is not a number asks for,
    // 47 follows a null pointer. The values become NaN here.
    Point none;
    none.v_i.fill(NAN);
    none.v_o.fill(NAN);
    none.i_i.fill(NAN);
    none.i_o.fill(NAN);
    const auto item = [&](int64_t k) -> const Point& { return k > tail() ? none : point(k); };

    bool ext = false;
    for (std::size_t i = 0; i < n; i++) {
        const auto between = [&](const Point& p, const Point& q, double t, Square& v_i, Square& v_o,
                                 Square& i_i, Square& i_o) {
            const double f = (t - static_cast<double>(p.time)) / static_cast<double>(q.time - p.time);
            for (std::size_t j = 0; j < n; j++) {
                v_i[i][j] = p.v_i[j] + f * (q.v_i[j] - p.v_i[j]);
                v_o[i][j] = p.v_o[j] + f * (q.v_o[j] - p.v_o[j]);
                i_i[i][j] = p.i_i[j] + f * (q.i_i[j] - p.i_i[j]);
                i_o[i][j] = p.i_o[j] + f * (q.i_o[j] - p.i_o[j]);
            }
        };
        ratio[i] = 0.0;
        if (tb[i] <= 0) {
            d.v1_i[i] = d.v2_i[i] = dc1_;
            d.v1_o[i] = d.v2_o[i] = dc2_;
            d.i1_i[i] = d.i2_i[i] = dc_i1_;
            d.i1_o[i] = d.i2_o[i] = dc_i2_;
            continue;
        }
        int64_t before = cp.vi_head;
        int64_t after = before + 1;
        if (ta[i] <= 0) {
            d.v1_i[i] = dc1_;
            d.v1_o[i] = dc2_;
            d.i1_i[i] = dc_i1_;
            d.i1_o[i] = dc_i2_;
        } else {
            for (; after <= tail() && static_cast<double>(point(after).time) < ta[i]; ++after)
                before = after;
            between(item(before), item(after), ta[i], d.v1_i, d.v1_o, d.i1_i, d.i1_o);
            if (i == mini) cp.vi_head = before;
        }

        if (tb[i] > start_time) {
            ext = true;
            double f = ratio[i] = (tb[i] - start_time) / static_cast<double>(t2 - t1);
            const Point& p = history_.back();  // the point at t1
            f = 1 - f;
            for (std::size_t j = 0; j < n; j++) {
                d.v2_i[i][j] = p.v_i[j] * f;
                d.v2_o[i][j] = p.v_o[j] * f;
                d.i2_i[i][j] = p.i_i[j] * f;
                d.i2_o[i][j] = p.i_o[j] * f;
            }
        } else {
            for (; after <= tail() && static_cast<double>(point(after).time) < tb[i]; ++after)
                before = after;
            between(item(before), item(after), tb[i], d.v2_i, d.v2_o, d.i2_i, d.i2_o);
        }
    }
    return ext;
}

bool CplLine::right_consts(State& cp, int64_t t, int64_t time, double h, double h1, Row& ff,
                           Row& gg, Row& ratio) {
    const auto n = static_cast<std::size_t>(dim_);
    for (std::size_t j = 0; j < n; j++) {
        ff[j] = 0.0;
        gg[j] = 0.0;
        for (std::size_t k = 0; k < n; k++) {
            const Transfer& tms = h1_[j * n + k];
            const Convolution& cnv = cp.h1[j * n + k];
            std::array<double, 3>& h1e = cp.h1e[j * n + k];
            const double v_i = node_v_i_[k];
            const double v_o = node_v_o_[k];
            if (tms.pair) {
                double er, ei, a, b, a1, b1;
                const double e = h1e[0] = std::exp(tms.x[0] * h);
                exp_c(tms.x[1], tms.x[2], h, &er, &ei);
                h1e[1] = er;
                h1e[2] = ei;
                const double ff1 = tms.c[0] * e * h1;
                ff[j] -= cnv.i[0] * e;
                gg[j] -= cnv.o[0] * e;
                ff[j] -= ff1 * v_i;
                gg[j] -= ff1 * v_o;
                mult_c(tms.c[1], tms.c[2], er, ei, &a1, &b1);
                mult_c(cnv.i[1], cnv.i[2], er, ei, &a, &b);
                ff[j] -= 2.0 * (a1 * h1 * v_i + a);
                mult_c(cnv.o[1], cnv.o[2], er, ei, &a, &b);
                gg[j] -= 2.0 * (a1 * h1 * v_o + a);
            } else {
                double ff1 = 0.0;
                for (std::size_t i = 0; i < 3; i++) {
                    const double e = h1e[i] = std::exp(tms.x[i] * h);
                    ff1 -= tms.c[i] * e;
                    ff[j] -= cnv.i[i] * e;
                    gg[j] -= cnv.o[i] * e;
                }
                ff[j] += ff1 * h1 * v_i;
                gg[j] += ff1 * h1 * v_o;
            }
        }
    }

    Delayed d;
    const bool ext = delayed_values(t, time, cp, d, ratio);

    // The delayed waves: voltages through h3, currents through h2.
    const auto add = [&](std::size_t j, const Transfer& tms, Convolution& cnv, double v1_i,
                         double v2_i, double v1_o, double v2_o) {
        if (tms.pair) {
            double er, ei, a, b, a1, b1;
            exp_c(tms.x[1], tms.x[2], h, &er, &ei);
            const double a2 = h1 * tms.c[1];
            const double b2 = h1 * tms.c[2];
            mult_c(cnv.i[1], cnv.i[2], er, ei, &a, &b);
            mult_c(a2, b2, v1_i * er + v2_i, v1_i * ei, &a1, &b1);
            cnv.i[1] = a + a1;
            cnv.i[2] = b + b1;
            mult_c(cnv.o[1], cnv.o[2], er, ei, &a, &b);
            mult_c(a2, b2, v1_o * er + v2_o, v1_o * ei, &a1, &b1);
            cnv.o[1] = a + a1;
            cnv.o[2] = b + b1;
            const double e = std::exp(tms.x[0] * h);
            cnv.i[0] = cnv.i[0] * e + h1 * tms.c[0] * (v1_i * e + v2_i);
            cnv.o[0] = cnv.o[0] * e + h1 * tms.c[0] * (v1_o * e + v2_o);
            ff[j] += tms.aten * v2_o + cnv.o[0] + 2.0 * cnv.o[1];
            gg[j] += tms.aten * v2_i + cnv.i[0] + 2.0 * cnv.i[1];
        } else {
            for (std::size_t i = 0; i < 3; i++) {
                const double e = std::exp(tms.x[i] * h);
                cnv.i[i] = cnv.i[i] * e + h1 * tms.c[i] * (v1_i * e + v2_i);
                cnv.o[i] = cnv.o[i] * e + h1 * tms.c[i] * (v1_o * e + v2_o);
                ff[j] += cnv.o[i];
                gg[j] += cnv.i[i];
            }
            ff[j] += tms.aten * v2_o;
            gg[j] += tms.aten * v2_i;
        }
    };
    for (std::size_t j = 0; j < n; j++) {
        for (std::size_t k = 0; k < n; k++)
            for (std::size_t l = 0; l < n; l++) {
                const std::size_t jkl = (j * n + k) * n + l;
                add(j, h3_[jkl], cp.h3[jkl], d.v1_i[l][k], d.v2_i[l][k], d.v1_o[l][k],
                    d.v2_o[l][k]);
            }
        for (std::size_t k = 0; k < n; k++)
            for (std::size_t l = 0; l < n; l++) {
                const std::size_t jkl = (j * n + k) * n + l;
                add(j, h2_[jkl], cp.h2[jkl], d.i1_i[l][k], d.i2_i[l][k], d.i1_o[l][k],
                    d.i2_o[l][k]);
            }
    }
    return ext;
}

} // namespace neospice
