// MOS2 ngspice comparison suite.
// Tests: DC operating point, AC small-signal.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"

#include <cmath>
#include <complex>
#include <string>
#include <algorithm>

using namespace neospice;

// ============================================================================
// Test fixture
// ============================================================================

class Mos2Validation : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ============================================================================
// DC Operating Point — Nmos
// ============================================================================

TEST_F(Mos2Validation, NmosOperatingPoint) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/mos2_nmos_dc_op.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.node_voltages.empty()) {
        FAIL() << "required ngspice returned empty DC result (MOS2 may not be compiled in)";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    DCResult cs_result = sim_.run_dc(ckt);

    auto cmp = compare_dc(ng_result, cs_result, {1e-2, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "DC OP comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify basic MOSFET physics
    double v_drain = cs_result.voltage("drain");
    EXPECT_GT(v_drain, 0.1) << "V(drain) should be above ground";
    EXPECT_LT(v_drain, 1.8) << "V(drain) should be below Vdd";
}

// ============================================================================
// DC Operating Point — Pmos
// ============================================================================

TEST_F(Mos2Validation, PmosOperatingPoint) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/mos2_pmos_dc_op.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.node_voltages.empty()) {
        FAIL() << "required ngspice returned empty DC result (MOS2 may not be compiled in)";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    DCResult cs_result = sim_.run_dc(ckt);

    auto cmp = compare_dc(ng_result, cs_result, {1e-2, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "DC OP comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify PMOS physics
    double v_drain = cs_result.voltage("drain");
    EXPECT_GT(v_drain, 0.01) << "PMOS drain should be pulled up";
    EXPECT_LT(v_drain, 1.8) << "PMOS drain should be below Vdd";
}

// ============================================================================
// AC Small-Signal — Nmos
// ============================================================================

TEST_F(Mos2Validation, NmosAcResponse) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/mos2_nmos_ac.cir";

    // Run ngspice
    ACResult ng_result;
    try {
        ng_result = ngspice_->run_ac(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.frequency.empty()) {
        FAIL() << "required ngspice returned empty AC result";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    ACResult cs_result = sim_.run_ac(ckt, AnalysisCommand::DEC, 10, 100.0, 10e6);

    ASSERT_FALSE(cs_result.frequency.empty());
    ASSERT_EQ(ng_result.frequency.size(), cs_result.frequency.size())
        << "Frequency point count mismatch";

    // Filter out internal nodes from ngspice result
    for (auto it = ng_result.voltages.begin(); it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }

    auto cmp = compare_ac(ng_result, cs_result, {5e-2, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "AC comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;
}

// ============================================================================
// ngspice 47 re-migration checks
// ============================================================================

// ngspice 47 mos2load.c computes the narrow-width factor and the fast
// surface-state slope from the oxide capacitance of one unit (W*L*COX), not
// of the M-scaled device. With M=4 and DELTA/NFS set, the pre-47 translation
// moved the threshold and the subthreshold slope.
TEST_F(Mos2Validation, WeakInversionMultiplierMatchesNgspice47) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/mos2_weak_inversion_multiplier.cir";
    const auto expected = ngspice_->run_dc_sweep(path);
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto& actual = std::get<DCSweepResult>(run.analysis);
    const auto data_error = validate_dc_sweep_data(expected, actual);
    ASSERT_TRUE(data_error.empty()) << data_error;
    // Drain currents span 2 pA (subthreshold) to 23 uA. Every point but the
    // second agrees to <1e-9; the second differs by 3e-14 A (far inside
    // ngspice's ABSTOL=1e-12) because the DC-sweep predictor step of the
    // shared engine differs from dctrcurv.c (also seen with LEVEL=3). The
    // 1e-10 floor (1e-13 A absolute) admits that and nothing near the pre-47
    // error (35%).
    const auto cmp = compare_dc_sweep(expected, actual, {1e-3, 1e-10});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// Instance TEMP/DTEMP, circuit .temp and M together on the DC operating point.
TEST_F(Mos2Validation, TemperatureWithMultiplierMatchesNgspice47) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/mos2_temperature_multiplier.cir";
    const auto expected = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-4, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

// ngspice 47 mos2noi.c: thermal noise at the instance temperature
// (NevalSrcInstanceTemp), conductances and gm already M-scaled, and the
// NLEV=2 default flicker law KF*gm^2/(M*f^AF*W*Leff*COX).
TEST_F(Mos2Validation, NoiseHotMultiplierMatchesNgspice47) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/mos2_noise_hot_multiplier.cir";
    const auto expected = ngspice_->run_noise(path);
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-3, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// NLEV=3 channel noise (GDSNOI) and the NLEV=1 flicker law, added in ngspice 47.
TEST_F(Mos2Validation, NoiseNlevMatchesNgspice47) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/mos2_noise_nlev.cir";
    const auto expected = ngspice_->run_noise(path);
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-3, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}
