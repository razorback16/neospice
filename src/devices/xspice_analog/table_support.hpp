#pragma once
// The code shared by table2d and table3d (ngspice 47 src/xspice/icm/table/
// support/{gettokens.c,interp.c} and mada/{eno,eno2,eno3}.c): the number and
// token readers of the data file, the bisection and the interpolations, and
// the essentially non-oscillatory (ENO) interpolation of the Madagascar
// project, which the models use for the partial derivatives.
#include <cstddef>
#include <string>
#include <vector>

namespace neospice::event {
class CallContext;
}

namespace neospice::xspice_analog::table {

// cnv_get_spice_value: 0, or -1 with *p_value = 0 for a text that does not
// start with a number.
int cnv_get_spice_value(const char* str, double* p_value);

// CNVgettok: the next token of the line at `s`, which advances over it and
// the separators behind it; false at the end of the line (NULL in 47).
bool cnv_gettok(const char*& s, std::string& token);

// findCrossOver: the highest index of an element of the increasing array that
// is not above `x`, 0 when all are.
int findCrossOver(const double* arr, int n, double x);

// The data file as init_local_data reads it: opened with fopen_with_path,
// then in NGSPICE_INPUT_DIR, and read whole. `text` ends at the first NUL (47
// treats it as a C string), `length` is the size the file system reports.
// A file that cannot be opened or read sends its message and ends the run
// (cm_cexit(1)).
struct TableFile {
    std::string text;
    std::size_t length = 0;
};
TableFile read_table_file(event::CallContext& ctx, const std::string& filename);

// The line loop of init_local_data: a line runs to its first newline and
// takes the newlines that follow it. `consumed` is lTotalChar.
class LineReader {
public:
    explicit LineReader(const TableFile& file) : text_(file.text) {}
    bool at_end() const { return pos_ >= text_.size(); }
    std::string next();
    std::size_t consumed() const { return pos_; }

private:
    const std::string& text_;
    std::size_t pos_ = 0;
};

// table[iy][ix] and table[iz][iy][ix].
using Table2 = std::vector<std::vector<double>>;
using Table3 = std::vector<std::vector<std::vector<double>>>;

double BilinearInterpolation(double x, double y, int xind, int yind, const Table2& td);
double TrilinearInterpolation(double x, double y, double z, int xind, int yind, int zind,
                              const Table3& td);

// sf_eno_apply's `der`.
enum class Der { Func, Der, Both };

// struct Eno: differences of one row of data.
class Eno {
public:
    // sf_eno_init: false when 47 reports an allocation failure (never here).
    Eno(int order, int n);
    // sf_eno_set
    void set(const double* c);
    // sf_eno_apply
    void apply(int i, double x, double* f, double* f1, Der what) const;

private:
    int order_, n_;
    std::vector<std::vector<double>> diff_;
};

// struct Eno2.
class Eno2 {
public:
    // sf_eno2_init; `error` gets the 47 message when it fails.
    static bool init(Eno2& out, int order, int n1, int n2, std::string& error);
    void set(const Table2& c);
    // sf_eno2_apply; f1 has two entries.
    void apply(int i, int j, double x, double y, double* f, double* f1, Der what);

private:
    int order_ = 0, ng_ = 0, n1_ = 0, n2_ = 0;
    Eno jnt_{1, 1};
    std::vector<Eno> ent_;
    std::vector<double> f_, f1_;
};

// struct Eno3.
class Eno3 {
public:
    // sf_eno3_init; `error` gets the 47 message when it fails.
    static bool init(Eno3& out, int order, int n1, int n2, int n3, std::string& error);
    void set(const Table3& c);
    // sf_eno3_apply; f1 has three entries.
    void apply(int i, int j, int k, double x, double y, double z, double* f, double* f1, Der what);

private:
    int order_ = 0, ng_ = 0, n1_ = 0, n2_ = 0, n3_ = 0;
    Eno2 jnt_;
    std::vector<std::vector<Eno>> ent_;  // [n3][n2]
    Table2 f_, f1_;                      // [ng][ng]
};

}  // namespace neospice::xspice_analog::table
