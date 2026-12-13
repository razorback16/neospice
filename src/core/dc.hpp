#pragma once
#include "core/circuit.hpp"
#include "core/signal_lookup.hpp"
#include "core/sim_status.hpp"
#include "core/newton.hpp"
#include "event/event_result.hpp"
#include "neospice/types.hpp"
#include <optional>
#include <span>
#include <string>
#include <map>
#include <vector>
#include <stdexcept>

namespace neospice {

struct DCResult {
    std::map<std::string, double> node_voltages;
    std::map<std::string, double> branch_currents;

    double voltage(const std::string& node) const {
        auto it = find_signal(node_voltages, "v", node);
        if (it != node_voltages.end()) return it->second;
        throw std::out_of_range("DC voltage not found: " + node);
    }

    double current(const std::string& dev) const {
        auto it = find_signal(branch_currents, "i", dev);
        if (it != branch_currents.end()) return it->second;
        throw std::out_of_range("DC current not found: " + dev);
    }

    double diff(const std::string& node_p, const std::string& node_n) const {
        return voltage(node_p) - voltage(node_n);
    }

    std::vector<std::string> signal_names() const {
        std::vector<std::string> names;
        names.reserve(node_voltages.size() + branch_currents.size());
        for (const auto& [k, v] : node_voltages) names.push_back(k);
        for (const auto& [k, v] : branch_currents) names.push_back(k);
        return names;
    }

    // Dense storage indexed by node/device ordinal
    std::vector<double> node_voltages_dense;
    std::vector<double> branch_currents_dense;

    // Handle-based O(1) access
    double voltage(NodeId node) const {
        auto idx = static_cast<int32_t>(node);
        if (idx < 0 || idx >= static_cast<int32_t>(node_voltages_dense.size()))
            throw std::out_of_range("Invalid NodeId for voltage access");
        return node_voltages_dense[idx];
    }

    double current(DevId dev) const {
        auto idx = static_cast<int32_t>(dev);
        if (idx < 0 || idx >= static_cast<int32_t>(branch_currents_dense.size()))
            throw std::out_of_range("Invalid DevId for current access");
        return branch_currents_dense[idx];
    }

    double diff(NodeId p, NodeId n) const {
        return voltage(p) - voltage(n);
    }

    SimStatus status;

    // Circuits whose plots use ngspice 47's vector list (uses_ngspice_vectors:
    // event instances or XSPICE MIF devices; empty otherwise).
    //
    // `columns`: every analog vector of the operating point in ngspice 47's
    // order (node equations, then branch equations in CKTsetup order), each
    // with its full ngspice vector name: "a", "va#branch",
    // "auto_dac3#branch_1_0". Repeated raw-file labels stay separate
    // columns; the raw writer writes these in this order. The map keys of
    // the branch currents of hybrid devices are i(<full name>), so
    // current("auto_dac3#branch_1_1") reads the second DAC output.
    struct Column {
        std::string name;  // ngspice vector name
        bool current = false;  // a branch equation
        double value = 0.0;
    };
    std::vector<Column> columns;
    bool ngspice_columns = false;  // columns are set, even when empty
    // The event-node values after EVTop_save (design section 4.8).
    std::optional<event::EventResult> events;
};

struct DCSweepResult {
    std::string sweep_var;
    // The name of ngspice 47's scale vector for the inner sweep
    // (dctrcurv.c:183-192): "v-sweep", "i-sweep", "temp-sweep" or
    // "res-sweep". The raw writer labels the scale with it on the
    // ngspice-columns path (outitf.c guess_type).
    std::string sweep_vector;
    std::vector<double> sweep_values;
    std::map<std::string, std::vector<double>> voltages;
    std::map<std::string, std::vector<double>> currents;

    // Circuits whose plots use ngspice 47's vector list
    // (uses_ngspice_vectors; empty otherwise): every analog vector in
    // ngspice 47's order and spelling (ngspice_vectors), one value per sweep
    // point. The raw writer writes these after the sweep column.
    struct Column {
        std::string name;  // ngspice vector name
        bool current = false;  // a branch equation
        std::vector<double> values;
    };
    std::vector<Column> columns;
    bool ngspice_columns = false;  // columns are set, even when empty

    const std::vector<double>& voltage(const std::string& node) const {
        auto it = find_signal(voltages, "v", node);
        if (it != voltages.end()) return it->second;
        throw std::out_of_range("DC sweep voltage not found: " + node);
    }

    const std::vector<double>& current(const std::string& dev) const {
        auto it = find_signal(currents, "i", dev);
        if (it != currents.end()) return it->second;
        throw std::out_of_range("DC sweep current not found: " + dev);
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
    std::vector<std::vector<double>> voltages_dense;   // [node_idx][sweep_point]
    std::vector<std::vector<double>> currents_dense;    // [dev_idx][sweep_point]

    std::span<const double> voltage(NodeId node) const {
        auto idx = static_cast<int32_t>(node);
        if (idx < 0 || idx >= static_cast<int32_t>(voltages_dense.size()))
            throw std::out_of_range("Invalid NodeId for sweep voltage");
        return voltages_dense[idx];
    }

    std::span<const double> current(DevId dev) const {
        auto idx = static_cast<int32_t>(dev);
        if (idx < 0 || idx >= static_cast<int32_t>(currents_dense.size()))
            throw std::out_of_range("Invalid DevId for sweep current");
        return currents_dense[idx];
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
    std::optional<event::EventResult> events;
};

DCResult solve_dc(Circuit& ckt);
DCResult re_solve_dc(Circuit& ckt);
/// solve_dc without the XSPICE event alternation (EVTop): the operating
/// point of an analysis that calls CKTop directly, such as .sens
/// (cktsens.c:174). Identical to solve_dc for circuits without event
/// instances.
DCResult solve_dc_without_event_op(Circuit& ckt);

class ISolver;

/// The operating-point sequence of ngspice 47 CKTop (cktop.c), shared by .op,
/// DC sweep points, the transient operating point, .tf and .pz.  `firstmode`
/// and `continuemode` are CKTop's arguments: the analysis bit (MODEDCOP,
/// MODETRANOP or MODEDCTRANCURVE) and the caller's MODEUIC bit, with
/// MODEINITJCT and MODEINITFLOAT.  The first NIiter (skipped under
/// .options noopiter) starts from `first_iter_mode` when it is not -1.
/// Then come gmin stepping (gminsteps: 1 dynamic and true gmin, or dynamic
/// only with dyngmin; above 1 spice3 gmin), source stepping (srcsteps: 1
/// Gillespie, above 1 spice3) and OPtran.  The neospice-only aids run only
/// after all of these have failed.  `status` records the stage that
/// converged.  `rc`, when given, takes CKTop's return code: 0 on success
/// (a neospice-only aid included), OPtran's E_TIMESTEP (106) when it ran
/// and failed (optran.c:814-821), else the code CKTop had before OPtran
/// (cktop.c:47, 93-96): 1 when no stage ran, E_ITERLIM (103) otherwise.
NewtonResult ckt_op(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                    int firstmode, int continuemode, SimStatus& status,
                    NewtonWorkspace* workspace = nullptr, int first_iter_mode = -1,
                    int* rc = nullptr);

DCSweepResult solve_dc_sweep(Circuit& ckt, const std::vector<DCSweepParam>& params);
/// The XSPICE event DC sweep driver (plan D1, D2); defined in
/// core/dc_sweep_events.cpp. solve_dc_sweep dispatches here for event circuits.
DCSweepResult solve_dc_sweep_events(Circuit& ckt, const std::vector<DCSweepParam>& params);

} // namespace neospice
