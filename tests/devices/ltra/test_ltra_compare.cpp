// LTRA (Lossy Transmission Line) ngspice comparison suite.
// Tests: DC operating point and transient analysis for RC, RLC, LC, and RG
// line models.  Each test runs the same .cir circuit through both ngspice
// and neospice and compares results within engineering tolerances.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include "devices/ltra.hpp"
#include "core/circuit.hpp"

#include <cmath>
#include <string>

using namespace neospice;

// ============================================================================
// Test fixture — shared NgspiceRunner + Simulator for all LTRA validation
// ============================================================================

class LTRAValidation : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ============================================================================
// 1.  DC Operating Point — RC lossy line
//
// Circuit: V1 (1V) -> O1 (R=50, C=100p, LEN=0.01) -> R1 (1k) -> GND
// At DC, the RC line acts as a series resistor R*LEN = 50*0.01 = 0.5 ohm.
// Expected V(out) = 1 * 1000/(1000+0.5) ≈ 0.9995 V
// ============================================================================

TEST_F(LTRAValidation, DCOperatingPointRC) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/ltra_dc_rc.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    auto cs_result = sim_.run_dc(ckt);

    // Use compare_dc for consistent comparison.
    // Strip ngspice internal nodes (containing '#') that we name differently.
    for (auto it = ng_result.node_voltages.begin();
         it != ng_result.node_voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.node_voltages.erase(it);
        else
            ++it;
    }

    auto cmp = compare_dc(ng_result, cs_result, {5e-14, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;

    // Also verify absolute values are physically reasonable
    double v_out_ng = ng_result.node_voltages.count("v(out)")
                          ? ng_result.node_voltages.at("v(out)")
                          : 0.0;
    double v_out_cs = cs_result.node_voltages.count("v(out)")
                          ? cs_result.node_voltages.at("v(out)")
                          : 0.0;
    // RC line at DC: R*LEN = 0.5 ohm, load = 1k => V(out) ≈ 0.9995 V
    double expected_vout = 1.0 * 1000.0 / (1000.0 + 0.5);
    EXPECT_NEAR(v_out_ng, expected_vout, 0.01)
        << "ngspice V(out) should match analytical expectation";
    EXPECT_NEAR(v_out_cs, expected_vout, 0.01)
        << "neospice V(out) should match analytical expectation";
}

// ============================================================================
// 2.  DC Operating Point — RG lossy line
//
// Circuit: V1 (1V) -> O1 (R=100, G=0.01, LEN=0.5) -> R1 (1k) -> GND
// RG line at DC uses cosh/sinh formulation.
// The output voltage should be between 0 and 1 V due to series R and shunt G.
// ============================================================================

TEST_F(LTRAValidation, DCOperatingPointRG) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/ltra_dc_rg.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    auto cs_result = sim_.run_dc(ckt);

    // Strip ngspice internal nodes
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

    // Verify output is physically reasonable: 0 < V(out) < 1
    double v_out_cs = cs_result.node_voltages.count("v(out)")
                          ? cs_result.node_voltages.at("v(out)")
                          : -1.0;
    EXPECT_GT(v_out_cs, 0.0) << "V(out) should be positive";
    EXPECT_LT(v_out_cs, 1.0) << "V(out) should be less than source voltage";
}

// ============================================================================
// 3-5.  Transient — RC, RLC and LC lines with step input, plus a mismatched
//       RLC line with reflections and a multi-corner PWL drive.
//
// Every public reference signal (port voltages, i(v1) and both LTRA port
// currents i(o1#i1)/i(o1#i2)) is compared at the standard comparator
// tolerance: relative 1e-3, denominator floor 1e-9, over the union of both
// time grids. TransientRC previously used relative 5e-2 with floor 5e-3 plus
// a 0.15 V absolute check, and the RLC/LC tests only the 0.15 V check. That
// 0.15 V bound hid an 18.7 mV v(out) error on the RLC line at the delayed
// source corner (t = 6 ns): neospice did not schedule LTRAaccept's
// delayed-slope breakpoints (ltraacct.c CKTsetBreak(t[k-1] + LTRAtd)).
// ============================================================================

namespace {
void expect_ltra_reference_signals(const TransientResult& reference) {
    EXPECT_TRUE(reference.voltages.count("v(out)")) << "ngspice 47 returned no v(out)";
    EXPECT_TRUE(reference.currents.count("i(v1)")) << "ngspice 47 returned no i(v1)";
    EXPECT_TRUE(reference.currents.count("i(o1#i1)")) << "ngspice 47 returned no i(o1#i1)";
    EXPECT_TRUE(reference.currents.count("i(o1#i2)")) << "ngspice 47 returned no i(o1#i2)";
}
}  // namespace

TEST_F(LTRAValidation, TransientRC) {
    const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/ltra_tran_rc.cir";
    const auto ng_result = ngspice_->run_transient(cir_path);
    expect_ltra_reference_signals(ng_result);

    auto ckt = sim_.load(cir_path);
    const auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    const auto& actual = std::get<TransientResult>(cs_result.analysis);
    ASSERT_TRUE(actual.voltages.count("v(out)"));
    ASSERT_GT(actual.voltages.at("v(out)").size(), 10u);
    EXPECT_NEAR(actual.voltages.at("v(out)").front(), 0.0, 0.01) << "v(out) should start at 0";

    const auto cmp = compare_transient(ng_result, actual, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
    EXPECT_EQ(cmp.signals.size(), ng_result.voltages.size() + ng_result.currents.size());
}

TEST_F(LTRAValidation, TransientRLC) {
    const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/ltra_tran_rlc.cir";
    const auto ng_result = ngspice_->run_transient(cir_path);
    expect_ltra_reference_signals(ng_result);

    auto ckt = sim_.load(cir_path);
    const auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    const auto& actual = std::get<TransientResult>(cs_result.analysis);
    ASSERT_GT(actual.voltages.at("v(out)").size(), 10u);

    const auto cmp = compare_transient(ng_result, actual, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
    EXPECT_EQ(cmp.signals.size(), ng_result.voltages.size() + ng_result.currents.size());

    // The delayed corner of the source rise (1 ns + TD 5 ns) is a time point
    // in ngspice 47 because LTRAaccept schedules it. It must be one here too.
    bool has_delayed_corner = false;
    for (double t : actual.time)
        if (std::fabs(t - 6e-9) <= 1e-18) has_delayed_corner = true;
    EXPECT_TRUE(has_delayed_corner) << "no time point at the delayed breakpoint 6 ns";
}

TEST_F(LTRAValidation, TransientLC) {
    const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/ltra_tran_lc.cir";
    const auto ng_result = ngspice_->run_transient(cir_path);
    expect_ltra_reference_signals(ng_result);

    auto ckt = sim_.load(cir_path);
    const auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    const auto& actual = std::get<TransientResult>(cs_result.analysis);
    ASSERT_GT(actual.voltages.at("v(out)").size(), 10u);

    const auto cmp = compare_transient(ng_result, actual, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
    EXPECT_EQ(cmp.signals.size(), ng_result.voltages.size() + ng_result.currents.size());
}

// Source resistance and a mismatched load make waves reflect at both ports,
// and a multi-corner PWL drive changes the incident slope repeatedly, so the
// breakpoint test fires on both port 1 and port 2 inputs.
TEST_F(LTRAValidation, TransientReflectingLinesMatchNgspice47) {
    for (const char* deck : {"/ltra_tran_rlc_reflect.cir", "/ltra_tran_lc_reflect.cir"}) {
        SCOPED_TRACE(deck);
        const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + deck;
        const auto ng_result = ngspice_->run_transient(cir_path);
        expect_ltra_reference_signals(ng_result);

        auto ckt = sim_.load(cir_path);
        const auto cs_result = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
        const auto& actual = std::get<TransientResult>(cs_result.analysis);

        const auto cmp = compare_transient(ng_result, actual, {1e-3, 1e-9});
        EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
        EXPECT_EQ(cmp.signals.size(), ng_result.voltages.size() + ng_result.currents.size());
    }
}

TEST_F(LTRAValidation, ACFrequencyResponseAllLineTypes) {
    for (const std::string kind : {"lc", "rc", "rlc", "rg", "lc_floating", "rg_options"}) {
        SCOPED_TRACE(kind);
        const std::string path = std::string(TEST_CIRCUITS_DIR) + "/ltra_ac_" + kind + ".cir";
        auto reference = ngspice_->run_ac(path);
        // The port currents are compared with every other reference signal.
        ASSERT_TRUE(reference.currents.count("i(o1#i1)"));
        ASSERT_TRUE(reference.currents.count("i(o1#i2)"));
        auto circuit = sim_.load(path);
        const auto actual = std::get<ACResult>(sim_.run(circuit).analysis);
        const auto cmp = compare_ac(reference, actual, {1e-8, 1e-9});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        ASSERT_EQ(actual.frequency.size(), 29u);
        if (kind.starts_with("lc")) {
            // Matched 50-ohm line: half-amplitude delayed sinusoid. Checking
            // the full complex voltage distinguishes propagation from a short.
            const auto& output = actual.voltages.at("v(out)");
            ASSERT_EQ(output.size(), actual.frequency.size());
            for (size_t i = 0; i < output.size(); ++i) {
                const auto expected = std::polar(0.5, -2 * M_PI * actual.frequency[i] * 5e-9);
                EXPECT_NEAR(std::abs(output[i] - expected), 0.0, 1e-10);
            }
        }
    }
}


// ============================================================================
// LTRA port currents against ngspice 47.
//
// ngspice allocates the two LTRA branch equations through CKTmkVolt
// (ltraset.c:176,182), so its vectors are named <line>#i1 and <line>#i2 with
// no "#branch" marker, although they hold the port currents. The reference
// runner keys them as currents, i(<line>#i1) and i(<line>#i2), and neospice
// publishes its two MNA branch unknowns under the same keys in DC, DC sweep,
// AC and transient results. Every comparison above therefore includes them.
// The tests below hold the exposure and the per-port pairing explicitly.
// ============================================================================

TEST_F(LTRAValidation, PortCurrentsMatchNgspice47AtDC) {
    for (const char* deck : {"/ltra_dc_rc.cir", "/ltra_dc_rg.cir"}) {
        SCOPED_TRACE(deck);
        const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + deck;

        const auto reference = ngspice_->run_dc(cir_path);
        ASSERT_TRUE(reference.branch_currents.count("i(o1#i1)"))
            << "ngspice 47 no longer exposes the LTRA branch equations";
        ASSERT_TRUE(reference.branch_currents.count("i(o1#i2)"));

        auto ckt = sim_.load(cir_path);
        const auto actual = sim_.run_dc(ckt);
        ASSERT_TRUE(actual.branch_currents.count("i(o1#i1)"));
        ASSERT_TRUE(actual.branch_currents.count("i(o1#i2)"));

        const auto* device =
            dynamic_cast<const LossyTransmissionLine*>(ckt.find_device_ptr("o1"));
        ASSERT_NE(device, nullptr) << "o1 is not an LTRA instance";
        const std::vector<double>* solution = ckt.operating_point();
        ASSERT_NE(solution, nullptr) << "no operating point was cached";
        // Branch unknowns are indexed after every node, so this also proves
        // these are branch indices rather than node indices.
        ASSERT_GE(device->br_eq1(), ckt.num_nodes());
        ASSERT_GE(device->br_eq2(), ckt.num_nodes());
        ASSERT_LT(static_cast<size_t>(device->br_eq2()), solution->size());
        // The published values are the solution's branch unknowns, i1 for
        // br_eq1 and i2 for br_eq2.
        EXPECT_EQ(actual.branch_currents.at("i(o1#i1)"), (*solution)[device->br_eq1()]);
        EXPECT_EQ(actual.branch_currents.at("i(o1#i2)"), (*solution)[device->br_eq2()]);

        // Both engines index the two ports the same way. A sign flip here
        // would be a real disagreement, not a convention difference to absorb.
        const double ng_i1 = reference.branch_currents.at("i(o1#i1)");
        const double ng_i2 = reference.branch_currents.at("i(o1#i2)");
        const double neo_i1 = actual.branch_currents.at("i(o1#i1)");
        const double neo_i2 = actual.branch_currents.at("i(o1#i2)");
        const double scale = std::max({std::fabs(ng_i1), std::fabs(ng_i2), 1e-12});
        EXPECT_NEAR(neo_i1, ng_i1, 1e-9 * scale + 1e-15)
            << "port 1 current: neospice " << neo_i1 << " vs ngspice " << ng_i1;
        EXPECT_NEAR(neo_i2, ng_i2, 1e-9 * scale + 1e-15)
            << "port 2 current: neospice " << neo_i2 << " vs ngspice " << ng_i2;
    }
}

// Transient port currents for the RC, RLC and LC lines, at the standard
// comparator tolerance (relative 1e-3, denominator floor 1e-9 A) over the
// union of both time grids. In each deck port 1 is driven by V1 and port 2
// is loaded by R1 to ground, so KCL also fixes both currents independently of
// either simulator's LTRA equations: i1 = -i(v1) and i2 = -v(out)/R1.
TEST_F(LTRAValidation, TransientPortCurrentsMatchNgspice47) {
    struct Deck { const char* file; double r_load; };
    for (const Deck deck : {Deck{"/ltra_tran_rc.cir", 1e3},
                            Deck{"/ltra_tran_rlc.cir", 50.0},
                            Deck{"/ltra_tran_lc.cir", 50.0}}) {
        SCOPED_TRACE(deck.file);
        const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + deck.file;

        const auto full_reference = ngspice_->run_transient(cir_path);
        auto ckt = sim_.load(cir_path);
        const auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);

        TransientResult reference;
        reference.time = full_reference.time;
        for (const char* key : {"i(o1#i1)", "i(o1#i2)"}) {
            ASSERT_TRUE(full_reference.currents.count(key))
                << "ngspice 47 returned no " << key;
            ASSERT_TRUE(actual.currents.count(key)) << "neospice did not publish " << key;
            reference.currents[key] = full_reference.currents.at(key);
        }
        const auto cmp = compare_transient(reference, actual, {1e-3, 1e-9});
        EXPECT_TRUE(cmp.passed)
            << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
        ASSERT_EQ(cmp.signals.size(), 2u);
        for (const auto& signal : cmp.signals) {
            EXPECT_GT(signal.points, 10) << signal.name;
            std::printf("LTRA_TRAN_PORT|%s|%s|points=%d|max_abs=%.6g|max_norm=%.6g|t=%.6g\n",
                        deck.file, signal.name.c_str(), signal.points,
                        signal.max_absolute_error, signal.max_normalized_error,
                        signal.worst_coordinate);
        }

        // The ports carry real current: an identically zero pair would pass
        // the comparison above if both engines published nothing useful.
        const auto& i1 = actual.currents.at("i(o1#i1)");
        const auto& i2 = actual.currents.at("i(o1#i2)");
        const auto peak = [](const std::vector<double>& v) {
            double m = 0.0;
            for (double x : v) m = std::max(m, std::fabs(x));
            return m;
        };
        EXPECT_GT(peak(i1), 1e-4);
        EXPECT_GT(peak(i2), 1e-4);

        // KCL at both ports, pointwise on neospice's own grid.
        const auto& iv1 = actual.currents.at("i(v1)");
        const auto& vout = actual.voltages.at("v(out)");
        ASSERT_EQ(i1.size(), actual.time.size());
        ASSERT_EQ(iv1.size(), actual.time.size());
        for (size_t k = 0; k < actual.time.size(); ++k) {
            EXPECT_NEAR(i1[k], -iv1[k], 1e-12 + 1e-9 * std::fabs(iv1[k]))
                << "port 1 KCL at t=" << actual.time[k];
            const double i_load = vout[k] / deck.r_load;
            EXPECT_NEAR(i2[k], -i_load, 1e-12 + 1e-9 * std::fabs(i_load))
                << "port 2 KCL at t=" << actual.time[k];
        }
    }
}
