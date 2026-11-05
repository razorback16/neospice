// Netlist-reading regressions compared live against ngspice 47 in PSpice
// compatibility mode (-D ngbehavior=psa), the mode the corpus runs in.
// Compatibility mode is process-global in the shared library, so these tests
// live in their own executable.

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

void psa_configuration() {
    static NgspiceLib configuration;
    static const bool configured = [] {
        configuration.command("set ngbehavior=psa");
        return true;
    }();
    (void)configured;
}

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    const auto dir = std::filesystem::temp_directory_path() / "neospice_parser_psa";
    std::filesystem::create_directories(dir);
    const auto path = dir / (name + "_" + std::to_string(::getpid()) + "_" +
                             std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

// Run one .op deck through both simulators and compare every signal.
void expect_op_matches_ngspice47(const std::string& name, const std::string& text) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
    std::filesystem::remove(path);
}

// Run one deck that holds an .ac command through both simulators.
void expect_ac_matches_ngspice47(const std::string& name, const std::string& text) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = std::get<ACResult>(sim.run(ckt).analysis);
    const auto cmp = compare_ac(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
    std::filesystem::remove(path);
}

} // namespace

// ngspice 47 create_model (inpgmod.c) reads a parameter name with INPgetTok
// and its value with INPevaluate. Both skip '=', '(' and ',' as separators,
// so "IS 1e-14", "IS=1e-14" and "RB(1.17)" are the same assignment. A token
// that parses as a number in the name position (the stray "7 8") is dropped
// silently. A real parameter with no number after it (the trailing RS) is
// set to 0, not treated as a flag. The baseline read every spaced pair as two
// flags, leaving IS=BF=...=1 (corpus case Sborka.lib::BFU520W).
TEST(ParserPsaCompare, ModelParametersWithoutEqualsMatchNgspice47) {
    expect_op_matches_ngspice47("model_kv", R"(model parameters without equals signs
.model QK NPN
+ IS 71.49E-18 BF 133.81 NF 1.00 VAF 183.69
+ IKF 252.72m ISE 89.4f NE 2.50 RB(1.17) RC=3
.model JK NJF vto -2 beta 1.09m lambda 0.005 rs 2
.model DK D IS 1e-14 N 1.05 7 8 RS
Vcc c 0 5
Rc c cq 1k
Rb c bq 470k
Q1 cq bq 0 QK
Vd dd 0 -0.5
Rj c jd 1k
J1 jd dd 0 JK
Rd c dk 1k
D1 dk 0 DK
.op
.end
)");
}

// fairch.lib writes the diode junction potential as a PSpice TEMP expression,
// VJ={0.7*{-0.0022*TEMP+0.755}}. ngspice 47 evaluates a TEMPER expression on
// any model parameter (inp.c, inp_evaluate_temper). VJ only reaches DIOtemp
// and the junction capacitance, so a deferred value is exact; the baseline
// rejected it ("temperature-dependent DIO parameter 'vj' not implemented").
// AC at 60 C checks the value through the depletion capacitance. M, FC and IBV
// expressions cover other parameters that setup does not read.
TEST(ParserPsaCompare, DiodeTemperatureExpressionsMatchNgspice47) {
    expect_ac_matches_ngspice47("dio_temp_expr", R"(diode temperature expressions
.temp 60
.MODEL DDS D(BV={20*{0.00075*TEMP+0.98125}} M={0.3+0.001*TEMP} CJO=450p
+ VJ={0.7*{-0.0022*TEMP+0.755}} FC={0.4+0.002*TEMP} IBV={1m*(1+0.01*TEMP)})
V1 in 0 DC 2 AC 1
R1 in k 10k
D1 0 k DDS
Rb k 0 1meg
.ac dec 5 1k 10meg
.end
)");
}

// RS sizes an internal node in DIOsetup, so a deferred RS cannot be applied
// after setup. neospice rejects it explicitly instead of simulating without
// the series resistance.
TEST(ParserPsaCompare, DiodeSetupParameterTemperatureExpressionIsRejected) {
    Simulator sim;
    sim.set_pspice_compat(true);
    EXPECT_THROW(sim.parse("diode RS expression\n.model DM D(RS={1+0.01*TEMP})\n"
                           "V1 a 0 1\nR1 a d 1k\nD1 d 0 DM\n.op\n.end\n"),
                 std::exception);
}

// fairchild_PMOS.lib NDS0605/FAI writes VTO={-1.9{-0.0012*TEMP+1.03}}, with
// the '*' missing. In PSpice mode ngspice 47 rem_double_braces (inpcompat.c)
// turns the inner braces into parentheses, and the TEMPER expression goes to
// the B-source parser, which accepts -1.9 and ignores the rest of the top
// level without a message (bison default reduction on 'expression: exp').
// So VTO=-1.9 at any temperature, while KP still follows TEMP.
TEST(ParserPsaCompare, TemperatureExpressionTrailingTextMatchesNgspice47) {
    expect_op_matches_ngspice47("nds0605_vto", R"(nested brace typo in a temperature expression
.temp 40
.MODEL DMOS PMOS (VTO={-1.9{-0.0012*TEMP+1.03}}  KP={-0.0006*TEMP+0.315}
+   THETA=0.086 VMAX=3.8E5  LEVEL=3)
M1 d g 0 0 DMOS L=1u W=1u
vg g 0 -2.5
rd d ss 100
vss ss 0 -5
.op
.end
)");
    // Trailing text after a complete top-level expression is accepted too.
    expect_op_matches_ngspice47("trailing_number", R"(trailing number in a temperature expression
.MODEL DMOS PMOS (VTO={-1.9+0.001*TEMP 7} KP=0.3 LEVEL=3)
M1 d g 0 0 DMOS L=1u W=1u
vg g 0 -2.5
rd d ss 100
vss ss 0 -5
.op
.end
)");
}

// Inside an open parenthesis the B-source parser has no default reduction,
// so the same kind of text is a syntax error in ngspice 47 ("YYparse error")
// and an error in neospice.
TEST(ParserPsaCompare, TemperatureExpressionTextInsideParenthesesIsRejected) {
    Simulator sim;
    sim.set_pspice_compat(true);
    EXPECT_THROW({
        auto ckt = sim.parse("paren junk\n.MODEL DMOS PMOS (VTO={-1.9*(0.001*TEMP 1.03)} "
                             "KP=0.3 LEVEL=3)\nM1 d g 0 0 DMOS L=1u W=1u\nvg g 0 -2.5\n"
                             "rd d 0 100\n.op\n.end\n");
        (void)sim.run_dc(ckt);
    }, std::exception);
}

// numparam conditionals at the top level. ngspice 47 dotifeval/recifeval
// (inp.c) take a condition as true when atoi() of the number numparam wrote
// is nonzero, which holds for every finite nonzero value: 0.5, -0.3 and 1e-20
// all select the .if branch. .elseif is taken when the earlier conditions
// are false. The baseline emitted every branch.
TEST(ParserPsaCompare, TopLevelDotIfMatchesNgspice47) {
    expect_op_matches_ngspice47("dotif_top", R"(top-level .if
.param half=0.5 neg=-0.3 tiny=1e-20 zero=0
V1 in 0 1
.if (half)
R1 in a 1k
.else
R1 in a 2k
.endif
Ra a 0 1k
.if (neg)
R2 in b 1k
.else
R2 in b 2k
.endif
Rb b 0 1k
.if(tiny)
R3 in c 1k
.else
R3 in c 2k
.endif
Rc c 0 1k
.if (zero)
R4 in d 1k
.elseif (half > 0.1)
R4 in d 3k
.elseif (half > 0.2)
R4 in d 5k
.else
R4 in d 2k
.endif
Rd d 0 1k
.op
.end
)");
}

// Inside a subcircuit numparam substitutes the condition with each
// instance's parameters before the conditional pass, and a nested .if is
// evaluated where it stands. A .model card inside a branch is conditional
// too (the tswitch.cir pattern). .param lines are numparam's own and are not
// conditional: both definitions of rv are read and the last one wins.
TEST(ParserPsaCompare, SubcircuitDotIfPerInstanceMatchesNgspice47) {
    expect_op_matches_ngspice47("dotif_subckt", R"(per-instance .if
.param sel=1
.if (sel == 1)
.param rv=1k
.else
.param rv=5k
.endif
V1 in 0 1
R1 in a {rv}
Ra a 0 1k
.subckt cell p n mode=0 inner=0
.if (mode == 0)
Rx p n 1k
.elseif (mode == 1)
.if (inner)
Rx p n 2k
.else
Rx p n 3k
.endif
.else
Rx p n 4k
.endif
.ends
.subckt sw2 p n on=0
S1 p n c 0 tsw
.if(on==0)
.model tsw sw vt=1 vh=0.02 ron=10 roff=1meg
Vc c 0 2
.else
.model tsw sw vt=1 vh=0.02 ron=1meg roff=10
Vc c 0 0
.endif
.ends
X1 in b cell mode=0
Rb b 0 1k
X2 in c cell mode=1 inner=1
Rc c 0 1k
X3 in d cell mode=1 inner=0
Rd d 0 1k
X4 in e cell mode=2
Re e 0 1k
X5 in f sw2 on=0
Rf f 0 1k
X6 in g sw2 on=1
Rg g 0 1k
.op
.end
)");
}

// ngspice 47 error behaviour: a .if without parentheses is fatal in
// inp_dot_if ("Bad sytax"), an undefined parameter in a condition is fatal in
// numparam, and a control line outside any .if block stays in the deck and is
// an unimplemented dot command. A missing .endif is only a message; the rest
// of the deck then belongs to the open branch.
TEST(ParserPsaCompare, DotIfErrorsFollowNgspice47) {
    Simulator sim;
    sim.set_pspice_compat(true);
    EXPECT_THROW(sim.parse("t\nV1 in 0 1\n.if 1\nR1 in 0 1k\n.endif\n.op\n.end\n"),
                 std::exception);
    EXPECT_THROW(sim.parse("t\nV1 in 0 1\n.if (nosuch == 1)\nR1 in 0 1k\n.endif\n"
                           "R2 in 0 1k\n.op\n.end\n"),
                 std::exception);
    EXPECT_THROW(sim.parse("t\nV1 in 0 1\nR1 in 0 1k\n.endif\n.op\n.end\n"),
                 std::exception);
    auto ckt = sim.parse("t\nV1 in 0 1\nR1 in a 1k\nRa a 0 1k\n.if (0)\nRb a 0 1k\n");
    const auto result = sim.run_dc(ckt);
    EXPECT_NEAR(result.voltage("a"), 0.5, 1e-12);
}
