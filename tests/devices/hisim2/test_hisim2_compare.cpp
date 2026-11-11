// HiSIM2 (LEVEL=68 / LEVEL=61) ngspice comparison suite.
// Tests: DC operating point (NMOS, PMOS), IV curve (DC sweep), AC small-signal.
// Each test runs the same .cir circuit through both ngspice and neospice
// and compares results within engineering tolerances.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"

#include <cmath>
#include <complex>
#include <string>
#include <algorithm>
#include <variant>

using namespace neospice;

// ============================================================================
// Test fixture -- shared NgspiceRunner + Simulator for all HiSIM2 validation
// ============================================================================

class HiSIM2Validation : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ============================================================================
// 1.  DC Operating Point -- NMOS with Rd=1k, Vgs=0.9V, Vdd=1.8V
//
// Circuit: Vdd(1.8V) -> Rd(1k) -> drain, M1(drain,gate,0,0)
// HiSIM2 LEVEL=68, W=10u L=1u, TOX=3nm, NSUBC=5e17, VFBC=-1.0
// Expected: drain near 1.34V (MOSFET conducting ~460uA)
// ============================================================================

TEST_F(HiSIM2Validation, NmosOperatingPoint) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_nmos_dc_op.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.node_voltages.empty()) {
        FAIL() << "required ngspice returned empty DC result (HiSIM2 may not be compiled in)";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    DCResult cs_result = sim_.run_dc(ckt);

    // Compare all node voltages and branch currents.
    // HiSIM2 DC should be very close to ngspice since both use the same
    // model equations. Use 1% relative, 1uV absolute.
    auto cmp = compare_dc(ng_result, cs_result, {2e-12, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "DC OP comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify basic MOSFET physics
    ASSERT_TRUE(cs_result.node_voltages.count("v(drain)") > 0);
    ASSERT_TRUE(cs_result.node_voltages.count("v(gate)") > 0);
    ASSERT_TRUE(cs_result.node_voltages.count("v(vdd)") > 0);

    double v_drain = cs_result.voltage("drain");
    double v_gate  = cs_result.voltage("gate");
    double v_vdd   = cs_result.voltage("vdd");

    EXPECT_NEAR(v_vdd, 1.8, 0.01);
    EXPECT_NEAR(v_gate, 0.9, 0.01);

    // Drain should be in a reasonable range (MOSFET conducting through Rd)
    EXPECT_GT(v_drain, 0.5)
        << "V(drain) should be above ground (MOSFET should not be saturating Rd)";
    EXPECT_LT(v_drain, 1.8)
        << "V(drain) should be below Vdd (current should be flowing)";
}

// ============================================================================
// 2.  PMOS DC Operating Point -- Verify PMOS polarity works correctly
//
// Circuit: Vdd(1.8V) -> M1(drain,gate,vdd,vdd) -> Rload(1k) -> GND
// PMOS: source at Vdd, drain pulled to ground through Rload.
// Vgs = V(gate) - V(vdd) = 1.0 - 1.8 = -0.8V (ON).
// ============================================================================

TEST_F(HiSIM2Validation, PmosOperatingPoint) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_pmos_dc_op.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.node_voltages.empty()) {
        FAIL() << "required ngspice returned empty DC result (HiSIM2 may not be compiled in)";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    DCResult cs_result = sim_.run_dc(ckt);

    auto cmp = compare_dc(ng_result, cs_result, {1e-14, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "PMOS DC OP comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify PMOS physics
    ASSERT_TRUE(cs_result.node_voltages.count("v(drain)") > 0);
    double v_drain = cs_result.voltage("drain");

    EXPECT_GT(v_drain, 0.01)
        << "PMOS drain should be pulled up from ground through Rload";
    EXPECT_LT(v_drain, 1.8)
        << "PMOS drain should be below Vdd";
}

// ============================================================================
// 3.  NMOS IV Curve -- DC sweep Vds from 0 to 1.8V at fixed Vgs=0.9V
//
// Measures drain current vs Vds. Should show linear region at low Vds
// transitioning to saturation.
// ============================================================================

TEST_F(HiSIM2Validation, NmosIvCurveSweep) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_nmos_iv_sweep.cir";

    // Run ngspice
    DCSweepResult ng_result;
    try {
        ng_result = ngspice_->run_dc_sweep(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.sweep_values.empty()) {
        FAIL() << "required ngspice returned empty DC sweep result";
    }

    // Run neospice on the same circuit
    auto ckt = sim_.load(cir_path);
    DCSweepResult cs_result = sim_.run_dc_sweep(ckt,
        {{DCSweepParam{"Vds", 0.0, 1.8, 0.02}}});

    const auto sweep_error = validate_dc_sweep_data(ng_result, cs_result);
    ASSERT_TRUE(sweep_error.empty()) << sweep_error;

    ASSERT_FALSE(cs_result.sweep_values.empty());

    // Both should have the same number of sweep points
    ASSERT_EQ(ng_result.sweep_values.size(), cs_result.sweep_values.size())
        << "ngspice and neospice should have the same number of sweep points";

    // Compare drain current i(vds) at each sweep point.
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

        // Use adaptive tolerance
        double abstol = 1e-9;  // 1nA absolute floor
        double reltol = 1e-6;  // measured agreement is exact to <=3.4e-14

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

    // No sweep point may mismatch.
    int max_mismatches = 0;
    EXPECT_LE(mismatches, max_mismatches)
        << mismatches << "/" << ng_result.sweep_values.size()
        << " sweep points exceed tolerance. Worst relative error: "
        << worst_rel_err << " at sweep index " << worst_idx
        << " (Vds=" << ng_result.sweep_values[worst_idx]
        << ", ngspice i(vds)=" << ng_ids[worst_idx]
        << ", neospice i(vds)=" << cs_ids[worst_idx] << ")";

    // Verify basic IV physics: current should increase with Vds in linear
    // region and saturate in saturation region.
    // At Vds=0, Id should be near zero.
    EXPECT_NEAR(std::abs(cs_ids[0]), 0.0, 1e-6)
        << "Drain current should be near zero at Vds=0";

    // At Vds=1.8V (well into saturation), current should be significant.
    double ids_at_max = std::abs(cs_ids.back());
    EXPECT_GT(ids_at_max, 0.01e-3)
        << "Saturation drain current should be > 10uA at Vds=1.8V";
    EXPECT_LT(ids_at_max, 100e-3)
        << "Drain current should be < 100mA at Vds=1.8V";
}

// ============================================================================
// 4.  AC Small-Signal -- NMOS common-source amplifier
//
// Circuit: Vdd(1.8V) -> Rd(1k) -> drain, M1(drain,gate,0,0), Vin AC=1 at gate.
// HiSIM2 model provides intrinsic capacitances for AC response.
// ============================================================================

TEST_F(HiSIM2Validation, NmosAcResponse) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_nmos_ac.cir";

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

    // Filter out internal nodes (names containing '#') from ngspice result
    for (auto it = ng_result.voltages.begin(); it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }

    // Compare AC results. HiSIM2 AC should be close since both use the same
    // linearized model. Use 5% relative tolerance, 1e-9 absolute.
    auto cmp = compare_ac(ng_result, cs_result, {5e-13, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "AC comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify basic AC physics
    ASSERT_TRUE(cs_result.voltages.count("v(drain)") > 0);
    const auto& v_drain_ac = cs_result.voltage("drain");

    // Low-frequency gain: |Av| = gm * Rd should be > 0.1 for a CS amplifier
    double gain_low = std::abs(v_drain_ac.front());
    EXPECT_GT(gain_low, 0.1)
        << "CS amplifier gain at low frequency should be > 0.1";
    EXPECT_LT(gain_low, 50.0)
        << "CS amplifier gain should not be unreasonably high for this circuit";

    // Phase at low frequency: CS amplifier inverts, so phase should be
    // near +/-180 degrees.
    double phase_low_deg = std::arg(v_drain_ac.front()) * 180.0 / M_PI;
    EXPECT_GT(std::abs(phase_low_deg), 90.0)
        << "CS amp should show inverting phase (|phase| > 90 deg) at low frequency";
}

// ============================================================================
// HiSIM2 2.80 (ngspice 47 hisim2/) behaviour
// ============================================================================

namespace {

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
    erase_internal_signals(expected.node_voltages);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
    EXPECT_FALSE(expected.branch_currents.empty());
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

void expect_dc_sweep_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                       const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    auto expected = ngspice.run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = sim.load(path);
    auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis),
                                      {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
}

std::string load_output(Simulator& sim, const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    auto ckt = sim.load(path);
    std::string out = testing::internal::GetCapturedStdout();
    out += testing::internal::GetCapturedStderr();
    return out;
}

} // namespace

// hsm2set.c:126-138: VERSION defaults to, and is forced to, 2.80; 47 prints
// "2.80 is selected for VERSION". With CODDLT=1 (the 2.80 default,
// hsm2set.c:168) DDLTSLP defaults to 10 and DDLTICT to 0 (hsm2set.c:192-198),
// and hsm2temp.c:496-502 uses the 2.80 DDLT formula.
TEST_F(HiSIM2Validation, ShortChannelDefaultsMatchNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "hisim2_short_default_op.cir");
}

TEST_F(HiSIM2Validation, ExplicitVersion280IsAcceptedLikeNgspice47) {
    const std::string out = load_output(sim_, "hisim2_version280_op.cir");
    EXPECT_EQ(out.find("not available for VERSION"), std::string::npos) << out;
    EXPECT_EQ(out.find("only available VERSION"), std::string::npos) << out;
    expect_op_matches_ngspice47(*ngspice_, sim_, "hisim2_version280_op.cir");
}

// hsm2.c:171-172 and hsm2temp.c:496-499: CODDLT=0 keeps the 2.70 DDLT formula.
TEST_F(HiSIM2Validation, CoddltZeroMatchesNgspice47) {
    const std::string out = load_output(sim_, "hisim2_coddlt0_op.cir");
    EXPECT_EQ(out.find("unrecognized parameter"), std::string::npos) << out;
    expect_op_matches_ngspice47(*ngspice_, sim_, "hisim2_coddlt0_op.cir");
}

// hsm2temp.c:280-282 scales NINVD by NINVDL/NINVDLP over LG, and
// hsm2eval.c:4767-4770 applies the C_m2cm effective-field correction.
TEST_F(HiSIM2Validation, NinvdLengthDependenceMatchesNgspice47) {
    const std::string out = load_output(sim_, "hisim2_ninvd_op.cir");
    EXPECT_EQ(out.find("unrecognized parameter"), std::string::npos) << out;
    expect_op_matches_ngspice47(*ngspice_, sim_, "hisim2_ninvd_op.cir");
}

// hsm2eval.c substrate current (COISUB=1) into the bulk resistor.
TEST_F(HiSIM2Validation, SubstrateCurrentDcSweepMatchesNgspice47) {
    expect_dc_sweep_matches_ngspice47(*ngspice_, sim_, "hisim2_coisub_dcsweep.cir");
}

// hsm2.c depletion-mode entries, hsm2set.c:484-528 defaults, hsm2temp.c:597-645
// and hsm2eval_dep.h: CODEP=1 runs the depletion-mode MOSFET model.
TEST_F(HiSIM2Validation, DepletionModeOperatingPointMatchesNgspice47) {
    const std::string out = load_output(sim_, "hisim2_codep_op.cir");
    EXPECT_EQ(out.find("unrecognized parameter"), std::string::npos) << out;
    expect_op_matches_ngspice47(*ngspice_, sim_, "hisim2_codep_op.cir");
}

TEST_F(HiSIM2Validation, DepletionModeGateSweepMatchesNgspice47) {
    expect_dc_sweep_matches_ngspice47(*ngspice_, sim_, "hisim2_codep_dcsweep.cir");
}

// hsm2.c:715-720 and hsm2mpar.c: vgsr_max .. vbdr_max are model parameters.
TEST_F(HiSIM2Validation, ReverseSoaLimitsAreModelParametersLikeNgspice47) {
    const std::string out = load_output(sim_, "hisim2_soa_reverse_op.cir");
    EXPECT_EQ(out.find("unrecognized parameter"), std::string::npos) << out;
    expect_op_matches_ngspice47(*ngspice_, sim_, "hisim2_soa_reverse_op.cir");
}

TEST_F(HiSIM2Validation, ShortChannelTransientMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_short_default_tran.cir";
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

TEST_F(HiSIM2Validation, ShortChannelAcMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_short_default_ac.cir";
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

// hsm2acld.c carries no M factor (HSM2eval/HSM2temp scale by M already), so
// M=2 AC and noise must not double-count the multiplier.
TEST_F(HiSIM2Validation, MultiplierAcMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_m2_ac.cir";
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

TEST_F(HiSIM2Validation, MultiplierNoiseMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/hisim2_m2_noise.cir";
    auto expected = ngspice_->run_noise(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_->diagnostics();
    auto ckt = sim_.load(path);
    auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-6, 1e-15});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}
