// Behavioral resistors and capacitors against ngspice 47.
//
// ngspice 47 inp_compat (frontend/inpcom.c:6822-6995) lowers, before any
// subcircuit is expanded,
//   C n1 n2 Q={eq}          into  gC n1 n2 C_int1 0 m, lC C_int1 0 1 and
//                                 bC 0 C_int1 i=({eq}) reciproctc=1;
//   C n1 n2 {eq with v(...), i(...), temper, hertz or time}
//                           into  gC/rC/cC/vcurrmeasC/rCpar and
//                                 bC n1 n2 i=1e6*i(vcurrmeasC)*({eq});
//   R n1 n2 {eq with v(...), i(...), temper, hertz or time}
//                           into  bR n1 n2 i=v(n1, n2)/({eq}) reciproctc=1
//                                 reciprocm=0, plus a noise network with
//                                 noisy=1.
// neospice rejected the Q= capacitor and the resistor, and read the
// capacitance expression once as a constant. Every comparison below covers
// all of 47's vectors, the internal nodes and branches of the networks
// included, so the topology has to match as well as the waveforms.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <variant>

using namespace neospice;

namespace {

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    const auto dir = std::filesystem::temp_directory_path() /
                     ("neospice_behavioral_passive_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = dir / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

void expect_tran_matches(const std::string& name, const std::string& text,
                         Tolerance tol) {
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto cmp = compare_transient(expected, std::get<TransientResult>(run.analysis), tol);
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
}

void expect_ac_matches(const std::string& name, const std::string& text) {
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}

DCResult expect_op_matches(const std::string& name, const std::string& text) {
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    EXPECT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    EXPECT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
    return actual;
}

// A nonlinear charge at the top level, with literal coefficients, and one in
// a subcircuit, with a parameter and m=2 (the G gain).
const char* kChargeCircuit = R"(.subckt qcap p q
.param k=2u
C1 p q Q={k*v(p,q) + 0.25u*v(p,q)*v(p,q)} m=2
.ends
V1 a 0 dc 1 sin(1 1 1k) ac 1
R1 a b 1k
C1 b 0 Q={1u*v(b)+0.5u*v(b)*v(b)}
R2 a c 1k
X1 c 0 qcap
)";

} // namespace

TEST(BehavioralPassiveCompare, ChargeCapacitorTransientMatchesNgspice47) {
    expect_tran_matches("charge_tran",
                        std::string("charge capacitor transient\n") + kChargeCircuit +
                            ".tran 10u 2m\n.end\n",
                        {1e-6, 1e-12});
}

TEST(BehavioralPassiveCompare, ChargeCapacitorAcMatchesNgspice47) {
    expect_ac_matches("charge_ac", std::string("charge capacitor ac\n") + kChargeCircuit +
                                       ".ac dec 5 10 100k\n.end\n");
}

// The charge network is DC-neutral: the inductor shorts C1_int1 to ground.
TEST(BehavioralPassiveCompare, ChargeCapacitorOperatingPointMatchesNgspice47) {
    const auto actual = expect_op_matches(
        "charge_op", std::string("charge capacitor op\n") + kChargeCircuit + ".op\n.end\n");
    EXPECT_NEAR(actual.voltage("b"), 1.0, 1e-12);
    EXPECT_NEAR(actual.voltage("c1_int1"), 0.0, 1e-15);
}

// A voltage-controlled capacitance (capacitance form). At the operating
// point i(vcurrmeasC2) is 0, so the AC capacitance is 1n*(1+0.5*v(b)) at the
// 1 V bias.
const char* kCapacitanceCircuit = R"(V1 a 0 dc 1 sin(1 0.5 10k) ac 1
R1 a b 1k
C2 b 0 {1n*(1+0.5*v(b))}
)";

TEST(BehavioralPassiveCompare, VoltageDependentCapacitanceAcMatchesNgspice47) {
    expect_ac_matches("capacitance_ac", std::string("voltage dependent capacitance ac\n") +
                                            kCapacitanceCircuit + ".ac dec 5 1k 10meg\n.end\n");
}

TEST(BehavioralPassiveCompare, VoltageDependentCapacitanceTransientMatchesNgspice47) {
    expect_tran_matches("capacitance_tran",
                        std::string("voltage dependent capacitance transient\n") +
                            kCapacitanceCircuit + ".tran 1u 300u\n.end\n",
                        {1e-6, 1e-9});
}

// Voltage-dependent resistors at the top level and in a subcircuit, with a
// parameter, m=2 and tc1 (scaled by 1/(1+tc1*(T-300.15)) through
// reciproctc=1), swept over the source.
TEST(BehavioralPassiveCompare, VoltageDependentResistorSweepMatchesNgspice47) {
    const auto path = write_deck("resistor_sweep", R"(voltage dependent resistor
.param r0=1k
.subckt vr p q
.param rs=2k
R1 p q R={rs*(1+0.1*v(p,q))} m=2
.ends
V1 a 0 dc 1
R1 a b {r0*(1+0.2*v(a))}
R2 b 0 1k
R3 a c {r0+100*v(c)} tc1=0.01
R4 c 0 2k
X1 a 0 vr
.temp 50
.dc V1 0 5 0.25
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc_sweep(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto& actual = std::get<DCSweepResult>(run.analysis);
    const auto cmp = compare_dc_sweep(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}

// A TEMPER resistor becomes a B source too, so it follows .temp.
TEST(BehavioralPassiveCompare, TemperatureDependentResistorMatchesNgspice47) {
    for (const char* temperature : {"0", "27", "85"}) {
        SCOPED_TRACE(temperature);
        expect_op_matches("resistor_temper", std::string(R"(temperature dependent resistor
.param rr=1k
V1 a 0 dc 2
R1 a b {rr*(1+0.004*(temper-27))}
R2 b 0 1k
.temp )") + temperature + "\n.op\n.end\n");
    }
}

// noisy=1 adds 47's noise network: bR_1, rR_2 and vR_3.
TEST(BehavioralPassiveCompare, NoisyBehavioralResistorMatchesNgspice47) {
    expect_op_matches("resistor_noisy", R"(noisy behavioral resistor
V1 a 0 dc 2
R1 a b {1k*(1+0.1*v(a))} noisy=1 tc1=1m
R2 b 0 1k
.op
.end
)");
}

// The lowered R and C cards are B sources, and a top-level B source takes the
// top-level .param values (inp_bsource_compat hands every identifier outside
// a v()/i() probe to numparam). A parameter named like a node stays a node
// inside v().
TEST(BehavioralPassiveCompare, TopLevelBehavioralSourceParametersMatchNgspice47) {
    expect_op_matches("bsource_params", R"(top-level B source parameters
.param kq=0.5m b=3
V1 a 0 dc 1
R1 a b 1k
B1 b 0 i=kq*v(b)*b
.op
.end
)");
}
