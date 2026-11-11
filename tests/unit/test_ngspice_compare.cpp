#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <variant>
#include <vector>

using namespace neospice;

class NgspiceCompareTest : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ---------------------------------------------------------------------------
// DC operating-point tests — these should match ngspice very tightly.
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, ModelExpressionsRefreshDcAndCachedAcAcrossTemperatures) {
    const auto base = std::string(TEST_CIRCUITS_DIR) + "/model_temperature_";
    auto ckt = sim_.load(base + "27.cir");
    double original_current = 0;
    for (const int temperature : {27, 0, 60, 27}) {
        SCOPED_TRACE(temperature);
        const auto path = base + std::to_string(temperature) + ".cir";
        ckt.options.temp = temperature + 273.15;
        // Run AC first: a temperature change must invalidate the previous OP,
        // even when the user does not explicitly request another DC analysis.
        const auto expected_ac = ngspice_->run_ac(path);
        const auto actual_ac = sim_.run_ac(ckt, ACMode::DEC, 5, 10, 1e5);
        const auto ac = compare_ac(expected_ac, actual_ac);
        EXPECT_TRUE(ac.passed) << ac.worst_signal << " " << ac.worst_error;
        auto expected_dc = ngspice_->run_dc(path);
        std::erase_if(expected_dc.node_voltages, [](const auto& item) {
            return item.first.find('#') != std::string::npos;
        });
        const auto actual_dc = sim_.run_dc(ckt);
        const auto dc = compare_dc(expected_dc, actual_dc);
        EXPECT_TRUE(dc.passed) << dc.worst_signal << " " << dc.worst_error;
        EXPECT_GT(std::abs(actual_dc.current("vcc")), 1e-5);
        EXPECT_GT(std::abs(actual_dc.current("vdd")), 1e-5);
        EXPECT_GT(std::abs(actual_dc.current("vdiode")), 1e-5);
        if (temperature == 27) {
            if (original_current == 0) original_current = actual_dc.current("vcc");
            else EXPECT_NEAR(actual_dc.current("vcc"), original_current, 1e-12);
        }
    }
}

// ngspice 47 outside ps mode rewrites every gnd to 0 (inp_fix_gnd_name,
// inpcom.c:2354), also on a .subckt line. The formal then names ground and the
// net bound to it is not connected inside. A mixed-case Gnd behaves the same.
TEST_F(NgspiceCompareTest, SubcktPortNamedGndIsGroundOutsidePsMode) {
    const std::string deck = R"(gnd port in the default mode
.subckt s in PORT
R1 in PORT 1k
R2 in n1 1k
R3 n1 PORT 1k
.ends
V1 a 0 1
X1 a b s
Rb b 0 1k
Rc a 0 1k
.op
.end
)";
    int index = 0;
    for (const std::string spelling : {"gnd", "GND", "Gnd"}) {
        SCOPED_TRACE(spelling);
        std::string text = deck;
        for (std::size_t at; (at = text.find("PORT")) != std::string::npos;)
            text.replace(at, 4, spelling);
        const auto path = std::filesystem::temp_directory_path() /
                          ("neospice_gnd_port_" + std::to_string(::getpid()) + "_" +
                           std::to_string(index++) + ".cir");
        std::ofstream(path) << text;
        auto expected = ngspice_->run_dc(path.string());
        ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
        Simulator sim;
        sim.set_pspice_compat(false);
        auto ckt = sim.load(path.string());
        const auto actual = sim.run_dc(ckt);
        const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                  cmp.signals.size());
        std::filesystem::remove(path);
    }
}

// ngspice 47 inp_fix_temper_in_param (inpcom.c:8018) runs in every mode: a
// .param whose value names TEMPER becomes a function, and so does each
// .param or .func that uses it, on the lines of the same subcircuit body.
// B sources then follow a .dc TEMP sweep. The plain parameter sharing the
// first .param line stays a parameter. The baseline evaluated TEMPER as 0.
TEST_F(NgspiceCompareTest, TemperParametersBecomeFunctionsOfTemperature) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_temper_param_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << R"(temper parameters become functions
.param kt={1+0.01*(temper-25)} a=2
.func f(x) {x*kt}
.subckt cell o
.param kc='2*temper+a' kd={kc*f(1)}
B2 o 0 V={kd+a}
R2 o 0 1k
.ends
B1 n1 0 V={kt*1000}
R1 n1 0 1k
X1 n2 cell
V3 n3 0 {a}
R3 n3 0 1k
.dc temp -15 75 30
.end
)";
    const auto expected = ngspice_->run_dc_sweep(path.string());
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_->diagnostics();
    Simulator sim;
    sim.set_pspice_compat(false);
    auto ckt = sim.load(path.string());
    auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis),
                                      {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
    std::filesystem::remove(path);
}

// ngspice 47 inp_parse_temper (inp.c:2243) takes every TEMPER assignment off
// a .model line, so the device starts from its default. inp_evaluate_temper
// (inp.c:2369) then sets the value with com_altermod before each analysis and
// at each point of a .dc TEMP sweep. This works for every model type: here
// SW RON and VT, CSW ROFF and R TC1/TC2. VT flips S2 inside the sweep, and R6
// keeps its own TC1 over the model's (RESupdate_conduct, restemp.c). The
// baseline refused these cards ("temperature expressions for this model type
// are not implemented").
TEST_F(NgspiceCompareTest, SwitchAndResistorModelTemperExpressionsFollowTemperature) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_temper_sw_r_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << R"(switch and resistor model temper expressions
V1 c 0 0.5
V2 a 0 1
R1 a b 1k
S1 b 0 c 0 swr
R2 a b2 1k
S2 b2 0 c 0 swt
V3 a3 0 1
R3 a3 b3 1k
W1 b3 0 V1 cswr
R4 a r4 rm 1k
R5 r4 0 1k
R6 a r6 rm 1k tc1=2m
R7 r6 0 1k
.model swr sw(ron={10+temper} roff=1meg vt=0.1 vh=0)
.model swt sw(ron=1 roff=1meg vt={0.25+0.005*temper} vh=0)
.model cswr csw(ron=1 roff={1000+10*temper} it=1 ih=0)
.model rm r(tc1={1e-3*temper/27} tc2={1e-6*(1+temper/50)})
.dc temp 0 100 25
.end
)";
    const auto expected = ngspice_->run_dc_sweep(path.string());
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_->diagnostics();
    Simulator sim;
    sim.set_pspice_compat(false);
    auto ckt = sim.load(path.string());
    auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto& actual = std::get<DCSweepResult>(run.analysis);
    const auto cmp = compare_dc_sweep(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
    std::filesystem::remove(path);
}

// The same TEMPER path for an L model, at two .temp values through AC. L3
// keeps its own TC1 (INDtemp, indtemp.c).
TEST_F(NgspiceCompareTest, InductorModelTemperExpressionsFollowTemperature) {
    for (const int temperature : {0, 60}) {
        SCOPED_TRACE(temperature);
        const auto path = std::filesystem::temp_directory_path() /
                          ("neospice_temper_l_" + std::to_string(::getpid()) + "_" +
                           std::to_string(temperature) + ".cir");
        std::ofstream(path) << "inductor model temper expressions\n"
                               "V1 in 0 DC 0 AC 1\n"
                               "R2 in l 1k\n"
                               "L1 l 0 lm 1m\n"
                               "R3 in l3 1k\n"
                               "L3 l3 0 lm 1m tc1=1m\n"
                               ".model lm l(tc1={2e-3*temper/30} tc2={1e-5*(1+temper/40)})\n"
                               ".temp " << temperature << "\n"
                               ".ac dec 2 10k 1meg\n"
                               ".end\n";
        const auto expected = ngspice_->run_ac(path.string());
        ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
        Simulator sim;
        sim.set_pspice_compat(false);
        auto ckt = sim.load(path.string());
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
        const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
        std::filesystem::remove(path);
    }
}

// ngspice 47 NIiter gates convergence on CKTnoncon and NIconvTest only. PTdivide
// turns V/0 into a fudged quotient near 5e32 and 47 accepts that operating
// point with a branch current of -5e28 through the behavioral source. There is
// no magnitude veto on a loaded voltage constraint.
TEST_F(NgspiceCompareTest, BehavioralDivideByZeroLoadedSolutionConverges) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_div_zero_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << R"(behavioral divide by zero
.subckt div in1 in2 out
B1 out 0 V=V(in1)/V(in2)
R1 in1 0 1G
R2 in2 0 1G
.ends div
X1 net_in1 net_in2 out_net div
RLOAD out_net 0 10k
VSTIM stim 0 DC 5
RSTIM stim net_in1 1k
R_in2 net_in2 0 100k
.op
.end
)";
    const auto expected = ngspice_->run_dc(path.string());
    ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
    auto ckt = sim_.load(path.string());
    const auto actual = sim_.run_dc(ckt);
    EXPECT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    double largest = 0;
    for (const auto& [name, value] : expected.node_voltages)
        largest = std::max(largest, std::abs(value));
    EXPECT_GT(largest, 1e30);
    std::filesystem::remove(path);
}

TEST_F(NgspiceCompareTest, ResistorDividerDC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/resistor_divider.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, Mos3AndDiodeBreakdownExpressionsFollowTemperature) {
    const auto base = std::string(TEST_CIRCUITS_DIR) + "/mos3_diode_temperature_";
    auto ckt = sim_.load(base + "27.cir");
    for (const int temperature : {27, 0, 60, 27}) {
        SCOPED_TRACE(temperature);
        const auto path = base + std::to_string(temperature) + ".cir";
        ckt.options.temp = temperature + 273.15;
        const auto ac = compare_ac(ngspice_->run_ac(path),
                                  sim_.run_ac(ckt, ACMode::DEC, 5, 10, 1e5));
        EXPECT_TRUE(ac.passed) << ac.worst_signal << " " << ac.worst_error;
        auto expected = ngspice_->run_dc(path);
        std::erase_if(expected.node_voltages, [](const auto& item) {
            return item.first.find('#') != std::string::npos;
        });
        const auto actual = sim_.run_dc(ckt);
        const auto dc = compare_dc(expected, actual);
        EXPECT_TRUE(dc.passed) << dc.worst_signal << " " << dc.worst_error;
        EXPECT_GT(std::abs(actual.current("vdn")), 1e-3);
        EXPECT_GT(std::abs(actual.current("vbreak")), 1e-3);
        // MOS3's temperature corrections need not preserve N/P symmetry.
        // Each polarity is compared against its own ngspice result above.
        EXPECT_LT(actual.current("vdn"), -1e-3);
        EXPECT_GT(actual.current("vdp"), 1e-3);
        EXPECT_NEAR(actual.current("vdshared"), 2*actual.current("vdn"), 1e-10);
    }
}

TEST_F(NgspiceCompareTest, MosModelNamesDoNotCaptureSubcircuitNodes) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/mos_model_node_collision.cir";
    auto ckt = sim_.load(path);
    auto expected = ngspice_->run_dc(path);
    std::erase_if(expected.node_voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
    const auto actual = sim_.run_dc(ckt);
    const auto comparison = compare_dc(expected, actual);
    EXPECT_TRUE(comparison.passed) << comparison.worst_signal << " " << comparison.worst_error;
    EXPECT_GT(std::abs(actual.current("vdcontrol")), 1e-3);
    EXPECT_NEAR(actual.current("vdformal"), actual.current("vdcontrol"), 1e-10);
    EXPECT_NEAR(actual.current("vdinternal"), actual.current("vdcontrol"), 1e-10);
}

TEST_F(NgspiceCompareTest, UnusedModelsDoNotCaptureKeywordsNodesOrParameterNames) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/unused_model_name_collisions.cir";
    auto ckt = sim_.load(path);
    const auto expected = ngspice_->run_dc(path);
    const auto actual = sim_.run_dc(ckt);
    const auto comparison = compare_dc(expected, actual);
    EXPECT_TRUE(comparison.passed) << comparison.worst_signal << " " << comparison.worst_error;
    EXPECT_NEAR(actual.current("v1"), -0.002, 1e-12);
    EXPECT_GT(std::abs(actual.current("vd")), 1e-3);
    EXPECT_THROW(sim_.parse("Actually used invalid model\nV1 in 0 1\n"
        "D1 in 0 DC\n.model DC D(IS={missing})\n.op\n.end\n"), ParseError);
}

TEST_F(NgspiceCompareTest, TlineDC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/tline_dc.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    // Strip ngspice internal nodes (containing '#') that neospice doesn't expose.
    for (auto it = ng_result.node_voltages.begin();
         it != ng_result.node_voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.node_voltages.erase(it);
        else
            ++it;
    }
    auto cmp = compare_dc(ng_result, cs_result, {1e-5, 1e-6});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// AC small-signal test — should match well since both use direct solve.
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, RCACAnalysis) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/rc_ac.cir";
    auto ng_result = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis));
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {2e-14, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, IsrcACAnalysis) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/isrc_ac.cir";
    auto ng_result = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis));
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {2e-14, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// Transient tests — both neospice and ngspice use trapezoidal integration.
// Remaining error sources:
//   1. Interpolation mismatch near zero crossings vs ngspice adaptive steps
//   2. Slight timestep control differences affecting switching edges
// We compare at our time grid and use tightened tolerances where possible.
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, RCLowpassTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/rc_lowpass.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {3e-5, 3e-5});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, RLCSeriesTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/rlc_series.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {5e-3, 1e-3});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, RLCUnderdampedTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/rlc_underdamped.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {2e-5, 2e-5});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// Switch hysteresis tests
// ---------------------------------------------------------------------------

// Helper: extract transition times from a switch waveform
static std::vector<double> find_transitions(
    const std::vector<double>& time,
    const std::vector<double>& values,
    double threshold)
{
    std::vector<double> transitions;
    for (size_t i = 1; i < values.size(); ++i) {
        if (std::abs(values[i] - values[i-1]) > threshold)
            transitions.push_back(time[i]);
    }
    return transitions;
}

// Helper: interpolate a piecewise-linear series at time t
static double interp_at(const std::vector<double>& time,
                        const std::vector<double>& vals, double t)
{
    if (t <= time.front()) return vals.front();
    if (t >= time.back())  return vals.back();
    auto it = std::lower_bound(time.begin(), time.end(), t);
    size_t i = std::distance(time.begin(), it);
    if (i == 0) return vals[0];
    double frac = (t - time[i-1]) / (time[i] - time[i-1]);
    return vals[i-1] + frac * (vals[i] - vals[i-1]);
}

TEST_F(NgspiceCompareTest, SwitchHysteresisTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/switch_hysteresis.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));

    auto& cs_tr = std::get<TransientResult>(cs_result.analysis);

    // 1. Check that both have v(out)
    auto cs_it = cs_tr.voltages.find("v(out)");
    auto ng_it = ng_result.voltages.find("v(out)");
    ASSERT_NE(cs_it, cs_tr.voltages.end());
    ASSERT_NE(ng_it, ng_result.voltages.end());

    // 2. Compare transition times (hard switch: jump > 1V)
    auto cs_trans = find_transitions(cs_tr.time, cs_it->second, 1.0);
    auto ng_trans = find_transitions(ng_result.time, ng_it->second, 1.0);
    ASSERT_EQ(cs_trans.size(), ng_trans.size())
        << "Different number of transitions: neospice=" << cs_trans.size()
        << " ngspice=" << ng_trans.size();
    for (size_t i = 0; i < cs_trans.size(); ++i) {
        EXPECT_NEAR(cs_trans[i], ng_trans[i], 2e-7)  // within 0.2us
            << "Transition " << i << " time mismatch";
    }

    // 3. Compare steady-state levels away from edges (sample at mid-period)
    // ON level: sample at 50% between first ON transition and next OFF transition
    if (cs_trans.size() >= 2) {
        double t_mid_on = 0.5 * (cs_trans[0] + cs_trans[1]);
        double cs_val = interp_at(cs_tr.time, cs_it->second, t_mid_on);
        double ng_val = interp_at(ng_result.time, ng_it->second, t_mid_on);
        EXPECT_NEAR(cs_val, ng_val, 1e-3)
            << "ON-state level mismatch at t=" << t_mid_on;
    }
    if (cs_trans.size() >= 3) {
        double t_mid_off = 0.5 * (cs_trans[1] + cs_trans[2]);
        double cs_val = interp_at(cs_tr.time, cs_it->second, t_mid_off);
        double ng_val = interp_at(ng_result.time, ng_it->second, t_mid_off);
        EXPECT_NEAR(cs_val, ng_val, 1e-3)
            << "OFF-state level mismatch at t=" << t_mid_off;
    }
}

// ---------------------------------------------------------------------------
// SW and CSW state machines (swload.c, cswload.c, swtrunc.c, cswtrunc.c,
// swacload.c, cswacld.c). The switch state and control value live in the
// circuit state ring, so state1 is the last accepted point as in 47.
// ---------------------------------------------------------------------------

namespace {

std::string write_switch_deck(const std::string& name, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_switch_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

} // namespace

// swtrunc.c limits each step so that the control value, extrapolated from
// its last change, covers at most 75% of the distance to the next threshold
// plus 0.05. The switch is the only device with a truncation limit here, so
// the accepted time points are those of SWtrunc. Zero hysteresis takes the
// non-positive branch of swload.c.
TEST_F(NgspiceCompareTest, SwitchTruncationFollowsControlSlopeLikeNgspice47) {
    for (const std::string vh : {"0.3", "-0.3", "0"}) {
        SCOPED_TRACE("vh=" + vh);
        const auto path = write_switch_deck("trunc", R"(sw truncation
vc c 0 sin(0 5 1k)
vin in 0 5
s1 in out c 0 sm
r1 out 0 1k
.model sm sw vt=2.5 vh=)" + vh + R"( ron=1 roff=1meg
.tran 50u 3m
.end
)");
        const auto expected = ngspice_->run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
        auto ckt = sim_.load(path);
        const auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        EXPECT_EQ(actual.time.size(), expected.time.size());
        const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        std::filesystem::remove(path);
    }
}

// CSWload never stores CSWctrlvalue (the store is commented out in 47), so
// CSWtrunc never limits the step.
TEST_F(NgspiceCompareTest, CurrentSwitchHasNoTruncationLimitLikeNgspice47) {
    for (const std::string ih : {"0.3m", "-0.3m", "0"}) {
        SCOPED_TRACE("ih=" + ih);
        const auto path = write_switch_deck("csw_trunc", R"(csw truncation
vc c 0 sin(0 5 1k)
vs c c2 0
rc c2 0 1k
vin in 0 5
w1 in out vs wm
r1 out 0 1k
.model wm csw it=2.5m ih=)" + ih + R"( ron=1 roff=1meg
.tran 50u 3m
.end
)");
        const auto expected = ngspice_->run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
        auto ckt = sim_.load(path);
        const auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        EXPECT_EQ(actual.time.size(), expected.time.size());
        const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        std::filesystem::remove(path);
    }
}

// Zero and negative hysteresis use the "negative hysteresis" branch. With
// the control inside the band (for zero hysteresis: exactly at threshold)
// MODEINITFLOAT maps the previous state: during the operating point state1
// is still REALLY_OFF, so an OFF switch becomes HYST_ON and conducts.
// Positive-hysteresis and ON switches are included for the other branches.
TEST_F(NgspiceCompareTest, SwitchOperatingPointStatesFollowNgspice47) {
    const std::string body = R"(vc c 0 1
vin in 0 5
s1 in o1 c 0 s0
r1 o1 0 1k
s2 in o2 c 0 sn
r2 o2 0 1k
s3 in o3 c 0 sn on
r3 o3 0 1k
s4 in o6 c 0 sp
r6 o6 0 1k
s5 in o7 c 0 sp on
r7 o7 0 1k
vs c c2 0
rc c2 0 1k
w1 in o4 vs w0
r4 o4 0 1k
w2 in o5 vs wn
r5 o5 0 1k
w3 in o8 vs wp on
r8 o8 0 1k
.model s0 sw vt=1 vh=0 ron=1 roff=1meg
.model sn sw vt=1 vh=-0.5 ron=1 roff=1meg
.model sp sw vt=1 vh=0.5 ron=1 roff=1meg
.model w0 csw it=1m ih=0 ron=1 roff=1meg
.model wn csw it=1m ih=-0.5m ron=1 roff=1meg
.model wp csw it=1m ih=0.5m ron=1 roff=1meg
)";
    {
        const auto path = write_switch_deck("op", "switch op states\n" + body + ".op\n.end\n");
        const auto expected = ngspice_->run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
        auto ckt = sim_.load(path);
        const auto actual = sim_.run_dc(ckt);
        const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        // s1 (zero hysteresis, control exactly at threshold) conducts.
        EXPECT_NEAR(actual.voltage("o1"), 5.0 * 1000.0 / 1001.0, 1e-9);
        std::filesystem::remove(path);
    }
    {
        const auto path = write_switch_deck("dc", "switch dc states\n" + body +
                                                      ".dc vc 0 2 0.25\n.end\n");
        const auto expected = ngspice_->run_dc_sweep(path);
        ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_->diagnostics();
        auto ckt = sim_.load(path);
        const auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
        const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis),
                                          {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        std::filesystem::remove(path);
    }
}

// SWacLoad and CSWacLoad stamp the state that the MODEINITSMSIG load copies
// from state1. A plain operating point never writes state1, so it is still
// zero (REALLY_OFF) and every native switch has its off conductance in AC,
// whatever its operating-point state.
TEST_F(NgspiceCompareTest, SwitchAcStampsSmallSignalStateLikeNgspice47) {
    const auto path = write_switch_deck("ac", R"(switch ac states
vc c 0 2
vb b 0 1
v1 in 0 dc 1 ac 1
s1 in o1 c 0 sm
r1 o1 0 1k
s2 in o2 b 0 sm
r2 o2 0 1k
s3 in o3 b 0 sm on
r3 o3 0 1k
vs c c2 0
rc c2 0 1k
w1 in o4 vs wm
r4 o4 0 1k
w2 in o5 vs wm on
r5 o5 0 1k
.model sm sw vt=1 vh=0.5 ron=1 roff=1e6
.model wm csw it=1m ih=0.5m ron=1 roff=1e6
.ac lin 1 1k 1k
.end
)");
    const auto expected = ngspice_->run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_->diagnostics();
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto& actual = std::get<ACResult>(run.analysis);
    const auto cmp = compare_ac(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    const double off_gain = 1000.0 / (1e6 + 1000.0);
    for (const char* node : {"v(o1)", "v(o3)", "v(o4)", "v(o5)"})
        EXPECT_NEAR(std::abs(actual.voltages.at(node).at(0)), off_gain, 1e-12) << node;
    std::filesystem::remove(path);
}

// With positive hysteresis and the control inside the band, CSWload keeps
// the last accepted state (state1) where SWload keeps the latest iterate
// (state0). Here turning W1 on halves its own control current back into
// the band, so CSW returns to REALLY_OFF on every iteration and the
// transient cannot pass 5 mA. ngspice 47 aborts with "Timestep too small".
TEST_F(NgspiceCompareTest, CurrentSwitchInBandKeepsAcceptedStateLikeNgspice47) {
    const auto path = write_switch_deck("csw_band", R"(csw in-band feedback
i1 0 a pwl(0 0 1m 8m)
vs a b 0
rb b 0 1k
w1 a 0 vs wm
.model wm csw it=3m ih=2m ron=1k roff=1meg
.tran 10u 1m
.end
)");
    bool reference_failed = false;
    double reference_end = 0;
    try {
        const auto expected = ngspice_->run_transient(path);
        reference_end = expected.time.empty() ? 0 : expected.time.back();
    } catch (const std::exception&) {
        reference_failed = true;
    }
    const auto diagnostics = ngspice_->diagnostics();
    reference_failed = reference_failed ||
                       diagnostics.find("Timestep too small") != std::string::npos;
    ASSERT_TRUE(reference_failed) << "ngspice 47 finished at " << reference_end;
    auto ckt = sim_.load(path);
    try {
        sim_.run(ckt);
        ADD_FAILURE() << "neospice passed the CSW threshold";
    } catch (const SimulationError& e) {
        // The control current reaches it+ih = 5 mA at t = 0.625 ms.
        const auto& message = std::string(e.what());
        const auto at = message.find("t=");
        ASSERT_NE(at, std::string::npos) << message;
        EXPECT_NEAR(std::stod(message.substr(at + 2)), 0.625e-3, 0.002e-3) << message;
    }
    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// Noise analysis tests — compare noise spectral density against ngspice.
// neospice stores V^2/Hz; ngspice stores V/sqrt(Hz). The comparator handles
// the unit conversion (sqrt).
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, ResistorDividerNoise) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/resistor_divider_noise.cir";
    auto ng_result = ngspice_->run_noise(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(cs_result.analysis));
    ASSERT_EQ(ng_result.frequency.size(), std::get<NoiseResult>(cs_result.analysis).frequency.size());
    auto cmp = compare_noise(ng_result, std::get<NoiseResult>(cs_result.analysis), {1e-5, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, RCLowpassNoise) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/rc_lowpass_noise.cir";
    auto ng_result = ngspice_->run_noise(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(cs_result.analysis));
    ASSERT_EQ(ng_result.frequency.size(), std::get<NoiseResult>(cs_result.analysis).frequency.size());
    // RC lowpass rolls off noise — input-referred stays flat, output follows |H(f)|
    auto cmp = compare_noise(ng_result, std::get<NoiseResult>(cs_result.analysis), {1e-5, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// PULSE/SIN default parameter tests — verify ngspice-compatible defaults.
// When TR/TF/PW/PER are omitted from PULSE, ngspice uses tstep/tstop.
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, TlineIC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/tline_ic.cir";
    auto ng_result = ngspice_->run_transient(path);
    // Port voltages and source current are the public observables here.
    // These four vectors are ngspice's private T-line companion equations.
    for (const char* name : {"v(t1#i1)", "v(t1#i2)", "v(t1#int1)", "v(t1#int2)"})
        ng_result.voltages.erase(name);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {5e-2, 1e-3});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, TlineICIgnoredWithoutUIC) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/tline_ic_no_uic.cir";
    auto reference = ngspice_->run_transient(path);
    for (const char* name : {"v(t1#i1)", "v(t1#i2)", "v(t1#int1)", "v(t1#int2)"})
        reference.voltages.erase(name);
    auto ckt = sim_.load(path);
    const auto actual = std::get<TransientResult>(sim_.run(ckt).analysis);
    const auto cmp = compare_transient(reference, actual, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
    ASSERT_TRUE(actual.status.converged);
    ASSERT_FALSE(actual.time.empty());
    // No UIC: both 50-ohm terminations carry the steady DC divider voltage,
    // regardless of the contradictory line initial conditions.
    for (const char* name : {"v(tl_in)", "v(tl_out)"})
        for (double value : actual.voltages.at(name))
            EXPECT_NEAR(value, 0.5, 1e-12);
}

TEST_F(NgspiceCompareTest, UICInitialStepBreakpoint) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/uic_resistor.cir";
    const auto reference = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    const auto actual = std::get<TransientResult>(sim_.run(ckt).analysis);
    ASSERT_TRUE(reference.status.converged);
    ASSERT_TRUE(actual.status.converged);
    // ngspice schedules the requested output interval as a startup breakpoint
    // under UIC, even without a reactive device or time-varying source.
    const auto contains_startup = [](const auto& times) {
        return std::any_of(times.begin(), times.end(), [](double t) {
            return std::abs(t - 1e-10) < 1e-23;
        });
    };
    ASSERT_TRUE(contains_startup(reference.time));
    EXPECT_TRUE(contains_startup(actual.time));
    const auto cmp = compare_transient(reference, actual, {1e-12, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// ngspice 47 CKTic (cktic.c:75-82) calls DEVsetic for every device under
// MODEUIC, before the first load. Each *getic routine fills an instance IC
// that the card does not give from CKTrhs, which holds the .ic values (else
// the .nodeset values) of the external nodes. Each deck has an instance with
// node-only .ic, one with instance-only IC=, and one where both are given and
// the instance IC wins. The diode deck takes ICs from .ic and .nodeset.
TEST_F(NgspiceCompareTest, UicDeviceInitialConditionsFromNodeValues) {
    for (const char* device : {"dio", "bjt", "vbic", "mos1", "mos2", "mos3", "mos9",
                               "bsim3", "bsim3v32", "bsim4v7", "jfet", "jfet2", "mes",
                               "hfet1", "vdmos"}) {
        SCOPED_TRACE(device);
        const std::string path = std::string(TEST_CIRCUITS_DIR) + "/uic_getic_" +
                                 device + ".cir";
        auto reference = ngspice_->run_transient(path);
        ASSERT_TRUE(reference.status.converged) << ngspice_->diagnostics();
        std::erase_if(reference.voltages, [](const auto& item) {
            return item.first.find('#') != std::string::npos;
        });
        Simulator sim;
        auto ckt = sim.load(path);
        ckt.options.no_throw = true;
        const auto actual = std::get<TransientResult>(sim.run(ckt).analysis);
        ASSERT_TRUE(actual.status.converged);
        ASSERT_FALSE(actual.time.empty());
        ASSERT_FALSE(reference.time.empty());
        // The first accepted point carries the device initial state.
        EXPECT_NEAR(actual.time.front(), reference.time.front(), 1e-22);
        for (const auto& [name, values] : reference.voltages) {
            ASSERT_TRUE(actual.voltages.count(name)) << name;
            EXPECT_NEAR(actual.voltages.at(name).front(), values.front(),
                        1e-6 * std::abs(values.front()) + 1e-9) << name;
        }
        const auto cmp = compare_transient(reference, actual);
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    }
}

// ngspice 47 dioparam.c:62-64 stores the diode IC= without setting
// DIOinitCondGiven, and nothing else sets it, so DIOgetic (diogetic.c:28)
// always replaces it with the node voltages: IC= has no effect under UIC.
// neospice ignores it the same way: the deck with IC= matches 47, and equals
// the deck without IC=.
TEST_F(NgspiceCompareTest, UicDiodeInstanceIcIsIgnoredLike47) {
    const std::string with_ic =
        std::string(TEST_CIRCUITS_DIR) + "/uic_getic_dio_instance_ic.cir";
    const std::string without_ic =
        std::string(TEST_CIRCUITS_DIR) + "/uic_getic_dio_no_instance_ic.cir";
    const auto ng_with = ngspice_->run_transient(with_ic);
    const auto ng_without = ngspice_->run_transient(without_ic);
    ASSERT_TRUE(ng_with.status.converged);
    ASSERT_TRUE(ng_without.status.converged);
    const auto same = compare_transient(ng_without, ng_with, {1e-12, 1e-15});
    EXPECT_TRUE(same.passed) << same.worst_signal << " " << same.worst_error;

    Simulator sim;
    auto ckt = sim.load(with_ic);
    const auto actual = std::get<TransientResult>(sim.run(ckt).analysis);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_transient(ng_with, actual);
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, UicCurrentIntegratorSkipsDcOperatingPoint) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/uic_current_integrator.cir";
    const auto reference = ngspice_->run_transient(path);
    auto circuit = sim_.load(path);
    // Repeated analyses must reinitialize the charge and UIC startup state.
    for (int run = 0; run < 2; ++run) {
        SCOPED_TRACE(run);
        const auto actual = std::get<TransientResult>(sim_.run(circuit).analysis);
        ASSERT_TRUE(actual.status.converged);
        ASSERT_FALSE(actual.time.empty());
        EXPECT_GT(actual.time.front(), 0.0);
        const auto comparison = compare_transient(reference, actual);
        EXPECT_TRUE(comparison.passed) << comparison.worst_signal << " " << comparison.worst_error;
        ASSERT_EQ(actual.voltage("initialized").size(), actual.time.size());
        ASSERT_EQ(actual.voltage("zero").size(), actual.time.size());
        for (size_t i = 0; i < actual.time.size(); ++i) {
            // V=Vinitial+(I/C)*t, including the .ic override of .nodeset.
            EXPECT_NEAR(actual.voltage("initialized")[i], 0.25 + 1000.0 * actual.time[i], 1e-9);
            EXPECT_NEAR(actual.voltage("zero")[i], 2000.0 * actual.time[i], 1e-9);
        }
    }
}

TEST_F(NgspiceCompareTest, ConstantTlineTimeGridMatchesNgspice) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/tline_ic_no_uic.cir";
    const auto reference = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    const auto actual = std::get<TransientResult>(sim_.run(ckt).analysis);
    ASSERT_TRUE(reference.status.converged);
    ASSERT_TRUE(actual.status.converged);
    // A stationary matched line introduces no delayed-wave corners. With no
    // reactive truncation or source edges, both drivers should grow to maxstep
    // on the same grid, without extra stops at arbitrary multiples of TD.
    ASSERT_EQ(actual.time.size(), reference.time.size());
    for (size_t i = 0; i < reference.time.size(); ++i)
        EXPECT_NEAR(actual.time[i], reference.time[i], 1e-22) << "point " << i;
}

TEST_F(NgspiceCompareTest, TlineAC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/tline_ac.cir";
    auto ng_result = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis));
    // Strip ngspice internal nodes (containing '#') that neospice doesn't expose.
    for (auto it = ng_result.voltages.begin();
         it != ng_result.voltages.end(); ) {
        if (it->first.find('#') != std::string::npos)
            it = ng_result.voltages.erase(it);
        else
            ++it;
    }
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {5e-15, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, PulseDefaultsTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/pulse_defaults.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {1e-7, 1e-7});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, PwlSourceTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/pwl_source.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {5e-14, 5e-14});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, ExpSourceTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/exp_source.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    // Drop currents — capacitive spike through voltage source at EXP edges
    // is Dirac-delta-like and impossible to match point-wise.
    ng_result.currents.clear();
    std::get<TransientResult>(cs_result.analysis).currents.clear();
    // Slightly relaxed tolerance: time-grid interpolation at the sharp EXP
    // breakpoint edges (td1, td2) causes a small mismatch that inflates the
    // relative error when the signal is near zero.
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {2e-1, 2e-2});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, SffmSourceTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/sffm_source.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {2e-3, 5e-4});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, AmSourceTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/am_source.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {1e-4, 1e-4});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, AmOffsetsAndPhasesTransient) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/am_offsets_phases.cir";
    const auto reference = ngspice_->run_transient(path);
    auto circuit = sim_.load(path);
    const auto actual = sim_.run(circuit);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(actual.analysis));
    const auto& transient = std::get<TransientResult>(actual.analysis);
    const auto comparison = compare_transient(reference, transient, {1e-4, 1e-4});
    EXPECT_TRUE(comparison.passed) << comparison.worst_signal << ": " << comparison.worst_error;
    // The current source and its load implement the same terminal waveform.
    const auto& voltage = transient.voltage("voltage_out");
    const auto& current = transient.voltage("current_out");
    ASSERT_EQ(voltage.size(), current.size());
    ASSERT_FALSE(voltage.empty());
    for (size_t i = 0; i < voltage.size(); ++i)
        EXPECT_NEAR(voltage[i], current[i], 1e-12);
}

// ngspice 47 cktsopt.c OPT_XMU stores .options xmu unchanged and nicomcof.c
// builds the order-2 trapezoidal coefficients ag0 = 1/(dt*(1-xmu)) and
// ag1 = xmu/(1-xmu) from it. Values outside [0, 0.5] are not clamped:
// xmu=0.75 gives ag0=4/dt, ag1=3 and xmu=-0.25 gives ag0=0.8/dt, ag1=-0.2.
// The baseline clamped xmu into [0, 0.5], so these decks ran with 0.5 and 0.
TEST_F(NgspiceCompareTest, XmuOutsideHalfIntervalIsUsedUnchanged) {
    const auto deck = [](const std::string& xmu) {
        return "RC xmu trapezoidal coefficient\n"
               "V1 in 0 PULSE(0 5 0 10n 10n 1u 2u)\n"
               "R1 in out 1k\n"
               "C1 out 0 1n\n"
               ".options xmu=" + xmu + "\n"
               ".tran 10n 6u\n"
               ".end\n";
    };
    const auto write = [&](const std::string& xmu, const std::string& tag) {
        const auto path = std::filesystem::temp_directory_path() /
                          ("neospice_xmu_" + tag + "_" + std::to_string(::getpid()) + ".cir");
        std::ofstream(path) << deck(xmu);
        return path;
    };
    struct Case { std::string xmu; std::string clamped; double value; std::string tag; };
    for (const Case& c : {Case{"0.75", "0.5", 0.75, "above"},
                          Case{"-0.25", "0", -0.25, "negative"}}) {
        SCOPED_TRACE(c.xmu);
        const auto path = write(c.xmu, c.tag);
        const auto clamped_path = write(c.clamped, c.tag + "_clamped");
        const auto expected = ngspice_->run_transient(path.string());
        ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
        const auto clamped = ngspice_->run_transient(clamped_path.string());
        ASSERT_FALSE(clamped.time.empty()) << ngspice_->diagnostics();

        auto ckt = sim_.load(path.string());
        EXPECT_EQ(ckt.options.xmu, c.value);
        auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        const auto cmp = compare_transient(expected, actual, {1e-6, 1e-9});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;

        // The clamped value gives a measurably different 47 waveform, so the
        // comparison above detects a clamp.
        const auto differs = compare_transient(expected, clamped, {1e-6, 1e-9});
        EXPECT_FALSE(differs.passed) << differs.worst_signal << ": " << differs.worst_error;
        std::filesystem::remove(path);
        std::filesystem::remove(clamped_path);
    }
}

// ---------------------------------------------------------------------------
// Temperature coefficient tests
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, ResistorTempCoeff) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/resistor_temp.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-7, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, ResistorTcKeywordIsFirstOrderCoefficient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/resistor_tc_alias.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-7, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// Multiplier (m) parameter tests
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, ResistorMultiplier) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/resistor_m2.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-7, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// ASRC TEMPER variable test
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, AsrcTemper) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/asrc_temper.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// ASRC PWL function test
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, AsrcPwl) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/asrc_pwl.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// ASRC HERTZ variable test
// ---------------------------------------------------------------------------

// ngspice 47 re-solves the operating point at every frequency when a B source
// names hertz (acan.c:251-300, noisean.c:371-429). neospice does not, so it
// refuses AC and noise analyses on such circuits instead of returning
// frequency-blind results.
TEST_F(NgspiceCompareTest, AcWithHertzBSourceIsRefused) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/ac_hertz_bsource.cir";
    const auto expected = ngspice_->run_ac(path);
    EXPECT_TRUE(expected.status.converged);
    auto ckt = sim_.load(path);
    EXPECT_THROW(sim_.run_ac(ckt, ACMode::DEC, 2, 1e3, 1e7), UnsupportedInputError);
}

TEST_F(NgspiceCompareTest, NoiseWithHertzBSourceIsRefused) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/noise_hertz_bsource.cir";
    auto ckt = sim_.load(path);
    EXPECT_THROW(sim_.run_noise(ckt, "out", "v1", ACMode::DEC, 2, 1e3, 1e7),
                 UnsupportedInputError);
}

TEST_F(NgspiceCompareTest, AsrcHertz) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/asrc_hertz.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// ASRC DDT() time derivative test
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, AsrcDdtTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/asrc_ddt.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    // Use the same netlist options as the ngspice reference.
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {5e-14, 5e-14});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;

    // Reusing the circuit must restart source time and DDT history.
    auto repeated = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(repeated.analysis));
    auto repeated_cmp = compare_transient(
        ng_result, std::get<TransientResult>(repeated.analysis), {5e-14, 5e-14});
    EXPECT_TRUE(repeated_cmp.passed)
        << "Repeated run: " << repeated_cmp.worst_signal
        << " error: " << repeated_cmp.worst_error;
}

// ---------------------------------------------------------------------------
// ASRC IDT() time integral test
// IDT is a neospice/XSPICE extension (ngspice does not support idt() in B
// sources), so we verify the expected analytical result directly:
//   V(in)=1 constant  =>  IDT(V(in)) = integral(1, 0..t) = t
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, AsrcIdtTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/asrc_idt.cir";
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    const auto& tr = std::get<TransientResult>(cs_result.analysis);
    const auto& t = tr.time;
    const auto& v_out = tr.voltage("out");
    ASSERT_EQ(t.size(), v_out.size());
    ASSERT_GT(t.size(), 2u);
    // V(out) = IDT(1) = t at each timepoint (skip t=0 where integral is 0)
    for (size_t i = 1; i < t.size(); ++i) {
        EXPECT_NEAR(v_out[i], t[i], 1e-3)
            << "IDT(1) mismatch at t=" << t[i]
            << ": expected " << t[i] << " got " << v_out[i];
    }
}

// ---------------------------------------------------------------------------
// ASRC exp() limit outside PSpice compatibility. ngspice 47 PTexp
// (spicelib/parser/ptfuncs.c) returns 1e99 for an argument above 227.9559242
// in every mode, and the PTF_EXP derivative exp(u) is evaluated by the same
// PTexp. Only ps mode adds the linear continuation above 14, so here exp(20)
// stays exact. The baseline's plain exp gave 7.7x the 47 value at 230 and
// 2.9e5x at 240 (constant folded by mkf).
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, AsrcExpCapAboveArgumentLimit) {
    const std::string circuit = R"(exp cap outside ps mode
V20 a20 0 DC 20 AC 1
V230 a230 0 DC 230 AC 1
B20 0 o20 I=1e-9*exp(V(a20))
R20 o20 0 1
B230 0 o230 I=1e-100*exp(V(a230))
R230 o230 0 1
Bc 0 oc I=1e-100*exp(240)
Rc oc 0 1
)";
    auto write = [](const std::string& suffix, const std::string& text) {
        const auto path = std::filesystem::temp_directory_path() /
                          ("neospice_asrc_exp_cap_" + suffix + "_" +
                           std::to_string(::getpid()) + ".cir");
        std::ofstream(path) << text;
        return path.string();
    };
    const auto op_path = write("op", circuit + ".op\n.end\n");
    const auto ac_path = write("ac", circuit + ".ac lin 1 1k 1k\n.end\n");
    sim_.set_pspice_compat(false);

    const auto expected_dc = ngspice_->run_dc(op_path);
    ASSERT_TRUE(expected_dc.status.converged) << ngspice_->diagnostics();
    auto op_ckt = sim_.load(op_path);
    const auto dc = compare_dc(expected_dc, sim_.run_dc(op_ckt), {1e-6, 1e-12});
    EXPECT_TRUE(dc.passed) << dc.worst_signal << ": " << dc.worst_error;
    EXPECT_EQ(expected_dc.node_voltages.size() + expected_dc.branch_currents.size(),
              dc.signals.size());

    const auto expected_ac = ngspice_->run_ac(ac_path);
    ASSERT_TRUE(expected_ac.status.converged) << ngspice_->diagnostics();
    auto ac_ckt = sim_.load(ac_path);
    const auto ac = compare_ac(expected_ac,
                               std::get<ACResult>(sim_.run(ac_ckt).analysis),
                               {1e-6, 1e-12});
    EXPECT_TRUE(ac.passed) << ac.worst_signal << ": " << ac.worst_error;
    EXPECT_FALSE(ac.signals.empty());
    std::filesystem::remove(op_path);
    std::filesystem::remove(ac_path);
}

// ---------------------------------------------------------------------------
// Resistor model card test — .model RMOD R(TC1=... TC2=...)
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, ResistorModelCard) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/resistor_model.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-7, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// Inductor model card test — .model LMOD L(TC1=... TC2=...)
// Uses an RL AC divider at elevated temperature to verify that the
// temperature-adjusted inductance matches ngspice.
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, InductorModelCard) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/inductor_model.cir";
    auto ng_result = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis));
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {1e-14, 1e-15});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// F POLY(1) — current-controlled current source with polynomial
// ---------------------------------------------------------------------------
TEST_F(NgspiceCompareTest, CccsPolyDC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/cccs_poly.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, CccsPoly2DC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/cccs_poly2.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// H POLY(1) — current-controlled voltage source with polynomial
// ---------------------------------------------------------------------------
TEST_F(NgspiceCompareTest, CcvsPolyDC) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/ccvs_poly.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    // Strip ngspice internal xspice nodes/branches (containing '$')
    for (auto it = ng_result.node_voltages.begin();
         it != ng_result.node_voltages.end(); ) {
        if (it->first.find('$') != std::string::npos)
            it = ng_result.node_voltages.erase(it);
        else
            ++it;
    }
    for (auto it = ng_result.branch_currents.begin();
         it != ng_result.branch_currents.end(); ) {
        if (it->first.find('$') != std::string::npos)
            it = ng_result.branch_currents.erase(it);
        else
            ++it;
    }
    auto cmp = compare_dc(ng_result, cs_result, {1e-8, 1e-12});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// tnoiMod=2 noise — correlated drain-gate noise (CORLNOIZ)
// ---------------------------------------------------------------------------

TEST_F(NgspiceCompareTest, BSIM4v7_Noise_TnoiMod2) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/nmos_noise_tnoi2.cir";
    auto ng_result = ngspice_->run_noise(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(cs_result.analysis));
    auto cmp = compare_noise(ng_result, std::get<NoiseResult>(cs_result.analysis), {1e-5, 1e-30});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

TEST_F(NgspiceCompareTest, LongRCPulseCornerSampling) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/rc_lowpass.cir";
    Simulator simulator;
    auto circuit = simulator.load(path);
    auto actual = simulator.run_transient(circuit, 1e-6, 5e-4);
    NgspiceRunner reference;
    reference.load(path);
    reference.command("tran 1e-6 5e-4");
    auto expected = reference.read_transient();
    auto result = compare_transient(expected, actual, {1e-3, 1e-9});
    EXPECT_TRUE(result.passed) << result.worst_signal << ": " << result.worst_error;
}

TEST_F(NgspiceCompareTest, LongRLCPulseCornerSampling) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/rlc_series.cir";
    Simulator simulator;
    auto circuit = simulator.load(path);
    auto actual = simulator.run_transient(circuit, 1e-7, 1e-4);
    NgspiceRunner reference;
    reference.load(path);
    reference.command("tran 1e-7 1e-4");
    auto expected = reference.read_transient();
    auto result = compare_transient(expected, actual, {1e-3, 1e-9});
    EXPECT_TRUE(result.passed) << result.worst_signal << ": " << result.worst_error;
}

// ngspice 47 inp_compat (inpcom.c:7061-7098) splits a K card that names more
// than two inductors into one card per pair before subcircuit expansion, so
// every pair couples inside the instance. Before the split, neospice
// prefixed only the first two names on expansion, did not find the third
// inductor and dropped the coupling. A three-winding transformer (one
// reversed winding) and a four-winding one nested two levels deep are
// compared in AC and transient.
namespace {
const char* const kMultiInductorKDeck = R"(multi-inductor K cards in subcircuits
.subckt xfmr p s1 s2
Lp p 0 1m
Ls1 s1 0 4m
Ls2 0 s2 0.25m
K1 Lp Ls1 Ls2 0.99
.ends
.subckt quad a b c d
L1 a 0 1m
L2 b 0 2m
L3 c 0 3m
L4 0 d 0.5m
Kq L1 L2 L3 L4 0.95
.ends
.subckt nest p s1 s2 a b c d
X1 p s1 s2 xfmr
X2 a b c d quad
.ends
V1 in 0 DC 0 AC 1 SIN(0 1 10k)
R1 in p 1
R2 s1 0 1k
R3 s2 0 100
V2 in2 0 DC 0 AC 1 SIN(0 1 20k)
R4 in2 a 10
R5 b 0 1k
R6 c 0 500
R7 d 0 50
Xn p s1 s2 a b c d nest
)";
} // namespace

TEST_F(NgspiceCompareTest, MultiInductorKInSubcircuitCouplesEveryPairAC) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_multi_k_ac_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << kMultiInductorKDeck << ".ac dec 10 100 1meg\n.end\n";
    auto expected = ngspice_->run_ac(path.string());
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_->diagnostics();
    auto ckt = sim_.load(path.string());
    auto result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(result.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(result.analysis), {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_GE(cmp.signals.size(), 9u);
    std::filesystem::remove(path);
}

// In transient the subcircuit deck must give the same waveforms as the same
// windings written flat with one card per pair, as in 47 after inp_compat.
// The comparison is against neospice itself: coupled-inductor time-step
// control does not yet follow 47 (device_model-recon-12-mutual-inductance-
// lifecycle), so a single flat K pair already departs from 47 near t=0.
TEST_F(NgspiceCompareTest, MultiInductorKInSubcircuitMatchesFlatPairsTransient) {
    const std::string flat = R"(the same windings written flat, one K per pair
Lp p 0 1m
Ls1 s1 0 4m
Ls2 0 s2 0.25m
K1_1_2 Lp Ls1 0.99
K1_1_3 Lp Ls2 0.99
K1_2_3 Ls1 Ls2 0.99
L1 a 0 1m
L2 b 0 2m
L3 c 0 3m
L4 0 d 0.5m
Kq_1_2 L1 L2 0.95
Kq_1_3 L1 L3 0.95
Kq_1_4 L1 L4 0.95
Kq_2_3 L2 L3 0.95
Kq_2_4 L2 L4 0.95
Kq_3_4 L3 L4 0.95
V1 in 0 DC 0 AC 1 SIN(0 1 10k)
R1 in p 1
R2 s1 0 1k
R3 s2 0 100
V2 in2 0 DC 0 AC 1 SIN(0 1 20k)
R4 in2 a 10
R5 b 0 1k
R6 c 0 500
R7 d 0 50
.tran 0.5u 300u
.end
)";
    const std::string nested = std::string(kMultiInductorKDeck) + ".tran 0.5u 300u\n.end\n";
    auto run = [&](const std::string& text) {
        auto ckt = sim_.parse(text);
        auto result = sim_.run(ckt);
        EXPECT_TRUE(std::holds_alternative<TransientResult>(result.analysis));
        return std::get<TransientResult>(result.analysis);
    };
    const auto expected = run(flat);
    const auto actual = run(nested);
    ASSERT_EQ(expected.time.size(), actual.time.size());
    for (std::size_t i = 0; i < expected.time.size(); ++i)
        ASSERT_NEAR(expected.time[i], actual.time[i], 1e-15) << i;
    for (const char* node : {"p", "s1", "s2", "a", "b", "c", "d"}) {
        const auto& want = expected.voltage(node);
        const auto& got = actual.voltage(node);
        double peak = 0;
        for (double v : want) peak = std::max(peak, std::abs(v));
        ASSERT_GT(peak, 1e-3) << node;
        for (std::size_t i = 0; i < want.size(); ++i)
            ASSERT_NEAR(want[i], got[i], 1e-9 * peak) << node << " at " << expected.time[i];
    }
}

// ---------------------------------------------------------------------------
// F and H controls bind to any branch provider, as CKTfndBranch does.
//
// ngspice 47 resolves the control of F, H, F POLY and H POLY at setup with
// CKTfndBranch (cccsset.c:36, ccvsset.c:45, mifsetup.c:370). It asks every
// device type that implements DEVfindBranch: V, linear E, linear H and B
// (vsrcfbr.c, vcvsfbr.c, ccvsfbr.c, asrcfbr.c). Every card is in the circuit
// by then, so a control may name a device on a later card. The baseline bound
// only independent V sources and dropped the F or H source with a warning
// (corpus UCC38084.lib: "F1 Vdd 1 E1 -1" with "E1 Rt COM ok 0 1.5").
// ---------------------------------------------------------------------------
namespace {

// Run one .op deck through both simulators and compare every signal that
// 47 reports, except signals of 47's own card translations: '$' names
// (POLY cards become XSPICE A devices) and the names in `ng_internal`.
void expect_fh_op_matches_ngspice47(const std::string& name, const std::string& text,
                                    const std::vector<std::string>& ng_internal = {}) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_fh_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    NgspiceRunner ngspice;
    auto expected = ngspice.run_dc(path.string());
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    auto is_internal = [&](const std::string& signal) {
        return signal.find('$') != std::string::npos ||
               std::find(ng_internal.begin(), ng_internal.end(), signal) != ng_internal.end();
    };
    for (auto* signals : {&expected.node_voltages, &expected.branch_currents})
        for (auto it = signals->begin(); it != signals->end();)
            it = is_internal(it->first) ? signals->erase(it) : std::next(it);
    Simulator sim;
    sim.set_pspice_compat(false);
    auto ckt = sim.load(path.string());
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
    std::filesystem::remove(path);
}

// 47 stops the run with "<name>: unknown controlling source <control>".
void expect_fh_rejected_like_ngspice47(const std::string& name, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_fh_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    NgspiceRunner ngspice;
    bool rejected = false;
    try {
        rejected = !ngspice.run_dc(path.string()).status.converged;
    } catch (const std::exception&) {
        rejected = true;
    }
    EXPECT_TRUE(rejected) << name;
    Simulator sim;
    sim.set_pspice_compat(false);
    EXPECT_THROW(sim.load(path.string()), std::exception) << name;
    std::filesystem::remove(path);
}

} // namespace

// A linear E controls F and H from an earlier card.
TEST_F(NgspiceCompareTest, FAndHControlledByLinearEMatchNgspice47) {
    expect_fh_op_matches_ngspice47("lin_e", R"(F and H controlled by a later linear E
V1 a 0 2
R1 a b 1k
Rb b 0 1k
F1 0 d E1 3
Rd d 0 1k
H1 h 0 E1 500
Rh h 0 1k
E1 c 0 b 0 1
Rc c 0 2k
.op
.end
)");
}

// An H controls H and F, the first through a forward reference.
TEST_F(NgspiceCompareTest, FAndHControlledByLinearHMatchNgspice47) {
    expect_fh_op_matches_ngspice47("lin_h", R"(H and F controlled by H
V1 a 0 2
R1 a b 1k
Vs b s 0
Rs s 0 1k
H1 h 0 H2 100
Rh h 0 1k
F1 0 d H1 2
Rd d 0 1k
H2 c 0 Vs 1000
Rc c 0 2k
.op
.end
)");
}

// A voltage-mode B source owns a branch (ASRCfindBr).
TEST_F(NgspiceCompareTest, FAndHControlledByVoltageBMatchNgspice47) {
    expect_fh_op_matches_ngspice47("volt_b", R"(F and H controlled by a voltage B source
V1 a 0 2
R1 a b 1k
Rb b 0 1k
F1 0 d B1 3
Rd d 0 1k
H1 h 0 B1 250
Rh h 0 1k
B1 c 0 V=V(b)*V(b)+1
Rc c 0 2k
.op
.end
)");
}

// The 47 frontend turns E VALUE and E TABLE into a linear E driven by a B
// source (inpcom.c inp_compat), so the E name stays a control.
TEST_F(NgspiceCompareTest, FAndHControlledByEValueAndTableMatchNgspice47) {
    expect_fh_op_matches_ngspice47("e_value_table", R"(F and H controlled by E VALUE and E TABLE
V1 a 0 2
R1 a b 1k
Rb b 0 1k
F1 0 d E1 3
Rd d 0 1k
H1 h 0 E2 200
Rh h 0 1k
E1 c 0 VALUE={V(b)*2}
Rc c 0 2k
E2 g 0 TABLE {V(b)} = (0,0) (2,4)
Rg g 0 4k
.op
.end
)", {"i(be1)", "i(be2)", "i(ae2)", "v(e1_int1)", "v(e2_int1)", "v(e2_int2)"});
}

// F POLY and H POLY take their controls through CKTfndBranch as well.
TEST_F(NgspiceCompareTest, PolyFAndHControlledByEAndHMatchNgspice47) {
    expect_fh_op_matches_ngspice47("poly", R"(F POLY and H POLY controlled by E and H
V1 a 0 2
R1 a b 1k
Vs b s 0
Rs s 0 1k
F1 0 d POLY(2) E1 H2 0 3 2
Rd d 0 1k
H1 h 0 POLY(1) E1 0.5 400
Rh h 0 1k
E1 c 0 b 0 1
Rc c 0 2k
H2 g 0 Vs 1000
Rg g 0 2k
.op
.end
)");
}

// Inside subcircuits the control names the instance's own E, through two
// levels of nesting.
TEST_F(NgspiceCompareTest, FAndHControlledByEInNestedSubcircuitsMatchNgspice47) {
    expect_fh_op_matches_ngspice47("nested", R"(F and H controlled by E in nested subcircuits
.subckt inner in out
F1 0 out E1 -2
Rout out 0 1k
E1 m 0 in 0 1
Rm m 0 500
.ends
.subckt outer in out hout
X1 in out inner
H1 hout 0 E1 300
Rh hout 0 1k
E1 n 0 in 0 2
Rn n 0 1k
.ends
V1 a 0 1.5
R1 a b 1k
Rb b 0 1k
X1 b o1 h1 outer
X2 b o2 h2 outer
.op
.end
)");
}

TEST_F(NgspiceCompareTest, FWithUnknownControlIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "unknown", "t\nV1 a 0 2\nR1 a 0 1k\nF1 0 d Vnone 3\nRd d 0 1k\n.op\n.end\n");
}

TEST_F(NgspiceCompareTest, HWithUnknownControlIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "unknown_h", "t\nV1 a 0 2\nR1 a 0 1k\nH1 d 0 Vnone 3\nRd d 0 1k\n.op\n.end\n");
}

// The inductor implements no DEVfindBranch.
TEST_F(NgspiceCompareTest, FControlledByInductorIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "inductor", "t\nV1 a 0 2\nR1 a b 1k\nL1 b 0 1m\nF1 0 d L1 3\nRd d 0 1k\n.op\n.end\n");
}

// E POLY becomes the XSPICE device a$poly$e1, which owns no findable branch.
TEST_F(NgspiceCompareTest, FControlledByPolyEIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "poly_e", "t\nV1 a 0 2\nR1 a b 1k\nRb b 0 1k\nE1 c 0 POLY(1) b 0 0 1\n"
                  "Rc c 0 2k\nF1 0 d E1 3\nRd d 0 1k\n.op\n.end\n");
}

TEST_F(NgspiceCompareTest, HControlledByPolyHIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "poly_h", "t\nV1 a 0 2\nR1 a b 1k\nVs b s 0\nRs s 0 1k\n"
                  "H2 c 0 POLY(1) Vs 0 1000\nRc c 0 2k\nH1 d 0 H2 3\nRd d 0 1k\n.op\n.end\n");
}

// The control is looked up in the instance's scope: x1.e1, not the top E1.
TEST_F(NgspiceCompareTest, FInSubcircuitWithTopLevelControlIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "scope", "t\nV1 a 0 2\nR1 a b 1k\nRb b 0 1k\nE1 c 0 b 0 1\nRc c 0 2k\n"
                 ".subckt s p\nF1 0 p E1 3\nRp p 0 1k\n.ends\nX1 d s\n.op\n.end\n");
}

// The corpus fixture: with F1 and F2 now bound to E1 and E2, the deck is
// still rejected by both simulators for its LTspice A-device cards (47:
// "MIF-ERROR - unable to find definition of model"), a separate cause.
TEST_F(NgspiceCompareTest, Ucc38084FixtureIsStillRejectedLikeNgspice47) {
    const std::string lib = std::string(TEST_CIRCUITS_DIR) +
        "/../../third_party/KiCad-Spice-Library/Models/uncategorized/"
        "Bordodynovs Electronics Lib/sub/UCC38084.lib";
    ASSERT_TRUE(std::filesystem::exists(lib)) << lib;
    expect_fh_rejected_like_ngspice47("ucc38084", "* Test subcircuit UCC38084\n"
        ".include \"" + lib + "\"\n"
        "VCC vcc_net 0 5\n"
        "X1 net_vfb net_iset net_ifb net_rt net_com out_net out_net vcc_net UCC38084\n"
        "RLOAD out_net 0 10k\nR_vfb net_vfb 0 100k\nR_iset net_iset 0 100k\n"
        "R_ifb net_ifb 0 100k\nR_rt net_rt 0 100k\nR_com net_com 0 100k\n.op\n.end\n");
}

// ---------------------------------------------------------------------------
// .ac sweep parameters. ngspice 47 checks them in three layers: dot_ac
// (inp2dot.c) replaces npoints < 1 with 10, fstart < 0 with 1 and
// fstop < fstart with 1000 * fstart; ACsetParm (acsetp.c) rejects only
// negative frequencies; ACan (acan.c) rejects fstart <= 0 only for DEC and
// OCT, so a LIN sweep may start at 0 Hz. neospice rejected every fstart <= 0
// and every fstop < fstart.
// ---------------------------------------------------------------------------

namespace {

std::string write_ac_sweep_deck(const std::string& name, const std::string& ac_line) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_ac_sweep_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << "ac sweep parameters\nV1 in 0 DC 0 AC 1\nR1 in out 1k\n"
                           "C1 out 0 1u\nL1 out x 10m\nR2 x 0 100\n"
                        << ac_line << "\n.end\n";
    return path.string();
}

void expect_ac_sweep_matches_ngspice47(const std::string& name, const std::string& ac_line,
                                       size_t expected_points) {
    SCOPED_TRACE(ac_line);
    const auto path = write_ac_sweep_deck(name, ac_line);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(path);
    ASSERT_EQ(expected.frequency.size(), expected_points) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = std::get<ACResult>(sim.run(ckt).analysis);
    ASSERT_EQ(actual.frequency.size(), expected.frequency.size());
    for (size_t i = 0; i < expected.frequency.size(); ++i)
        EXPECT_EQ(actual.frequency[i], expected.frequency[i]) << i;
    const auto cmp = compare_ac(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
    std::filesystem::remove(path);
}

void expect_ac_sweep_rejected_like_ngspice47(const std::string& name, const std::string& ac_line) {
    SCOPED_TRACE(ac_line);
    const auto path = write_ac_sweep_deck(name, ac_line);
    NgspiceRunner ngspice;
    try {
        ngspice.run_ac(path);
        ADD_FAILURE() << "ngspice 47 accepted " << ac_line;
    } catch (const std::exception&) {
        EXPECT_NE(ngspice.diagnostics().find("AC startfreq <= 0"), std::string::npos)
            << ngspice.diagnostics();
    }
    Simulator sim;
    auto ckt = sim.load(path);
    try {
        sim.run(ckt);
        ADD_FAILURE() << "neospice accepted " << ac_line;
    } catch (const SimulationError& e) {
        EXPECT_NE(std::string(e.what()).find("AC startfreq <= 0"), std::string::npos) << e.what();
    }
    std::filesystem::remove(path);
}

} // namespace

TEST_F(NgspiceCompareTest, AcLinearSweepFromZeroHertzMatchesNgspice47) {
    expect_ac_sweep_matches_ngspice47("lin_zero", ".ac lin 3 0 2", 3);
    expect_ac_sweep_matches_ngspice47("lin_zero_single", ".ac lin 1 0 0", 1);
    expect_ac_sweep_matches_ngspice47("lin_zero_two", ".ac lin 2 0 5", 1);
}

TEST_F(NgspiceCompareTest, AcInvertedSweepRunsToThousandTimesStartLikeNgspice47) {
    expect_ac_sweep_matches_ngspice47("lin_inverted", ".ac lin 4 5 2", 4);
    expect_ac_sweep_matches_ngspice47("dec_inverted", ".ac dec 2 10 1", 7);
    expect_ac_sweep_matches_ngspice47("oct_inverted", ".ac oct 1 10 1", 10);
}

TEST_F(NgspiceCompareTest, AcNegativeStartAndZeroPointsUseNgspice47Defaults) {
    // fstart < 0 becomes 1, then fstop < 1 becomes 1000.
    expect_ac_sweep_matches_ngspice47("dec_negative", ".ac dec 2 -5 -1", 7);
    expect_ac_sweep_matches_ngspice47("lin_negative", ".ac lin 3 -5 2", 3);
    // npoints < 1 becomes 10.
    expect_ac_sweep_matches_ngspice47("dec_zero_points", ".ac dec 0 1 100", 21);
    expect_ac_sweep_matches_ngspice47("lin_zero_points", ".ac lin 0 0 9", 10);
}

TEST_F(NgspiceCompareTest, AcLogarithmicSweepFromZeroIsRejectedLikeNgspice47) {
    expect_ac_sweep_rejected_like_ngspice47("dec_zero", ".ac dec 10 0 1k");
    expect_ac_sweep_rejected_like_ngspice47("oct_zero", ".ac oct 4 0 1k");
    // dot_ac makes fstop 0 from 1000 * 0; ACan then rejects the DEC start.
    expect_ac_sweep_rejected_like_ngspice47("dec_zero_inverted", ".ac dec 10 0 -1");
}

// ngspice 47 inp_meas_current (inpcom.c:8790-9023) rewrites i(xyz) of a
// device that is not a V source to i(v_xyz), and puts the 0V source
// "v_xyz n1 n1_vmeas_<k> 0" in front of node 1 of xyz, on the level of the
// probe. The compare includes the generated sources and nodes.
TEST_F(NgspiceCompareTest, CurrentProbesOfDiodeResistorAndVccsMatchNgspice47) {
    expect_fh_op_matches_ngspice47("probe_top", R"(diode, resistor and VCCS probes
V1 a 0 2
R1 a b 1k
D1 b 0 dmod
.model dmod d is=1e-14
G1 c 0 b 0 1m
R2 c 0 1k
B1 o1 0 V=I(D1)*1k
Ro1 o1 0 1k
B2 o2 0 I=2*I(R1)
Ro2 o2 0 1k
B3 o3 0 V={I(G1)*1k + I( D1 )*1k}
Ro3 o3 0 1k
.op
.end
)");
}

// A probe inside a subcircuit finds the device of that body, a repeated
// probe reuses its source, and linear E and H keep their own branch.
TEST_F(NgspiceCompareTest, CurrentProbesInNestedSubcircuitsMatchNgspice47) {
    expect_fh_op_matches_ngspice47("probe_nested", R"(nested probes
V1 in 0 3
X1 in out1 probe
Rl1 out1 0 1k
X2 in out2 outer
Rl2 out2 0 1k
E1 e 0 in 0 0.5
Re e 0 2k
H1 h 0 V1 100
Rh h 0 1k
Bt t 0 V={I(E1)*1k + I(H1)*1k + I(Re)*2k}
Rt t 0 1k
.subckt probe a y
D6 a m dmod
R6 m 0 2k
B2 y 0 V={I(D6)*1k + I(D6)*500}
.ends probe
.subckt outer a y
R1 a q 1k
X3 q y probe
B3 z 0 I=I(R1)
Rz z 0 1k
.ends outer
.model dmod d is=1e-14 n=1.5
.op
.end
)");
}

// The probes reach G VALUE and E TABLE, which 47 lowers to B sources after
// this step, and inductor and capacitor probes get a source as well.
TEST_F(NgspiceCompareTest, CurrentProbesInGValueAndETableMatchNgspice47) {
    expect_fh_op_matches_ngspice47("probe_lowered", R"(lowered probes
V1 a 0 2
R1 a b 1k
C1 b 0 1u
L1 b c 1m
R2 c 0 3k
B1 o1 0 V={I( R1 )*1k}
Ro1 o1 0 1k
G1 0 o2 VALUE={I(R2)*2}
Ro2 o2 0 1k
E1 o3 0 TABLE {I(R2)*1k} = (0,0) (1,2)
Ro3 o3 0 1k
B4 o4 0 V=I(L1)*1k + I(C1)
Ro4 o4 0 1k
.op
.end
)", {"v(g1_int1)", "v(e1_int1)", "v(e1_int2)", "i(ae1)", "i(be1)"});
}

// ---------------------------------------------------------------------------
// E/G TABLE. ngspice 47 inp_compat lowers "Exxx n1 n2 TABLE {expr} = pairs"
// to "Exxx n1 n2 Exxx_int1 0 1", a B source "bExxx Exxx_int2 0 v = expr" and
// an XSPICE pwl A instance from Exxx_int2 to Exxx_int1 (input_domain=0.1,
// fraction=TRUE, limit=TRUE); G takes the multiplier after "m=", and a single
// pair becomes a V source on Exxx_int1. The A device reads its input through
// MIFload (state 1 on the first iteration of a time point) and limits it in
// cm_pwl, and its presence lowers trtol to 1.
// ---------------------------------------------------------------------------

namespace {

std::filesystem::path write_table_deck(const std::string& name, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_table_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    return path;
}

// The internal nodes of the lowered cards; neospice keeps them out of its
// results as it does for E/G VALUE.
template <typename Map>
void erase_table_internal_nodes(Map& signals) {
    for (auto it = signals.begin(); it != signals.end();) {
        const auto& n = it->first;
        const bool internal = n.find("_int1)") != std::string::npos ||
                              n.find("_int2)") != std::string::npos;
        it = internal ? signals.erase(it) : std::next(it);
    }
}

void expect_table_tran_matches_ngspice47(const std::string& name, const std::string& text) {
    const auto path = write_table_deck(name, text);
    NgspiceRunner ngspice;
    auto expected = ngspice.run_transient(path.string());
    erase_table_internal_nodes(expected.voltages);
    Simulator sim;
    auto ckt = sim.load(path.string());
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(expected.time.size(), actual.time.size());
    const auto cmp = compare_transient(expected, actual, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    std::filesystem::remove(path);
}

} // namespace

// TIME reaches the A device through the B output node, one Newton iteration
// late at each time point, so the reported points near a breakpoint are the
// linearisation of the smoothed corner at the previous time.
TEST_F(NgspiceCompareTest, TimeDrivenEAndGTableTransientMatchNgspice47) {
    expect_table_tran_matches_ngspice47("time", R"(E and G TABLE driven by TIME
E1 a 0 TABLE {TIME} = (0,0) (1m,1) (2m,-1) (3m,0.5)
R1 a b 1k
C1 b 0 100n
G1 0 c TABLE {TIME*1k} = (0,0) (1,1m) (2,-1m) (3,0.5m) m=2
R3 c 0 1k
E2 d 0 TABLE {V(b)} = (-1,-2) (0,0) (1,1)
R4 d 0 1k
E5 e 0 TABLE {V(a)} = (0,0.7)
R5 e 0 1k
.tran 10u 4m
.end
)");
}

// A fast input step drives the pwl input across several short segments, so
// cm_pwl's last_x_value limiting sets the iteration count and time steps.
TEST_F(NgspiceCompareTest, StepDrivenEAndGTableTransientMatchNgspice47) {
    expect_table_tran_matches_ngspice47("step", R"(E and G TABLE with a fast input step
V1 in 0 PULSE(0 4 1u 10n 10n 5u 10u)
R1 in 0 1k
E1 a 0 TABLE {V(in)} = (0,0) (0.1,0.05) (0.2,0.2) (0.3,0.25) (0.5,1) (1,1.2) (2,3) (3,3.1) (4,2)
R2 a b 1k
C2 b 0 1n
G1 0 c TABLE {V(in,0)*2} = (0,0) (1,1m) (2,3m) (4,-1m) (8,2m)
R3 c 0 1k
.tran 20n 20u
.end
)");
}

// Operating point and AC gain of the lowered cards, including G m= and a
// single-pair table, with the control inside a smoothed corner.
TEST_F(NgspiceCompareTest, EAndGTableOperatingPointAndAcMatchNgspice47) {
    const auto path = write_table_deck("opac", R"(E and G TABLE operating point and AC
V1 in 0 DC 1.02 AC 1
R1 in 0 1k
E1 a 0 TABLE {V(in)} = (0,0) (1,2) (2,1)
R2 a 0 1k
G1 0 b TABLE {V(in)*1k} = (0,0) (1k,1m) (2k,3m) m=3
R3 b 0 1k
G2 0 c TABLE {V(a)} = (0,2m)
R4 c 0 1k
.op
.ac dec 5 10 1e5
.end
)");
    NgspiceRunner ngspice;
    auto expected = ngspice.run_dc(path.string());
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    erase_table_internal_nodes(expected.node_voltages);
    Simulator sim;
    auto ckt = sim.load(path.string());
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;

    auto expected_ac = ngspice.run_ac(path.string());
    erase_table_internal_nodes(expected_ac.voltages);
    const auto actual_ac = sim.run_ac(ckt, ACMode::DEC, 5, 10, 1e5);
    const auto ac = compare_ac(expected_ac, actual_ac, {1e-9, 1e-15});
    EXPECT_TRUE(ac.passed) << ac.worst_signal << ": " << ac.worst_error;
    std::filesystem::remove(path);
}

// 47 converts a probe only after an arithmetic character, '{', '=' or
// white space; after ',' the resistor stays a control that has no branch.
TEST_F(NgspiceCompareTest, CurrentProbeAfterCommaIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "probe_comma", "t\nV1 a 0 2\nR1 a 0 1k\nB1 o 0 V=max(0,I(R1))*1k\nRo o 0 1k\n.op\n.end\n");
}

// A top-level probe of a subcircuit device is not looked up in the body:
// the rewritten i(v_x1.r1) names no source.
TEST_F(NgspiceCompareTest, HierarchicalCurrentProbeIsRejectedLikeNgspice47) {
    expect_fh_rejected_like_ngspice47(
        "probe_hier", "t\nV1 a 0 2\nX1 a sub1\nB1 o 0 V=I(x1.R1)*1k\nRo o 0 1k\n"
                      ".subckt sub1 p\nR1 p 0 1k\n.ends\n.op\n.end\n");
}

// ---------------------------------------------------------------------------
// SIN and EXP defaults: ngspice 47 vsrcload.c and isrcload.c replace FREQ,
// TD1, TAU1, TD2 and TAU2 only when they are omitted or exactly 0, and
// resolve them from CKTstep and CKTfinalTime on every load. neospice replaced
// any value <= 0, so a negative frequency or delay was lost, and it stored
// the resolved values, so a second .tran reused the first one's defaults.
// ---------------------------------------------------------------------------
namespace {

std::string write_source_deck(const std::string& name, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_srcwave_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

const char* kNegativeSinExpDeck = R"(negative SIN frequency and EXP delays
V1 a 0 SIN(0.5 1 -2k 0 0 30)
R1 a 0 1k
I1 0 b SIN(0 1m -3k 50u)
R2 b 0 1k
V2 c 0 EXP(0 1 -5u 100u 600u 50u)
R3 c 0 1k
I2 0 d EXP(0 2m 100u 50u -20u 80u)
R4 d 0 1k
.tran 2u 1m
.end
)";

} // namespace

TEST_F(NgspiceCompareTest, NegativeSinFrequencyAndExpDelaysMatchNgspice47) {
    const auto path = write_source_deck("negative", kNegativeSinExpDeck);
    const auto expected = ngspice_->run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto cmp = compare_transient(expected, std::get<TransientResult>(run.analysis),
                                       {1e-6, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
    std::filesystem::remove(path);
}

TEST_F(NgspiceCompareTest, SinExpDefaultsFollowEachTransientLikeNgspice47) {
    const std::string body = R"(omitted SIN frequency and EXP times
V1 a 0 SIN(0 1)
R1 a 0 1k
I1 0 b EXP(0 1m 0 0 0)
R2 b 0 1k
)";
    const auto second = write_source_deck("repeat", body + ".tran 4u 2m\n.end\n");
    const auto expected = ngspice_->run_transient(second);
    ASSERT_FALSE(expected.time.empty()) << ngspice_->diagnostics();
    auto ckt = sim_.parse(body + ".end\n");
    (void)sim_.run_transient(ckt, 1e-6, 1e-3);
    const auto actual = sim_.run_transient(ckt, 4e-6, 2e-3);
    const auto cmp = compare_transient(expected, actual, {1e-6, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
    std::filesystem::remove(second);
}

// ---------------------------------------------------------------------------
// BSIM3, BSIM3v32, BSIM4v7, BSIMSOI, HiSIM2 and HiSIM_HV convergence tests.
// ngspice 47 defines NEWCONV (macros.h), so each load flags CKTnoncon only
// for junction limiting and its in-load current check is compiled out.
// NIconvTest then runs the device's DEVconvTest (*cvtest.c) once the node
// voltages have converged: on CKTrhsOld it rejects an iterate whose gate or
// drain voltage DEVfetlim/DEVlimvds limited, which no CKTnoncon reports.
// The decks step the gate (or the body) in one DC sweep step with supplies
// stiff enough that the node test passes on the limited iterate.
// ---------------------------------------------------------------------------

namespace {

std::filesystem::path write_convtest_deck(const std::string& name, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_convtest_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    return path;
}

std::string limited_gate_step_deck(const std::string& title, const std::string& model,
                                   double vdd, double vgate) {
    const std::string vd = std::to_string(vdd);
    const std::string vg = std::to_string(vgate);
    return title + "\nVDD vdd 0 " + vd + "\nRVDD vdd 0 1\nVG g 0 0\nRD vdd d 1\n"
           "M1 d g 0 0 nmod W=1u L=0.1u\n" + model + "\n.dc VG 0 " + vg + " " + vg +
           "\n.end\n";
}

void expect_dc_sweep_matches_ngspice47(const std::string& name, const std::string& text,
                                       Tolerance tol) {
    SCOPED_TRACE(name);
    const auto path = write_convtest_deck(name, text);
    NgspiceRunner ngspice;
    auto expected = ngspice.run_dc_sweep(path.string());
    ASSERT_EQ(expected.sweep_values.size(), 2u) << ngspice.diagnostics();
    // neospice does not report device-internal nodes such as BSIMSOI's m1#body.
    std::erase_if(expected.voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
    Simulator sim;
    auto ckt = sim.load(path.string());
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis), tol);
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
    std::filesystem::remove(path);
}

void expect_mos_tran_matches_ngspice47(const std::string& name, const std::string& path) {
    SCOPED_TRACE(name);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(expected.time.size(), actual.time.size());
    const auto cmp = compare_transient(expected, actual, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
}

} // namespace

// DEVfetlim holds the gate step to von+0.5 V; only DEVconvTest rejects it.
TEST_F(NgspiceCompareTest, Bsim3FamilyConvTestRejectsLimitedGateStepLikeNgspice47) {
    expect_dc_sweep_matches_ngspice47(
        "bsim3", limited_gate_step_deck("BSIM3 gate step", ".model nmod nmos level=49 version=3.3.0",
                                        1.2, 3.0),
        {1e-9, 1e-12});
    expect_dc_sweep_matches_ngspice47(
        "bsim3v32", limited_gate_step_deck("BSIM3v32 gate step",
                                           ".model nmod nmos level=49 version=3.2.4", 1.2, 3.0),
        {1e-9, 1e-12});
}

TEST_F(NgspiceCompareTest, Bsim4v7AndBsimsoiConvTestRejectsLimitedGateStepLikeNgspice47) {
    expect_dc_sweep_matches_ngspice47(
        "bsim4v7", limited_gate_step_deck("BSIM4v7 gate step",
                                          ".model nmod nmos level=14 version=4.7", 1.2, 1.2),
        {1e-9, 1e-12});
    expect_dc_sweep_matches_ngspice47(
        "bsimsoi", limited_gate_step_deck("BSIMSOI gate step", ".model nmod nmos level=10",
                                          1.2, 1.2),
        {1e-9, 1e-12});
}

// HiSIM2: without NEWCONV and HSM2convTest the drain differs from 47 by
// 2e-5 V.
TEST_F(NgspiceCompareTest, Hisim2ConvTestRejectsLimitedGateStepLikeNgspice47) {
    expect_dc_sweep_matches_ngspice47(
        "hisim2", limited_gate_step_deck("HiSIM2 gate step", ".model nmod nmos level=68",
                                         1.2, 1.2),
        {1e-9, 1e-12});
}

// HiSIM_HV flags every DEVfetlim, DEVlimvds and DEVpnjlim limit through
// Check3, so HSMHV2convTest only confirms what the load reports here.
TEST_F(NgspiceCompareTest, HisimhvConvTestOnBodyForwardBiasStepLikeNgspice47) {
    expect_dc_sweep_matches_ngspice47("hisimhv", R"(HiSIM_HV body forward-bias step
VDD vdd 0 3.3
RVDD vdd 0 1
VG g 0 1.5
VB b 0 0
RB b 0 1
RD vdd d 1
M1 d g 0 b nmod W=10u L=5u
.model nmod nmos level=73
.dc VB 0 0.9 0.9
.end
)",
                                      {1e-9, 1e-12});
}

// ngspice 47 INPdomodel (inpdomod.c, case 73) sends a level-73 card whose
// VERSION starts with "1.1" or "1.2" to HiSIMHV1 (HiSIM_HV 1.x), a different
// model from the HiSIMHV2 2.20 model neospice has. neospice used to drop the
// VERSION string and simulate the card as 2.20; it now refuses it, naming the
// version. A 2.x card still runs and matches 47.
TEST_F(NgspiceCompareTest, HisimhvVersion1CardIsRefusedNotRunAs220) {
    auto deck = [](const std::string& version) {
        return "HiSIM_HV VERSION " + version +
               "\nVdd vdd 0 3.3\nVgs gate 0 1.5\nRd vdd drain 1k\n"
               "M1 drain gate 0 0 nmod W=10u L=5u\n"
               ".model nmod nmos level=73 version=" + version + "\n.op\n.end\n";
    };
    const auto v2_path = write_convtest_deck("hisimhv_v22", deck("2.2"));
    NgspiceRunner ngspice;
    const auto v2_expected = ngspice.run_dc(v2_path.string());
    ASSERT_TRUE(v2_expected.status.converged) << ngspice.diagnostics();
    {
        Simulator sim;
        auto ckt = sim.load(v2_path.string());
        const auto actual = sim.run_dc(ckt);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_dc(v2_expected, actual, {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }
    std::filesystem::remove(v2_path);

    for (const std::string version : {"1.2", "1.20", "1.1", "1.10"}) {
        SCOPED_TRACE("VERSION=" + version);
        const auto path = write_convtest_deck("hisimhv_v1", deck(version));
        // 47 simulates the card with HiSIMHV1, and the result is not the
        // 2.20 one that neospice used to report.
        NgspiceRunner reference;
        const auto expected = reference.run_dc(path.string());
        ASSERT_TRUE(expected.status.converged) << reference.diagnostics();
        EXPECT_GT(std::abs(expected.voltage("drain") - v2_expected.voltage("drain")), 1e-3);
        Simulator sim;
        try {
            sim.load(path.string());
            ADD_FAILURE() << "neospice accepted a HiSIM_HV " << version << " card";
        } catch (const ParseError& e) {
            const std::string what = e.what();
            EXPECT_NE(what.find("VERSION=" + version), std::string::npos) << what;
            EXPECT_NE(what.find("HiSIM_HV 1.x"), std::string::npos) << what;
        }
        std::filesystem::remove(path);
    }
}

// Switching transients: the in-load current check that 47 compiles out
// changed the Newton path and the accepted values at each time point.
TEST_F(NgspiceCompareTest, Bsim3AndBsim4v7InverterTransientsMatchNgspice47Newconv) {
    expect_mos_tran_matches_ngspice47(
        "bsim3", std::string(TEST_CIRCUITS_DIR) + "/bsim3_cmos_inverter.cir");
    const auto path = write_convtest_deck("bsim4v7_inv", R"(BSIM4v7 inverter fast edge
VDD vdd 0 1.2
VIN in 0 PULSE(0 1.2 1n 20p 20p 2n 4n)
M1 out in vdd vdd pmod W=2u L=0.1u
M2 out in 0 0 nmod W=1u L=0.1u
CL out 0 5f
.model nmod nmos level=14 version=4.7
.model pmod pmos level=14 version=4.7
.tran 5p 10n
.end
)");
    expect_mos_tran_matches_ngspice47("bsim4v7", path.string());
    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// Device truncation routines (b4soitrunc.c, hfettrunc.c). ngspice 47 limits
// the timestep only by the charges each DEVtrunc passes to CKTterr: qb, qg
// and qd for BSIMSOI, qgs and qgd for HFET1. The other integrated charges
// (BSIMSOI qe, qbs, qbd and the rgatemod=3 qgmid; HFET1 qds from CDS) do not
// limit it, so the accepted time points of these decks are those of 47.
// The step limit is (tstop - tstart) / 50 so that truncation sets the grid.
// ---------------------------------------------------------------------------

namespace {

void expect_tran_grid_matches_ngspice47(NgspiceRunner& ngspice, Simulator& sim,
                                        const std::string& name, const std::string& text) {
    SCOPED_TRACE(name);
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_trunc_" + name + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    auto expected = ngspice.run_transient(path.string());
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    // neospice does not report device-internal nodes such as m1#gate.
    std::erase_if(expected.voltages, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
    auto ckt = sim.load(path.string());
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    ASSERT_EQ(actual.time.size(), expected.time.size());
    for (std::size_t i = 0; i < expected.time.size(); ++i)
        ASSERT_NEAR(actual.time[i], expected.time[i], 1e-21) << "point " << i;
    const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    std::filesystem::remove(path);
}

} // namespace

TEST_F(NgspiceCompareTest, BsimsoiTruncationChecksOnlyQbQgQdLikeNgspice47) {
    const std::string body = R"(vdd vdd 0 1.8
vin g 0 pulse(0 1.8 1n 0.2n 0.2n 2n 5n)
ve e 0 0.3
rd vdd d 2k
cl d 0 20f
m1 d g 0 e 0 nmod w=10u l=0.5u
)";
    expect_tran_grid_matches_ngspice47(*ngspice_, sim_, "bsimsoi_backgate",
        "BSIMSOI back-gate and junction charges\n" + body +
        ".model nmod nmos level=10\n.tran 1n 12n\n.end\n");
    expect_tran_grid_matches_ngspice47(*ngspice_, sim_, "bsimsoi_rgatemod3",
        "BSIMSOI gate-mid charge\n" + body +
        ".model nmod nmos level=10 rgatemod=3 xrcrg1=12 xrcrg2=1 rshg=10\n"
        ".tran 1n 12n\n.end\n");
}

TEST_F(NgspiceCompareTest, Hfet1TruncationIgnoresCdsChargeLikeNgspice47) {
    expect_tran_grid_matches_ngspice47(*ngspice_, sim_, "hfet1_cds", R"(HFET1 drain-source charge
vdd vdd 0 1.5
vin g 0 pulse(0 0.6 1n 0.2n 0.2n 2n 5n)
rd vdd d 500
z1 d g 0 hmod l=1u w=10u
.model hmod nhfet level=5 rd=60 rs=60 vto=0.13 cds=50f
.tran 1n 12n
.end
)");
}

// Outside compatibility mode too, a number and its scale suffix are one token
// in ngspice 47 (inp_modify_exp reads it with INPevaluate and skips the
// letters after it), so a parameter named like a suffix never replaces the
// suffix: with .param N=1, {N*1n} is 1e-9. neospice gave 11 (1n became
// 1 followed by N's value). The deck defines a parameter for every suffix.
TEST_F(NgspiceCompareTest, ScaleSuffixNamedParametersMatchNgspice47) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_scale_suffix_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << R"(parameters named like scale suffixes
.param N=1 f=2 p=3 u=4 m=5 k=6 g=7 t=8 meg=9 mil=10 a=11
.func fs(n,u) {n*2n*1e9+u*3u*1e6}
B1 n 0 V={N*1n}
Rn n 0 1
B2 b2 0 V={f*1f*1e15 + p*1p*1e12 + u*1u*1e6 + m*1m*1e3}
R2 b2 0 1
B3 b3 0 V={k*1k*1e-3 + g*1g*1e-9 + t*1t*1e-12 + meg*1meg*1e-6}
R3 b3 0 1
B4 b4 0 V={mil*1mil*1e6 + a*1a*1e18 + fs(2,3)}
R4 b4 0 1
B5 b5 0 V={(N+p)*.5n*1e9 + 1e-3k}
R5 b5 0 1
.subckt sub o
.param n=7
B1 o 0 V={n*2n*1e9}
Ro o 0 1
.ends
X1 x sub
.op
.end
)";
    const auto expected = ngspice_->run_dc(path.string());
    ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
    auto ckt = sim_.load(path.string());
    const auto actual = sim_.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
    EXPECT_NEAR(actual.voltage("n"), 1e-9, 1e-21);
    std::filesystem::remove(path);
}
