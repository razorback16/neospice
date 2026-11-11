// BSIMSOI ngspice comparison suite.
// Tests: DC operating point, AC small-signal, switching transient.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"

#include <cmath>
#include <complex>
#include <string>
#include <algorithm>
#include <cctype>
#include <set>
#include <variant>

using namespace neospice;

// ============================================================================
// Test fixture
// ============================================================================

class BsimsoiValidation : public ::testing::Test {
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

TEST_F(BsimsoiValidation, NmosOperatingPoint) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/bsimsoi_nmos_dc_op.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.node_voltages.empty()) {
        FAIL() << "required ngspice returned empty DC result (BSIMSOI may not be compiled in)";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    DCResult cs_result = sim_.run_dc(ckt);

    auto cmp = compare_dc(ng_result, cs_result, {1e-12, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "DC OP comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify basic MOSFET physics
    ASSERT_TRUE(cs_result.node_voltages.count("v(drain)") > 0);
    double v_drain = cs_result.voltage("drain");
    EXPECT_GT(v_drain, 0.1) << "V(drain) should be above ground";
    EXPECT_LT(v_drain, 1.8) << "V(drain) should be below Vdd";
}

// ============================================================================
// DC Operating Point — Pmos
// ============================================================================

TEST_F(BsimsoiValidation, PmosOperatingPoint) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/bsimsoi_pmos_dc_op.cir";

    // Run ngspice
    DCResult ng_result;
    try {
        ng_result = ngspice_->run_dc(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.node_voltages.empty()) {
        FAIL() << "required ngspice returned empty DC result (BSIMSOI may not be compiled in)";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    DCResult cs_result = sim_.run_dc(ckt);

    auto cmp = compare_dc(ng_result, cs_result, {1e-14, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "DC OP comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify PMOS physics: with minimal .model (default thresholds) and
    // Vgs=-0.8V the PMOS is essentially off, so drain ≈ 0V through Rload.
    ASSERT_TRUE(cs_result.node_voltages.count("v(drain)") > 0);
    double v_drain = cs_result.voltage("drain");
    EXPECT_GE(v_drain, 0.0) << "PMOS drain voltage should be non-negative";
    EXPECT_LT(v_drain, 1.8) << "PMOS drain should be below Vdd";
}

// ============================================================================
// AC Small-Signal — Nmos
// ============================================================================

TEST_F(BsimsoiValidation, NmosAcResponse) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/bsimsoi_nmos_ac.cir";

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

    auto cmp = compare_ac(ng_result, cs_result, {2e-14, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "AC comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;
}

// ============================================================================
// RGATEMOD=1 -- ngspice 47 b4soiacld.c stamps the gate electrode conductance
// geltd on GEge, Gge, GEg and Gg.
// ============================================================================

TEST_F(BsimsoiValidation, GateElectrodeResistanceAcMatchesNgspice47) {
    const std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/bsimsoi_rgatemod1_ac.cir";

    ACResult ng_result = ngspice_->run_ac(cir_path);
    ASSERT_FALSE(ng_result.frequency.empty());
    std::erase_if(ng_result.voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });

    auto ckt = sim_.load(cir_path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));

    auto cmp = compare_ac(ng_result, std::get<ACResult>(run.analysis), {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "AC comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;
}

// ============================================================================
// ngspice 47 b4soi.c / b4soimpar.c / b4soiset.c / b4soisoachk.c parity
// ============================================================================

// ============================================================================
// Transient -- resistive-load switching, compared sample-by-sample against
// ngspice 47 (charge storage, NQS-off default model).
// ============================================================================

TEST_F(BsimsoiValidation, NmosSwitchingTransientMatchesNgspice47) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/bsimsoi_nmos_tran.cir";

    TransientResult ng_result = ngspice_->run_transient(cir_path);
    ASSERT_FALSE(ng_result.time.empty()) << ngspice_->diagnostics();

    auto ckt = sim_.load(cir_path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));

    for (auto it = ng_result.voltages.begin(); it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }
    auto& cs_tran = std::get<TransientResult>(cs_result.analysis);
    ng_result.currents.clear();
    cs_tran.currents.clear();

    auto cmp = compare_transient(ng_result, cs_tran, {1e-6, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "Transient comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;
}

namespace {

void expect_soi_op_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                     const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    std::erase_if(expected.node_voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
    EXPECT_FALSE(expected.branch_currents.empty());
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

std::string soi_load_stderr(Simulator& sim, const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    testing::internal::CaptureStderr();
    auto ckt = sim.load(path);
    return testing::internal::GetCapturedStderr();
}

std::string soi_tran_stderr(NgspiceRunner& ngspice, Simulator& sim,
                            const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    auto expected = ngspice.run_transient(path);
    EXPECT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    auto ckt = sim.load(path);
    testing::internal::CaptureStderr();
    auto run = sim.run(ckt);
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    return err;
}

} // namespace

// b4soi.c:93-94: delvt0 is an IOPR alias of the delvto instance parameter,
// here given as a .model instance default (47: Id 4.60e-10 A, against
// 7.41e-9 A without the 0.1 V threshold shift).
TEST_F(BsimsoiValidation, Delvt0InstanceAliasLikeNgspice47) {
    const std::string err = soi_load_stderr(sim_, "bsimsoi_delvt0_op.cir");
    EXPECT_EQ(err.find("unrecognized parameter"), std::string::npos) << err;
    expect_soi_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_delvt0_op.cir");
}

// b4soi.c:1112-1116 and b4soimpar.c: vgsr_max .. vbdr_max are model parameters.
TEST_F(BsimsoiValidation, ReverseSoaLimitsAreModelParametersLikeNgspice47) {
    const std::string err = soi_load_stderr(sim_, "bsimsoi_soa_reverse_op.cir");
    EXPECT_EQ(err.find("unrecognized parameter"), std::string::npos) << err;
    expect_soi_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_soa_reverse_op.cir");
}

// b4soisoachk.c: with vgsr_max given, an NMOS checks a negative Vgs against
// vgsr_max (47 first reports "Vgs=-0.55 has exceeded Vgsr_max=0.5" on this
// deck), although |Vgs| stays below vgs_max.
TEST_F(BsimsoiValidation, ReverseGateSourceSoaLimitIsCheckedLikeNgspice47) {
    const std::string err =
        soi_tran_stderr(*ngspice_, sim_, "bsimsoi_soa_reverse_tran.cir");
    EXPECT_NE(err.find("SOA violation in M1: Vgs = -0.55 (limit 0.5)"), std::string::npos)
        << err;
}

// b4soisoachk.c: |Vds| between the internal drain and source nodes is checked
// against vds_max (47 first reports "Vds=1.02 has exceeded Vds_max=1").
TEST_F(BsimsoiValidation, DrainSourceSoaLimitIsCheckedLikeNgspice47) {
    const std::string err = soi_tran_stderr(*ngspice_, sim_, "bsimsoi_soa_vds_tran.cir");
    EXPECT_NE(err.find("SOA violation in M1: Vds = 1.02 (limit 1)"), std::string::npos)
        << err;
}

// ============================================================================
// Terminal count -- ngspice 47 inp2m.c binds the terminals an instance line
// gives and leaves the rest at -1. b4soiset.c:2262-2362 then chooses floating
// body, body tie, and the internal or external temperature node from them.
// ============================================================================

namespace {

// 47 names device-internal nodes v(<instance>#<node>) in its results.
// neospice keeps the same nodes as __<instance>_<Node> outside DCResult, so
// their operating-point values are read from the stored solution.
void add_internal_node_voltages(const Circuit& ckt, const DCResult& expected,
                                DCResult& actual) {
    const auto* op = ckt.operating_point();
    ASSERT_NE(op, nullptr);
    for (const auto& [key, value] : expected.node_voltages) {
        const auto hash = key.find('#');
        if (hash == std::string::npos) continue;
        std::string inst = key.substr(2, hash - 2);
        std::string node = key.substr(hash + 1, key.size() - hash - 2);
        for (auto& c : inst) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        node[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(node[0])));
        const auto id = static_cast<int32_t>(ckt.find_node("__" + inst + "_" + node));
        actual.node_voltages[key] = op->at(static_cast<std::size_t>(id));
    }
}

void expect_soi_terminal_op_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                              const std::string& circuit) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    auto ckt = sim.load(path);
    auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    add_internal_node_voltages(ckt, expected, actual);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

// Every accepted time agrees with 47; the grid is the same step sequence.
void expect_soi_time_grid_matches(const std::vector<double>& expected,
                                  const std::vector<double>& actual) {
    ASSERT_EQ(actual.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
        ASSERT_LE(std::abs(actual[i] - expected[i]), 1e-21)
            << "point " << i << ": neospice " << actual[i] << ", ngspice 47 " << expected[i];
}

} // namespace

// Four terminals: floating body (b4soiset.c:2274-2281). 47 gives
// i(vd) = -3.9806e-5 A; a body tied to ground through 1 ohm gives -3.8723e-5 A.
TEST_F(BsimsoiValidation, FourTerminalCardFloatsTheBodyLikeNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_4node_floating_op.cir");
}

// Five terminals, rbody = rbsh = 0: the body is the driven p node
// (b4soiset.c:2287-2292).
TEST_F(BsimsoiValidation, FiveTerminalCardTiesTheBodyToPLikeNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_5node_ideal_tie_op.cir");
}

// Five terminals, rbody > 0: internal Body node behind rbody (b4soiset.c:2293-2298).
TEST_F(BsimsoiValidation, FiveTerminalCardWithRbodyUsesAnInternalBodyLikeNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_5node_rbody_op.cir");
}

// shmod=1, rth0>0 with no temperature terminal: internal Temp node
// (b4soiset.c:2355-2361). 47 gives v(d) = 1.39608 V; without self-heating it
// would be 1.37248 V.
TEST_F(BsimsoiValidation, SixTerminalSelfHeatingOperatingPointMatchesNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_6node_selfheat_op.cir");
}

TEST_F(BsimsoiValidation, FourTerminalSelfHeatingOperatingPointMatchesNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_4node_selfheat_op.cir");
}

// Seven terminals: the 7th is the temperature node, so v(t) is the device
// temperature rise.
TEST_F(BsimsoiValidation, SeventhTerminalIsTheTemperatureNodeLikeNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_7node_tnode_op.cir");
}

// tnodeout: the last given terminal is the temperature node
// (b4soiset.c:2312-2350) for five, six and seven terminals.
TEST_F(BsimsoiValidation, TnodeoutFlagSelectsTheTemperatureTerminalLikeNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_tnodeout_5node_op.cir");
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_tnodeout_6node_op.cir");
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_tnodeout_7node_op.cir");
}

// The 6-terminal branch sets the shared model's rbody to 1 when rbody and
// rbsh are 0 (b4soiset.c:2302-2306); instances set up after it see that value.
TEST_F(BsimsoiValidation, MixedTerminalCountsShareTheModelRbodyLikeNgspice47) {
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_, "bsimsoi_mixed_terminals_op.cir");
    expect_soi_terminal_op_matches_ngspice47(*ngspice_, sim_,
                                             "bsimsoi_mixed_terminals_ideal_op.cir");
}

TEST_F(BsimsoiValidation, TnodeoutSelfHeatingAcMatchesNgspice47) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsimsoi_tnodeout_selfheat_ac.cir";
    const ACResult expected = ngspice_->run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_->diagnostics();
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << "worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
    EXPECT_TRUE(expected.voltages.count("v(t)"));
}

namespace {

void expect_soi_selfheat_tran_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                                const std::string& circuit,
                                                const std::set<std::string>& internal) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + circuit;
    TransientResult expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    // TransientResult carries no device-internal node; the listed 47 vector
    // is the only one, and the 7-terminal deck exposes the same temperature
    // node as v(t).
    std::set<std::string> found;
    for (const auto& [key, value] : expected.voltages)
        if (key.find('#') != std::string::npos) found.insert(key);
    ASSERT_EQ(found, internal);
    for (const auto& key : internal) expected.voltages.erase(key);

    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    expect_soi_time_grid_matches(expected.time, actual.time);
    const auto cmp = compare_transient(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << circuit << " worst: " << cmp.worst_signal
                            << " error: " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
}

} // namespace

// 47: 266 accepted points; without self-heating the step sequence drifts by
// up to 9e-14 s and v(drain) by 1.6e-3 V.
TEST_F(BsimsoiValidation, SixTerminalSelfHeatingTransientMatchesNgspice47) {
    expect_soi_selfheat_tran_matches_ngspice47(*ngspice_, sim_, "bsimsoi_6node_selfheat_tran.cir",
                                               {"v(m1#temp)"});
}

TEST_F(BsimsoiValidation, SelfHeatingWithRgatemod3TransientMatchesNgspice47) {
    expect_soi_selfheat_tran_matches_ngspice47(
        *ngspice_, sim_, "bsimsoi_6node_selfheat_rgatemod3_tran.cir",
        {"v(m1#gate)", "v(m1#midgate)", "v(m1#temp)"});
}

TEST_F(BsimsoiValidation, SevenTerminalSelfHeatingTransientMatchesNgspice47) {
    expect_soi_selfheat_tran_matches_ngspice47(*ngspice_, sim_, "bsimsoi_7node_selfheat_tran.cir",
                                               {});
}
