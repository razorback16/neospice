#pragma once
#include "core/circuit.hpp"
#include "core/signal_lookup.hpp"
#include "core/dc.hpp"
#include "event/event_result.hpp"
#include <optional>
#include "core/sim_status.hpp"
#include "core/timestep.hpp"
#include "neospice/types.hpp"
#include <span>
#include <vector>
#include <string>
#include <map>
#include <stdexcept>

namespace neospice {

enum class IntegrationMethod { TRAPEZOIDAL, GEAR2 };

struct TransientResult {
    std::vector<double> time;
    std::map<std::string, std::vector<double>> voltages;
    std::map<std::string, std::vector<double>> currents;
    int rejected_steps = 0;  // diagnostic

    // Circuits whose plots use ngspice 47's vector list (uses_ngspice_vectors:
    // event instances or XSPICE MIF devices; empty otherwise).
    //
    // `columns`: every analog vector of the transient in ngspice 47's order
    // and spelling (node equations, then branch equations in CKTsetup
    // order; the list ngspice_vectors builds for DCResult::columns too),
    // one value per point of `time`. Repeated raw-file labels stay separate
    // columns; the raw writer writes these in this order. On failure the
    // columns hold the points up to the last accepted one.
    struct Column {
        std::string name;  // ngspice vector name
        bool current = false;  // a branch equation
        std::vector<double> values;
    };
    std::vector<Column> columns;
    bool ngspice_columns = false;  // columns are set, even when empty
    // The event-node histories of the run, make_event_result(kernel,
    // "tran"), with EVTop's/DCtran's return code.
    std::optional<event::EventResult> events;

    const std::vector<double>& voltage(const std::string& node) const {
        auto it = find_signal(voltages, "v", node);
        if (it != voltages.end()) return it->second;
        throw std::out_of_range("Transient voltage not found: " + node);
    }

    const std::vector<double>& current(const std::string& dev) const {
        auto it = find_signal(currents, "i", dev);
        if (it != currents.end()) return it->second;
        throw std::out_of_range("Transient current not found: " + dev);
    }

    std::vector<double> diff(const std::string& node_p, const std::string& node_n) const {
        const auto& vp = voltage(node_p);
        const auto& vn = voltage(node_n);
        std::vector<double> result(vp.size());
        for (std::size_t i = 0; i < vp.size(); ++i)
            result[i] = vp[i] - vn[i];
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
    std::vector<std::vector<double>> voltages_dense;   // [node_idx][timepoint]
    std::vector<std::vector<double>> currents_dense;    // [dev_idx][timepoint]

    std::span<const double> voltage(NodeId node) const {
        auto idx = static_cast<int32_t>(node);
        if (idx < 0 || idx >= static_cast<int32_t>(voltages_dense.size()))
            throw std::out_of_range("Invalid NodeId for voltage access");
        return voltages_dense[idx];
    }

    std::span<const double> current(DevId dev) const {
        auto idx = static_cast<int32_t>(dev);
        if (idx < 0 || idx >= static_cast<int32_t>(currents_dense.size()))
            throw std::out_of_range("Invalid DevId for current access");
        return currents_dense[idx];
    }

    std::span<const double> time_span() const {
        return std::span<const double>(time);
    }

    std::vector<double> diff(NodeId p, NodeId n) const {
        auto vp = voltage(p);
        auto vn = voltage(n);
        std::vector<double> result(vp.size());
        for (std::size_t i = 0; i < vp.size(); ++i)
            result[i] = vp[i] - vn[i];
        return result;
    }

    SimStatus status;
};

struct TransientOptions {
    const DCResult* ic_from = nullptr;
    bool uic = false;
    double tstart = 0;  // output start time (simulation still runs from t=0)
    double tmax = 0;    // .tran TMAX (TRANmaxStep); 0 means not given
};

/// ngspice 47 TRANinit (traninit.c): the maximum step is TMAX when given.
/// Otherwise it is TSTEP when TSTEP < (TSTOP - TSTART)/50 and option
/// nostepsizelimit is unset, and (TSTOP - TSTART)/50 in every other case.
double transient_max_step(double tstep, double tstop, double tstart, double tmax,
                          bool nostepsizelimit);

TransientResult solve_transient(Circuit& ckt, double tstep, double tstop,
                                bool uic = false, double tstart = 0, double tmax = 0);
TransientResult solve_transient(Circuit& ckt, double tstep, double tstop,
                                const TransientOptions& opts);

} // namespace neospice
