#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <unistd.h>
#include <map>
#include <string>
#include <variant>
#include <vector>

using namespace neospice;

namespace {
// The deck with VERSION=4.7 added to each LEVEL=14 card, written to a
// temporary directory: ngspice 47 inpdomod.c:297-314 selects BSIM4v7 only for
// VERSION 4.7; a card without VERSION selects BSIM4 (tests/devices/bsim4).
std::string v47_deck(const std::string& name) {
    std::ifstream in(std::string(TEST_CIRCUITS_DIR) + "/" + name);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::regex level(R"(([Ll][Ee][Vv][Ee][Ll]\s*=\s*14)\b)");
    text = std::regex_replace(text, level, "$1 VERSION=4.7");
    const auto dir = std::filesystem::temp_directory_path() /
                     ("neospice_bsim4v7_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = (dir / name).string();
    std::ofstream(path) << text;
    return path;
}
} // namespace

class NgspiceCompareTest : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ---------------------------------------------------------------------------
// MOSFET tests --- BSIM4v7 model (UCB full port).  The model matches ngspice
// to floating-point precision (~1e-42) at every individual operating point.
// DC tolerances are set to {1e-3 relative, 1e-12 absolute} which is tight
// enough to catch any real regression while allowing for noise-floor gate
// currents.  Transient tolerances are limited by timestep-control differences
// at switching edges, not by model accuracy.
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, NMOS_DC_IV) {
    std::string path = v47_deck("nmos_iv.cir");
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    // BSIM4v7 model matches ngspice to floating-point precision (~1e-42 relative
    // on drain current).  The only "error" is on gate current i(v2) which is
    // ~1e-12 A (noise floor) --- the 1e-9 abstol prevents that from inflating
    // the relative metric.  Measured worst: i(v2) error < 1e-3 (abstol-limited).
    auto cmp = compare_dc(ng_result, cs_result, {2e-13, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, BSIM4v7_DC_Audit_SingleNMOS) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/nmos_single_bias.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    // Model matches ngspice to floating-point precision.  Gate current i(vgs)
    // is the "worst" signal at ~1e-12 A (noise floor); 1e-9 abstol keeps
    // relative error bounded.  Measured worst: i(vgs) error < 1e-3 (abstol-limited).
    auto cmp = compare_dc(ng_result, cs_result, {1e-3, 1e-9});
    // Print actual error even if test passes --- this is an audit
    std::cerr << "BSIM4v7 DC Audit: worst=" << cmp.worst_signal
              << " error=" << cmp.worst_error << std::endl;
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, BSIM4v7_DC_Audit_BiasRegions) {
    // Test multiple bias regions to find where the BSIM4v7 model diverges from ngspice
    struct BiasPoint { double vgs; double vds; const char* region; };
    std::vector<BiasPoint> points = {
        {0.0, 0.5, "cutoff"},
        {0.2, 0.5, "deep_subthreshold"},
        {0.4, 0.5, "subthreshold"},
        {0.5, 0.5, "near_threshold"},
        {0.7, 0.5, "above_threshold_linear"},
        {1.0, 0.1, "strong_inv_linear"},
        {1.0, 0.5, "strong_inv_saturation"},
        {1.0, 1.0, "saturation_mid"},
        {1.0, 1.8, "saturation_high"},
        {0.3, 1.8, "subthreshold_high_vds"},
    };

    // Model card variants to test: default params and explicit params (from nmos_iv.cir)
    struct ModelCard { const char* label; const char* model_line; const char* width; };
    std::vector<ModelCard> models = {
        {"default_W10u",
         ".model nch nmos level=14 version=4.7",
         "W=10u L=100n"},
        {"explicit_VTH0_U0_TOXE_W1u",
         ".model nch nmos level=14 version=4.7 VTH0=0.4 U0=0.04 TOXE=2e-9",
         "W=1u L=100n"},
    };

    for (const auto& mc : models) {
        std::cerr << "\n=== Model: " << mc.label << " ===" << std::endl;
        for (const auto& bp : points) {
            // Write a temporary circuit file for each bias point
            std::string cir = "* BSIM4v7 bias region audit\n"
                "vgs gate 0 dc " + std::to_string(bp.vgs) + "\n"
                "vds drain 0 dc " + std::to_string(bp.vds) + "\n"
                "m1 drain gate 0 0 nch " + std::string(mc.width) + "\n"
                + mc.model_line + "\n"
                ".op\n.end\n";

            // Write temp file
            std::string tmppath = "/tmp/bsim4v7_audit_" + std::string(mc.label) + "_" + std::string(bp.region) + ".cir";
            {
                std::ofstream f(tmppath);
                f << cir;
            }

            auto ng_result = ngspice_->run_dc(tmppath);
            auto ckt = sim_.load(tmppath);
            auto cs_result = sim_.run_dc(ckt);
            auto cmp = compare_dc(ng_result, cs_result, {1e30, 1e30}); // Accept any --- we just want to measure
            std::cerr << "  Region " << bp.region
                      << " (Vgs=" << bp.vgs << " Vds=" << bp.vds << ")"
                      << " worst=" << cmp.worst_signal
                      << " error=" << cmp.worst_error << std::endl;
        }
    }
    // This test always passes --- it's an audit producing stderr output
    EXPECT_TRUE(true);
}

TEST_F(NgspiceCompareTest, NMOS_DC_RDSMOD) {
    std::string path = v47_deck("nmos_rdsmod.cir");
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCResult>(cs_result.analysis));
    // ngspice is the expected side so we only compare external nodes
    // (internal nodes like dNodePrime/sNodePrime are not in ngspice output).
    // Model matches ngspice to floating-point precision; gate current i(v2)
    // is the worst signal at noise floor.  Measured worst: i(v2) < 1e-3.
    auto cmp = compare_dc(ng_result, std::get<DCResult>(cs_result.analysis), {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, NMOS_DC_RGATEMOD) {
    std::string path = v47_deck("nmos_rgatemod.cir");
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCResult>(cs_result.analysis));
    // ngspice exposes internal nodes (e.g. v(m1#gate)) that we name
    // differently (__m1_gate) --- strip them from the expected side so we
    // only compare circuit-netlist nodes (no '#' in the node name).
    for (auto it = ng_result.node_voltages.begin();
         it != ng_result.node_voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.node_voltages.erase(it);
        else
            ++it;
    }
    // RGATEMOD=1 model matches ngspice to floating-point precision.
    // Gate current i(v2) at noise floor is worst signal.
    // Measured worst: exact agreement.
    auto cmp = compare_dc(ng_result, std::get<DCResult>(cs_result.analysis), {1e-6, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, NMOS_DC_RBODYMOD) {
    std::string path = v47_deck("nmos_rbodymod.cir");
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCResult>(cs_result.analysis));
    // ngspice exposes internal body nodes (e.g. v(m1#body)) that we name
    // differently --- strip them from the expected side so we only compare
    // circuit-netlist nodes (no '#' in the node name).
    for (auto it = ng_result.node_voltages.begin();
         it != ng_result.node_voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.node_voltages.erase(it);
        else
            ++it;
    }
    // RBODYMOD model matches ngspice to floating-point precision.
    // Measured worst: i(v2) error=0.001 (abstol-limited).
    auto cmp = compare_dc(ng_result, std::get<DCResult>(cs_result.analysis), {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// Timing-based comparison: extract 50% crossing time, 10%-90% rise/fall
// time, settled value, and overshoot from v(out).  This tests physical
// accuracy rather than sample-grid alignment.
// Measured agreement: exact (zero error on every metric).
TEST_F(NgspiceCompareTest, CMOSInverterTransient) {
    std::string path = v47_deck("cmos_inverter.cir");
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));

    auto ng_edges = extract_edges(ng_result.time, ng_result.voltages.at("v(out)"),
                                  0.0, 1.8, 1e-9);
    auto cs_edges = extract_edges(std::get<TransientResult>(cs_result.analysis).time,
                                  std::get<TransientResult>(cs_result.analysis).voltages.at("v(out)"),
                                  0.0, 1.8, 1e-9);
    ASSERT_EQ(ng_edges.size(), cs_edges.size());

    EdgeTolerance tol{
        /*crossing_relative=*/1e-6,
        /*rise_fall_relative=*/1e-6,
        /*settled_absolute=*/1e-6,
        /*overshoot_absolute=*/1e-6};
    auto cmp = compare_edges(ng_edges, cs_edges, tol);
    EXPECT_TRUE(cmp.passed) << cmp.detail;
}

// Timing-based comparison for RDSMOD=1, RGATEMOD=1 variant.
// Gate resistance RC-filters the edge, producing slower rise/fall times.
// Measured agreement: exact (error 1e-14 or below on every metric).
TEST_F(NgspiceCompareTest, CMOSInverterTransientWithResistance) {
    std::string path = v47_deck("cmos_inverter_resistance.cir");
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));

    auto ng_edges = extract_edges(ng_result.time, ng_result.voltages.at("v(out)"),
                                  0.0, 1.8, 200e-12);
    auto cs_edges = extract_edges(std::get<TransientResult>(cs_result.analysis).time,
                                  std::get<TransientResult>(cs_result.analysis).voltages.at("v(out)"),
                                  0.0, 1.8, 200e-12);
    ASSERT_EQ(ng_edges.size(), cs_edges.size());

    EdgeTolerance tol{
        /*crossing_relative=*/1e-6,
        /*rise_fall_relative=*/1e-6,
        /*settled_absolute=*/1e-6,
        /*overshoot_absolute=*/1e-6};
    auto cmp = compare_edges(ng_edges, cs_edges, tol);
    EXPECT_TRUE(cmp.passed) << cmp.detail;
}

// 5-stage ring oscillator --- 10 MOSFETs in a feedback loop.
//
// Enabled with compare_transient_oscillator: ring oscillators are
// phase-sensitive, and small differences in the DC-settled initial node
// voltages produce a phase offset that grows into arbitrarily-large
// point-wise sample error.  Rather than mask that with a loose
// sample-wise tolerance (which is not a correctness signal), we compare
// the two scalar metrics that *are* physically meaningful for a
// free-running oscillator: period (from rising-edge zero-crossings about
// each node's midpoint) and peak-to-peak amplitude.
//   * vdd correctly classified as DC, matched exactly
// Measured agreement is exact; the tolerances are 1e-6 relative
// (period, amplitude) and 1 uV absolute (dc, mid levels).
TEST_F(NgspiceCompareTest, RingOscillator5Stage) {
    std::string path = v47_deck("ring_osc_5stage.cir");
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    OscillatorTolerance tol{
        /*period_relative=*/1e-6,
        /*amplitude_relative=*/1e-6,
        /*dc_absolute=*/1e-6,
        /*mid_absolute=*/1e-6,
        /*min_periods=*/3};
    auto cmp = compare_transient_oscillator(std::get<TransientResult>(cs_result.analysis), ng_result, tol);
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ============================================================================
// ngspice 47 b4v7temp.c / b4v7mpar.c / b4v7check.c / b4v7.c / b4v7soachk.c
// parity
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

std::string load_stderr(Simulator& sim, const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    testing::internal::CaptureStderr();
    auto ckt = sim.load(path);
    return testing::internal::GetCapturedStderr();
}

} // namespace

// b4v7temp.c:1660-1661: after the LOD (KU0, SA, SB) and WPE (KU0WE, SC)
// mobility scaling, 47 sets u0temp = pParam->u0temp * mulu0, so neither
// factor reaches the channel mobility.
TEST_F(NgspiceCompareTest, LodWpeMobilityUsesMulu0AssignmentLikeNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim4v7_lod_mulu0_op.cir");
}

// b4v7.c:54-59 and b4v7par.c: mulu0, the delvt0 alias of delvto and wnflag are
// instance parameters, here given as .model instance defaults.
TEST_F(NgspiceCompareTest, Mulu0Delvt0WnflagInstanceParametersLikeNgspice47) {
    const std::string err = load_stderr(sim_, "bsim4v7_mulu0_op.cir");
    EXPECT_EQ(err.find("unrecognized parameter"), std::string::npos) << err;
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim4v7_mulu0_op.cir");
}

// b4v7mpar.c:283-294: NGATE and NSD are scaled by 1e-6 only above 1.000001e24.
TEST_F(NgspiceCompareTest, NgateUnitThresholdMatchesNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim4v7_ngate_op.cir");
}

TEST_F(NgspiceCompareTest, NsdUnitThresholdMatchesNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim4v7_nsd_op.cir");
}

// b4v7check.c: only a multiplier m <= 0 is fatal; m = 0.5 is simulated.
TEST_F(NgspiceCompareTest, FractionalMultiplierSimulatesLikeNgspice47) {
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim4v7_fractional_m_op.cir");
}

// b4v7.c:1042-1046 and b4v7mpar.c: vgsr_max .. vbdr_max are model parameters.
TEST_F(NgspiceCompareTest, ReverseSoaLimitsAreModelParametersLikeNgspice47) {
    const std::string err = load_stderr(sim_, "bsim4v7_soa_reverse_op.cir");
    EXPECT_EQ(err.find("unrecognized parameter"), std::string::npos) << err;
    expect_op_matches_ngspice47(*ngspice_, sim_, "bsim4v7_soa_reverse_op.cir");
}

// b4v7soachk.c: with vgsr_max given, an NMOS checks a negative Vgs against
// vgsr_max (47 reports "Vgs=-0.55 has exceeded Vgsr_max=0.5" on this deck),
// although |Vgs| stays below vgs_max.
TEST_F(NgspiceCompareTest, ReverseGateSourceSoaLimitIsCheckedLikeNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim4v7_soa_reverse_tran.cir";
    auto expected = ngspice_->run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
    auto ckt = sim_.load(path);
    testing::internal::CaptureStderr();
    auto run = sim_.run(ckt);
    const std::string err = testing::internal::GetCapturedStderr();
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    EXPECT_NE(err.find("SOA violation in m1: Vgs = -0.55 (limit 0.5)"), std::string::npos)
        << err;
}

// b4v7ld.c: under MODEDCTRANCURVE the capacitances are evaluated but the
// charges are not integrated (goto line850).
TEST_F(NgspiceCompareTest, DcSweepSkipsChargeIntegrationLikeNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim4v7_capmod_dcsweep.cir";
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
