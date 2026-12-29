// Translated from ngspice 47 src/xspice/icm/analog/file_source/cfunc.mod
// (cm_filesource, cnv_get_spice_value, CNVgettok) and ifspec.ifs.
// 20 May 2011 Thomas Sailer; Public Domain - Georgia Tech Research
// Corporation (XSPICE).
//
// Analog only: the vector output `out`. The file is read at the first call of
// the job, through fopen_with_path like the files of d_source and d_state. A
// missing file ends the run. The table is not part of the state vectors.
//
// As in 47: before the first time of the file the output is the value of the
// second row; after the last row it is 0; a row whose data column is not a
// number stays shorter than the others, which shifts the rows after it (with
// a warning). The model has no AC source.
//
// Defects of 47 that are not copied:
//   - It reads up to two rows past the last one, from memory it did not
//     initialize, and with a time step back to before the first row also in
//     front of the table. Rows outside the table are 0 here, which is what 47
//     finds in fresh memory; the row index does not go below the first row.
//     An analysis after a transient that ran past the last row starts at the
//     first row again.
//   - A row with fewer columns than the outputs, or with separators only,
//     makes it read a null pointer and stop with a segmentation fault. That
//     ends the run here with a message.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kOut = 0;
constexpr int kTimeoffset = 0;
constexpr int kTimescale = 1;
constexpr int kTimerelative = 2;
constexpr int kAmplstep = 3;
constexpr int kAmploffset = 4;
constexpr int kAmplscale = 5;
constexpr int kFile = 6;
constexpr int kLocdata = 0;

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool is_alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
bool is_separator(char c) { return is_space(c) || c == '=' || c == '(' || c == ')' || c == ','; }

// cnv_get_spice_value: false for a text that does not start with a number.
bool cnv_get_spice_value(const std::string& str, double* p_value) {
    constexpr std::size_t kLineT = 82;  // typedef char line_t[82]
    const std::size_t len = str.size() > kLineT - 1 ? kLineT - 1 : str.size();
    char c = ' ';
    std::size_t i;
    for (i = 0; i < len; i++) {
        c = str[i];
        if ((is_alpha(c) && (c != 'E') && (c != 'e')) || is_space(c)) break;
    }
    const std::string val_str = str.substr(0, i);

    double scale_factor = 1.0;
    if (i < len && is_alpha(c)) {
        switch (std::tolower(static_cast<unsigned char>(c))) {
        case 't': scale_factor = 1.0e12; break;
        case 'g': scale_factor = 1.0e9; break;
        case 'k': scale_factor = 1.0e3; break;
        case 'u': scale_factor = 1.0e-6; break;
        case 'n': scale_factor = 1.0e-9; break;
        case 'p': scale_factor = 1.0e-12; break;
        case 'f': scale_factor = 1.0e-15; break;
        case 'a': scale_factor = 1.0e-18; break;
        case 'm': {
            scale_factor = 1.0e-3;
            i++;
            if (i >= len) break;
            const int c1 = std::toupper(static_cast<unsigned char>(str[i]));
            if (c1 == 'E')
                scale_factor = 1.0e6;
            else if (c1 == 'I')
                scale_factor = 25.4e-6;
            break;
        }
        default: break;
        }
    }

    double value;
    if (std::sscanf(val_str.c_str(), "%le", &value) < 1) {
        *p_value = 0.0;
        return false;
    }
    *p_value = value * scale_factor;
    return true;
}

// CNVgettok: the next token, false at the end of the line (NULL in 47).
bool cnv_gettok(const char*& s, std::string& token) {
    while (is_separator(*s)) s++;
    token.clear();
    if (*s == '\0') return false;
    while (*s != '\0' && !is_separator(*s)) token += *s++;
    while (is_separator(*s)) s++;
    return true;
}

// Local_Data_t, filesource_state and infiledata.
struct LocalData {
    std::vector<double> datavec;
    double timeinterval[2] = {0.0, 0.0};
    int actpointer = 0;

    double at(int i) const {
        return i >= 0 && static_cast<std::size_t>(i) < datavec.size()
                   ? datavec[static_cast<std::size_t>(i)]
                   : 0.0;
    }
    int maxoccupied() const { return static_cast<int>(datavec.size()); }
};

class FileSource final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const int size = ctx.port_size(kOut);
        const int stepsize = size + 1;

        if (ctx.analysis() == Analysis::Ac) return;
        if (ctx.init()) read_file(ctx, size);

        LocalData* loc = static_cast<LocalData*>(ctx.static_var(kLocdata).pvalue);
        const double time = ctx.time();
        const auto set_interval = [&] {
            loc->timeinterval[0] = loc->at(loc->actpointer);
            loc->timeinterval[1] = loc->at(loc->actpointer + stepsize);
        };

        // Another analysis after one that ran past the last row.
        if (time == 0.0 && loc->actpointer > loc->maxoccupied()) {
            loc->actpointer = 0;
            set_interval();
        }

        // TIME went back: a rejected time point or another analysis.
        if (time < loc->timeinterval[0] && loc->actpointer >= stepsize) {
            while (loc->actpointer >= stepsize && time < loc->at(loc->actpointer))
                loc->actpointer -= stepsize;
            set_interval();
        }

        while (time > loc->timeinterval[1]) {
            if (loc->actpointer > loc->maxoccupied()) return;
            loc->actpointer += stepsize;
            if (loc->actpointer > loc->maxoccupied()) return;
            set_interval();
        }

        const double t0 = loc->timeinterval[0];
        const double t1 = loc->timeinterval[1];
        const auto ampl0 = [&](int i) { return loc->at(loc->actpointer + i + 1); };
        const auto ampl1 = [&](int i) { return loc->at(loc->actpointer + stepsize + i + 1); };

        if (t0 <= time && time <= t1) {
            if (!ctx.param_null(kAmplstep) && ctx.param_bool(kAmplstep)) {
                for (int i = 0; i < size; ++i) ctx.output(kOut, i) = ampl0(i);
            } else {
                const double mul0 = (t1 - time) / (t1 - t0);
                const double mul1 = 1.0 - mul0;
                for (int i = 0; i < size; ++i)
                    ctx.output(kOut, i) = mul0 * ampl0(i) + mul1 * ampl1(i);
            }
        } else {
            for (int i = 0; i < size; ++i) ctx.output(kOut, i) = ampl1(i);
        }
    }

private:
    // The INIT section.
    static void read_file(CallContext& ctx, int size) {
        double tprev = ctx.param_null(kTimeoffset) ? 0. : ctx.param_real(kTimeoffset);
        bool terr = false;
        bool derr = false;

        auto owned = std::make_shared<LocalData>();
        LocalData* loc = owned.get();
        ctx.static_var_inst(kLocdata).storage = owned;
        ctx.static_var(kLocdata).pvalue = loc;

        const std::string& name = ctx.param_string(kFile);
        std::FILE* opened = ctx.fopen_with_path(name.c_str(), "r");
        if (!opened && ctx.files().input_dir && !ctx.files().input_dir->empty())
            opened = std::fopen((*ctx.files().input_dir + "/" + name).c_str(), "r");
        if (!opened) {
            ctx.message_send("cannot open file " + name);
            ctx.cm_cexit(1);
        }
        const std::unique_ptr<std::FILE, int (*)(std::FILE*)> fp(opened, std::fclose);

        const int amplscalesize = ctx.param_null(kAmplscale) ? 0 : ctx.param_size(kAmplscale);
        const int amploffssize = ctx.param_null(kAmploffset) ? 0 : ctx.param_size(kAmploffset);
        const auto incomplete_row = [&](int row) {
            ctx.message_send("file " + name + ", line " + std::to_string(row) + ": a time and " +
                             std::to_string(size) + " data value(s) are expected");
            ctx.cm_cexit(1);
        };

        char line[512];
        std::string token;
        for (int row = 1; std::fgets(line, sizeof(line), fp.get()); ++row) {
            const char* cp = line;
            double t = 0;
            double d = 0;

            while (*cp && is_space(*cp)) ++cp;
            if (*cp == '*' || *cp == '#' || *cp == ';' || *cp == '\0') continue;
            if (!cnv_gettok(cp, token)) incomplete_row(row);
            if (!cnv_get_spice_value(token, &t)) {
                terr = true;
                continue;
            }
            if (!ctx.param_null(kTimescale)) t *= ctx.param_real(kTimescale);
            if (!ctx.param_null(kTimerelative) && ctx.param_bool(kTimerelative))
                t += tprev;
            else if (!ctx.param_null(kTimeoffset))
                t += ctx.param_real(kTimeoffset);
            tprev = t;
            loc->datavec.push_back(t);

            for (int i = 0; i < size; ++i) {
                if (!cnv_gettok(cp, token)) incomplete_row(row);
                if (!cnv_get_spice_value(token, &d)) {
                    derr = true;
                    break;
                }
                if (i < amplscalesize) d *= ctx.param_real(kAmplscale, i);
                if (i < amploffssize) d += ctx.param_real(kAmploffset, i);
                loc->datavec.push_back(d);
            }
        }

        loc->timeinterval[0] = loc->at(loc->actpointer);
        loc->timeinterval[1] = loc->at(loc->actpointer + size + 1);

        if (terr)
            ctx.message_send("WARNING: some error occurred during reading the time values");
        if (derr)
            ctx.message_send("WARNING: some error occurred during reading the data values");
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_filesource() { return std::make_unique<FileSource>(); }

}  // namespace neospice::xspice_analog
