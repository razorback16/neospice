// BSIM3v32 (LEVEL=49 VERSION=3.24) ngspice comparison/validation suite.
// Tests: DC operating point and AC small-signal — each compared against ngspice.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"

#include <cmath>
#include <complex>
#include <string>
#include <algorithm>
#include <map>
#include <variant>

using namespace neospice;

// ============================================================================
// Test fixture
// ============================================================================

class BSIM3v32Validation : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ============================================================================
// 1.  NMOS DC Operating Point — compare node voltages against ngspice
// ============================================================================

TEST_F(BSIM3v32Validation, NMOS_DC_OperatingPoint) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3v32_nmos_dc_op.cir";

    // Run ngspice
    auto ng_result = ngspice_->run_dc(path);

    // Run neospice
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);

    // Filter out internal nodes (ngspice names them with '#')
    for (auto it = ng_result.node_voltages.begin();
         it != ng_result.node_voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.node_voltages.erase(it);
        else
            ++it;
    }

    auto cmp = compare_dc(ng_result, cs_result, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;

    // Sanity: drain and gate should be at their applied voltage
    EXPECT_NEAR(cs_result.voltage("drain"), 1.0, 0.01);
    EXPECT_NEAR(cs_result.voltage("gate"), 1.0, 0.01);

    // Drain current should be non-zero and positive (NMOS in saturation)
    auto it = cs_result.branch_currents.find("i(v1)");
    ASSERT_NE(it, cs_result.branch_currents.end())
        << "Branch current i(v1) not found";
    double id = -it->second;  // conventional drain current
    EXPECT_GT(id, 1e-6) << "NMOS drain current should be positive and non-trivial";
    EXPECT_LT(id, 1e-2) << "NMOS drain current should be reasonable";
}

// ============================================================================
// 2.  NMOS AC Analysis — compare gain/phase against ngspice
// ============================================================================

TEST_F(BSIM3v32Validation, NMOS_CS_Amplifier_AC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3v32_nmos_ac.cir";

    // Run ngspice AC analysis
    auto ng_result = ngspice_->run_ac(path);

    // Run neospice AC analysis
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis))
        << "AC analysis result is missing — ac_stamp may not be implemented for BSIM3v32";

    // Filter out internal nodes (names containing '#' from ngspice)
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

    // Compare AC voltage results.  BSIM3v32 AC should be close since both use
    // the same model and linearize at the same DC operating point.
    // Use 25% relative tolerance to account for sensitivity to DC bias
    // differences at high frequency.
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {1e-6, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ============================================================================
// 3.  AC sanity check: NMOS AC produces non-zero output at drain
// ============================================================================

TEST_F(BSIM3v32Validation, NMOS_AC_NonZero_Output) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3v32_nmos_ac.cir";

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
        << "v(drain) magnitude is near zero at all frequencies — BSIM3v32 ac_stamp may not be working";
}

// ============================================================================
// ngspice 47 b3v32set.c / b3v32temp.c / b3v32ld.c / b3v32mpar.c / b3v32.c /
// devsup.c parity
// ============================================================================

namespace {

void erase_internal_nodes(std::map<std::string, double>& voltages) {
    std::erase_if(voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
}

template <typename Map>
void erase_internal_signals(Map& signals) {
    std::erase_if(signals, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
}

std::string circuit_path(const std::string& circuit) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
}

void expect_op_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                 const std::string& circuit) {
    const std::string path = circuit_path(circuit);
    auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    erase_internal_nodes(expected.node_voltages);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
    EXPECT_FALSE(expected.branch_currents.empty());
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

void expect_ac_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                 const std::string& circuit) {
    const std::string path = circuit_path(circuit);
    auto expected = ngspice.run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = sim.load(path);
    auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
}

void expect_noise_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                    const std::string& circuit) {
    const std::string path = circuit_path(circuit);
    const auto expected = ngspice.run_noise(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto& actual = std::get<NoiseResult>(run.analysis);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_noise(expected, actual, {1e-8, 1e-30});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
}

} // namespace

// b3v32set.c:997-1070 and devsup.c ACM_SourceDrainResistances: ACM=2 builds
// the drain/source resistance from RD/RS, LD, LDIF, HDIF, RSH and RDC/RSC, and
// the internal nodes exist because that resistance is nonzero.
TEST_F(BSIM3v32Validation, Acm2SeriesResistanceMatchesNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3v32_acm2_op.cir");
}

// b3v32set.c: with ACM=0 the series resistance is RSH*NRD, zero here, so 47
// makes no internal node and the drain stays connected to the channel even
// though RDC and RSC are given.
TEST_F(BSIM3v32Validation, Acm0RdcOnlyCreatesNoSeriesNodeLikeNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3v32_acm0_rdc_op.cir");
}

// devsup.c ACM_saturationCurrents / ACM_junctionCapacitances, ACM=12 with
// CALCACM=1, through a switching transient.
TEST_F(BSIM3v32Validation, Acm12JunctionsTransientMatchesNgspice47) {
    const std::string path = circuit_path("bsim3v32_acm12_tran.cir");
    auto expected = ngspice_->run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = sim_.load(path);
    auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto cmp = compare_transient(expected, std::get<TransientResult>(run.analysis),
                                       {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// b3v32ld.c:2555-2615: for 3.2.4 ACM_junctionCapacitances takes the
// temperature-scaled area, sidewall and gate-sidewall capacitances.
TEST_F(BSIM3v32Validation, Acm3TemperatureJunctionsAcMatchesNgspice47) {
    expect_ac_matches_ngspice47(*ngspice_, sim_, "bsim3v32_acm3_temp_ac.cir");
}

// b3v32ld.c:3126-3131: a DC sweep keeps evaluating capacitances but skips the
// charge integration (MODEDCTRANCURVE goto line850).
TEST_F(BSIM3v32Validation, Acm2DcSweepMatchesNgspice47) {
    const std::string path = circuit_path("bsim3v32_acm2_dcsweep.cir");
    auto expected = ngspice_->run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_->diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = sim_.load(path);
    auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis),
                                      {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// b3v32set.c:294-295 and 1089-1092, b3v32mpar.c, b3v32.c: LMLT is a model
// parameter that scales every instance length.
TEST_F(BSIM3v32Validation, LmltScalesChannelLengthLikeNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3v32_lmlt_op.cir");
}

// b3v32mpar.c:138: NGATE is scaled by 1e-6 only above 1.000001e24.
TEST_F(BSIM3v32Validation, NgateUnitThresholdMatchesNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3v32_ngate_op.cir");
}

// b3v32.c and b3v32mpar.c:1749-1768: vgsr_max .. vbdr_max are model parameters.
TEST_F(BSIM3v32Validation, ReverseSoaLimitsAreModelParametersLikeNgspice47) {
    const std::string path = circuit_path("bsim3v32_soa_reverse_op.cir");
    testing::internal::CaptureStderr();
    auto ckt = sim_.load(path);
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_EQ(err.find("unrecognized parameter"), std::string::npos) << err;
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3v32_soa_reverse_op.cir");
}

// b3v32mpar.c BSIM3v32_MOD_VERSION keeps the VERSION text. For 3.2,
// b3v32temp.c scales CJ/CJSW/CJSWG in place and b3v32ld.c:2489-2575 reads
// those values for the drain and source junctions.
TEST_F(BSIM3v32Validation, Version32SidewallJunctionsAcMatchNgspice47) {
    expect_ac_matches_ngspice47(*ngspice_, sim_, "bsim3v32_v32_sidewall_ac.cir");
}

// b3v32set.c:87-95 selects the version from the VERSION text; b3v32noi.c
// uses the 3.2.4 thermal and flicker forms only for 3.2.4.
TEST_F(BSIM3v32Validation, Version322NoiseMatchesNgspice47) {
    expect_noise_matches_ngspice47(*ngspice_, sim_, "noise47_bsim3v32_v322_noimod2.cir");
}

// b3v32set.c compares by prefix (strncmp(version, "3.24", 4)), so 3.245 is
// version 3.2.4, and b3v32check.c gives no wrong-version warning for it.
TEST_F(BSIM3v32Validation, VersionPrefixSelects324LikeNgspice47) {
    const std::string path = circuit_path("noise47_bsim3v32_v3245_noimod2.cir");
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    auto ckt = sim_.load(path);
    auto run = sim_.run(ckt);
    const std::string out = testing::internal::GetCapturedStdout() +
                            testing::internal::GetCapturedStderr();
    EXPECT_EQ(out.find("wrong version number"), std::string::npos) << out;
    expect_noise_matches_ngspice47(*ngspice_, sim_, "noise47_bsim3v32_v3245_noimod2.cir");
}
