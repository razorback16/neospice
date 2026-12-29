#pragma once
// Runs one deck in neospice and in the linked ngspice 47 library and compares
// every vector of the one analysis the deck has. For decks written as text in
// the tests of the XSPICE analog code models.
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <variant>

namespace neospice::live {

// Rebuilds the named maps of a result from its ngspice 47 vector list, under
// the labels NgspiceRunner uses: the maps of an event circuit leave out the
// branches of the MIF devices.
template <class Result, class Voltages, class Currents>
void label_columns(Result& r, Voltages& voltages, Currents& currents) {
    if (!r.ngspice_columns) return;
    voltages.clear();
    currents.clear();
    for (const auto& c : r.columns) {
        const std::size_t cut = c.name.find("#branch");
        if constexpr (requires { c.value; }) {
            if (cut == std::string::npos) voltages["v(" + c.name + ")"] = c.value;
            else currents["i(" + c.name.substr(0, cut) + ")"] = c.value;
        } else {
            if (cut == std::string::npos) voltages["v(" + c.name + ")"] = c.values;
            else currents["i(" + c.name.substr(0, cut) + ")"] = c.values;
        }
    }
}

// `circuit` is a deck without its analysis card and .end; `analysis` is one
// .op, .dc, .ac or .tran card (options cards may precede it). The time points
// must be equal bit for bit and the vector names the same; `tol` bounds the
// values. The title line of the messages names the deck.
inline void expect_match(const std::string& circuit, const std::string& analysis,
                         Tolerance tol = {1e-12, 1e-18}) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_live_" +
                             std::to_string(::getpid()) + "_" + std::to_string(serial++) + ".cir";
    {
        std::ofstream f(path);
        f << circuit;
        if (circuit.back() != '\n') f << '\n';
        f << analysis << "\n.end\n";
    }
    struct Remove {
        std::string path;
        ~Remove() { std::remove(path.c_str()); }
    } remove{path};

    const std::size_t card = analysis.rfind("\n.") == std::string::npos ? 0 : analysis.rfind("\n.") + 1;
    const std::string kind = analysis.substr(card, analysis.find_first_of(" \n", card) - card);

    NgspiceRunner ngspice;
    Simulator sim;
    const auto check = [&](const CompareResult& cmp) {
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    };
    try {
        if (kind == ".op") {
            const auto expected = ngspice.run_dc(path);
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<DCResult>(run.analysis));
            auto actual = std::get<DCResult>(run.analysis);
            label_columns(actual, actual.node_voltages, actual.branch_currents);
            check(compare_dc(expected, actual, tol));
        } else if (kind == ".dc") {
            const auto expected = ngspice.run_dc_sweep(path);
            ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
            auto actual = std::get<DCSweepResult>(run.analysis);
            label_columns(actual, actual.voltages, actual.currents);
            EXPECT_EQ(actual.signal_names(), expected.signal_names());
            check(compare_dc_sweep(expected, actual, tol));
        } else if (kind == ".ac") {
            const auto expected = ngspice.run_ac(path);
            ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
            auto actual = std::get<ACResult>(run.analysis);
            label_columns(actual, actual.voltages, actual.currents);
            EXPECT_EQ(actual.signal_names(), expected.signal_names());
            check(compare_ac(expected, actual, tol));
        } else if (kind == ".tran") {
            const auto expected = ngspice.run_transient(path);
            ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
            auto actual = std::get<TransientResult>(run.analysis);
            label_columns(actual, actual.voltages, actual.currents);
            ASSERT_EQ(actual.time, expected.time);
            EXPECT_EQ(actual.signal_names(), expected.signal_names());
            check(compare_transient(expected, actual, tol));
        } else {
            FAIL() << "unknown analysis card " << kind;
        }
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}

}  // namespace neospice::live
