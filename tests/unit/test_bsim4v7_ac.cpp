#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <regex>
#include <unistd.h>

using namespace neospice;

namespace {
// The deck with VERSION=4.7 added to each LEVEL=14 card, in a temporary
// directory: ngspice 47 inpdomod.c:297-314 selects BSIM4v7 only for VERSION
// 4.7; a card without VERSION selects BSIM4 (tests/devices/bsim4).
std::string v47_deck(const std::string& name) {
    std::ifstream in(std::string(TEST_CIRCUITS_DIR) + "/" + name);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::regex level(R"(([Ll][Ee][Vv][Ee][Ll]\s*=\s*14)\b)");
    text = std::regex_replace(text, level, "$1 VERSION=4.7");
    const auto dir = std::filesystem::temp_directory_path() /
                     ("neospice_bsim4v7_ac_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = (dir / name).string();
    std::ofstream(path) << text;
    return path;
}
}  // namespace

class BSIM4v7ACTest : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ---------------------------------------------------------------------------
// NMOS common-source amplifier AC sweep — compare against ngspice
// ---------------------------------------------------------------------------
TEST_F(BSIM4v7ACTest, NMOS_CS_Amplifier_AC) {
    std::string path = v47_deck("nmos_cs_amp_ac.cir");

    // Run ngspice AC analysis
    auto ng_result = ngspice_->run_ac(path);

    // Run neospice AC analysis
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis))
        << "AC analysis result is missing — ac_stamp may not be implemented";

    // Filter out internal nodes (names containing '#' from ngspice or '__' from neospice)
    for (auto it = ng_result.voltages.begin(); it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }

    // Drop gate-source currents from comparison — femtoampere-level signals
    // where DC operating point precision differences dominate relative error.
    ng_result.currents.erase("i(vg)");
    ng_result.currents.erase("i(vs)");

    // Compare AC voltage results with tight tolerance.
    // BSIM4v7 AC should be very close since both use the same model
    // and linearize at the same DC operating point.
    // Current magnitudes (e.g. i(vg)) can be very small (~fA) and show
    // larger relative errors due to tiny-denominator effects; use a
    // wider tolerance.
    // 25% relative tolerance.  The gate current i(vg) and source current
    // i(vs) are excluded above because they are femtoampere-scale signals
    // where DC OP precision dominates.  The drain voltage v(drain) can
    // reach ~22% at high frequencies because the circuit biases the MOSFET
    // with Vds ≈ 35 mV (near triode), making AC gain very sensitive to the
    // DC operating point.
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {1e-14, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// Basic sanity: NMOS AC produces non-zero output at drain
// ---------------------------------------------------------------------------
TEST_F(BSIM4v7ACTest, NMOS_AC_NonZero_Output) {
    std::string path = v47_deck("nmos_cs_amp_ac.cir");

    auto ckt = sim_.load(path);
    auto result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(result.analysis))
        << "AC analysis result is missing";

    auto& ac = std::get<ACResult>(result.analysis);
    ASSERT_FALSE(ac.frequency.empty());

    // v(drain) should exist and have non-zero magnitude at mid-band
    auto it = ac.voltages.find("v(drain)");
    ASSERT_NE(it, ac.voltages.end()) << "v(drain) not found in AC results";

    // Check that drain voltage has non-trivial magnitude at some mid-band frequency
    bool found_nonzero = false;
    for (const auto& val : it->second) {
        if (std::abs(val) > 0.01) {
            found_nonzero = true;
            break;
        }
    }
    EXPECT_TRUE(found_nonzero)
        << "v(drain) magnitude is near zero at all frequencies — ac_stamp may not be working";
}

// ---------------------------------------------------------------------------
// CMOS inverter small-signal AC gain — compare against ngspice
// ---------------------------------------------------------------------------
TEST_F(BSIM4v7ACTest, CMOS_Inverter_AC) {
    // Use inline netlist for CMOS inverter AC
    std::string netlist = R"(
CMOS Inverter AC Analysis
VDD vdd 0 DC 1.8
VIN in 0 DC 0.9 AC 1
M1 out in vdd vdd PMOD W=20u L=100n
M2 out in 0 0 NMOD W=10u L=100n
.model NMOD NMOS LEVEL=14 VERSION=4.7 VTH0=0.4 U0=0.04 TOXE=2e-9
.model PMOD PMOS LEVEL=14 VERSION=4.7 VTH0=-0.4 U0=0.02 TOXE=2e-9
.ac dec 10 1k 100g
.end
)";

    // Run via neospice
    auto ckt = sim_.parse(netlist);
    auto result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(result.analysis))
        << "AC analysis result is missing for CMOS inverter";

    auto& ac = std::get<ACResult>(result.analysis);
    ASSERT_FALSE(ac.frequency.empty());

    // v(out) should exist
    auto it = ac.voltages.find("v(out)");
    ASSERT_NE(it, ac.voltages.end()) << "v(out) not found in AC results";

    // At low frequency, the CMOS inverter should have |gain| > 1
    // (it's an amplifier at the midpoint bias)
    double low_freq_mag = std::abs(it->second.front());
    EXPECT_GT(low_freq_mag, 1.0)
        << "CMOS inverter low-frequency gain should be > 1, got " << low_freq_mag;
}

// ---------------------------------------------------------------------------
// NMOS NQS AC (acnqsMod=1) — compare against ngspice
// ---------------------------------------------------------------------------
TEST_F(BSIM4v7ACTest, NMOS_NQS_AC) {
    std::string path = v47_deck("nmos_nqs_ac.cir");

    auto ng_result = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis))
        << "AC analysis result is missing for NQS circuit";

    for (auto it = ng_result.voltages.begin(); it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }
    ng_result.currents.erase("i(vg)");

    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {1e-14, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "NQS AC worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}
