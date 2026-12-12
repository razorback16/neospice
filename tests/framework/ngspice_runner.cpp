#include "framework/ngspice_runner.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

namespace neospice {

NgspiceRunner::NgspiceRunner() = default;

std::string NgspiceRunner::find_plot(const std::string& prefix) {
    char** plots = ng_.all_plots();
    if (!plots) throw std::runtime_error("ngSpice_AllPlots returned null");

    std::string best;
    for (int i = 0; plots[i]; ++i) {
        std::string p = plots[i];
        std::string lower = p;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
        if (lower.find(prefix) == 0) {
            if (best.empty() || p > best)
                best = p;
        }
    }
    if (best.empty())
        throw std::runtime_error("No plot found with prefix '" + prefix + "'");
    return best;
}

std::vector<std::string> NgspiceRunner::vec_names(const std::string& plot) {
    std::vector<std::string> names;
    char** vecs = ng_.all_vecs(plot);
    if (!vecs) return names;
    for (int i = 0; vecs[i]; ++i)
        names.emplace_back(vecs[i]);
    return names;
}

std::string NgspiceRunner::normalize_name(const std::string& name) {
    std::string n = name;
    std::transform(n.begin(), n.end(), n.begin(), ::tolower);

    // The shared library API returns bare internal names while the .raw file
    // format wraps them: node "mid" -> "v(mid)", "v1#branch" -> "i(v1)".
    // Convert to .raw-compatible names so the comparator sees matching keys.

    // Branch current: "v1#branch" -> "i(v1)"
    auto hash_pos = n.find("#branch");
    if (hash_pos != std::string::npos) {
        std::string dev = n.substr(0, hash_pos);
        n = "i(" + dev + ")";
    }

    // LTRA port currents: ngspice 47 allocates the two branch equations with
    // CKTmkVolt(..., "i1"/"i2") (ltraset.c:176,182), so the vectors are named
    // "o1#i1"/"o1#i2" (nested: "o.x1.o1#i1") and carry no "#branch" marker.
    // They hold currents; key them as neospice publishes them, "i(o1#i1)".
    else if (n.size() > 3 && n[0] == 'o' &&
             (n.ends_with("#i1") || n.ends_with("#i2")) &&
             n.find('#') == n.size() - 3) {
        n = "i(" + n + ")";
    }

    // Strip XSPICE POLY wrapper: i(a$poly$e.x1.eos) -> i(e.x1.eos)
    if (n.size() > 2 && n[0] == 'i' && n[1] == '(') {
        const std::string poly_prefix = "a$poly$";
        size_t pos = n.find(poly_prefix, 2);
        if (pos != std::string::npos) {
            n = "i(" + n.substr(pos + poly_prefix.size());
        }
    }
    // Scale/sweep vectors and special names — keep bare
    else if (n == "time" || n == "frequency" || n == "v-sweep" || n == "i-sweep" ||
             n == "temp-sweep" || n == "res-sweep" || n == "onoise_spectrum" || n == "inoise_spectrum") {
        // no wrapping
    }
    // Bare node name — wrap as voltage: "mid" -> "v(mid)"
    else {
        n = "v(" + n + ")";
    }
    return n;
}

namespace {
// True for the plot type names ngspice gives an operating point: "op1", "op2".
bool is_op_plot_name(const std::string& name, int* number) {
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    if (lower.size() < 2 || lower.compare(0, 2, "op") != 0) return false;
    int n = 0;
    for (size_t i = 2; i < lower.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(lower[i]))) return false;
        n = n * 10 + (lower[i] - '0');
    }
    *number = n;
    return true;
}
} // namespace

OpPlotResult NgspiceRunner::run_op_columns(const std::string& cir_path) {
    ng_.reset();
    ng_.set_definition_errors(NgspiceLib::DefinitionErrors::RecordOnly);
    OpPlotResult result;
    try {
        ng_.load_circuit(cir_path);
        result.load = ng_.last_operation();
        ng_.command("run");
        result.run = ng_.last_operation();
    } catch (...) {
        ng_.set_definition_errors(NgspiceLib::DefinitionErrors::Reject);
        throw;
    }
    ng_.set_definition_errors(NgspiceLib::DefinitionErrors::Reject);
    OpPlotResult plot = read_op_columns();
    plot.load = std::move(result.load);
    plot.run = std::move(result.run);
    return plot;
}

OpPlotResult NgspiceRunner::read_op_columns() {
    OpPlotResult result;
    char** plots = ng_.all_plots();
    if (!plots) throw std::runtime_error("ngSpice_AllPlots returned null");

    // Select the operating point by plot name, the newest if several.
    int best = -1;
    for (int i = 0; plots[i]; ++i) {
        int number = 0;
        if (is_op_plot_name(plots[i], &number) && number > best) {
            best = number;
            result.plot = plots[i];
        }
    }
    for (int i = 0; plots[i]; ++i) {
        const std::string name = plots[i];
        if (name == result.plot) continue;
        std::string lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
        if (lower == "const") continue; // the constants plot is not an analysis
        ExtraAnalysis extra;
        extra.plot = name;
        for (const auto& vec : vec_names(name)) {
            pvector_info vi = ng_.get_vec_info(name + "." + vec);
            ++extra.vectors;
            if (vi) extra.points = std::max(extra.points, static_cast<int>(vi->v_length));
        }
        result.extra_analyses.push_back(std::move(extra));
    }
    if (result.plot.empty()) return result;
    result.plot_found = true;
    result.plot_complete = true;

    for (const auto& raw_name : vec_names(result.plot)) {
        pvector_info vi = ng_.get_vec_info(result.plot + "." + raw_name);
        if (!vi || vi->v_length == 0) {
            result.plot_complete = false;
            continue;
        }
        OpColumn column;
        column.full_name = raw_name;
        std::transform(column.full_name.begin(), column.full_name.end(),
                       column.full_name.begin(), ::tolower);
        column.display_name = normalize_name(raw_name);
        const int last = vi->v_length - 1;
        column.value = vi->v_compdata ? vi->v_compdata[last].cx_real : vi->v_realdata[last];
        result.columns.push_back(std::move(column));
    }
    // The library lists a plot's vectors newest first; the raw file lists them
    // oldest first. `occurrence` is the raw-file ordinal of a repeated display
    // name, so it counts from the end of the library's list.
    std::map<std::string, int> seen;
    for (auto it = result.columns.rbegin(); it != result.columns.rend(); ++it)
        it->occurrence = seen[it->display_name]++;
    return result;
}

DCResult NgspiceRunner::run_dc(const std::string& cir_path) {
    ng_.reset();
    ng_.load_circuit(cir_path);
    ng_.command("run");
    return read_dc();
}

DCResult NgspiceRunner::read_dc() {

    std::string plot = find_plot("op");
    auto names = vec_names(plot);

    DCResult result;
    last_dc_columns_.clear();
    for (const auto& raw_name : names) {
        std::string qname = plot + "." + raw_name;
        pvector_info vi = ng_.get_vec_info(qname);
        if (!vi || vi->v_length == 0) continue;

        std::string name = normalize_name(raw_name);
        int last = vi->v_length - 1;
        double value = vi->v_compdata
            ? vi->v_compdata[last].cx_real
            : vi->v_realdata[last];

        // The maps below key by display name, so a repeated name overwrites.
        // The ordered vector keeps every column.
        OpColumn column;
        column.full_name = raw_name;
        std::transform(column.full_name.begin(), column.full_name.end(),
                       column.full_name.begin(), ::tolower);
        column.display_name = name;
        column.value = value;
        last_dc_columns_.push_back(std::move(column));

        if (name.find("v(") == 0 || name == "v-sweep") {
            result.node_voltages[name] = value;
        } else if (name.find("i(") == 0 || name.find("#branch") != std::string::npos) {
            result.branch_currents[name] = value;
        } else {
            result.node_voltages[name] = value;
        }
    }
    std::map<std::string, int> seen;  // raw-file ordinal, as in read_op_columns()
    for (auto it = last_dc_columns_.rbegin(); it != last_dc_columns_.rend(); ++it)
        it->occurrence = seen[it->display_name]++;
    return result;
}

std::map<std::string, double> NgspiceRunner::read_last_values(const std::string& prefix) {
    const std::string plot = find_plot(prefix);
    std::map<std::string, double> values;
    for (const auto& raw_name : vec_names(plot)) {
        pvector_info vi = ng_.get_vec_info(plot + "." + raw_name);
        if (!vi || vi->v_length == 0) continue;
        const int last = vi->v_length - 1;
        std::string name = raw_name;
        std::transform(name.begin(), name.end(), name.begin(), ::tolower);
        values[name] = vi->v_compdata ? vi->v_compdata[last].cx_real : vi->v_realdata[last];
    }
    return values;
}

DCSweepResult NgspiceRunner::run_dc_sweep(const std::string& cir_path) {
    ng_.reset();
    ng_.load_circuit(cir_path);
    ng_.command("run");
    return read_dc_sweep();
}

DCSweepResult NgspiceRunner::read_dc_sweep() {

    std::string plot = find_plot("dc");
    auto names = vec_names(plot);

    DCSweepResult result;
    for (const auto& raw_name : names) {
        std::string qname = plot + "." + raw_name;
        pvector_info vi = ng_.get_vec_info(qname);
        if (!vi || vi->v_length <= 0 || !vi->v_realdata || vi->v_compdata)
            throw std::runtime_error("Invalid real DC sweep vector: " + qname);

        std::string name = normalize_name(raw_name);
        std::vector<double> data(vi->v_length);
        for (int i = 0; i < vi->v_length; ++i) {
            data[i] = vi->v_realdata[i];
            if (!std::isfinite(data[i]))
                throw std::runtime_error("Nonfinite DC sweep vector: " + qname);
        }

        // dctrcurv.c names the coordinate after the swept quantity.
        if (name == "v-sweep" || name == "i-sweep" || name == "temp-sweep" ||
            name == "res-sweep") {
            result.sweep_var = name;
            result.sweep_values = std::move(data);
        } else if (name.find("v(") == 0) {
            result.voltages[name] = std::move(data);
        } else if (name.find("i(") == 0 || name.find("#branch") != std::string::npos) {
            result.currents[name] = std::move(data);
        } else {
            result.voltages[name] = std::move(data);
        }
    }
    if (result.sweep_values.empty() || (result.voltages.empty() && result.currents.empty()))
        throw std::runtime_error("DC sweep has no coordinates or observable signals");
    for (const auto* signals : {&result.voltages, &result.currents})
        for (const auto& [name, values] : *signals)
            if (values.size() != result.sweep_values.size())
                throw std::runtime_error("Incomplete DC sweep vector: " + name);
    return result;
}

TransientResult NgspiceRunner::run_transient(const std::string& cir_path) {
    ng_.reset();
    ng_.load_circuit(cir_path);
    ng_.command("run");
    return read_transient();
}

TransientResult NgspiceRunner::read_transient() {

    std::string plot = find_plot("tran");
    auto names = vec_names(plot);

    TransientResult result;
    for (const auto& raw_name : names) {
        std::string qname = plot + "." + raw_name;
        pvector_info vi = ng_.get_vec_info(qname);
        if (!vi || vi->v_length == 0) continue;

        std::string name = normalize_name(raw_name);
        std::vector<double> data(vi->v_length);
        for (int i = 0; i < vi->v_length; ++i)
            data[i] = vi->v_realdata[i];

        if (name == "time") {
            result.time = std::move(data);
        } else if (name.find("v(") == 0) {
            result.voltages[name] = std::move(data);
        } else if (name.find("i(") == 0 || name.find("#branch") != std::string::npos) {
            result.currents[name] = std::move(data);
        } else {
            result.voltages[name] = std::move(data);
        }
    }
    return result;
}

ACResult NgspiceRunner::run_ac(const std::string& cir_path) {
    ng_.reset();
    ng_.load_circuit(cir_path);
    ng_.command("run");
    return read_ac();
}

ACResult NgspiceRunner::read_ac() {

    std::string plot = find_plot("ac");
    auto names = vec_names(plot);

    ACResult result;
    for (const auto& raw_name : names) {
        std::string qname = plot + "." + raw_name;
        pvector_info vi = ng_.get_vec_info(qname);
        if (!vi || vi->v_length == 0) continue;

        std::string name = normalize_name(raw_name);

        if (name == "frequency") {
            result.frequency.resize(vi->v_length);
            for (int i = 0; i < vi->v_length; ++i)
                result.frequency[i] = vi->v_compdata
                    ? vi->v_compdata[i].cx_real
                    : vi->v_realdata[i];
        } else {
            std::vector<std::complex<double>> cdata(vi->v_length);
            if (vi->v_compdata) {
                for (int i = 0; i < vi->v_length; ++i)
                    cdata[i] = {vi->v_compdata[i].cx_real, vi->v_compdata[i].cx_imag};
            } else {
                for (int i = 0; i < vi->v_length; ++i)
                    cdata[i] = {vi->v_realdata[i], 0.0};
            }
            if (name.find("v(") == 0) {
                result.voltages[name] = std::move(cdata);
            } else if (name.find("i(") == 0 || name.find("#branch") != std::string::npos) {
                result.currents[name] = std::move(cdata);
            } else {
                result.voltages[name] = std::move(cdata);
            }
        }
    }
    return result;
}

NgspiceNoiseResult NgspiceRunner::run_noise(const std::string& cir_path) {
    ng_.reset();
    ng_.load_circuit(cir_path);
    ng_.command("run");
    return read_noise();
}

NgspiceNoiseResult NgspiceRunner::read_noise() {

    // Noise produces two plots: spectral density (many points) and integrated
    // noise (single point). Find the spectral density plot.
    char** plots = ng_.all_plots();
    if (!plots) throw std::runtime_error("ngSpice_AllPlots returned null");

    std::string spectral_plot;
    for (int i = 0; plots[i]; ++i) {
        std::string p = plots[i];
        std::string lower = p;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
        if (lower.find("noise") != 0) continue;

        auto vnames = vec_names(p);
        for (const auto& vn : vnames) {
            std::string qname = p + "." + vn;
            pvector_info vi = ng_.get_vec_info(qname);
            if (vi && vi->v_length > 1) {
                spectral_plot = p;
                break;
            }
        }
        if (!spectral_plot.empty()) break;
    }
    if (spectral_plot.empty())
        throw std::runtime_error("No noise spectral density plot found");

    auto names = vec_names(spectral_plot);
    NgspiceNoiseResult result;

    for (const auto& raw_name : names) {
        std::string qname = spectral_plot + "." + raw_name;
        pvector_info vi = ng_.get_vec_info(qname);
        if (!vi || vi->v_length == 0) continue;

        std::string name = normalize_name(raw_name);
        std::vector<double> data(vi->v_length);
        for (int i = 0; i < vi->v_length; ++i)
            data[i] = vi->v_realdata[i];

        if (name == "frequency")
            result.frequency = std::move(data);
        else if (name == "onoise_spectrum")
            result.onoise_spectrum = std::move(data);
        else if (name == "inoise_spectrum")
            result.inoise_spectrum = std::move(data);
    }

    if (result.frequency.empty() || result.onoise_spectrum.empty() || result.inoise_spectrum.empty())
        throw std::runtime_error("Noise spectral plot missing expected variables");

    return result;
}

} // namespace neospice
