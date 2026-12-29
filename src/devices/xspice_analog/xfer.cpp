// Translated from ngspice 47 src/xspice/icm/analog/xfer/cfunc.mod (cm_xfer,
// read_file) and ifspec.ifs.
// Public Domain (XSPICE code model of the ngspice project).
//
// Analog only: input `in`, output `out`. The gain of the first table entry in
// .op, .dc and transient, the interpolated table in AC. The model sets no
// partial derivative, so the DC output follows the input one iteration late.
//
// Deviations from the C code, both in read_file:
//  - It finds the frequency unit of the option line and never uses it, so
//    every file is read as if in Hz. The frequencies are scaled here.
//  - It steps over the character after every word of the option line, so it
//    misses the first letter of a second word ("# Hz RI"), and it reads past
//    the end of the line. The words are split at white space here. Both agree
//    on "# Hz S RI R 50".
//
// E and G FREQ cards use their own device (devices/xspice_xfer.hpp).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cerrno>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kTable = 0;
constexpr int kFile = 1;
constexpr int kRI = 2;
constexpr int kDb = 3;
constexpr int kRad = 4;
constexpr int kSpan = 5;
constexpr int kOffset = 6;
constexpr int kTableVar = 0;
constexpr int kWarned = 1;

constexpr double kPi = 3.141592653589793238462643383279502884197;

struct Data {
    std::vector<double> f;                // radians/s
    std::vector<std::complex<double>> s;  // the S-parameter table
};

// The Touchstone file: frequency and one parameter of every record. False
// when the file cannot be read.
bool read_file(CallContext& ctx, const std::string& fn, int span, int offset,
               std::vector<double>& data, bool* ri, bool* db) {
    const auto close = [](std::FILE* f) { std::fclose(f); };
    const std::unique_ptr<std::FILE, decltype(close)> fp(ctx.fopen_with_path(fn.c_str(), "r"),
                                                         close);
    if (!fp) {
        ctx.message_send("Can not open file " + fn + ": " + std::strerror(errno));
        return false;
    }

    char buff[1024] = "";
    int line = 0;
    while (std::fgets(buff, sizeof buff, fp.get())) {
        ++line;
        if (buff[0] == '#') break;
    }
    if (buff[0] != '#') {
        ctx.message_send("No option line found in file " + fn);
        return false;
    }

    double mult = 1.0e9;  // GHz
    std::istringstream words(buff + 1);
    for (std::string word; words >> word;) {
        if (word == "MHz")
            mult = 1.0e6;
        else if (word == "KHz")
            mult = 1.0e3;
        else if (word == "Hz")
            mult = 1.0;
        else if (word == "DB")
            *db = true;
        else if (word == "RI")
            *ri = true;
    }

    int want = 0, skip = 0;
    while (std::fgets(buff, sizeof buff, fp.get())) {
        ++line;
        double vals[9];
        const int count = std::sscanf(buff, "%lg%lg%lg%lg%lg%lg%lg%lg%lg", vals, vals + 1, vals + 2,
                                      vals + 3, vals + 4, vals + 5, vals + 6, vals + 7, vals + 8);
        if (!count) continue;
        if (span == 9 && count == 5) {
            // Noise data in a 2-port file.
            ctx.message_send("Ignoring noise parameters in file " + fn);
            break;
        }
        int j;
        if (skip) {
            if (count > skip) {
                j = skip;
                skip = 0;
            } else {
                skip -= count;
                continue;
            }
        } else {
            j = 0;
        }
        while (j < count) {
            data.push_back(vals[j]);
            switch (want) {
            case 0:
                if (j != 0)
                    ctx.message_send("Warning: frequency not at start of line " +
                                     std::to_string(line));
                data.back() *= mult;
                want = 2;
                j += offset;
                if (j >= count) skip = j - count;
                break;
            case 1:
                want = 0;
                j += span - offset - 1;
                if (j >= count) skip = j - count;
                break;
            case 2:
                j++;
                want = 1;
                skip = 0;
                break;
            }
        }
    }
    if (want || skip) ctx.message_send("Warning: unexpected end of file data.");
    return true;
}

class Xfer final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        if (ctx.init()) init_table(ctx);

        const Data* table = static_cast<Data*>(ctx.static_var_inst(kTableVar).storage.get());
        if (!table) return;

        if (ctx.analysis() == Analysis::Ac) {
            const std::size_t size = table->f.size();
            const double rv = ctx.rad_freq();
            std::complex<double> ac_gain;
            if (rv <= table->f[0]) {
                ac_gain = table->s[0];
            } else if (rv >= table->f[size - 1]) {
                ac_gain = table->s[size - 1];
            } else {
                std::size_t i;
                for (i = 0; i < size; i++)
                    if (table->f[i] > rv) break;
                const double factor = (rv - table->f[i - 1]) / (table->f[i] - table->f[i - 1]);
                const std::complex<double>& a = table->s[i - 1];
                const std::complex<double>& b = table->s[i];
                ac_gain = {a.real() + factor * (b.real() - a.real()),
                           a.imag() + factor * (b.imag() - a.imag())};
            }
            ctx.ac_gain(kOut, 0, kIn, 0) = ac_gain;
        } else {
            if (ctx.analysis() == Analysis::Tran && !ctx.static_var(kWarned).ivalue) {
                ctx.static_var(kWarned).ivalue = 1;
                ctx.message_send("The xfer code model does not support transient analysis.");
            }
            ctx.output(kOut) = table->s[0].real() * ctx.input(kIn);
        }
    }

private:
    static void init_table(CallContext& ctx) {
        const int offset = ctx.param_int(kOffset);
        int span = ctx.param_int(kSpan);
        if (offset < 1 || span < offset + 2) {
            ctx.message_send("Error: impossible span/offset.");
            return;
        }

        bool ri, db, rad;
        int size;
        std::vector<double> file_data;
        const bool from_file = !ctx.param_null(kFile);
        if (!from_file) {
            size = ctx.param_size(kTable);
            bool bad = size % span || size == 0;
            for (int i = 0; !bad && i < size - span; i += span)
                bad = ctx.param_real(kTable, i) < 0 ||
                      ctx.param_real(kTable, i + span) < ctx.param_real(kTable, i);
            if (bad) {
                ctx.message_send("Error: badly formed table.");
                return;
            }
            size /= span;
            ri = ctx.param_bool(kRI);
            db = ctx.param_bool(kDb);
            rad = ctx.param_bool(kRad);
        } else {
            if (!ctx.param_null(kTable)) {
                ctx.message_send("Error: both file and table parameters given.");
                return;
            }
            db = false;
            ri = false;
            if (!read_file(ctx, ctx.param_string(kFile), span, offset, file_data, &ri, &db)) return;
            size = static_cast<int>(file_data.size() / 3);
            span = 3;
            rad = false;
            // Explicit parameters override the file.
            if (!ctx.param_null(kRI)) ri = ctx.param_bool(kRI);
            if (!ctx.param_null(kDb)) db = ctx.param_bool(kDb);
            if (!ctx.param_null(kRad)) rad = ctx.param_bool(kRad);
            if (size == 0) return;
        }

        auto table = std::make_shared<Data>();
        for (int i = 0, j = 0; i < size; i++, j += span) {
            double f, a, b;
            if (from_file) {
                const std::size_t k = static_cast<std::size_t>(j);
                f = file_data[k];
                a = file_data[k + 1];
                b = file_data[k + 2];
            } else {
                f = ctx.param_real(kTable, j);
                a = ctx.param_real(kTable, j + offset);
                b = ctx.param_real(kTable, j + offset + 1);
            }
            table->f.push_back(f * 2.0 * kPi);
            if (ri) {
                table->s.emplace_back(a, b);
            } else {
                if (db) a = std::pow(10, a / 20);
                if (!rad) b *= 2 * kPi / 360;
                table->s.emplace_back(a * std::cos(b), a * std::sin(b));
            }
        }
        ctx.static_var_inst(kTableVar).storage = std::move(table);
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_xfer() { return std::make_unique<Xfer>(); }

}  // namespace neospice::xspice_analog
