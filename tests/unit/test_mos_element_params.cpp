// MOS element-line keys reach the device's instance table, as in ngspice 47.
//
// INP2M calls INPdevParse (inpdpar.c), which looks every key=value pair up in
// the device's instance parameter table, applies it, and stops the run with
// "unknown parameter" when the table lacks the key. neospice used to keep only
// geometry, temp, dtemp, off and ic and drop every other key silently, so
// "delvto=0.2" on a BSIM3 line had no effect. Each deck is run through the
// ngspice 47 CLI and the in-process reference runner.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/types.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

using namespace neospice;

namespace {

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_mos_element_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    const auto path = dir / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

std::string ngspice47_batch(const std::string& path) {
    const std::string cmd = "ngspice -b " + path + " 2>&1";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    std::string out;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) out += buffer;
    pclose(pipe);
    return out;
}

std::string deck(const std::string& title, const std::string& mline, const std::string& model) {
    return title + "\nVD vd 0 1.2\nRD vd d 1k\nVG g 0 0.7\n" + mline + "\n" + model +
           "\n.op\n.end\n";
}

// 47 and neospice reach the same operating point for the deck, and the keys
// change it relative to the same deck without them.
void expect_keys_applied(const std::string& name, const std::string& mline_with,
                         const std::string& mline_without, const std::string& model) {
    SCOPED_TRACE(name);
    NgspiceRunner ngspice;
    const auto path = write_deck(name, deck(name, mline_with, model));
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;

    const auto base_path = write_deck(name + "_base", deck(name, mline_without, model));
    const auto base = ngspice.run_dc(base_path);
    ASSERT_TRUE(base.status.converged) << ngspice.diagnostics();
    const auto moved = compare_dc(base, expected, {1e-6, 1e-12});
    EXPECT_FALSE(moved.passed) << "the keys must change 47's operating point";
}

void expect_both_reject(const std::string& name, const std::string& mline,
                        const std::string& model, const std::string& key) {
    SCOPED_TRACE(name);
    const auto path = write_deck(name, deck(name, mline, model));
    const std::string ng = ngspice47_batch(path);
    EXPECT_NE(ng.find("unknown parameter (" + key + ")"), std::string::npos) << ng;
    EXPECT_EQ(ng.find("Node                                  Voltage"), std::string::npos) << ng;
    Simulator sim;
    try {
        auto ckt = sim.load(path);
        ADD_FAILURE() << "neospice accepted a deck ngspice 47 rejects";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("unknown parameter (" + key + ")"),
                  std::string::npos)
            << e.what();
    }
}

} // namespace

TEST(MosElementParams, Bsim3AppliesDelvtoAndMulu0) {
    const std::string model = ".model nch nmos level=8";
    expect_keys_applied("bsim3", "M1 d g 0 0 nch W=10u L=1u delvto=0.2 mulu0=0.8",
                        "M1 d g 0 0 nch W=10u L=1u", model);
}

TEST(MosElementParams, Bsim4AppliesDelvtoAndMulu0) {
    const std::string model = ".model nch nmos level=14 version=4.7";
    expect_keys_applied("bsim4", "M1 d g 0 0 nch W=10u L=1u delvto=0.2 mulu0=0.8",
                        "M1 d g 0 0 nch W=10u L=1u", model);
}

TEST(MosElementParams, BsimSoiAppliesDelvto) {
    const std::string model = ".model nch nmos level=10";
    expect_keys_applied("bsimsoi", "M1 d g 0 0 0 0 nch W=10u L=1u delvto=0.2",
                        "M1 d g 0 0 0 0 nch W=10u L=1u", model);
}

TEST(MosElementParams, Mos1RejectsKeysItsTableLacks) {
    const std::string model = ".model nch nmos level=1";
    expect_both_reject("mos1_delvto", "M1 d g 0 0 nch W=10u L=1u delvto=0.2", model, "delvto");
    expect_both_reject("mos1_sa", "M1 d g 0 0 nch W=10u L=1u sa=1u", model, "sa");
    expect_both_reject("mos1_foo", "M1 d g 0 0 nch W=10u L=1u foo=1", model, "foo");
}

TEST(MosElementParams, HigherLevelsRejectUnknownKeys) {
    expect_both_reject("bsim3_foo", "M1 d g 0 0 nch W=10u L=1u foo=1",
                       ".model nch nmos level=8", "foo");
    expect_both_reject("bsim4_foo", "M1 d g 0 0 nch W=10u L=1u foo=1",
                       ".model nch nmos level=14 version=4.7", "foo");
    expect_both_reject("soi_foo", "M1 d g 0 0 0 0 nch W=10u L=1u foo=1",
                       ".model nch nmos level=10", "foo");
}
