// HFET1 (Level 5 heterojunction FET) ngspice comparison suite.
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

class HFET1Validation : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ============================================================================
// 1.  DC Operating Point -- NHFET LEVEL=5 with Vgs=0.3V, Vds=1V
// ============================================================================

TEST_F(HFET1Validation, NhfetOperatingPoint) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/hfet1_nfet_dc_op.cir";

    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.node_voltages.empty()) {
        FAIL() << "required ngspice returned empty DC result";
    }

    auto ckt = sim_.load(cir_path);
    DCResult cs_result = sim_.run_dc(ckt);

    auto cmp = compare_dc(ng_result, cs_result, {2e-5, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "DC OP comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    ASSERT_TRUE(cs_result.node_voltages.count("v(drain)") > 0);
    ASSERT_TRUE(cs_result.node_voltages.count("v(gate)") > 0);

    double v_drain = cs_result.voltage("drain");
    double v_gate  = cs_result.voltage("gate");

    EXPECT_NEAR(v_drain, 1.0, 0.01);
    EXPECT_NEAR(v_gate, 0.3, 0.01);
}

// ============================================================================
// 2.  AC Small-Signal -- NHFET common-source amplifier
// ============================================================================

TEST_F(HFET1Validation, NhfetAcResponse) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/hfet1_nfet_ac.cir";

    ACResult ng_result;
    try {
        ng_result = ngspice_->run_ac(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.frequency.empty()) {
        FAIL() << "required ngspice returned empty AC result";
    }

    auto ckt = sim_.load(cir_path);
    ACResult cs_result = sim_.run_ac(ckt, AnalysisCommand::DEC, 10, 100.0, 10e6);

    ASSERT_FALSE(cs_result.frequency.empty());
    ASSERT_EQ(ng_result.frequency.size(), cs_result.frequency.size());

    for (auto it = ng_result.voltages.begin(); it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }

    auto cmp = compare_ac(ng_result, cs_result, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "AC comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    ASSERT_TRUE(cs_result.voltages.count("v(drain)") > 0);
    const auto& v_drain_ac = cs_result.voltage("drain");

    double gain_low = std::abs(v_drain_ac.front());
    EXPECT_GT(gain_low, 0.01)
        << "CS amplifier should have measurable gain at low frequency";
}

// ============================================================================
// 3.  AC with KAPPA -- ngspice 47 hfetacl.c scales gds by
//     1 + KAPPA/2*(1 + tanh((f - FGDS)/DELF)) at each frequency. The sweep
//     crosses FGDS, so the output conductance changes across the band.
// ============================================================================

TEST_F(HFET1Validation, KappaOutputConductanceFollowsFrequencyLikeNgspice47) {
    const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/hfet1_kappa_ac.cir";

    ACResult ng_result = ngspice_->run_ac(cir_path);
    ASSERT_FALSE(ng_result.frequency.empty());
    std::erase_if(ng_result.voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });

    auto ckt = sim_.load(cir_path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto& cs_result = std::get<ACResult>(run.analysis);

    auto cmp = compare_ac(ng_result, cs_result, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "AC comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // The deck must reach the frequency-dependent term: the drain gain at
    // the top of the sweep differs from the one at the bottom.
    const auto& vd = cs_result.voltage("drain");
    EXPECT_GT(std::abs(std::abs(vd.front()) - std::abs(vd.back())),
              1e-3 * std::abs(vd.front()));
}
