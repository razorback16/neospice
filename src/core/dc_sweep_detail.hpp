// The DC sweep helpers that both DCtrCurv drivers use: the analog sweep
// (solve_dc_sweep, core/dc.cpp) and the XSPICE event sweep
// (solve_dc_sweep_events, core/dc_sweep_events.cpp). Translated from ngspice
// 47 src/spicelib/analysis/dctrcurv.c (plan decision D1): the sweep levels and
// their lookup, the start values, the stop test, the next step, the restore
// at the end, and the result columns of every point (CKTdump).
//
// Only core/dc.cpp and core/dc_sweep_events.cpp include this header.
#pragma once

#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "core/ngspice_vectors.hpp"
#include "devices/asrc/asrc_device.hpp"
#include "devices/isource.hpp"
#include "devices/ltra.hpp"
#include "devices/resistor.hpp"
#include "devices/vsource.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace neospice::dc_sweep_detail {

constexpr double kCelsiusToKelvin = 273.15;  // CONSTCtoK

enum class SweepKind { Vsource, Isource, Resistor, Temperature };

struct SweepLevel {
    SweepKind kind = SweepKind::Vsource;
    std::string name;
    Device* device = nullptr;
    double start = 0.0;
    double stop = 0.0;
    double step = 0.0;
    double saved = 0.0;        // TRCVvSave
    bool saved_given = false;  // TRCVgSave
};

inline std::string lower_name(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

// inp2dot.c rejects only a zero step.  A step that points away from stop is
// accepted: dctrcurv.c's stop test ends that level before its first point.
inline void validate_sweep_range(const DCSweepParam& p) {
    if (!std::isfinite(p.start) || !std::isfinite(p.stop) || !std::isfinite(p.step) ||
        p.step == 0.0)
        throw std::invalid_argument("DC sweep requires finite endpoints and a finite nonzero step");
    // ngspice would loop forever on this sweep; neospice rejects it.
    if (p.start + p.step == p.start)
        throw std::invalid_argument("DC sweep step is too small to advance the source value");
}

// Look the names up in dctrcurv.c's order: resistor, voltage source,
// current source, then the reserved name TEMP.  params[0] is the inner
// (fastest) sweep, as TRCVvName[0] is in ngspice.
inline std::vector<SweepLevel> resolve_levels(Circuit& ckt,
                                              const std::vector<DCSweepParam>& params) {
    std::vector<SweepLevel> levels;
    for (const auto& p : params) {
        SweepLevel level;
        level.name = lower_name(p.source_name);
        level.start = p.start;
        level.stop = p.stop;
        level.step = p.step;
        for (auto& dev : ckt.devices()) {
            if (lower_name(dev->name()) != level.name) continue;
            if (dynamic_cast<Resistor*>(dev.get())) {
                level.kind = SweepKind::Resistor;
                level.device = dev.get();
                break;
            }
        }
        if (!level.device) {
            for (auto& dev : ckt.devices()) {
                if (lower_name(dev->name()) != level.name) continue;
                if (dynamic_cast<VSource*>(dev.get())) {
                    level.kind = SweepKind::Vsource;
                    level.device = dev.get();
                    break;
                }
                if (dynamic_cast<ISource*>(dev.get())) {
                    level.kind = SweepKind::Isource;
                    level.device = dev.get();
                    break;
                }
            }
        }
        if (!level.device) {
            if (level.name != "temp")
                throw std::invalid_argument("DC sweep: source '" + p.source_name + "' not found");
            level.kind = SweepKind::Temperature;
        }
        levels.push_back(level);
    }
    return levels;
}

// The scale vector of the plot, named by the type of the inner sweep
// (dctrcurv.c:183-192, IFnewUid).
inline const char* sweep_vector_name(SweepKind kind) {
    switch (kind) {
    case SweepKind::Vsource: return "v-sweep";
    case SweepKind::Isource: return "i-sweep";
    case SweepKind::Temperature: return "temp-sweep";
    case SweepKind::Resistor: return "res-sweep";
    }
    return "?-sweep";
}

// Swept values live where dctrcurv.c keeps them: VSRCdcValue,
// ISRCdcValue, RESresist (the nominal resistance) and CKTtemp (kelvin).
inline double value_of(const Circuit& ckt, const SweepLevel& level) {
    switch (level.kind) {
    case SweepKind::Vsource:  return static_cast<VSource*>(level.device)->dc_value();
    case SweepKind::Isource:  return static_cast<ISource*>(level.device)->dc_value();
    case SweepKind::Resistor: return static_cast<Resistor*>(level.device)->resistance_nom();
    case SweepKind::Temperature: return ckt.options.temp - kCelsiusToKelvin;
    }
    return 0.0;
}

// RESupdate_conduct: the conductance follows the new nominal resistance
// at the present temperature.
inline void set_resistance(Circuit& ckt, Resistor* r, double value) {
    r->set_value(value);
    r->process_temperature(ckt.options.temp, ckt.options.tnom);
}

// CKTtemp (and inp_evaluate_temper) at the new circuit temperature.
inline void set_temperature(Circuit& ckt, double kelvin) {
    ckt.options.temp = kelvin;
    ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
}

inline void set_start(Circuit& ckt, SweepLevel& level) {
    switch (level.kind) {
    case SweepKind::Vsource:
        static_cast<VSource*>(level.device)->set_dc_value(level.start);
        break;
    case SweepKind::Isource:
        static_cast<ISource*>(level.device)->set_dc_value(level.start);
        break;
    case SweepKind::Resistor:
        set_resistance(ckt, static_cast<Resistor*>(level.device), level.start);
        break;
    case SweepKind::Temperature:
        set_temperature(ckt, level.start + kCelsiusToKelvin);
        break;
    }
}

// CKTtime is what behavioral sources read as TIME (ifeval.c).  Voltage
// and current sources do not see it: in MODEDC their waveforms are
// evaluated at time 0 (vsrcload.c, isrcload.c).
inline std::vector<ASRCDevice*> behavioral_sources(Circuit& ckt) {
    std::vector<ASRCDevice*> asources;
    for (auto& dev : ckt.devices())
        if (auto* bs = dynamic_cast<ASRCDevice*>(dev.get())) asources.push_back(bs);
    return asources;
}
struct SourceTime {
    std::vector<ASRCDevice*>& b;
    double saved;
};
inline void set_ckt_time(Circuit& ckt, std::vector<ASRCDevice*>& asources, double t) {
    ckt.integrator_ctx.current_time = t;
    for (auto* bs : asources) bs->set_time(t);
}

// Save the swept quantities and put them back however the sweep ends,
// as the "all done, lets put everything back" block does.  dctrcurv.c
// saves each level just before it applies that level's start value, so
// when both levels name one source the outer level saves the inner start
// value, and the restore (inner level first) leaves the source there.
inline void save_level(const Circuit& ckt, SweepLevel& level) {
    switch (level.kind) {
    case SweepKind::Vsource: {
        auto* vs = static_cast<VSource*>(level.device);
        level.saved = vs->dc_value();
        level.saved_given = vs->dc_given();
        break;
    }
    case SweepKind::Isource: {
        auto* is = static_cast<ISource*>(level.device);
        level.saved = is->dc_value();
        level.saved_given = is->dc_given();
        break;
    }
    case SweepKind::Resistor:
        level.saved = static_cast<Resistor*>(level.device)->resistance_nom();
        break;
    case SweepKind::Temperature:
        level.saved = ckt.options.temp;
        break;
    }
}

struct RestoreSweep {
    std::vector<SweepLevel>& levels;
    SourceTime& times;
    Circuit& ckt;
    std::size_t saved_count = 0;  // levels whose value has been saved
    // Put the source time back. The event driver leaves CKTtime at the last
    // sweep value, as DCtrCurv does (plan D2 item 4).
    bool restore_time = true;
    ~RestoreSweep() {
        for (std::size_t k = 0; k < saved_count; ++k) {
            auto& level = levels[k];
            switch (level.kind) {
            case SweepKind::Vsource: {
                auto* vs = static_cast<VSource*>(level.device);
                vs->set_dc_value(level.saved);
                vs->set_dc_given(level.saved_given);
                break;
            }
            case SweepKind::Isource: {
                auto* is = static_cast<ISource*>(level.device);
                is->set_dc_value(level.saved);
                is->set_dc_given(level.saved_given);
                break;
            }
            case SweepKind::Resistor: {
                auto* r = static_cast<Resistor*>(level.device);
                r->set_value(level.saved);
                r->process_temperature(ckt.options.temp, ckt.options.tnom);
                break;
            }
            case SweepKind::Temperature:
                ckt.options.temp = level.saved;
                break;
            }
        }
        // ngspice leaves CKTtime at the last sweep value.  neospice's
        // other analyses do not reset source time themselves, so the
        // analog sweep does not leak its pseudo-time into them.
        if (restore_time) {
            ckt.integrator_ctx.current_time = times.saved;
            for (auto* bs : times.b) bs->set_time(times.saved);
        }
        try {
            ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
        } catch (...) {
            // A restore must not throw from a destructor; the next
            // analysis re-applies the temperature and reports errors.
        }
    }
};

// Every level was resolved before the first modification (dctrcurv.c's
// "found" loop); now save each level and apply its start value.
inline void apply_start_values(Circuit& ckt, std::vector<SweepLevel>& levels,
                               RestoreSweep& restore) {
    for (auto& level : levels) {
        save_level(ckt, level);
        ++restore.saved_count;
        if (level.kind == SweepKind::Vsource)
            static_cast<VSource*>(level.device)->set_dc_given(true);
        else if (level.kind == SweepKind::Isource)
            static_cast<ISource*>(level.device)->set_dc_given(true);
        set_start(ckt, level);
    }
}

// dctrcurv.c's stop test: the swept value has passed TRCVvStop by more
// than 1e3 * DBL_EPSILON (absolute) in the direction of the step.
inline bool past_stop(const Circuit& ckt, const SweepLevel& level) {
    return std::copysign(1.0, level.step) * (value_of(ckt, level) - level.stop) >
           DBL_EPSILON * 1e+03;
}

// When both levels name one source, the inner sweep resets the value the
// outer level steps.  The outer stop test then sees the same value after
// every inner sweep but the first, unless it ends the sweep at once, and
// ngspice loops forever.  A repeated value at that test is such a cycle.
inline bool shares_target(const std::vector<SweepLevel>& levels, int nest_level) {
    return nest_level == 1 &&
           (levels[0].kind == SweepKind::Temperature
                ? levels[1].kind == SweepKind::Temperature
                : levels[0].device == levels[1].device);
}

// nextstep: level i takes its next value.
inline void step_level(Circuit& ckt, std::vector<SweepLevel>& levels, int i, int nest_level,
                       bool shared_target, std::vector<double>& outer_values) {
    SweepLevel& level = levels[i];
    const double before = value_of(ckt, level);
    switch (level.kind) {
    case SweepKind::Vsource: {
        auto* vs = static_cast<VSource*>(level.device);
        vs->set_dc_value(vs->dc_value() + level.step);
        break;
    }
    case SweepKind::Isource: {
        auto* is = static_cast<ISource*>(level.device);
        is->set_dc_value(is->dc_value() + level.step);
        break;
    }
    case SweepKind::Resistor: {
        auto* r = static_cast<Resistor*>(level.device);
        set_resistance(ckt, r, r->resistance_nom() + level.step);
        break;
    }
    case SweepKind::Temperature:
        ckt.options.temp += level.step;
        break;
    }
    // ngspice would loop forever here; neospice rejects the sweep.
    if (value_of(ckt, level) == before)
        throw std::invalid_argument("DC sweep step is too small to advance the source value");
    if (shared_target && i == nest_level && !past_stop(ckt, level)) {
        const double value = value_of(ckt, level);
        if (std::find(outer_values.begin(), outer_values.end(), value) != outer_values.end())
            throw std::invalid_argument(
                "DC sweep: both levels sweep '" + level.name +
                "' and the outer level never reaches its stop value");
        outer_values.push_back(value);
    }
    if (level.kind == SweepKind::Temperature) {
        // The stop test comes first so CKTtemp never sees the step past
        // the end of the sweep.
        if (past_stop(ckt, level)) return;
        set_temperature(ckt, ckt.options.temp);
    }
}

// The result columns of a sweep and CKTdump of each point: the named maps,
// the ngspice 47 vector list (raw-file order and spelling) and the dense
// arrays.
class SweepColumns {
public:
    SweepColumns(Circuit& ckt, DCSweepResult& sweep_result)
        : ckt_(ckt), sweep_result_(sweep_result), n_(ckt.num_vars()),
          num_nodes_(ckt.num_nodes()) {
        for (int32_t i = 0; i < num_nodes_; ++i) {
            if (ckt.is_internal_node(i)) continue;
            sv_slots_.push_back({"v(" + lower_name(ckt.node_name(i)) + ")", i});
        }
        for (const auto& dev : ckt.devices()) {
            if (dynamic_cast<const XspiceHybridDevice*>(dev.get())) continue;
            add_sweep_slot(dev->branch_index(), dev->branch_current_key());
            if (auto* ltra = dynamic_cast<const LossyTransmissionLine*>(dev.get()))
                for (const auto& [suffix, br] : ltra->published_port_currents())
                    add_sweep_slot(br, ltra->branch_current_key(suffix));
        }
        // The MIFsetup branches of the XSPICE MIF devices under their raw-file
        // labels: i(<name>), v(<name>#ibranch_<c>_<p>).
        for (const HybridResultVector& hv : hybrid_result_vectors(ckt)) {
            if (hv.voltage)
                sv_slots_.push_back({hv.key, hv.equation});
            else
                add_sweep_slot(hv.equation, hv.key);
        }
        // The ngspice 47 vector list (raw-file order and spelling).
        if (uses_ngspice_vectors(ckt)) {
            sweep_result.ngspice_columns = true;
            sweep_vectors_ = ngspice_vectors(ckt);
            for (const NgspiceVector& v : sweep_vectors_)
                sweep_result.columns.push_back({v.name, v.current, {}});
        }

        for (auto& s : sv_slots_)
            sv_ptrs_.push_back(&sweep_result.voltages[s.key]);
        for (auto& s : sc_slots_)
            sc_ptrs_.push_back(&sweep_result.currents[s.key]);

        // Initialize dense arrays for handle-based access
        sweep_result.voltages_dense.resize(num_nodes_);
        sweep_result.currents_dense.resize(ckt.devices().size());
    }

    // CKTdump writes CKTrhsOld, the iterate NIiter converged against.
    void collect_point(const std::vector<double>& solution, double sweep_x) {
        sweep_result_.sweep_values.push_back(sweep_x);
        for (std::size_t k = 0; k < sv_slots_.size(); ++k)
            sv_ptrs_[k]->push_back(solution[sv_slots_[k].idx]);
        for (std::size_t k = 0; k < sc_slots_.size(); ++k)
            sc_ptrs_[k]->push_back(solution[sc_slots_[k].idx]);
        for (std::size_t k = 0; k < sweep_vectors_.size(); ++k)
            sweep_result_.columns[k].values.push_back(solution[sweep_vectors_[k].equation]);

        // Dense node voltage array (ALL nodes, including internal)
        for (int32_t i = 0; i < num_nodes_; ++i)
            sweep_result_.voltages_dense[i].push_back(solution[i]);
        // Dense branch current array (indexed by device ordinal)
        for (std::size_t d = 0; d < ckt_.devices().size(); ++d) {
            int32_t br = ckt_.devices()[d]->branch_index();
            if (br >= 0 && br < n_)
                sweep_result_.currents_dense[d].push_back(solution[br]);
            else
                sweep_result_.currents_dense[d].push_back(0.0);
        }
    }

private:
    struct SweepSlot {
        std::string key;
        int32_t idx;
    };
    void add_sweep_slot(int32_t br, const std::string& key) {
        if (br >= 0 && br < n_) sc_slots_.push_back({key, br});
    }

    Circuit& ckt_;
    DCSweepResult& sweep_result_;
    int32_t n_;
    int32_t num_nodes_;
    std::vector<SweepSlot> sv_slots_, sc_slots_;
    std::vector<NgspiceVector> sweep_vectors_;
    std::vector<std::vector<double>*> sv_ptrs_, sc_ptrs_;
};

}  // namespace neospice::dc_sweep_detail
