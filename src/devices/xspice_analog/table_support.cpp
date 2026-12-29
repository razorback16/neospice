// Translated from ngspice 47 src/xspice/icm/table/support/gettokens.c,
// support/interp.c and mada/eno.c, eno2.c, eno3.c (ENO interpolation from the
// Madagascar project, Copyright 2004 University of Texas at Austin, GPL).
// The arithmetic and its order are those of the C code.
#include "devices/xspice_analog/table_support.hpp"

#include "event/model.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

namespace neospice::xspice_analog::table {

namespace {

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool is_alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
bool is_separator(char c) { return is_space(c) || c == '=' || c == '(' || c == ')' || c == ','; }

}  // namespace

TableFile read_table_file(event::CallContext& ctx, const std::string& filename) {
    // fopen_with_path, then NGSPICE_INPUT_DIR (the same lookup as the other
    // file models).
    std::FILE* opened = ctx.fopen_with_path(filename.c_str(), "r");
    if (!opened && ctx.files().input_dir && !ctx.files().input_dir->empty())
        opened = std::fopen((*ctx.files().input_dir + "/" + filename).c_str(), "r");
    if (!opened) {
        ctx.message_send("cannot open file " + filename);
        ctx.cm_cexit(1);
    }
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> fp(opened, std::fclose);

    struct stat st;
    if (fstat(fileno(fp.get()), &st)) {
        ctx.message_send("cannot get length of file " + filename);
        ctx.cm_cexit(1);
    }
    TableFile file;
    file.length = static_cast<std::size_t>(st.st_size);
    std::string buffer(file.length, '\0');
    const std::size_t read = std::fread(buffer.data(), sizeof(char), file.length, fp.get());
    if (std::ferror(fp.get())) {
        ctx.message_send("Error reading data file " + filename);
        ctx.cm_cexit(1);
    }
    buffer.resize(read);
    file.text.assign(buffer.c_str());  // up to the first NUL
    return file;
}

std::string LineReader::next() {
    std::string line;
    bool is_newline = false;
    while (pos_ < text_.size()) {
        if (!is_newline) {
            if (text_[pos_] == '\n') is_newline = true;
        } else if (text_[pos_] != '\n') {
            break;
        }
        line += text_[pos_++];
    }
    return line;
}

// cnv_get_spice_value (gettokens.c).
int cnv_get_spice_value(const char* str, double* p_value) {
    constexpr std::size_t kLineT = 82;  // typedef char line_t[82]
    char val_str[kLineT];
    char c = ' ';
    std::size_t len = std::strlen(str);
    if (len > sizeof(val_str) - 1) len = sizeof(val_str) - 1;
    std::size_t i;
    for (i = 0; i < len; i++) {
        c = str[i];
        if (is_alpha(c) && (c != 'E') && (c != 'e'))
            break;
        else if (is_space(c))
            break;
        else
            val_str[i] = c;
    }
    val_str[i] = '\0';

    /* Determine the scale factor */
    double scale_factor;
    if ((i >= len) || (!is_alpha(c)))
        scale_factor = 1.0;
    else {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        switch (c) {
        case 't': scale_factor = 1.0e12; break;
        case 'g': scale_factor = 1.0e9; break;
        case 'k': scale_factor = 1.0e3; break;
        case 'u': scale_factor = 1.0e-6; break;
        case 'n': scale_factor = 1.0e-9; break;
        case 'p': scale_factor = 1.0e-12; break;
        case 'f': scale_factor = 1.0e-15; break;
        case 'm': {
            i++;
            if (i >= len) {
                scale_factor = 1.0e-3;
                break;
            }
            char c1 = str[i];
            if (!is_alpha(c1)) {
                scale_factor = 1.0e-3;
                break;
            }
            c1 = static_cast<char>(std::toupper(static_cast<unsigned char>(c1)));
            if (c1 == 'E')
                scale_factor = 1.0e6;
            else if (c1 == 'I')
                scale_factor = 25.4e-6;
            else
                scale_factor = 1.0e-3;
            break;
        }
        default: scale_factor = 1.0;
        }
    }

    double value;
    if (std::sscanf(val_str, "%le", &value) < 1) {
        *p_value = 0.0;
        return -1;
    }
    *p_value = value * scale_factor;
    return 0;
}

// CNVgettok (gettokens.c).
bool cnv_gettok(const char*& s, std::string& token) {
    while (is_separator(*s)) s++;
    token.clear();
    if (*s == '\0') return false;
    while (*s != '\0' && !is_separator(*s)) token += *s++;
    while (is_separator(*s)) s++;
    return true;
}

// findCrossOver (interp.c).
int findCrossOver(const double* arr, int n, double x) {
    int low = 0;
    int high = n; /* 1 more than highest index */

    while (high - low > 1) {
        const int mid = (low + high) / 2;
        if (arr[mid] > x) { /* search lower */
            high = mid;
        } else { /* search higher */
            low = mid;
        }
    }
    return low;
}

double BilinearInterpolation(double x, double y, int xind, int yind, const Table2& td) {
    double V00, V10, V01, V11, Vxyz;

    V00 = td[static_cast<std::size_t>(yind)][static_cast<std::size_t>(xind)];
    V10 = td[static_cast<std::size_t>(yind)][static_cast<std::size_t>(xind + 1)];
    V01 = td[static_cast<std::size_t>(yind + 1)][static_cast<std::size_t>(xind)];
    V11 = td[static_cast<std::size_t>(yind + 1)][static_cast<std::size_t>(xind + 1)];

    Vxyz = V00 * (1 - x) * (1 - y) + V10 * x * (1 - y) + V01 * (1 - x) * y + V11 * x * y;
    return Vxyz;
}

double TrilinearInterpolation(double x, double y, double z, int xind, int yind, int zind,
                              const Table3& td) {
    const auto at = [&](int zi, int yi, int xi) {
        return td[static_cast<std::size_t>(zi)][static_cast<std::size_t>(yi)]
                 [static_cast<std::size_t>(xi)];
    };
    double V000, V100, V010, V001, V101, V011, V110, V111, Vxyz;

    V000 = at(zind, yind, xind);
    V100 = at(zind, yind, xind + 1);
    V010 = at(zind, yind + 1, xind);
    V001 = at(zind + 1, yind, xind);
    V101 = at(zind + 1, yind, xind + 1);
    V011 = at(zind + 1, yind + 1, xind);
    V110 = at(zind, yind + 1, xind + 1);
    V111 = at(zind + 1, yind + 1, xind + 1);

    Vxyz = V000 * (1 - x) * (1 - y) * (1 - z) + V100 * x * (1 - y) * (1 - z) +
           V010 * (1 - x) * y * (1 - z) + V001 * (1 - x) * (1 - y) * z +
           V101 * x * (1 - y) * z + V011 * (1 - x) * y * z + V110 * x * y * (1 - z) +
           V111 * x * y * z;
    return Vxyz;
}

namespace {
template <typename T>
T sf_max(T a, T b) {
    return a < b ? b : a;
}
template <typename T>
T sf_min(T a, T b) {
    return a < b ? a : b;
}
}  // namespace

// ---- eno.c ----

// sf_eno_init allocates diff[i] of n - i values; 47 stops with its message
// when a size is negative. A row of exactly order - 1 values is a zero-size
// allocation there and sf_eno_apply then reads outside it; that case is
// refused too.
static bool check_row(int order, int n, std::string& error) {
    if (n >= order) return true;
    error.clear();
    int index = order - 1;
    if (n + 1 < order) {
        index = n + 1;
        error = "eno.c: illegal allocation(" + std::to_string(n - index) + " X 8 bytes)\n";
    }
    error += "Unable to allocate in sf_eno_init at index " + std::to_string(index) + ".";
    return false;
}

Eno::Eno(int order, int n) : order_(order), n_(n) {
    diff_.resize(static_cast<std::size_t>(order));
    for (int i = 0; i < order; i++) diff_[static_cast<std::size_t>(i)].assign(
        static_cast<std::size_t>(n - i > 0 ? n - i : 0), 0.0);
}

void Eno::set(const double* c) {
    int i, j;
    for (i = 0; i < n_; i++) {
        /* copy the initial data */
        diff_[0][static_cast<std::size_t>(i)] = c[i];
    }
    for (j = 1; j < order_; j++) {
        for (i = 0; i < n_ - j; i++) {
            /* compute difference tables */
            diff_[static_cast<std::size_t>(j)][static_cast<std::size_t>(i)] =
                diff_[static_cast<std::size_t>(j - 1)][static_cast<std::size_t>(i + 1)] -
                diff_[static_cast<std::size_t>(j - 1)][static_cast<std::size_t>(i)];
        }
    }
}

void Eno::apply(int i, double x, double* f, double* f1, Der what) const {
    int j, k, i1, i2, n;
    double s, s1, y, w, g, g1;
    const auto d = [&](int a, int b) {
        return diff_[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)];
    };

    i2 = sf_max(0, sf_min(i, n_ - order_));
    i1 = sf_min(i2, sf_max(0, i - order_ + 2));

    w = std::fabs(d(order_ - 1, i1));
    for (j = i1 + 1; j <= i2; j++) {
        g = std::fabs(d(order_ - 1, j));
        if (w > g) w = g;
    }

    /* loop over starting points */
    for (g = 0., g1 = 0., n = 0, j = i1; j <= i2; j++) {
        if (std::fabs(d(order_ - 1, j)) > w) continue;
        n++;
        y = x + i - j;

        /* loop to compute the polynomial */
        for (s = 1., s1 = 0., k = 0; k < order_; k++) {
            if (what != Der::Func) {
                g1 += s1 * d(k, j);
                s1 = (s + s1 * (y - k)) / (k + 1.);
            }
            if (what != Der::Der) g += s * d(k, j);
            s *= (y - k) / (k + 1.);
        }
    }

    if (what != Der::Der) *f = g / n;
    if (what != Der::Func) *f1 = g1 / n;
}

// ---- eno2.c ----

bool Eno2::init(Eno2& out, int order, int n1, int n2, std::string& error) {
    out.order_ = order;
    out.n1_ = n1;
    out.n2_ = n2;
    out.ng_ = 2 * order - 2;

    if (out.ng_ > out.n2_) {
        error = "eno2.c: ng=" + std::to_string(out.ng_) + " is too big";
        return false;
    }
    if (!check_row(order, n1, error)) return false;
    out.jnt_ = Eno(order, out.ng_);
    out.f_.assign(static_cast<std::size_t>(out.ng_), 0.0);
    out.f1_.assign(static_cast<std::size_t>(out.ng_), 0.0);
    out.ent_.clear();
    for (int i2 = 0; i2 < n2; i2++) out.ent_.emplace_back(order, n1);
    return true;
}

void Eno2::set(const Table2& c) {
    for (int i2 = 0; i2 < n2_; i2++)
        ent_[static_cast<std::size_t>(i2)].set(c[static_cast<std::size_t>(i2)].data());
}

void Eno2::apply(int i, int j, double x, double y, double* f, double* f1, Der what) {
    int k, b2;
    double g;

    if (j - order_ + 2 < 0)
        b2 = 0;
    else if (j + order_ - 1 > n2_ - 1)
        b2 = n2_ - ng_;
    else
        b2 = j - order_ + 2;

    j -= b2;

    for (k = 0; k < ng_; k++) {
        const std::size_t ku = static_cast<std::size_t>(k);
        if (what != Der::Func)
            ent_[static_cast<std::size_t>(b2 + k)].apply(i, x, &f_[ku], &f1_[ku], Der::Both);
        else
            ent_[static_cast<std::size_t>(b2 + k)].apply(i, x, &f_[ku], &f1_[ku], Der::Func);
    }

    jnt_.set(f_.data());
    jnt_.apply(j, y, f, f1 + 1, what);
    if (what != Der::Func) {
        jnt_.set(f1_.data());
        jnt_.apply(j, y, f1, &g, Der::Func);
    }
}

// ---- eno3.c ----

bool Eno3::init(Eno3& out, int order, int n1, int n2, int n3, std::string& error) {
    out.order_ = order;
    out.n1_ = n1;
    out.n2_ = n2;
    out.n3_ = n3;
    out.ng_ = 2 * order - 2;

    if (out.ng_ > n2 || out.ng_ > n3) {
        error = "eno3.c: ng=" + std::to_string(out.ng_) + " is too big";
        return false;
    }
    if (!check_row(order, n1, error)) return false;
    if (!Eno2::init(out.jnt_, order, out.ng_, out.ng_, error)) return false;
    const std::size_t ng = static_cast<std::size_t>(out.ng_);
    out.f_.assign(ng, std::vector<double>(ng, 0.0));
    out.f1_.assign(ng, std::vector<double>(ng, 0.0));
    out.ent_.clear();
    for (int i3 = 0; i3 < n3; i3++) {
        out.ent_.emplace_back();
        for (int i2 = 0; i2 < n2; i2++) out.ent_.back().emplace_back(order, n1);
    }
    return true;
}

void Eno3::set(const Table3& c) {
    for (int i3 = 0; i3 < n3_; i3++)
        for (int i2 = 0; i2 < n2_; i2++)
            ent_[static_cast<std::size_t>(i3)][static_cast<std::size_t>(i2)].set(
                c[static_cast<std::size_t>(i3)][static_cast<std::size_t>(i2)].data());
}

void Eno3::apply(int i, int j, int k, double x, double y, double z, double* f, double* f1,
                 Der what) {
    int i2, i3, b2, b3;
    double g;

    if (j - order_ + 2 < 0)
        b2 = 0;
    else if (j + order_ - 1 > n2_ - 1)
        b2 = n2_ - ng_;
    else
        b2 = j - order_ + 2;

    j -= b2;

    if (k - order_ + 2 < 0)
        b3 = 0;
    else if (k + order_ - 1 > n3_ - 1)
        b3 = n3_ - ng_;
    else
        b3 = k - order_ + 2;

    k -= b3;

    for (i3 = 0; i3 < ng_; i3++)
        for (i2 = 0; i2 < ng_; i2++)
            ent_[static_cast<std::size_t>(b3 + i3)][static_cast<std::size_t>(b2 + i2)].apply(
                i, x, &f_[static_cast<std::size_t>(i3)][static_cast<std::size_t>(i2)],
                &f1_[static_cast<std::size_t>(i3)][static_cast<std::size_t>(i2)],
                (what == Der::Func ? Der::Func : Der::Both));

    jnt_.set(f_);
    jnt_.apply(j, k, y, z, f, f1 + 1, what);

    if (what != Der::Func) {
        jnt_.set(f1_);
        jnt_.apply(j, k, y, z, f1, &g, Der::Func);
    }
}

}  // namespace neospice::xspice_analog::table
