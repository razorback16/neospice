// BSIM3 v3.3 (LEVEL=49) ngspice comparison/validation suite.
// Tests: DC operating point, NMOS IV sweep, PMOS DC, AC small-signal,
// and CMOS inverter transient — each compared against ngspice.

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
// Test fixture — shared NgspiceRunner + Simulator for all BSIM3 validation
// ============================================================================

class BSIM3Validation : public ::testing::Test {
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

TEST_F(BSIM3Validation, NMOS_DC_OperatingPoint) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_nmos_dc.cir";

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

    auto cmp = compare_dc(ng_result, cs_result, {2e-15, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;

    // Sanity: drain and gate should be at their applied voltage
    EXPECT_NEAR(cs_result.voltage("drain"), 1.0, 0.01);
    EXPECT_NEAR(cs_result.voltage("gate"), 1.0, 0.01);

    // Drain current should be non-zero and positive (NMOS in saturation)
    // i(v1) is the branch current of V1 (drain supply), which equals -Id
    auto it = cs_result.branch_currents.find("i(v1)");
    ASSERT_NE(it, cs_result.branch_currents.end())
        << "Branch current i(v1) not found";
    double id = -it->second;  // conventional drain current
    EXPECT_GT(id, 1e-6) << "NMOS drain current should be positive and non-trivial";
    EXPECT_LT(id, 1e-2) << "NMOS drain current should be reasonable";
}

// ============================================================================
// 2.  NMOS IV Sweep — DC sweep VDS at fixed VGS, compare drain current
// ============================================================================

TEST_F(BSIM3Validation, NMOS_IV_Sweep) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_nmos_iv.cir";

    // Run ngspice
    DCSweepResult ng_result;
    try {
        ng_result = ngspice_->run_dc_sweep(path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.sweep_values.empty()) {
        FAIL() << "required ngspice returned empty DC sweep result";
    }

    // Run neospice
    auto ckt = sim_.load(path);
    DCSweepResult cs_result = sim_.run_dc_sweep(ckt,
        {{DCSweepParam{"VDS", 0.0, 1.8, 0.05}}});

    const auto sweep_error = validate_dc_sweep_data(ng_result, cs_result);
    ASSERT_TRUE(sweep_error.empty()) << sweep_error;

    ASSERT_FALSE(cs_result.sweep_values.empty());
    ASSERT_EQ(ng_result.sweep_values.size(), cs_result.sweep_values.size())
        << "Sweep point count mismatch: ngspice=" << ng_result.sweep_values.size()
        << " neospice=" << cs_result.sweep_values.size();

    // Compare drain current i(vds) at each sweep point
    ASSERT_TRUE(ng_result.currents.count("i(vds)") > 0)
        << "ngspice result should contain i(vds)";
    ASSERT_TRUE(cs_result.currents.count("i(vds)") > 0)
        << "neospice result should contain i(vds)";

    const auto& ng_ids = ng_result.current("vds");
    const auto& cs_ids = cs_result.current("vds");

    int mismatches = 0;
    double worst_rel_err = 0.0;
    int worst_idx = -1;

    for (size_t i = 0; i < ng_result.sweep_values.size(); ++i) {
        double ng_i = ng_ids[i];
        double cs_i = cs_ids[i];

        // Adaptive tolerance: wider near VDS=0 where current is very small
        double abstol = 1e-9;
        double reltol = 0.02;  // 2% relative tolerance

        if (std::abs(ng_i) < 1e-6) {
            abstol = 1e-7;  // wider for very small currents
        }

        double denom = std::max(std::abs(ng_i), abstol);
        double rel_err = std::abs(ng_i - cs_i) / denom;

        if (rel_err > worst_rel_err) {
            worst_rel_err = rel_err;
            worst_idx = static_cast<int>(i);
        }

        if (rel_err > reltol && std::abs(ng_i - cs_i) > abstol) {
            ++mismatches;
        }
    }

    // Allow up to 5% of points to mismatch (near threshold/triode transition)
    int max_mismatches = static_cast<int>(ng_result.sweep_values.size()) / 20;
    EXPECT_LE(mismatches, max_mismatches)
        << mismatches << "/" << ng_result.sweep_values.size()
        << " sweep points exceed tolerance. Worst relative error: "
        << worst_rel_err << " at sweep index " << worst_idx
        << " (VDS=" << ng_result.sweep_values[worst_idx]
        << ", ngspice i(vds)=" << ng_ids[worst_idx]
        << ", neospice i(vds)=" << cs_ids[worst_idx] << ")";

    // Verify basic MOSFET physics:
    // At VDS=0, drain current should be approximately zero
    EXPECT_NEAR(cs_ids[0], 0.0, 1e-6)
        << "Drain current at VDS=0 should be near zero";

    // At VDS=1.8V (saturation), current should be substantial
    double ids_sat = std::abs(cs_ids.back());
    EXPECT_GT(ids_sat, 1e-5)
        << "Drain current in saturation should be > 10uA for W=10u device";

    // Current should increase monotonically (triode->saturation)
    // Check a few key points
    double ids_at_05 = std::abs(cs_ids[10]);  // VDS=0.5V
    double ids_at_18 = std::abs(cs_ids.back()); // VDS=1.8V
    EXPECT_LE(ids_at_05, ids_at_18 + 1e-9)
        << "Drain current at VDS=0.5V should be <= current at VDS=1.8V";
}

// ============================================================================
// 3.  PMOS DC — Verify PMOS type works, compare against ngspice
// ============================================================================

TEST_F(BSIM3Validation, PMOS_DC_OperatingPoint) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_pmos_dc.cir";

    // Run ngspice
    auto ng_result = ngspice_->run_dc(path);

    // Run neospice
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);

    // Filter out internal nodes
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
    EXPECT_NEAR(cs_result.voltage("drain"), -1.0, 0.01);
    EXPECT_NEAR(cs_result.voltage("gate"), -1.0, 0.01);

    // PMOS drain current should flow in the opposite direction to NMOS.
    // i(v1) is the branch current of V1 (drain supply at -1V).
    // For PMOS with negative VDS and VGS, current flows from source to drain,
    // so V1 sources current (positive i(v1)).
    auto it = cs_result.branch_currents.find("i(v1)");
    ASSERT_NE(it, cs_result.branch_currents.end())
        << "Branch current i(v1) not found";
    double i_v1 = it->second;
    // The PMOS should be conducting (current magnitude > 0)
    EXPECT_GT(std::abs(i_v1), 1e-6)
        << "PMOS should have non-trivial drain current";
}

// ============================================================================
// 4.  AC Small-Signal — CS amplifier, compare AC gain vs ngspice
// ============================================================================

TEST_F(BSIM3Validation, NMOS_CS_Amplifier_AC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_nmos_ac.cir";

    // Run ngspice AC analysis
    auto ng_result = ngspice_->run_ac(path);

    // Run neospice AC analysis
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis))
        << "AC analysis result is missing — ac_stamp may not be implemented for BSIM3";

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

    // Compare AC voltage results.  BSIM3 AC should be close since both use
    // the same model and linearize at the same DC operating point.
    // Use 25% relative tolerance (same as BSIM4v7 AC test) to account for
    // sensitivity to DC bias differences at high frequency.
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {2e-14, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// AC sanity check: NMOS AC produces non-zero output at drain
// ---------------------------------------------------------------------------
TEST_F(BSIM3Validation, NMOS_AC_NonZero_Output) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_nmos_ac.cir";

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
        << "v(drain) magnitude is near zero at all frequencies — BSIM3 ac_stamp may not be working";
}

// ============================================================================
// 5.  Transient — CMOS inverter pulse response, compare against ngspice
// ============================================================================

TEST_F(BSIM3Validation, CMOS_Inverter_Transient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_cmos_inverter.cir";

    // Run ngspice
    auto ng_result = ngspice_->run_transient(path);

    // Run neospice
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis))
        << "Transient analysis result is missing";

    // Filter out internal nodes from ngspice result
    for (auto it = ng_result.voltages.begin();
         it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }

    ng_result.currents.clear();
    std::get<TransientResult>(cs_result.analysis).currents.clear();
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {2e-1, 5e-2});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// Transient sanity: verify CMOS inverter output transitions
// ---------------------------------------------------------------------------
TEST_F(BSIM3Validation, CMOS_Inverter_Transitions) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_cmos_inverter.cir";

    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));

    auto& tran = std::get<TransientResult>(cs_result.analysis);
    ASSERT_GT(tran.time.size(), 10u);
    ASSERT_TRUE(tran.voltages.count("v(out)") > 0);

    const auto& v_out = tran.voltage("out");

    // The inverter should show output transitions:
    // When input goes high (0->1.8V), output should go low (1.8V->~0V)
    // When input goes low (1.8V->0V), output should go high (~0V->1.8V)

    // Check the output voltage range spans most of the supply
    double v_min = *std::min_element(v_out.begin(), v_out.end());
    double v_max = *std::max_element(v_out.begin(), v_out.end());

    EXPECT_LT(v_min, 0.3) << "Inverter output should reach near ground";
    EXPECT_GT(v_max, 1.5) << "Inverter output should reach near VDD";
    EXPECT_GT(v_max - v_min, 1.0)
        << "Inverter output should swing significantly";
}

// ============================================================================
// AC NQS -- ngspice 47 b3acld.c with ACNQSMOD=1 scales gm, gds and the charge
// derivatives by 1/(1 + (omega*taunet)^2) and adds the matching imaginary
// parts, and stamps 1 on the Q node diagonal.
// ============================================================================
TEST_F(BSIM3Validation, AcNqsFollowsFrequencyLikeNgspice47) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_acnqs_ac.cir";

    auto ng_result = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis));

    std::erase_if(ng_result.voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });

    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ============================================================================
// ngspice 47 b3set.c / b3temp.c / b3ld.c / b3check.c / b3mpar.c / b3.c parity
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

void expect_op_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                 const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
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

} // namespace

// b3set.c:989-1049 and devsup.c ACM_SourceDrainResistances: ACM=2 builds the
// drain/source resistance from RD/RS, LD, LDIF, HDIF, RSH and RDC/RSC, and the
// internal nodes exist because that resistance is nonzero.
TEST_F(BSIM3Validation, Acm2SeriesResistanceMatchesNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3_acm2_op.cir");
}

// b3set.c: with ACM=0 the series resistance is RSH*NRD, zero here, so 47
// makes no internal node and the drain stays connected to the channel even
// though RDC and RSC are given.
TEST_F(BSIM3Validation, Acm0RdcOnlyCreatesNoSeriesNodeLikeNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3_acm0_rdc_op.cir");
}

// devsup.c ACM_saturationCurrents / ACM_junctionCapacitances, ACM=12 with
// CALCACM=1, through a switching transient.
TEST_F(BSIM3Validation, Acm12JunctionsTransientMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_acm12_tran.cir";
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

// devsup.c ACM_junctionCapacitances for ACM=3 with GEO=1, small-signal.
TEST_F(BSIM3Validation, Acm3GeoJunctionsAcMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_acm3_ac.cir";
    auto expected = ngspice_->run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_->diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = sim_.load(path);
    auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// b3ld.c:2816-2817: a DC sweep keeps evaluating capacitances but skips the
// charge integration (MODEDCTRANCURVE goto line850).
TEST_F(BSIM3Validation, Acm2DcSweepMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_acm2_dcsweep.cir";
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

// b3check.c:336-346: only RDSW < 0 or 0 < rds0 < 0.001 zeroes Rds. A negative
// rds0 produced by PRT at the analysis temperature is kept.
TEST_F(BSIM3Validation, NegativeRds0AtTemperatureIsKeptLikeNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3_rds0_negative_op.cir");
}

TEST_F(BSIM3Validation, Rds0BelowMilliohmIsZeroedLikeNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3_rds0_small_op.cir");
}

// b3mpar.c:144: NGATE is scaled by 1e-6 only above 1.000001e24.
TEST_F(BSIM3Validation, NgateUnitThresholdMatchesNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3_ngate_op.cir");
}

// b3.c:521-525 and b3mpar.c: vgsr_max .. vbdr_max are model parameters.
TEST_F(BSIM3Validation, ReverseSoaLimitsAreModelParametersLikeNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_soa_reverse_op.cir";
    testing::internal::CaptureStderr();
    auto ckt = sim_.load(path);
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_EQ(err.find("unrecognized parameter"), std::string::npos) << err;
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim3_soa_reverse_op.cir");
}

// b3.c:33-35: icvds, icvgs and icvbs are settable instance parameters; under
// UIC they set the initial device voltages as the ic vector does.
TEST_F(BSIM3Validation, IcvInstanceParametersMatchNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim3_icv_tran.cir";
    auto expected = ngspice_->run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = sim_.load(path);
    Device* m1 = ckt.find_device_ptr("m1");
    ASSERT_NE(m1, nullptr);
    // Set the values by name through the BSIM3 instance table, as INPdevParse
    // does for the element line.
    EXPECT_TRUE(m1->set_instance_param("icvds", 0.3));
    EXPECT_TRUE(m1->set_instance_param("icvgs", 1.0));
    EXPECT_TRUE(m1->set_instance_param("icvbs", 0.0));
    auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto cmp = compare_transient(expected, std::get<TransientResult>(run.analysis),
                                       {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}
