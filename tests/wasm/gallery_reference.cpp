// Compare browser gallery results with the existing ngspice 47 comparators.
// Input is a whitespace-delimited export written by web/scripts/check-gallery.ts.
#ifndef XSPICE
#define XSPICE  // sharedspice.h declares the event-node interface with it
#endif
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
using namespace neospice;

template<class Map> void read_real(std::istream& in, Map& out, size_t signals, size_t points) {
    for (size_t i = 0; i < signals; ++i) {
        std::string name; in >> name;
        auto& values = out[name]; values.resize(points);
        for (double& value : values) in >> value;
    }
}
template<class Map> void read_complex(std::istream& in, Map& out, size_t signals, size_t points) {
    for (size_t i = 0; i < signals; ++i) {
        std::string name; in >> name;
        auto& values = out[name]; values.resize(points);
        for (auto& value : values) { double re, im; in >> re >> im; value = {re, im}; }
    }
}
// The states of a digital node, one entry per change.
struct LogicChange { double time; std::string value; };
using LogicTrace = std::vector<LogicChange>;
void add_change(LogicTrace& trace, double time, const std::string& value) {
    if (trace.empty() || trace.back().value != value) trace.push_back({time, value});
}
std::map<std::string, LogicTrace> read_digital(std::istream& in, size_t signals) {
    std::map<std::string, LogicTrace> out;
    for (size_t i = 0; i < signals; ++i) {
        std::string name; size_t events; in >> name >> events;
        for (size_t k = 0; k < events; ++k) {
            double time; std::string value; in >> time >> value;
            add_change(out[name], time, value);
        }
    }
    return out;
}
LogicTrace reference_trace(std::string node) {
    const auto* info = ngGet_Evt_NodeInfo(node.data());
    if (!info || !info->num_steps) throw std::runtime_error("ngspice has no event node " + node);
    LogicTrace trace;
    for (int i = 0; i < info->num_steps; ++i)
        add_change(trace, info->evt_dect[i]->step, info->evt_dect[i]->node_value);
    return trace;
}
// The same states in the same order, each change within `limit` seconds.
bool compare_digital(const std::string& id, const std::map<std::string, LogicTrace>& actual,
                     double limit) {
    bool passed = true; double worst = 0; size_t changes = 0; std::string worst_node = "none";
    for (const auto& [node, trace] : actual) {
        const auto expected = reference_trace(node);
        bool same = expected.size() == trace.size();
        for (size_t i = 0; i < std::min(expected.size(), trace.size()); ++i) {
            same = same && expected[i].value == trace[i].value;
            const double error = std::abs(expected[i].time - trace[i].time);
            if (error > worst) { worst = error; worst_node = node; }
        }
        if (!same) std::cout << "  " << node << ": states differ, " << expected.size()
                             << " reference and " << trace.size() << " WASM changes\n";
        passed = passed && same;
        changes += trace.size();
    }
    passed = passed && worst <= limit;
    std::cout << id << ": " << (passed ? "PASS" : "FAIL") << " digital, " << actual.size()
              << " nodes, " << changes << " changes, worst time error " << worst
              << " s at " << worst_node << " (limit " << limit << ")\n";
    return passed;
}
int main(int argc, char** argv) {
    if (argc != 4) { std::cerr << "Usage: gallery_reference netlist actual.txt example-id\n"; return 2; }
    try {
        std::ifstream in(argv[2]); in.exceptions(std::ios::failbit | std::ios::badbit);
        std::string mode; size_t count, nv, ni, nd; in >> mode >> count >> nv >> ni >> nd;
        NgspiceRunner reference;
        CompareResult comparison;
        bool digital_passed = true;
        const std::string id = argv[3];
        if (mode == "ac") {
            ACResult actual; actual.status.converged = true; actual.frequency.resize(count);
            for (auto& f : actual.frequency) in >> f;
            read_complex(in, actual.voltages, nv, count); read_complex(in, actual.currents, ni, count);
            const auto expected = reference.run_ac(argv[1]);
            comparison = compare_ac(expected, actual, {1e-3, 1e-6});
        } else if (mode == "dc") {
            DCResult actual; actual.status.converged = true;
            for (size_t i=0;i<nv;++i) {std::string key;double v;in>>key>>v;actual.node_voltages[key]=v;}
            for (size_t i=0;i<ni;++i) {std::string key;double v;in>>key>>v;actual.branch_currents[key]=v;}
            comparison = compare_dc(reference.run_dc(argv[1]), actual, {1e-3, 1e-6});
        } else if (mode == "transient") {
            TransientResult actual; actual.status.converged = true; actual.time.resize(count);
            for (auto& t : actual.time) in >> t;
            read_real(in, actual.voltages, nv, count); read_real(in, actual.currents, ni, count);
            const auto digital = read_digital(in, nd);
            auto expected = reference.run_transient(argv[1]);
            // The browser result lists the currents of the parts, not those
            // inside the automatic digital-to-analog bridges.
            std::erase_if(expected.currents, [](const auto& entry) {
                return entry.first.starts_with("i(auto_dac");
            });
            const double stop = actual.time.back();
            if (!digital.empty()) digital_passed = compare_digital(id, digital, 1e-3 * stop);
            if (id == "ring-oscillator" || id == "comparator-oscillator" ||
                id == "triangle-generator" || id == "timer-555") {
                // Existing RingOscillator5Stage contract, applied to every free-running oscillator.
                comparison = compare_transient_oscillator(expected, actual, {2e-4, 1e-3, 5e-2, 5e-2, 3});
            } else if (id == "cmos-inverter") {
                const auto invalid = validate_transient_data(expected, actual);
                if (!invalid.empty()) throw std::runtime_error(invalid);
                const auto ng = extract_edges(expected.time, expected.voltages.at("v(out)"), 0, 1.8, 1e-9);
                const auto neo = extract_edges(actual.time, actual.voltages.at("v(out)"), 0, 1.8, 1e-9);
                if (ng.empty() || ng.size()!=neo.size()) throw std::runtime_error("Missing or mismatched inverter edges");
                // Existing CMOSInverterTransient contract, unchanged.
                const auto edges = compare_edges(ng, neo, {1e-3, 2e-2, 1e-3, 7e-3});
                std::cout << id << ": " << (edges.passed?"PASS":"FAIL") << " " << edges.detail << '\n';
                return edges.passed && digital_passed?0:1;
            } else {
                Tolerance tolerance{1e-3, 1e-3};
                if (id=="rc-filter") tolerance={3e-5, 3e-5};
                if (id=="rlc-resonator") tolerance={2e-5, 2e-5};
                comparison=compare_transient(expected, actual, tolerance);
            }
        } else throw std::runtime_error("Unknown analysis mode");
        std::cout << std::setprecision(12) << id << ": " << (comparison.passed?"PASS":"FAIL")
                  << " worst=" << comparison.worst_signal << " error=" << comparison.worst_error << '\n';
        if (!comparison.passed) for (const auto& s : comparison.signals)
            std::cout << s.name << " absolute=" << s.max_absolute_error << " relative=" << s.max_normalized_error
                      << " at=" << s.worst_coordinate << " reference=" << s.reference_at_worst << " wasm=" << s.actual_at_worst << '\n';
        return comparison.passed && digital_passed?0:1;
    } catch (const std::exception& e) {std::cerr << e.what() << '\n';return 1;}
}
