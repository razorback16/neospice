#pragma once
#include "core/circuit.hpp"
#include "core/signal_lookup.hpp"
#include "core/dc.hpp"
#include "core/sim_status.hpp"
#include "event/event_result.hpp"
#include <memory>
#include <optional>
#include "neospice/types.hpp"
#include <complex>
#include <span>
#include <vector>
#include <string>
#include <map>
#include <cmath>
#include <stdexcept>

namespace neospice {

struct ACResult {
    std::vector<double> frequency;
    std::map<std::string, std::vector<std::complex<double>>> voltages;
    std::map<std::string, std::vector<std::complex<double>>> currents;

    // Circuits whose plots use ngspice 47's vector list
    // (uses_ngspice_vectors; empty otherwise): every analog vector in
    // ngspice 47's order and spelling (ngspice_vectors), one value per
    // frequency. The raw writer writes these after the frequency column.
    struct Column {
        std::string name;  // ngspice vector name
        bool current = false;  // a branch equation
        std::vector<std::complex<double>> values;
    };
    std::vector<Column> columns;
    bool ngspice_columns = false;  // columns are set, even when empty

    const std::vector<std::complex<double>>& voltage(const std::string& node) const {
        auto it = find_signal(voltages, "v", node);
        if (it != voltages.end()) return it->second;
        throw std::out_of_range("AC voltage not found: " + node);
    }

    const std::vector<std::complex<double>>& current(const std::string& dev) const {
        auto it = find_signal(currents, "i", dev);
        if (it != currents.end()) return it->second;
        throw std::out_of_range("AC current not found: " + dev);
    }

    std::vector<double> magnitude_db(const std::string& node) const {
        const auto& v = voltage(node);
        std::vector<double> result(v.size());
        for (std::size_t i = 0; i < v.size(); ++i)
            result[i] = 20.0 * std::log10(std::max(std::abs(v[i]), 1e-30));
        return result;
    }

    std::vector<double> phase_deg(const std::string& node) const {
        const auto& v = voltage(node);
        std::vector<double> result(v.size());
        for (std::size_t i = 0; i < v.size(); ++i)
            result[i] = std::atan2(v[i].imag(), v[i].real()) * (180.0 / M_PI);
        return result;
    }

    std::vector<double> magnitude(const std::string& node) const {
        const auto& v = voltage(node);
        std::vector<double> result(v.size());
        for (std::size_t i = 0; i < v.size(); ++i)
            result[i] = std::abs(v[i]);
        return result;
    }

    std::vector<std::complex<double>> diff(const std::string& node_p,
                                           const std::string& node_n) const {
        const auto& vp = voltage(node_p);
        const auto& vn = voltage(node_n);
        std::vector<std::complex<double>> result(vp.size());
        for (std::size_t i = 0; i < vp.size(); ++i)
            result[i] = vp[i] - vn[i];
        return result;
    }

    std::vector<double> diff_magnitude_db(const std::string& node_p,
                                          const std::string& node_n) const {
        auto d = diff(node_p, node_n);
        std::vector<double> result(d.size());
        for (std::size_t i = 0; i < d.size(); ++i)
            result[i] = 20.0 * std::log10(std::max(std::abs(d[i]), 1e-30));
        return result;
    }

    std::vector<double> current_magnitude_db(const std::string& dev) const {
        const auto& c = current(dev);
        std::vector<double> result(c.size());
        for (std::size_t i = 0; i < c.size(); ++i)
            result[i] = 20.0 * std::log10(std::max(std::abs(c[i]), 1e-30));
        return result;
    }

    std::vector<double> current_phase_deg(const std::string& dev) const {
        const auto& c = current(dev);
        std::vector<double> result(c.size());
        for (std::size_t i = 0; i < c.size(); ++i)
            result[i] = std::atan2(c[i].imag(), c[i].real()) * (180.0 / M_PI);
        return result;
    }

    std::vector<double> current_magnitude(const std::string& dev) const {
        const auto& c = current(dev);
        std::vector<double> result(c.size());
        for (std::size_t i = 0; i < c.size(); ++i)
            result[i] = std::abs(c[i]);
        return result;
    }

    std::vector<std::string> signal_names() const {
        std::vector<std::string> names;
        names.reserve(voltages.size() + currents.size());
        for (const auto& [k, v] : voltages) names.push_back(k);
        for (const auto& [k, v] : currents) names.push_back(k);
        return names;
    }

    // Dense storage indexed by node/device ordinal
    std::vector<std::vector<std::complex<double>>> voltages_dense;
    std::vector<std::vector<std::complex<double>>> currents_dense;

    std::span<const std::complex<double>> voltage(NodeId node) const {
        auto idx = static_cast<int32_t>(node);
        if (idx < 0 || idx >= static_cast<int32_t>(voltages_dense.size()))
            throw std::out_of_range("Invalid NodeId for voltage access");
        return voltages_dense[idx];
    }

    std::span<const std::complex<double>> current(DevId dev) const {
        auto idx = static_cast<int32_t>(dev);
        if (idx < 0 || idx >= static_cast<int32_t>(currents_dense.size()))
            throw std::out_of_range("Invalid DevId for current access");
        return currents_dense[idx];
    }

    // Derived quantities — return vector (computed on access)
    std::vector<double> magnitude_db(NodeId node) const {
        auto v = voltage(node);
        std::vector<double> result(v.size());
        for (std::size_t i = 0; i < v.size(); ++i)
            result[i] = 20.0 * std::log10(std::max(std::abs(v[i]), 1e-30));
        return result;
    }

    std::vector<double> phase_deg(NodeId node) const {
        auto v = voltage(node);
        std::vector<double> result(v.size());
        for (std::size_t i = 0; i < v.size(); ++i)
            result[i] = std::atan2(v[i].imag(), v[i].real()) * (180.0 / M_PI);
        return result;
    }

    std::vector<double> magnitude(NodeId node) const {
        auto v = voltage(node);
        std::vector<double> result(v.size());
        for (std::size_t i = 0; i < v.size(); ++i)
            result[i] = std::abs(v[i]);
        return result;
    }

    std::vector<std::complex<double>> diff(NodeId p, NodeId n) const {
        auto vp = voltage(p);
        auto vn = voltage(n);
        std::vector<std::complex<double>> result(vp.size());
        for (std::size_t i = 0; i < vp.size(); ++i)
            result[i] = vp[i] - vn[i];
        return result;
    }

    std::vector<double> diff_magnitude_db(NodeId p, NodeId n) const {
        auto d = diff(p, n);
        std::vector<double> result(d.size());
        for (std::size_t i = 0; i < d.size(); ++i)
            result[i] = 20.0 * std::log10(std::max(std::abs(d[i]), 1e-30));
        return result;
    }

    SimStatus status;
    std::optional<event::EventResult> events;
    // .options keepopinfo: the "AC Operating Point" plot ngspice 47 writes
    // before the AC plot (acan.c:155-166); see keepopinfo_operating_point.
    // A shared pointer, as in NoiseResult and PZResult.
    std::shared_ptr<const DCResult> keepopinfo_plot;
};

/// The operating-point plot of `.options keepopinfo`. ACan, NOISEan and PZan
/// write it after the MODEINITSMSIG CKTload as a real plot with no scale
/// vector, from CKTnames, as "AC Operating Point" (acan.c:155-166), "NOISE
/// Operating Point" (noisean.c:221-234) or "Distortion Operating Point"
/// (pzan.c:53-65). Its one point is CKTdump's CKTrhsOld (cktdump.c:37-41):
/// the operating point CKTop left, or under noopac the vector the job's
/// previous analysis left. `rhs_old` is that vector; the result has the
/// vectors of the circuit's .op result (DCResult), so the raw writer lists
/// them as it lists the .op plot.
DCResult keepopinfo_operating_point(const Circuit& ckt, const std::vector<double>& rhs_old);

struct ACOptions {
    const DCResult* op_from = nullptr;
};

/// Starts an AC or noise solver from the pivot order of the operating point:
/// ngspice factors the small-signal matrix of both analyses on the circuit
/// matrix that the operating point already ordered.
void adopt_operating_point_pivots(const Circuit& ckt, ISolver& solver);

/// ngspice 47 re-solves the operating point at every frequency when a B source
/// names `hertz` (acan.c:251-300, noisean.c:371-429); neospice does not, so an
/// AC or noise analysis on such a circuit is refused.
void require_no_hertz_expressions(const Circuit& ckt, const char* analysis);

ACResult solve_ac(Circuit& ckt, ACMode mode,
                  int npoints, double fstart, double fstop);
ACResult solve_ac(Circuit& ckt, ACMode mode,
                  int npoints, double fstart, double fstop,
                  const ACOptions& opts);

ACResult re_solve_ac(Circuit&, ACMode, int, double, double);

} // namespace neospice
