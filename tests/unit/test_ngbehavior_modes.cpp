// ngbehavior compatibility modes, compared with ngspice 47.
//
// 47 reads `ngbehavior` in set_compat_mode() (frontend/inpcompat.c): each of
// hs, ps, xs, lt, ki, a, ll, s3, eg, spe and mc is a substring of the value.
// neospice implements ps, a, ll (no effect), xs (the PULSE phase of
// vsrcload.c, vsrcacct.c, isrcload.c, isrcacct.c) and mc, and refuses the
// modes whose effects it does not reproduce.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/types.hpp"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

using namespace neospice;

namespace {

std::string deck_path(const std::string& name) {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_ngbehavior_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    return (dir / name).string();
}

std::string run_cli(const std::string& args) {
    FILE* pipe = popen(("ngspice " + args + " 2>&1").c_str(), "r");
    if (!pipe) return {};
    std::string out;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) out += buffer;
    pclose(pipe);
    return out;
}

// time, v(a) of the ngspice 47 transient run in `mode` (wrdata columns).
std::vector<std::pair<double, double>> ngspice47_tran(const std::string& mode,
                                                      const std::string& body,
                                                      const std::string& name) {
    static const bool is_47 = run_cli("-v").find("ngspice-47") != std::string::npos;
    EXPECT_TRUE(is_47) << "the ngspice on PATH must be the pinned ngspice 47 CLI";
    const std::string out_path = deck_path(name + ".dat");
    std::filesystem::remove(out_path);
    const std::string deck = deck_path(name + ".cir");
    std::ofstream(deck) << "ngbehavior\n" << body << ".tran 0.5u 40u\n.control\nset numdgt=12\n"
                        << "run\nwrdata " << out_path << " v(a)\n.endc\n.end\n";
    run_cli("-n -D ngbehavior=" + mode + " -b " + deck);
    std::vector<std::pair<double, double>> rows;
    std::ifstream in(out_path);
    double t, t2, v;
    while (in >> t >> v) rows.emplace_back(t, v);
    (void)t2;
    return rows;
}

void expect_tran_matches(const std::string& mode, const std::string& body,
                         const std::string& name) {
    const auto ng = ngspice47_tran(mode, body, name);
    ASSERT_FALSE(ng.empty()) << "ngspice 47 produced no transient";
    const std::string deck = deck_path(name + "_neo.cir");
    std::ofstream(deck) << "ngbehavior\n" << body << ".tran 0.5u 40u\n.end\n";
    Simulator sim;
    sim.set_ngbehavior(mode);
    auto ckt = sim.load(deck);
    const auto neo = sim.run_transient(ckt, 0.5e-6, 40e-6);
    const auto& v = neo.voltage("a");
    ASSERT_EQ(neo.time.size(), ng.size()) << "[" << mode << "] " << body;
    for (size_t i = 0; i < ng.size(); ++i) {
        EXPECT_NEAR(neo.time[i], ng[i].first, 1e-12 + 1e-9 * std::abs(ng[i].first)) << i;
        EXPECT_NEAR(v[i], ng[i].second, 1e-6) << "[" << mode << "] t=" << ng[i].first;
    }
}

}  // namespace

TEST(NgbehaviorModes, XsPulsePhaseVoltageSource) {
    expect_tran_matches("xs", "v1 a 0 pulse(0 1 1u 1u 1u 5u 20u 90)\nr1 a 0 1k\n", "xs_v90");
    expect_tran_matches("xs", "v1 a 0 pulse(0 1 1u 1u 1u 5u 20u 450)\nr1 a 0 1k\n", "xs_v450");
    expect_tran_matches("xs", "v1 a 0 pulse(0 1 2u 1u 1u 5u 20u -90)\nr1 a 0 1k\n", "xs_vneg");
}

TEST(NgbehaviorModes, XsPulsePhaseCurrentSource) {
    expect_tran_matches("xs", "i1 0 a pulse(0 1m 1u 1u 1u 5u 20u 90)\nr1 a 0 1k\n", "xs_i90");
    expect_tran_matches("xs", "i1 0 a pulse(0 1m 1u 1u 1u 5u 20u 200)\nr1 a 0 1k\n", "xs_i200");
}

TEST(NgbehaviorModes, WithoutXsEighthValueIsPulseCount) {
    expect_tran_matches("psa", "v1 a 0 pulse(0 1 1u 1u 1u 5u 20u 1)\nr1 a 0 1k\n", "cnt_v");
    expect_tran_matches("ps", "i1 0 a pulse(0 1m 1u 1u 1u 5u 20u 2)\nr1 a 0 1k\n", "cnt_i");
}

TEST(NgbehaviorModes, XsWithPsKeepsBothFlags) {
    expect_tran_matches("psxs", "v1 a 0 pulse(0 1 1u 1u 1u 5u 20u 90)\nr1 a 0 1k\n", "psxs_v");
}

// Modes whose effects neospice does not reproduce are refused by name, though
// 47 accepts them (its note lists the selected flags).
TEST(NgbehaviorModes, UnimplementedModesAreRefused) {
    const std::string deck = deck_path("refuse.cir");
    std::ofstream(deck) << "t\nv1 a 0 1\nr1 a 0 1k\n.op\n.end\n";
    for (const std::string mode : {"hs", "lt", "lta", "ki", "s3", "eg", "spe", "hsxs"}) {
        const std::string ng = run_cli("-n -D ngbehavior=" + mode + " -b " + deck);
        EXPECT_NE(ng.find("Compatibility modes selected"), std::string::npos) << mode << ng;
        Simulator sim;
        try {
            sim.set_ngbehavior(mode);
            ADD_FAILURE() << mode << " accepted";
        } catch (const UnsupportedInputError& e) {
            EXPECT_NE(std::string(e.what()).find("ngbehavior=" + mode), std::string::npos);
        }
    }
}

// 47 keeps ps when hs and ps are both named, and mc clears every mode.
TEST(NgbehaviorModes, ImplementedModesAreAccepted) {
    for (const std::string mode : {"ps", "psa", "xs", "a", "all", "ll", "spice3", "ng",
                                   "hsps", "mc", "pslt-mc", "psmc"}) {
        Simulator sim;
        EXPECT_NO_THROW(sim.set_ngbehavior(mode)) << mode;
    }
    Simulator spe;  // spe clears ps, lt, ki and eg, so only spe remains
    EXPECT_THROW(spe.set_ngbehavior("pslt-spe"), UnsupportedInputError);
}
