#pragma once
// Runs a deck in neospice and in the linked ngspice 47 library and compares
// every vector of its one analysis, for the B3SOI devices (LEVEL 55, 56, 57).
// The device-internal nodes (m1#body and the like) are left out of the
// reference, as neospice does not report them. Transient time points must be
// equal bit for bit.
#include "api/neospice.hpp"
#include "devices/device.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <typeinfo>
#include <variant>

namespace neospice::b3soi {

template <typename Map>
void erase_internal(Map& signals) {
    std::erase_if(signals, [](const auto& item) { return item.first.find('#') != std::string::npos; });
}

// `circuit` is a deck without analysis card and .end; `analysis` one .op, .dc,
// .ac, .tran or .noise card (option cards may precede it). `type` is the
// ngspice 47 device type every M instance of the deck must have.
inline void expect_match(const std::string& circuit, const std::string& analysis,
                         NgspiceDeviceType type, Tolerance tol = {1e-12, 1e-18}) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_b3soi_" +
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
        // B3SOI_SHOW_ERROR=1 prints the largest absolute and relative error of each case.
        if (std::getenv("B3SOI_SHOW_ERROR")) {
            double abs_err = 0, rel_err = 0;
            for (const auto& sig : cmp.signals) {
                abs_err = std::max(abs_err, sig.max_absolute_error);
                rel_err = std::max(rel_err, sig.max_normalized_error);
            }
            std::fprintf(stderr, "B3SOI_ERROR|%s|%d signals|abs %.3e|normalized %.3e\n", title.c_str(),
                         static_cast<int>(cmp.signals.size()), abs_err, rel_err);
        }
    };
    try {
        auto ckt = sim.load(path);
        int count = 0;
        for (const auto& d : ckt.devices())
            if (d->name()[0] == 'm') {
                EXPECT_EQ(d->ngspice_device_type(), type) << d->name();
                ++count;
            }
        EXPECT_GT(count, 0);
        if (kind == ".op") {
            auto expected = ngspice.run_dc(path);
            ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
            erase_internal(expected.node_voltages);
            erase_internal(expected.branch_currents);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<DCResult>(run.analysis));
            const auto cmp = compare_dc(expected, std::get<DCResult>(run.analysis), tol);
            check(cmp);
            EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                      cmp.signals.size());
        } else if (kind == ".dc") {
            auto expected = ngspice.run_dc_sweep(path);
            ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
            erase_internal(expected.voltages);
            erase_internal(expected.currents);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
            check(compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis), tol));
        } else if (kind == ".ac") {
            auto expected = ngspice.run_ac(path);
            ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
            erase_internal(expected.voltages);
            erase_internal(expected.currents);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
            check(compare_ac(expected, std::get<ACResult>(run.analysis), tol));
        } else if (kind == ".tran") {
            auto expected = ngspice.run_transient(path);
            ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
            erase_internal(expected.voltages);
            erase_internal(expected.currents);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
            const auto& actual = std::get<TransientResult>(run.analysis);
            ASSERT_EQ(actual.time, expected.time);
            check(compare_transient(expected, actual, tol));
        } else if (kind == ".noise") {
            const auto expected = ngspice.run_noise(path);
            ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
            check(compare_noise(expected, std::get<NoiseResult>(run.analysis), tol));
        } else {
            FAIL() << "unknown analysis card " << kind;
        }
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}

}  // namespace neospice::b3soi
