#include "output/raw_writer.hpp"
#include "api/neospice.hpp"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <complex>
#include <vector>
#include <string>
#include <cmath>

namespace neospice {

static std::string current_date_string() {
    std::time_t now = std::time(nullptr);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%a %b %d %H:%M:%S %Y", std::localtime(&now));
    return buf;
}

// guess_type (outitf.c:953-1013) for the names an analog plot of neospice
// holds, and the label of fileInit_pass2 (outitf.c:1017-1041) without
// `keep#branch`.
RawVariable ngspice_raw_variable(const std::string& name) {
    const std::size_t branch = name.find("#branch");
    if (branch != std::string::npos) return {"i(" + name.substr(0, branch) + ")", "current"};
    auto cieq = [&](const char* s) {
        std::size_t k = 0;
        for (; s[k] && k < name.size(); ++k)
            if (std::tolower(static_cast<unsigned char>(name[k])) != s[k]) return false;
        return s[k] == '\0' && k == name.size();
    };
    if (cieq("time")) return {name, "time"};
    if (cieq("frequency")) return {name, "frequency"};
    // The DC sweep scales (outitf.c:972-977): SV_TEMP and SV_RES print
    // their type name, "temp-sweep" and "res-sweep" (ft_typenames).
    if (cieq("temp-sweep")) return {name, "temp-sweep"};
    if (cieq("res-sweep")) return {name, "res-sweep"};
    if (cieq("i-sweep")) return {"i(" + name + ")", "current"};
    return {"v(" + name + ")", "voltage"};
}

struct RawVar {
    std::string label;  // the name as written in the rawfile
    const char* type;
    bool log_grid = false;
};

static void write_plot_header(FILE* fp, const std::string& title,
                              const char* plotname, bool complex_data,
                              const std::vector<RawVar>& vars, std::size_t npoints) {
    std::fprintf(fp, "Title: %s\n", title.c_str());
    std::fprintf(fp, "Date: %s\n", current_date_string().c_str());
    std::fprintf(fp, "Plotname: %s\n", plotname);
    std::fprintf(fp, "Flags: %s\n", complex_data ? "complex" : "real");
    std::fprintf(fp, "No. Variables: %zu\n", vars.size());
    std::fprintf(fp, "No. Points: %zu\n", npoints);
    std::fprintf(fp, "Variables:\n");
    for (std::size_t i = 0; i < vars.size(); ++i) {
        std::fprintf(fp, "\t%zu\t%s\t%s", i, vars[i].label.c_str(), vars[i].type);
        if (vars[i].log_grid) std::fprintf(fp, "\tgrid=3");
        std::fprintf(fp, "\n");
    }
    std::fprintf(fp, "Binary:\n");
}

// ---------------------------------------------------------------------------
// Internal helpers that write a single plot to an already-open FILE*.
// ---------------------------------------------------------------------------

// A transient with ngspice 47's vector list (circuits with event instances):
// time, then every column in order, labelled as outitf.c labels it, so
// repeated labels (two DAC outputs, both i(auto_dac3)) stay separate columns,
// as write_plot_dc_columns does.
static void write_plot_transient_columns(FILE* fp, const TransientResult& result,
                                         const std::string& title) {
    std::vector<RawVar> vars;
    vars.reserve(result.columns.size() + 1);
    vars.push_back({"time", "time"});
    for (const auto& c : result.columns) {
        RawVariable v = ngspice_raw_variable(c.name);
        vars.push_back({v.label, v.type});
    }
    const std::size_t npoints = result.time.size();
    write_plot_header(fp, title, "Transient Analysis", false, vars, npoints);
    std::vector<const std::vector<double>*> col_ptrs;
    col_ptrs.push_back(&result.time);
    for (const auto& c : result.columns) col_ptrs.push_back(&c.values);
    std::vector<double> row(col_ptrs.size());
    for (std::size_t pt = 0; pt < npoints; ++pt) {
        for (std::size_t c = 0; c < col_ptrs.size(); ++c)
            row[c] = pt < col_ptrs[c]->size() ? (*col_ptrs[c])[pt] : 0.0;
        std::fwrite(row.data(), sizeof(double), row.size(), fp);
    }
}

static void write_plot_transient(FILE* fp, const TransientResult& result,
                                 const std::string& title) {
    if (result.ngspice_columns) {
        write_plot_transient_columns(fp, result, title);
        return;
    }
    std::vector<std::string> var_names;
    std::vector<int> var_types;
    var_names.push_back("time");
    var_types.push_back(0);

    for (const auto& [name, _] : result.voltages) {
        var_names.push_back(name);
        var_types.push_back(1);
    }
    for (const auto& [name, _] : result.currents) {
        var_names.push_back(name);
        var_types.push_back(2);
    }

    std::size_t npoints = result.time.size();
    std::size_t nvars = var_names.size();

    std::fprintf(fp, "Title: %s\n", title.c_str());
    std::fprintf(fp, "Date: %s\n", current_date_string().c_str());
    std::fprintf(fp, "Plotname: Transient Analysis\n");
    std::fprintf(fp, "Flags: real\n");
    std::fprintf(fp, "No. Variables: %zu\n", nvars);
    std::fprintf(fp, "No. Points: %zu\n", npoints);
    std::fprintf(fp, "Variables:\n");
    for (std::size_t i = 0; i < nvars; ++i) {
        const char* type_str = (var_types[i] == 0) ? "time" :
                               (var_types[i] == 1) ? "voltage" : "current";
        std::fprintf(fp, "\t%zu\t%s\t%s\n", i, var_names[i].c_str(), type_str);
    }
    std::fprintf(fp, "Binary:\n");

    std::vector<const std::vector<double>*> col_ptrs;
    col_ptrs.push_back(&result.time);
    for (const auto& [name, data] : result.voltages)
        col_ptrs.push_back(&data);
    for (const auto& [name, data] : result.currents)
        col_ptrs.push_back(&data);

    std::vector<double> row(nvars);
    for (std::size_t pt = 0; pt < npoints; ++pt) {
        for (std::size_t c = 0; c < col_ptrs.size(); ++c)
            row[c] = (*col_ptrs[c])[pt];
        std::fwrite(row.data(), sizeof(double), nvars, fp);
    }
}

// An operating point with ngspice 47's vector list (circuits with event
// instances): every column in order, labelled as outitf.c labels it, so
// repeated labels stay separate columns. A purely digital .op has no analog
// vector; ngspice then writes "No. Variables: 0", one point and no payload
// (fileInit writes the counts, fileEnd the point count, outitf.c:930-945).
static void write_plot_dc_columns(FILE* fp, const DCResult& result, const std::string& title,
                                  const char* plotname) {
    std::vector<RawVar> vars;
    vars.reserve(result.columns.size());
    for (const auto& c : result.columns) {
        RawVariable v = ngspice_raw_variable(c.name);
        vars.push_back({v.label, v.type});
    }
    write_plot_header(fp, title, plotname, false, vars, 1);
    for (const auto& c : result.columns) {
        double v = c.value;
        std::fwrite(&v, sizeof(double), 1, fp);
    }
}

// `plotname` is "Operating Point" for .op (dcop.c) and the name of the
// operating-point plot of .options keepopinfo for AC, noise and .pz.
static void write_plot_dc(FILE* fp, const DCResult& result,
                          const std::string& title,
                          const char* plotname = "Operating Point") {
    if (result.ngspice_columns) {
        write_plot_dc_columns(fp, result, title, plotname);
        return;
    }
    std::vector<std::string> var_names;
    std::vector<int> var_types;

    for (const auto& [name, _] : result.node_voltages) {
        var_names.push_back(name);
        var_types.push_back(1);
    }
    for (const auto& [name, _] : result.branch_currents) {
        var_names.push_back(name);
        var_types.push_back(2);
    }

    std::size_t nvars = var_names.size();

    std::fprintf(fp, "Title: %s\n", title.c_str());
    std::fprintf(fp, "Date: %s\n", current_date_string().c_str());
    std::fprintf(fp, "Plotname: %s\n", plotname);
    std::fprintf(fp, "Flags: real\n");
    std::fprintf(fp, "No. Variables: %zu\n", nvars);
    std::fprintf(fp, "No. Points: 1\n");
    std::fprintf(fp, "Variables:\n");
    for (std::size_t i = 0; i < nvars; ++i) {
        const char* type_str = (var_types[i] == 1) ? "voltage" : "current";
        std::fprintf(fp, "\t%zu\t%s\t%s\n", i, var_names[i].c_str(), type_str);
    }
    std::fprintf(fp, "Binary:\n");

    for (const auto& [name, val] : result.node_voltages) {
        double v = val;
        std::fwrite(&v, sizeof(double), 1, fp);
    }
    for (const auto& [name, val] : result.branch_currents) {
        double v = val;
        std::fwrite(&v, sizeof(double), 1, fp);
    }
}

// An AC sweep with ngspice 47's vector list (uses_ngspice_vectors): the
// frequency, then every column in order, labelled as outitf.c labels it.
static void write_plot_ac_columns(FILE* fp, const ACResult& result, const std::string& title) {
    std::vector<RawVar> vars;
    vars.reserve(result.columns.size() + 1);
    vars.push_back({"frequency", "frequency", true});
    for (const auto& c : result.columns) {
        RawVariable v = ngspice_raw_variable(c.name);
        vars.push_back({v.label, v.type});
    }
    const std::size_t npoints = result.frequency.size();
    write_plot_header(fp, title, "AC Analysis", true, vars, npoints);
    std::vector<double> row(2 * vars.size());
    for (std::size_t pt = 0; pt < npoints; ++pt) {
        row[0] = result.frequency[pt];
        row[1] = 0.0;
        for (std::size_t c = 0; c < result.columns.size(); ++c) {
            const auto& values = result.columns[c].values;
            const std::complex<double> v = pt < values.size() ? values[pt] : 0.0;
            row[2 + 2 * c] = v.real();
            row[2 + 2 * c + 1] = v.imag();
        }
        std::fwrite(row.data(), sizeof(double), row.size(), fp);
    }
}

static void write_plot_ac(FILE* fp, const ACResult& result,
                          const std::string& title) {
    // acan.c:155-166: .options keepopinfo writes the operating point first.
    if (result.keepopinfo_plot)
        write_plot_dc(fp, *result.keepopinfo_plot, title, "AC Operating Point");
    if (result.ngspice_columns) {
        write_plot_ac_columns(fp, result, title);
        return;
    }
    std::vector<std::string> var_names;
    std::vector<int> var_types;
    var_names.push_back("frequency");
    var_types.push_back(0);

    for (const auto& [name, _] : result.voltages) {
        var_names.push_back(name);
        var_types.push_back(1);
    }
    for (const auto& [name, _] : result.currents) {
        var_names.push_back(name);
        var_types.push_back(2);
    }

    std::size_t npoints = result.frequency.size();
    std::size_t nvars = var_names.size();

    std::fprintf(fp, "Title: %s\n", title.c_str());
    std::fprintf(fp, "Date: %s\n", current_date_string().c_str());
    std::fprintf(fp, "Plotname: AC Analysis\n");
    std::fprintf(fp, "Flags: complex\n");
    std::fprintf(fp, "No. Variables: %zu\n", nvars);
    std::fprintf(fp, "No. Points: %zu\n", npoints);
    std::fprintf(fp, "Variables:\n");
    for (std::size_t i = 0; i < nvars; ++i) {
        const char* type_str = (var_types[i] == 0) ? "frequency" :
                               (var_types[i] == 1) ? "voltage" : "current";
        if (var_types[i] == 0)
            std::fprintf(fp, "\t%zu\t%s\t%s\tgrid=3\n", i, var_names[i].c_str(), type_str);
        else
            std::fprintf(fp, "\t%zu\t%s\t%s\n", i, var_names[i].c_str(), type_str);
    }
    std::fprintf(fp, "Binary:\n");

    std::vector<const std::vector<std::complex<double>>*> col_ptrs;
    for (const auto& [name, data] : result.voltages)
        col_ptrs.push_back(&data);
    for (const auto& [name, data] : result.currents)
        col_ptrs.push_back(&data);

    std::vector<double> row(2 * nvars);
    for (std::size_t pt = 0; pt < npoints; ++pt) {
        row[0] = result.frequency[pt];
        row[1] = 0.0;
        for (std::size_t c = 0; c < col_ptrs.size(); ++c) {
            row[2 + 2*c]     = (*col_ptrs[c])[pt].real();
            row[2 + 2*c + 1] = (*col_ptrs[c])[pt].imag();
        }
        std::fwrite(row.data(), sizeof(double), 2 * nvars, fp);
    }
}

// ngspice 47's scale vector of a DC sweep (dctrcurv.c:183-192), labelled as
// outitf.c labels it: v(v-sweep), i(i-sweep), temp-sweep, res-sweep. A result
// that did not come from a sweep of neospice may have no scale vector.
static RawVar dc_sweep_scale(const DCSweepResult& result) {
    if (result.sweep_vector.empty()) return {result.sweep_var, "sweep"};
    const RawVariable scale = ngspice_raw_variable(result.sweep_vector);
    return {scale.label, scale.type};
}

// A DC sweep with ngspice 47's vector list (uses_ngspice_vectors): the
// scale vector, then every column in order, labelled as outitf.c labels it.
static void write_plot_dc_sweep_columns(FILE* fp, const DCSweepResult& result,
                                        const std::string& title) {
    std::vector<RawVar> vars;
    vars.reserve(result.columns.size() + 1);
    vars.push_back(dc_sweep_scale(result));
    for (const auto& c : result.columns) {
        RawVariable v = ngspice_raw_variable(c.name);
        vars.push_back({v.label, v.type});
    }
    const std::size_t npoints = result.sweep_values.size();
    write_plot_header(fp, title, "DC transfer characteristic", false, vars, npoints);
    std::vector<double> row(vars.size());
    for (std::size_t pt = 0; pt < npoints; ++pt) {
        row[0] = result.sweep_values[pt];
        for (std::size_t c = 0; c < result.columns.size(); ++c) {
            const auto& values = result.columns[c].values;
            row[c + 1] = pt < values.size() ? values[pt] : 0.0;
        }
        std::fwrite(row.data(), sizeof(double), row.size(), fp);
    }
}

static void write_plot_dc_sweep(FILE* fp, const DCSweepResult& result,
                                const std::string& title) {
    if (result.ngspice_columns) {
        write_plot_dc_sweep_columns(fp, result, title);
        return;
    }
    std::vector<std::string> var_names;
    std::vector<int> var_types;
    const RawVar scale = dc_sweep_scale(result);
    var_names.push_back(scale.label);
    var_types.push_back(0);

    for (const auto& [name, _] : result.voltages) {
        var_names.push_back(name);
        var_types.push_back(1);
    }
    for (const auto& [name, _] : result.currents) {
        var_names.push_back(name);
        var_types.push_back(2);
    }

    std::size_t npoints = result.sweep_values.size();
    std::size_t nvars = var_names.size();

    std::fprintf(fp, "Title: %s\n", title.c_str());
    std::fprintf(fp, "Date: %s\n", current_date_string().c_str());
    std::fprintf(fp, "Plotname: DC transfer characteristic\n");
    std::fprintf(fp, "Flags: real\n");
    std::fprintf(fp, "No. Variables: %zu\n", nvars);
    std::fprintf(fp, "No. Points: %zu\n", npoints);
    std::fprintf(fp, "Variables:\n");
    for (std::size_t i = 0; i < nvars; ++i) {
        const char* type_str = (var_types[i] == 0) ? scale.type :
                               (var_types[i] == 1) ? "voltage" : "current";
        std::fprintf(fp, "\t%zu\t%s\t%s\n", i, var_names[i].c_str(), type_str);
    }
    std::fprintf(fp, "Binary:\n");

    std::vector<const std::vector<double>*> col_ptrs;
    col_ptrs.push_back(&result.sweep_values);
    for (const auto& [name, data] : result.voltages)
        col_ptrs.push_back(&data);
    for (const auto& [name, data] : result.currents)
        col_ptrs.push_back(&data);

    std::vector<double> row(nvars);
    for (std::size_t pt = 0; pt < npoints; ++pt) {
        for (std::size_t c = 0; c < col_ptrs.size(); ++c)
            row[c] = (*col_ptrs[c])[pt];
        std::fwrite(row.data(), sizeof(double), nvars, fp);
    }
}


// ---------------------------------------------------------------------------
// Plots of the analyses whose results are not time or frequency series with
// node and branch vectors (.noise, .tf, .pz).  Laid out as ngspice 47 writes
// them in batch mode (outitf.c fileInit/fileInit_pass2, guess_type).
// ---------------------------------------------------------------------------

// noisean.c: "Noise Spectral Density Curves" with the frequency scale and
// onoise_spectrum, inoise_spectrum (square roots of the densities), then, for
// a sweep from one frequency to another, "Integrated Noise" with onoise_total
// and inoise_total and no scale vector. The names v(onoise_total) and
// i(inoise_total) are guess_type's: the integrated types are SV_VOLTAGE and
// SV_CURRENT.
static void check_plots_noise(const NoiseResult& result) {
    if (result.save_given)
        throw UnsupportedInputError(
            "Raw output of .noise with a .save card: ngspice 47 keeps only the saved "
            "vectors of the plot");

    if (result.pts_per_summary != 0 && !result.unnamed_generators.empty())
        throw UnsupportedInputError(
            "Raw output of .noise with points per summary: ngspice 47 adds a vector for "
            "every noise generator, which neospice does not write for device '" +
            result.unnamed_generators + "'");
    if (result.integrated_plot && !result.integration_exact)
        throw UnsupportedInputError(
            "Raw output of the integrated noise plot: ngspice 47 integrates each "
            "generator of every device separately (ninteg.c), and neospice has verified "
            "that breakdown only for resistors");
}

static void write_plots_noise(FILE* fp, const NoiseResult& result,
                              const std::string& title) {
    // noisean.c:221-234: .options keepopinfo writes the operating point first.
    if (result.keepopinfo_plot)
        write_plot_dc(fp, *result.keepopinfo_plot, title, "NOISE Operating Point");
    const std::size_t npoints = result.frequency.size();
    std::vector<RawVar> vars{{"frequency", "frequency", result.log_sweep}};
    for (const auto& g : result.generators) vars.push_back({"onoise" + g.name, "voltage-density"});
    vars.push_back({"onoise_spectrum", "voltage-density"});
    vars.push_back(
        {"inoise_spectrum", result.input_is_current ? "current-density" : "voltage-density"});
    // NOISEan sets prtSummary at every NStpsSm-th step and writes no other.
    const std::size_t every =
        result.pts_per_summary == 0
            ? 1
            : static_cast<std::size_t>(std::abs(static_cast<long>(result.pts_per_summary)));
    write_plot_header(fp, title, "Noise Spectral Density Curves", false, vars,
                      (npoints + every - 1) / every);
    const auto onoise = result.output_noise_sqrt();
    const auto inoise = result.input_noise_sqrt();
    std::vector<double> row;
    for (std::size_t i = 0; i < npoints; i += every) {
        row.assign(1, result.frequency[i]);
        for (const auto& g : result.generators) row.push_back(std::sqrt(g.density[i]));
        row.push_back(onoise[i]);
        row.push_back(inoise[i]);
        std::fwrite(row.data(), sizeof(double), row.size(), fp);
    }
    if (!result.integrated_plot) return;
    std::vector<RawVar> totals;
    row.clear();
    const auto add_total = [&](const std::string& suffix, double output, double input) {
        totals.push_back({"v(onoise_total" + suffix + ")", "voltage"});
        totals.push_back({(result.input_is_current ? "i(inoise_total" : "v(inoise_total") + suffix +
                              ")",
                          result.input_is_current ? "current" : "voltage"});
        row.push_back(std::sqrt(output));
        row.push_back(std::sqrt(input));
    };
    for (const auto& g : result.generators)
        add_total(g.name, g.integrated_output, g.integrated_input);
    add_total("", result.integrated_output, result.integrated_input);
    write_plot_header(fp, title, "Integrated Noise", false, totals, 1);
    std::fwrite(row.data(), sizeof(double), row.size(), fp);
}

// tfanal.c: "Transfer Function", three real vectors and no scale. The vector
// names are v(Transfer_function), v(<input source>#Input_impedance) and, for a
// voltage output, v(output_impedance_at_V(<nodes>)) or, for a current output,
// v(<output source>#Output_impedance). dot_tf builds the V(...) text with a
// capital V.
static void write_plot_tf(FILE* fp, const TFResult& result, const std::string& title) {
    const std::string& out = result.output_var;
    const std::string inner = out.substr(2, out.size() - 3);
    const std::string output_impedance = (out[0] == 'v' || out[0] == 'V')
        ? "output_impedance_at_V(" + inner + ")"
        : inner + "#Output_impedance";
    std::vector<RawVar> vars{
        {"v(Transfer_function)", "voltage"},
        {"v(" + result.input_src + "#Input_impedance)", "voltage"},
        {"v(" + output_impedance + ")", "voltage"}};
    write_plot_header(fp, title, "Transfer Function", false, vars, 1);
    const double row[3] = {result.transfer_function, result.input_impedance,
                           result.output_impedance};
    std::fwrite(row, sizeof(double), 3, fp);
}

// pzan.c PZpost: "Pole-Zero Analysis", complex vectors pole(1).. then
// zero(1).., one point, no scale. A root with a nonzero imaginary part is
// followed by its conjugate.
static void check_plot_pz(const PZResult& result) {
    if (result.save_given)
        throw UnsupportedInputError(
            "Raw output of .pz with a .save card: ngspice 47 keeps only the saved "
            "vectors of the plot");
}

// Poles then zeros.
static void write_plot_pz(FILE* fp, const PZResult& result, const std::string& title) {
    // pzan.c:53-65: .options keepopinfo writes the operating point first,
    // under the name PZan gives it.
    if (result.keepopinfo_plot)
        write_plot_dc(fp, *result.keepopinfo_plot, title, "Distortion Operating Point");
    std::vector<std::complex<double>> poles, zeros;
    auto expand = [](const std::vector<std::complex<double>>& in,
                     std::vector<std::complex<double>>& out) {
        for (const auto& root : in) {
            if (root.imag() < 0.0) continue;
            out.push_back(root);
            if (root.imag() > 0.0) out.push_back(std::conj(root));
        }
    };
    expand(result.poles, poles);
    expand(result.zeros, zeros);
    std::vector<RawVar> vars;
    for (std::size_t i = 0; i < poles.size(); ++i)
        vars.push_back({"v(pole(" + std::to_string(i + 1) + "))", "voltage"});
    for (std::size_t i = 0; i < zeros.size(); ++i)
        vars.push_back({"v(zero(" + std::to_string(i + 1) + "))", "voltage"});
    write_plot_header(fp, title, "Pole-Zero Analysis", true, vars, 1);
    for (const auto* list : {&poles, &zeros})
        for (const auto& root : *list) {
            const double pair[2] = {root.real(), root.imag()};
            std::fwrite(pair, sizeof(double), 2, fp);
        }
}

static void check_plot_tf(const TFResult& result) {
    if (result.save_given)
        throw UnsupportedInputError(
            "Raw output of .tf with a .save card: ngspice 47 keeps only the saved "
            "vectors of the plot");

    const std::string& out = result.output_var;
    if (!(out.size() > 3 && out[1] == '(' && out.back() == ')'))
        throw UnsupportedInputError("Raw output of .tf with output '" + out + "'");
}

// cktsens.c writes one vector per instance and model parameter of every device
// (sgen.c). neospice holds one sensitivity per element.
static void reject_sens_plot() {
    throw UnsupportedInputError(
        "Raw output of .sens: ngspice 47 writes one vector for every instance and "
        "model parameter of every device; neospice computes one sensitivity per element");
}

// ---------------------------------------------------------------------------
// Public API: single-analysis overloads (open file, write one plot, close).
// ---------------------------------------------------------------------------

void write_raw(const std::string& filepath, const TransientResult& result,
               const std::string& title) {
    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    char stream_buf[256 * 1024];
    std::setvbuf(fp, stream_buf, _IOFBF, sizeof(stream_buf));
    write_plot_transient(fp, result, title.empty() ? "neospice Transient Analysis" : title);
    std::fclose(fp);
}

void write_raw(const std::string& filepath, const DCResult& result,
               const std::string& title) {
    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    write_plot_dc(fp, result, title.empty() ? "neospice DC Analysis" : title);
    std::fclose(fp);
}

void write_raw(const std::string& filepath, const ACResult& result,
               const std::string& title) {
    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    char stream_buf[256 * 1024];
    std::setvbuf(fp, stream_buf, _IOFBF, sizeof(stream_buf));
    write_plot_ac(fp, result, title.empty() ? "neospice AC Analysis" : title);
    std::fclose(fp);
}

void write_raw(const std::string& filepath, const DCSweepResult& result,
               const std::string& title) {
    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    char stream_buf[256 * 1024];
    std::setvbuf(fp, stream_buf, _IOFBF, sizeof(stream_buf));
    write_plot_dc_sweep(fp, result, title.empty() ? "neospice DC Sweep Analysis" : title);
    std::fclose(fp);
}

void write_raw(const std::string& filepath, const NoiseResult& result,
               const std::string& title) {
    check_plots_noise(result);
    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    write_plots_noise(fp, result, title.empty() ? "neospice Noise Analysis" : title);
    std::fclose(fp);
}

void write_raw(const std::string& filepath, const TFResult& result,
               const std::string& title) {
    check_plot_tf(result);
    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    write_plot_tf(fp, result, title.empty() ? "neospice Transfer Function" : title);
    std::fclose(fp);
}

void write_raw(const std::string& filepath, const PZResult& result,
               const std::string& title) {
    check_plot_pz(result);
    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    write_plot_pz(fp, result, title.empty() ? "neospice Pole-Zero Analysis" : title);
    std::fclose(fp);
}

void write_raw(const std::string& filepath, const SensResult&, const std::string&) {
    (void)filepath;
    reject_sens_plot();
}

// ---------------------------------------------------------------------------
// Multi-plot: writes every analysis of the run to one concatenated raw file,
// one plot per analysis in the order the analyses ran, as ngspice 47 writes
// each plot to the rawfile when its analysis runs.  An analysis whose plot
// neospice cannot write as 47 does throws UnsupportedInputError rather than
// leaving it out.
// ---------------------------------------------------------------------------

void write_raw(const std::string& filepath, const SimulationResult& result,
               const std::string& title) {
    // Refuse before the file is touched.
    auto check_analysis = [&](const AnalysisResult& analysis) {
        if (auto* p = std::get_if<NoiseResult>(&analysis)) check_plots_noise(*p);
        if (auto* p = std::get_if<TFResult>(&analysis)) check_plot_tf(*p);
        if (auto* p = std::get_if<PZResult>(&analysis)) check_plot_pz(*p);
        if (std::holds_alternative<SensResult>(analysis)) reject_sens_plot();
    };
    auto check_run = [&](const SimulationResult& run) {
        for (const auto& earlier : run.earlier_analyses) check_analysis(earlier);
        check_analysis(run.analysis);
    };
    if (result.step) {
        for (const auto& sub : result.step->results) check_run(sub);
    } else {
        check_run(result);
    }

    FILE* fp = std::fopen(filepath.c_str(), "wb");
    if (!fp) return;
    char stream_buf[256 * 1024];
    std::setvbuf(fp, stream_buf, _IOFBF, sizeof(stream_buf));

    std::string t = title.empty() ? "neospice" : title;

    auto write_analysis = [&](const AnalysisResult& analysis) {
        if (auto* p = std::get_if<ACResult>(&analysis))
            write_plot_ac(fp, *p, t);
        if (auto* p = std::get_if<TransientResult>(&analysis))
            write_plot_transient(fp, *p, t);
        if (auto* p = std::get_if<DCSweepResult>(&analysis))
            write_plot_dc_sweep(fp, *p, t);
        if (auto* p = std::get_if<DCResult>(&analysis))
            write_plot_dc(fp, *p, t);
        if (auto* p = std::get_if<NoiseResult>(&analysis))
            write_plots_noise(fp, *p, t);
        if (auto* p = std::get_if<TFResult>(&analysis))
            write_plot_tf(fp, *p, t);
        if (auto* p = std::get_if<PZResult>(&analysis))
            write_plot_pz(fp, *p, t);
    };

    auto write_run = [&](const SimulationResult& run) {
        for (const auto& earlier : run.earlier_analyses) write_analysis(earlier);
        write_analysis(run.analysis);
    };
    if (result.step) {
        for (const auto& sub : result.step->results) {
            write_run(sub);
        }
    } else {
        write_run(result);
    }

    std::fclose(fp);
}

} // namespace neospice
