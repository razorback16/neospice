// Netlist-reading regressions compared live against ngspice 47 in PSpice
// compatibility mode (-D ngbehavior=psa), the mode the corpus runs in.
// Compatibility mode is process-global in the shared library, so these tests
// live in their own executable.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/types.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>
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

// Run one deck that holds a .tran command through both simulators.
void expect_tran_matches_ngspice47(const std::string& name, const std::string& text,
                                   Tolerance tol) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto cmp = compare_transient(expected, std::get<TransientResult>(run.analysis), tol);
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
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

// ngspice 47 pspice_compat (inpcompat.c:1105-1119) removes the brackets of a
// PSpice substrate node from the Q card before subcircuit expansion. "[4]" on
// a Q card of a body is then port 4, and a node "[sub]" that an X card passes
// in stays apart from the node "sub" (corpus case MC1496.lib::MC1496).
TEST(ParserPsaCompare, BracketedSubstrateNodeMatchesNgspice47) {
    expect_op_matches_ngspice47("q_substrate", R"(bracketed substrate nodes
.model QN NPN(IS=5e-16 BF=220 ISS=1e-14)
Vc c 0 5
Vb b 0 0.6
Re1 e1 0 1k
Re2 e2 0 1k
Re3 e3 0 1k
Rs sub 0 1meg
Rt [sub] 0 2meg
Rp p 0 3meg
Q1 c b e1 [sub] QN 3
X1 c b e2 [sub] TPASS
X2 c b e3 p TPORT
.subckt TPASS 1 2 3 4
Q1 1 2 3 4 QN 3
R1 1 4 10meg
.ends
.subckt TPORT 1 2 3 4
Q1 1 2 3 [4] QN
.ends
.op
.end
)");
}

// Outside PSpice mode ngspice 47 keeps the brackets: "[sub]" is a node name.
TEST(ParserPsaCompare, BracketedSubstrateNodeIsAPlainNameOutsidePspiceMode) {
    Simulator sim;
    sim.set_pspice_compat(false);
    auto ckt = sim.parse("brackets\n.model QN NPN(IS=5e-16 BF=220 ISS=1e-14)\n"
                         "Vc c 0 5\nVb b 0 0.6\nRe e 0 1k\nRs sub 0 1meg\nRt [sub] 0 1meg\n"
                         "Q1 c b e [sub] QN\n.op\n.end\n");
    const auto dc = sim.run_dc(ckt);
    EXPECT_GT(dc.voltage("[sub]"), 1e-6);
    EXPECT_EQ(dc.voltage("sub"), 0.0);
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

// ngspice 47 reads a device type from the first character of the card
// (inppas2.c) and keeps it when it flattens a subcircuit (translate_inst_name
// in subckt.c). A dot inside an instance name is part of the name. The type
// was read from after the last dot, so R_1.5 had type '5' and was dropped.
TEST(ParserPsaCompare, DottedInstanceNamesMatchNgspice47) {
    expect_op_matches_ngspice47("dotted_top", R"(dotted names at top level
V1 in 0 1
R_1.5 in out 1k
R2. out 0 1k
L_2.2u out x 1m
R3 x 0 2k
C_2.2u x 0 1u
.op
.end
)");
    expect_op_matches_ngspice47("dotted_sub", R"(dotted names in subcircuits
.subckt inner a b
R_1.5 a n 1k
L_3.3 n b 1m
C_2.2u n 0 1u
.ends
.subckt outer a b
X_7.5 a m inner
R.tail m b 2k
.ends
V1 in 0 1
X1 in out outer
X_2.5 out 0 inner
R2 out 0 1k
.op
.end
)");
}

// A lowered E or G source keeps the 'b' on the local name: b.x1.be_1.5, and
// the E card itself stays e.x1.e_1.5. The _int1 helper nodes are out of scope
// here, so this checks the two branch-current names and values directly.
TEST(ParserPsaCompare, LoweredValueSourceNamesMatchNgspice47) {
    psa_configuration();
    const auto path = write_deck("dotted_value", R"(lowered E and G sources in a subcircuit
.subckt s a b
E_1.5 n 0 VALUE={V(a)*2}
G_2.5 m 0 VALUE={V(a)*1m}
Rm m 0 1k
R1 n b 1k
.ends
V1 in 0 1
X1 in out s
R2 out 0 1k
.op
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    for (const char* key : {"i(e.x1.e_1.5)", "i(b.x1.be_1.5)", "i(b.x1.bg_2.5)"}) {
        ASSERT_TRUE(expected.branch_currents.count(key)) << key;
        ASSERT_TRUE(actual.branch_currents.count(key)) << key;
        EXPECT_NEAR(actual.branch_currents.at(key), expected.branch_currents.at(key), 1e-12) << key;
    }
    std::filesystem::remove(path);
}

// The corpus case: a dotted resistor gives the node its only connection.
TEST(ParserPsaCompare, DottedResistorKeepsItsNodeLikeNgspice47) {
    expect_op_matches_ngspice47("dotted_only_connection", R"(WE-PD3 style deck
.subckt Type S_74451022_2.2u 1 2
L1 1 n3 2.2u
R1 n3 2 1k
.ends
X1 net_s_74451022_2.2u net_1 net_2 Type
R_s_74451022_2.2u net_s_74451022_2.2u 0 100k
R_1 net_1 0 100k
R_2 net_2 0 100k
.op
.end
)");
}

TEST(ParserPsaCompare, DottedInstanceNamesInAcMatchNgspice47) {
    expect_ac_matches_ngspice47("dotted_ac", R"(dotted names in .ac
.subckt f a b
L_3.3 a b 1m
C_2.2u b 0 1u
.ends
V1 in 0 AC 1
X_1.5 in out f
R_1.5 out 0 1k
L_2.2u out y 1m
Ry y 0 1k
.ac dec 2 1k 1e5
.end
)");
}

namespace {

// ngspice 47 reports the card in the deck and runs no analysis.
void expect_rejected_by_ngspice47(const std::string& name, const std::string& text) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    bool rejected = false;
    try {
        rejected = !ngspice.run_dc(path).status.converged;
    } catch (const std::exception&) {
        rejected = true;
    }
    EXPECT_TRUE(rejected) << name;
    Simulator sim;
    sim.set_pspice_compat(true);
    EXPECT_THROW(sim.parse(text), std::exception) << name;
    std::filesystem::remove(path);
}

} // namespace

// INPpas2 fails with "unknown device type" on any other leading character,
// and inp_sanitize_deck turns these listed characters into comments first.
TEST(ParserPsaCompare, UnknownDeviceTypeIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("unknown_digit",
                                 "t\nV1 in 0 1\nR1 in 0 1k\n7seg in 0 1k\n.op\n.end\n");
    expect_rejected_by_ngspice47("unknown_underscore",
                                 "t\nV1 in 0 1\nR1 in 0 1k\n_foo in 0 1k\n.op\n.end\n");
    expect_rejected_by_ngspice47(
        "unknown_in_subckt",
        "t\nV1 in 0 1\nR1 in 0 1k\n.subckt s a\n1bad a 0 1k\n.ends\nX1 in s\n.op\n.end\n");
    expect_rejected_by_ngspice47(
        "uncommented_prose",
        "t\nUse of this model is subject to the terms below\nV1 in 0 1\nR1 in 0 1k\n.op\n.end\n");
}

namespace {

std::string neospice_parse_error(const std::string& text) {
    Simulator sim;
    sim.set_pspice_compat(true);
    try {
        (void)sim.parse(text);
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

} // namespace

// An XSPICE A device with a digital code model (54hc32 in the KiCad corpus,
// one d_or gate in a subcircuit). ngspice 47 builds the code model, inserts an
// automatic dac bridge on the analog output (evtcheck_nodes.c) and drives it
// to out_high = vcc, which falls back to 3.3 V. neospice simulates it the same
// way (event/elaborate.hpp); it used to drop the card without a word and
// return 0 V on the output.
TEST(ParserPsaCompare, XspiceCodeModelDeviceIsSimulatedNotDropped) {
    const std::string deck = R"(xspice d_or gate in a subcircuit
.subckt 54hc32 in1 in2 out
aor [in1 in2] out ls_or
.model ls_or d_or(rise_delay=18n fall_delay=18n)
.ends
X1 net_in1 net_in2 out_net 54hc32
RLOAD out_net 0 10k
VSTIM stim 0 DC 5
RSTIM stim net_in1 1k
R_in2 net_in2 0 100k
.op
.end
)";
    psa_configuration();
    const auto path = write_deck("xspice_d_or", deck);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    EXPECT_NEAR(expected.voltage("out_net"), 3.3, 1e-9);

    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    std::filesystem::remove(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    ASSERT_FALSE(expected.node_voltages.empty());
    for (const auto& [node, v] : expected.node_voltages)
        EXPECT_NEAR(actual.voltage(node), v, 1e-3 * std::fabs(v) + 1e-6) << node;
}

// MIF_INP2A (mif_inp2.c) fails the deck when no .model defines the A
// device's model (mifgetmod.c: "unable to find definition of model"), as 47
// does on the LTspice A devices of UCC38084. Any A card is refused, so a line
// of prose that starts with an A is rejected too, as in 47.
TEST(ParserPsaCompare, XspiceDeviceWithoutModelIsRejectedLikeNgspice47) {
    const std::string top = "t\nV1 in 0 1\nR1 in 0 1k\na1 in out nomodel\nRo out 0 1k\n.op\n.end\n";
    expect_rejected_by_ngspice47("a_no_model", top);
    EXPECT_NE(neospice_parse_error(top).find("unable to find definition of model 'nomodel'"),
              std::string::npos);
    const std::string nested =
        "t\nV1 in 0 1\nR1 in 0 1k\n.subckt s a y\nagate a y missing\n.ends\nX1 in o s\n"
        "Ro o 0 1k\n.op\n.end\n";
    expect_rejected_by_ngspice47("a_no_model_subckt", nested);
    EXPECT_NE(neospice_parse_error(nested).find("unable to find definition of model"),
              std::string::npos);
    expect_rejected_by_ngspice47(
        "a_prose", "t\nAll rights reserved by the vendor\nV1 in 0 1\nR1 in 0 1k\n.op\n.end\n");
}

TEST(ParserPsaCompare, IgnoredLeadersAreCommentsLikeNgspice47) {
    expect_op_matches_ngspice47("ignored_leader",
                                "t\nV1 in 0 1\nR1 in 0 1k\n\"quoted words\n.op\n.end\n");
    expect_op_matches_ngspice47("ignored_hash",
                                "t\nV1 in 0 1\nR1 in 0 1k\n#foo words\n.op\n.end\n");
    // A DOS end-of-file ^Z, as vendor libraries end.
    expect_op_matches_ngspice47("ignored_ctrl_z", "t\nV1 in 0 1\nR1 in 0 1k\n\x1a\n.op\n.end\n");
    expect_op_matches_ngspice47(
        "ignored_leader_subckt",
        "t\nV1 in 0 1\nR1 in 0 1k\n.subckt s a\n\"bad a 0 1k\nR2 a 0 2k\n.ends\nX1 in s\n.op\n.end\n");
}

// ngspice 47 inp_fix_gnd_name (inpcom.c:2354) rewrites gnd to 0 on the
// lower-cased deck. In ps mode a .subckt line that names gnd makes every card
// through the next .ends leave gnd alone, so there it is an ordinary formal
// node. The baseline kept gnd global inside the subcircuit (and a mixed-case
// Gnd became a literal shared node).
TEST(ParserPsaCompare, SubcktPortNamedGndIsAFormalNodeLikeNgspice47) {
    const std::string deck = R"(gnd port bound to a non-ground net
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
    for (const std::string spelling : {"gnd", "GND", "Gnd"}) {
        SCOPED_TRACE(spelling);
        std::string text = deck;
        for (std::size_t at; (at = text.find("PORT")) != std::string::npos;)
            text.replace(at, 4, spelling);
        expect_op_matches_ngspice47("gnd_port", text);
    }
}

// Outside such a subcircuit every spelling of gnd is ground.
TEST(ParserPsaCompare, GndNotOnSubcktLineIsGroundLikeNgspice47) {
    expect_op_matches_ngspice47("gnd_unlisted", R"(gnd without a port
.subckt s in
R1 in gnd 1k
R2 in Gnd 2k
R3 in GND 3k
.ends
V1 a 0 1
X1 b s
Rb a b 1k
.op
.end
)");
    expect_op_matches_ngspice47("gnd_top", R"(gnd at the top level
V1 a gnd 1
R1 a b 1k
R2 b Gnd 1k
R3 b GND 1k
R4 b 0 1k
.op
.end
)");
    // The expression and the parenthesized node forms are rewritten as well.
    expect_op_matches_ngspice47("gnd_forms", R"(gnd in behavioral forms
.subckt s in
B1 n gnd V=V(in,gnd)*2
Rn n Gnd 1k
E1 m gnd (in, gnd) 2
Rm m gnd 1k
R1 in gnd 1k
.ends
V1 a gnd 1
R0 a b 1k
X1 b s
.op
.end
)");
}

TEST(ParserPsaCompare, GndPortThroughHierarchyMatchesNgspice47) {
    // Both levels list gnd.
    expect_op_matches_ngspice47("gnd_passthrough", R"(gnd passed down
.subckt inner x gnd
R1 x gnd 1k
.ends
.subckt outer in gnd
X1 in gnd inner
R2 in n 1k
R3 n gnd 1k
.ends
V1 a 0 1
X1 a b outer
Rb b 0 1k
.op
.end
)");
    // Only the inner definition lists it: the caller's gnd is ground.
    expect_op_matches_ngspice47("gnd_inner_only", R"(inner gnd port only
.subckt inner x gnd
R1 x gnd 1k
.ends
.subckt outer in
X1 in gnd inner
R2 in gnd 1k
.ends
V1 a 0 1
R0 a b 1k
X1 b outer
.op
.end
)");
    // The range ends at the first .ends, also a nested one: the inner R1 keeps
    // a local gnd, and the outer R2 after that .ends is grounded.
    expect_op_matches_ngspice47("gnd_nested_ends", R"(first ends closes the range
.subckt outer in gnd
.subckt inner x
R1 x gnd 1k
.ends
X1 in inner
R2 in gnd 1k
.ends
V1 a 0 1
X1 a b outer
Rb b 0 1k
.op
.end
)");
}

// search_plain_identifier also matches a gnd in the parameter list, and a
// parameter called gnd survives the rewrite.
TEST(ParserPsaCompare, GndParameterNamesMatchNgspice47) {
    expect_op_matches_ngspice47("gnd_header_param", R"(gnd only as a header parameter
.subckt s in out params: gnd=1k
R1 in out {gnd}
R2 in gnd 1k
.ends
V1 a 0 1
X1 a b s
Rb b 0 1k
.op
.end
)");
    expect_op_matches_ngspice47("gnd_spaced_param", R"(spaced .param named gnd
.param gnd = 1k
V1 a 0 1
R1 a b {gnd}
Rb b 0 1k
.op
.end
)");
}

// The corpus case (Sborka.lib::74AHC1G02): the fixture binds the gnd port to
// the amplifier output. The baseline shorted the port to ground inside the
// model, and v(x1.av) settled at -2.5 instead of -4.2451.
TEST(ParserPsaCompare, CmosGateWithGndPortMatchesNgspice47) {
    expect_op_matches_ngspice47("gnd_74ahc1g02", R"(Test subcircuit 74AHC1G02
.subckt 74AHC1G02 a b y vcc gnd
c vcc gnd 2p
ra a av 100
rb b bv 100
da1 av vcc di
da2 gnd av di
db1 bv vcc di
db2 gnd bv di
raw aw gnd 1Gig
mpi1 aw av vcc vcc lvp w=88u l=2u ad=290p as=550p pd=10u ps=100u
mni1 aw av gnd gnd lvn w=56u l=2u ad=162p as=550p pd=10u ps=75u
mpi2 bw bv vcc vcc lvp w=88u l=2u ad=290p as=550p pd=10u ps=100u
mni2 bw bv gnd gnd lvn w=56u l=2u ad=162p as=550p pd=10u ps=75u
MPL1 3 aw vcc vcc LVp w=112u L=2u AD=150P AS=300P PD= 75U PS=150U
MPL2 3 bw vcc vcc LVp w=112u L=2u AD=150P AS=300P PD= 75U PS=150U
MNL1 3 aw p gnd LVN w=300u L=2u AD=300P AS=300P PD=300U PS=300U
MNL2 p bw gnd gnd LVN w=300u L=2u AD=300P AS=300P PD=300U PS=300U
rfik1 p gnd 1Gig
rfik2 p 3 1Gig
cfik p gnd 10f
r2 3 4 170
mpout y 4 vcc vcc lvpo w=1080u l=2u ad=1200p as=1200p pd=30u ps=540u
mnout y 4 gnd gnd lvno w=420u l=2u ad=600p as=600p pd=30u ps=390u
cout y gnd 1.5p ic=0
.model di d cjo=3p
.model lvn nmos level=3 kp=65u vto=0.8 tox=30n nsub=2.8e15 gamma=0.94 phi=0.65 vmax=150k
+ xj=0.11u ld=0.4u theta=0.054
.model lvp pmos level=3 kp=20.3u vto=-0.8 tox=30n nsub=3.3e16 gamma=0.92 phi=0.65
+ vmax=970k xj=0.63u ld=0.15u theta=0.108
.model lvno nmos level=3 kp=65u vto=0.8 tox=30n nsub=2.8e15 gamma=0.94 phi=0.65 vmax=150k
+ xj=0.11u ld=0.4u theta=0.054
.model lvpo pmos level=3 kp=20.3u vto=-0.8 tox=30n nsub=3.3e16 gamma=0.92 phi=0.65
+vmax=970k xj=0.63u ld=0.15u theta=0.108
.ends 74AHC1G02
VCC vcc_net 0 5
VEE vee_net 0 -5
X1 in_p in_m vcc_net vee_net out_net 74AHC1G02
VIN in_p 0 DC 0.5
RFB out_net in_m 10k
RIN in_m 0 10k
RLOAD out_net 0 10k
.op
.end
)");
}

namespace {

// A driven deck around duplicate .subckt definitions. Each definition gives
// node 1 a distinct resistance and, through its internal nodes, a distinct
// signal count, so a comparison shows which definition was bound.
std::string duplicate_subckt_deck(const std::string& definitions, const std::string& call) {
    return "duplicate subckt definitions\n" + definitions + "I1 0 in 1m\n" + call +
           "\n.op\n.end\n";
}

} // namespace

// ngspice 47 add_subckt() (inpcom.c) warns "redefinition of .subckt foo,
// ignored" and renames each later definition in the same scope to "_oo". The
// first definition keeps the name. The baseline stored every definition under
// one map key, so the last definition was bound (corpus case
// OpAmp_AD.lib::OP227G, where 47 binds the first OP227G macromodel).
TEST(ParserPsaCompare, FirstDuplicateSubcktDefinitionIsBoundLikeNgspice47) {
    const std::string chain = ".subckt foo a b\nR1 a m1 300\nR2 m1 m2 300\nR3 m2 b 400\n.ends\n";
    const std::string single = ".subckt foo a b\nR1 a b 2k\n.ends\n";
    expect_op_matches_ngspice47("dup_chain_first",
                                duplicate_subckt_deck(chain + single, "X1 in 0 foo"));
    expect_op_matches_ngspice47("dup_single_first",
                                duplicate_subckt_deck(single + chain, "X1 in 0 foo"));
}

// The renamed definitions stay callable by the new name. subckt.c binds a name
// to the newest definition holding it, so "_oo" is the last redefinition, or a
// literal "_oo" defined after it.
TEST(ParserPsaCompare, RenamedDuplicateSubcktDefinitionsMatchNgspice47) {
    const std::string three = ".subckt foo a b\nR1 a b 1k\n.ends\n"
                              ".subckt foo a b\nR1 a m 1k\nR2 m b 1k\n.ends\n"
                              ".subckt foo a b\nR1 a m 1k\nR2 m n 1k\nR3 n b 1k\n.ends\n";
    expect_op_matches_ngspice47("dup_three_first", duplicate_subckt_deck(three, "X1 in 0 foo"));
    expect_op_matches_ngspice47("dup_three_renamed", duplicate_subckt_deck(three, "X1 in 0 _oo"));
    const std::string literal = ".subckt _oo a b\nR1 a b 9k\n.ends\n";
    const std::string pair = ".subckt foo a b\nR1 a b 1k\n.ends\n"
                             ".subckt foo a b\nR1 a m 1k\nR2 m b 1k\n.ends\n";
    expect_op_matches_ngspice47("dup_literal_before",
                                duplicate_subckt_deck(literal + pair, "X1 in 0 _oo"));
    expect_op_matches_ngspice47("dup_literal_after",
                                duplicate_subckt_deck(pair + literal, "X1 in 0 _oo"));
}

// inp_add_levels() gives every .subckt body its own scope. A duplicate inside
// one body binds the first of that body, and a nested definition still
// shadows a top-level name that is itself redefined.
TEST(ParserPsaCompare, NestedDuplicateSubcktDefinitionsMatchNgspice47) {
    expect_op_matches_ngspice47("dup_nested", duplicate_subckt_deck(
        ".subckt out a b\n"
        ".subckt in a b\nR1 a m 400\nR2 m b 600\n.ends\n"
        ".subckt in a b\nR1 a b 2k\n.ends\n"
        "X1 a b in\n.ends\n",
        "X1 in 0 out"));
    expect_op_matches_ngspice47("dup_nested_and_top", duplicate_subckt_deck(
        ".subckt in a b\nR1 a b 5k\n.ends\n"
        ".subckt out a b\n.subckt in a b\nR1 a m 400\nR2 m b 600\n.ends\nX1 a b in\n.ends\n"
        ".subckt in a b\nR1 a b 7k\n.ends\n",
        "X1 in 0 out\nI2 0 in2 1m\nX2 in2 0 in"));
    expect_op_matches_ngspice47("dup_top_shadowed", duplicate_subckt_deck(
        ".subckt foo a b params: r=1k\nR1 a b {r}\n.ends\n"
        ".subckt foo a b params: r=2k\nR1 a b {r}\n.ends\n"
        ".subckt top a b\n.subckt foo a b params: r=4k\nR1 a b {r}\n.ends\nX1 a b foo\n.ends\n",
        "X1 in 0 top"));
}

// inp_fix_inst_calls_for_numparam() looks the call up with find_subckt(),
// which returns the newest definition of the name. When the bound definition
// has parameters, the X line is rewritten to the newest header's values, each
// replaced by an X assignment of the same name, and nupa_subcktcall() binds
// them by position. So the first body runs with the last header's defaults.
TEST(ParserPsaCompare, DuplicateSubcktCallParametersMatchNgspice47) {
    const std::string r1k = ".subckt foo a b params: r=1k\nR1 a b {r}\n.ends\n";
    const std::string r2k = ".subckt foo a b params: r=2k\nR1 a m {r/2}\nR2 m b {r/2}\n.ends\n";
    const std::string r3k = ".subckt foo a b params: r=3k\nR1 a b {r*3}\n.ends\n";
    const std::string q2k = ".subckt foo a b params: q=2k\nR1 a b {q}\n.ends\n";
    expect_op_matches_ngspice47("dup_param_last_default", duplicate_subckt_deck(r1k + r2k, "X1 in 0 foo"));
    expect_op_matches_ngspice47("dup_param_three", duplicate_subckt_deck(r1k + r2k + r3k, "X1 in 0 foo"));
    expect_op_matches_ngspice47("dup_param_override", duplicate_subckt_deck(r1k + r2k, "X1 in 0 foo r=4k"));
    expect_op_matches_ngspice47("dup_param_other_name", duplicate_subckt_deck(r1k + q2k, "X1 in 0 foo"));
    expect_op_matches_ngspice47("dup_param_dropped", duplicate_subckt_deck(r1k + q2k, "X1 in 0 foo r=4k"));
    expect_op_matches_ngspice47("dup_param_positional", duplicate_subckt_deck(r1k + q2k, "X1 in 0 foo q=5k"));
    expect_op_matches_ngspice47("dup_param_no_keyword", duplicate_subckt_deck(
        ".subckt foo a b r=1k\nR1 a b {r}\n.ends\n.subckt foo a b r=2k\nR1 a b {r}\n.ends\n",
        "X1 in 0 foo"));
    expect_op_matches_ngspice47("dup_param_first_plain", duplicate_subckt_deck(
        ".subckt foo a b\nR1 a b 1k\n.ends\n" + r2k, "X1 in 0 foo"));
    expect_op_matches_ngspice47("dup_param_in_subckt", duplicate_subckt_deck(
        r1k + r2k + ".subckt top a b\nX1 a b foo\n.ends\n", "X1 in 0 top"));
    expect_op_matches_ngspice47("dup_param_nested", duplicate_subckt_deck(
        ".subckt top a b\n" + r1k + r2k + "X1 a b foo\n.ends\n", "X1 in 0 top"));
}

// The calls below end in a numparam error, which ngspice 47 treats as fatal.
// A fatal error detaches the shared library for the rest of the process, so
// each rejection is its own test.

// The last header has no parameters, so the first definition's r gets no value.
TEST(ParserPsaCompare, DuplicateSubcktMissingCallValueIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("dup_too_few", duplicate_subckt_deck(
        ".subckt foo a b params: r=1k\nR1 a b {r}\n.ends\n.subckt foo a b\nR1 a b 2k\n.ends\n",
        "X1 in 0 foo"));
}

// The last header has two parameters for the first definition's one.
TEST(ParserPsaCompare, DuplicateSubcktExtraCallValueIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("dup_too_many", duplicate_subckt_deck(
        ".subckt foo a b params: r=1k\nR1 a b {r}\n.ends\n"
        ".subckt foo a b params: r=2k s=3k\nR1 a b {r+s}\n.ends\n",
        "X1 in 0 foo"));
}

// An X-line m adds m=1 to the last header only (inp_fix_subckt_multiplier).
TEST(ParserPsaCompare, DuplicateSubcktMultiplierIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("dup_m", duplicate_subckt_deck(
        ".subckt foo a b params: r=1k\nR1 a b {r}\n.ends\n"
        ".subckt foo a b params: r=2k\nR1 a b {r}\n.ends\n",
        "X1 in 0 foo m=2"));
}

// The renamed name is not in the add_subckt() list, so its call gets no values.
TEST(ParserPsaCompare, RenamedSubcktWithParametersIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("dup_renamed_params", duplicate_subckt_deck(
        ".subckt foo a b params: r=1k\nR1 a b {r}\n.ends\n"
        ".subckt foo a b params: r=2k\nR1 a b {r}\n.ends\n",
        "X1 in 0 _oo"));
}

// Led_Light_and_IR.lib declares ".Subckt IR A C P tt =200n". ngspice 47
// inp_fix_subckt (inpcom.c) finds each parameter name by scanning back over
// white space from its '=', and inp_remove_ws then drops the white space
// around '='. So "tt =200n", "tt= 200n" and "tt = 200n" all declare a
// three-port subcircuit with tt=200n. The baseline read "tt" as a fourth port
// and "=200n" as a default with an empty name, and "tt = 200n" as three ports.
// tt sets the diode diffusion capacitance, which AC sees; rs sets a DC value.
TEST(ParserPsaCompare, SpacedSubcktDefaultAssignmentsMatchNgspice47) {
    std::string deck = "spaced subcircuit default assignments\n";
    const char* headers[] = {
        ".subckt ir1 a c p tt=200n",
        ".subckt ir2 a c p tt =200n",
        ".subckt ir3 a c p tt= 200n",
        ".subckt ir4 a c p tt = 200n",
        ".subckt ir5 a c p params: tt = 300n rs =2k",
    };
    for (int i = 0; i < 5; ++i) {
        const std::string n = std::to_string(i + 1);
        deck += std::string(headers[i]) + "\nD1 a c dir\nR1 c p " +
                (i == 4 ? "{rs}" : "1k") +
                "\n.model dir d is=1e-14 tt={tt}\n.ends\n";
        deck += "Rs" + n + " in a" + n + " 1k\nX" + n + " a" + n + " k" + n + " 0 ir" + n + "\n";
    }
    deck += "V1 in 0 DC 1 AC 1\n.ac dec 5 1k 10meg\n.end\n";
    expect_ac_matches_ngspice47("spaced_subckt_defaults", deck);
}

// ngspice 47 inp_fix_param_values (inpcom.c:4922) braces the right-hand side
// of an assignment unless it reads as a number, a brace expression, a string
// or a boolean. INP2R/INP2C/INP2L then take "r=", "c=" and "l=" in the value
// position as the device value on the default model (inp2r.c, inp2c.c,
// inp2l.c). Sborka.lib SWeq writes R 1 2 R=if((x==y),Rmin,Rmax): the baseline
// dropped the resistor ("unrecognized value/model") and left net_2 at 0 V.
// X1 has x==y (Rmin), X2 has x!=y (Rmax).
TEST(ParserPsaCompare, UnbracedResistorAssignmentInSubcktMatchesNgspice47) {
    expect_op_matches_ngspice47("unbraced_sweq", R"(unbraced resistor assignment
.SUBCKT SWeq 1 2 PARAMS: x=1 y=1 Rmin=1u Rmax=1T
R 1 2 R=if((x==y),Rmin,Rmax)
.ENDS
X1 net_1 net_2 SWeq PARAMS: x=1 y=1 Rmin=1u Rmax=1T
X2 net_1 net_3 SWeq PARAMS: x=1 y=2 Rmin=1u Rmax=1T
VSTIM stim 0 DC 5
RSTIM stim net_1 1k
R_2 net_2 0 100k
R_3 net_3 0 100k
.op
.end
)");
}

// R, C and L cards written key=identifier, key=expression and key={braced},
// at top level and in a subcircuit, plus a call argument list written with
// spaces, which 47 keeps inside one brace expression. AC checks the C and L
// values as well as R.
TEST(ParserPsaCompare, UnbracedPassiveAssignmentsMatchNgspice47) {
    expect_ac_matches_ngspice47("unbraced_rcl", R"(unbraced passive assignments
.param rv=2k cv=1n lv=1m
.subckt blk a b PARAMS: rs=1k cs=2n ls=3m
R1 a m R=rs
C1 m b C=cs*2
L1 m b L=max(ls,1u)
R2 a b r=rs*2
C2 a b c={cs}
L2 a b inductance=ls
.ends
V1 in 0 DC 1 AC 1
R1 in n1 R=rv
C1 n1 0 C=cv
L1 n1 n2 L=lv*2
R2 n2 0 r=min(rv, 5k)
C3 n2 0 capacitance={cv/2}
R3 n1 0 resistance={rv*10}
X1 n2 n3 blk PARAMS: rs=3k cs=1n ls=2m
R4 n3 0 1k
.ac dec 5 1k 1meg
.end
)");
}

// ngspice 47 reads V and I instance parameters with INPdevParse
// (inp2v.c/inp2i.c), where INPgetTok (inpgtok.c) treats '=' as a separator:
// "DC 5", "DC=5", "DC= 5", "DC =5" and "DC = 5" all set "dc". A leading
// bare number is applied as "dc" after the keywords, so it wins over a later
// DC assignment. Covers top level and a subcircuit with parameters, the
// MC33201 card forms "V4 19 98 DC=5.23" and "I2 50 99 DC=.604M", and a
// unit suffix as in "Vref 50 GND DC=4.8V".
TEST(ParserPsaCompare, SourceDcAssignmentsMatchNgspice47) {
    expect_op_matches_ngspice47("source_dc_assign", R"(source dc assignments
.param vp=1.5 ip=2m
.subckt blk a b PARAMS: vs=2 is=1m
V4 a m DC=5.23
I2 m b DC=.604M
R1 m b 1k
V5 b n DC={vs*2}
I3 n 0 dc = is
R2 n 0 2k
.ends
V1 n1 0 DC=5
R1 n1 0 1k
V2 n2 0 DC = 3
R2 n2 0 1k
V3 n3 0 DC =2
R3 n3 0 1k
V6 n4 0 DC= 4
R4 n4 0 1k
V7 n5 0 dc=4.8V
R5 n5 0 1k
V8 n6 0 DC={vp*2}
R6 n6 0 1k
V9 n7 0 3 DC=5
R7 n7 0 1k
V10 n8 0 DC=5 DC=2
R8 n8 0 1k
I1 0 n9 DC=5m
R9 n9 0 1k
I4 0 n10 DC = ip
R10 n10 0 1k
I5 0 n11 DC =1m
R11 n11 0 1k
X1 n12 0 blk PARAMS: vs=1 is=2m
R12 n12 0 1k
.op
.end
)");
}

// A DC assignment whose value is missing or cannot be evaluated stops
// ngspice 47 with an error on the card instead of giving a 0 V source.
TEST(ParserPsaCompare, UnreadableSourceDcAssignmentIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("dc_assign_empty",
                                 "t\nV1 in 0 DC=\nR1 in 0 1k\n.op\n.end\n");
    expect_rejected_by_ngspice47("dc_assign_undefined",
                                 "t\nV1 in 0 DC=foo\nR1 in 0 1k\n.op\n.end\n");
    expect_rejected_by_ngspice47("dc_assign_isrc_undefined",
                                 "t\nI1 0 in DC = foo\nR1 in 0 1k\n.op\n.end\n");
}

// ngspice 47 numparam has no XOR operator. fetchoperator() (xpressn.c) maps
// '**' to '^', both are power at precedence level 2 (above '*' and '/'),
// formula() evaluates them left to right, and operate() returns
// pow(fabs(x), y). A sign that opens a formula is the level-4 binary minus
// (-2^2 is -4); a '-' after a binary operator negates the number that
// follows it (2*-3^2 is 18). The baseline read '^' as a logical XOR, so
// 12^2 was 0.
TEST(ParserPsaCompare, CaretIsNumparamPowerLikeNgspice47) {
    expect_op_matches_ngspice47("caret_power", R"(caret is power in .param
.param x=3 two=2
.param p0={12^2} p1={2**3} p2={-2^2} p3={2^3^2} p4={2**3**2} p5={(-2)^3}
.param p6={(-8)^(1/3)} p7={2^-2} p8={2*-3^2} p9={-2^0.5} p10={2+-3^2}
.param p11={8^1/3} p12={1+2*3^2-4} p13={x^two} p14={-x^2} p15={(-x)^3}
.param p16={2^(-x)} p17={1-2^2} p18={p0^0.5+p3}
V0 n0 0 {p0}
R0 n0 0 1k
V1 n1 0 {p1}
R1 n1 0 1k
V2 n2 0 {p2}
R2 n2 0 1k
V3 n3 0 {p3}
R3 n3 0 1k
V4 n4 0 {p4}
R4 n4 0 1k
V5 n5 0 {p5}
R5 n5 0 1k
V6 n6 0 {p6}
R6 n6 0 1k
V7 n7 0 {p7}
R7 n7 0 1k
V8 n8 0 {p8}
R8 n8 0 1k
V9 n9 0 {p9}
R9 n9 0 1k
V10 n10 0 {p10}
R10 n10 0 1k
V11 n11 0 {p11}
R11 n11 0 1k
V12 n12 0 {p12}
R12 n12 0 1k
V13 n13 0 {p13}
R13 n13 0 1k
V14 n14 0 {p14}
R14 n14 0 1k
V15 n15 0 {p15}
R15 n15 0 1k
V16 n16 0 {p16}
R16 n16 0 1k
V17 n17 0 {p17}
R17 n17 0 1k
V18 n18 0 {p18}
R18 n18 0 1k
V19 n19 0 {3*two^x}
R19 n19 0 1k
.op
.end
)");
}

// smps_cb.lib BOOSTDCM computes IA={-((VOUT^2)/RL/VIN)*D}. With '^' read as
// XOR, IA was 0, the PWM switch resistor Ri={VAC/IA} was infinite and was
// dropped, and the operating point did not converge. ngspice 47 reads
// VOUT^2 as 144 and solves it. Subcircuits copied from smps_cb.lib; the
// driver is the corpus isolated_driven deck. In PSpice mode ngspice 47 also
// reports the internal nodes and branches of the B sources it makes from the
// E/G VALUE cards, which neospice does not create, so the comparison covers
// the nodes and sources the netlist names.
TEST(ParserPsaCompare, BoostDcmCaretParameterMatchesNgspice47) {
    psa_configuration();
    const auto path = write_deck("boostdcm_caret", R"(BOOSTDCM average model
.SUBCKT PWMDCM 1 2 3 4 5 PARAMS: RI=0.33 L=37.5U FS=50K RL=1 D=0.45 VAP=11 VAC=6 VCP=5 IC=0.8 IA=0.16 IP=0.64 VP=2V
.PARAM TS = {1/FS}
.PARAM KF = {-(D*TS*RI/L)}
Ri 1 3 { VAC/IA }
Gdi 1 3 VALUE= { V(17)*2*IA/D }
Gf 2 3 VALUE = { V(1,3)*2*IP/VAC }
Gdo 2 3 VALUE = { V(17)*2*IP/D }
Ro 2 3 { VCP/IP }
Rvc 5 0 10MEG
Ed 16 0 VALUE = { V(1,4)*KF + V(5) }
Rd 16 0 10MEG
EFm 17 0 VALUE = { V(16)*1/(VP+(VAC*TS*RI/L)) }
RFm 17 0 10MEG
.ENDS PWMDCM
.SUBCKT BOOSTDCM Vin Vout Gnd Control D PARAMS: RI=0.803 L=2.93U RS=90M FS=219K VOUT=12V RL=12 VIN=9.9V MC=1 VR=2
.PARAM D={SQRT(2*L*VOUT*(VOUT/VIN-1)/VIN*FS/RL)}
.PARAM VAP={-VOUT}
.PARAM VAC={-VIN}
.PARAM VCP={-VOUT+VIN}
.PARAM IA={-((VOUT^2)/RL/VIN)*D}
.PARAM IP={-VOUT/RL}
.PARAM IC={-VOUT/RL/(1-D)}
.PARAM VP={-VAC*(1/FS)*RI*(MC-1)/L}
EBD D 0 VALUE = {D}
RL Vin LL {RS}
L LL C {L}
X1 Gnd Vout C Vin Control PWMDCM PARAMS: RI={-RI} L={L} FS={FS} RL={RL} D={D}
+ VAP={VAP} VAC={VAC} VCP={VCP} IC={IC} IA={IA} IP={IP} VP={VP}
.ENDS
VCC vcc_net 0 5
VEE vee_net 0 -5
X1 in_p in_m vcc_net vee_net out_net BOOSTDCM PARAMS: RI=0.803 L=2.93U RS=90M FS=219K VOUT=12V RL=12 VIN=9.9V MC=1 VR=2
VIN in_p 0 DC 0.5
RFB out_net in_m 10k
RIN in_m 0 10k
RLOAD out_net 0 10k
.op
.end
)");
    NgspiceRunner ngspice;
    const auto reference = ngspice.run_dc(path);
    ASSERT_TRUE(reference.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    DCResult expected;
    expected.status = reference.status;
    for (const char* node : {"in_m", "in_p", "out_net", "vcc_net", "vee_net",
                             "x1.c", "x1.ll", "x1.x1.16", "x1.x1.17"})
        expected.node_voltages["v(" + std::string(node) + ")"] = reference.voltage(node);
    for (const char* source : {"vcc", "vee", "vin", "l.x1.l"})
        expected.branch_currents["i(" + std::string(source) + ")"] =
            reference.current(source);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(13u, cmp.signals.size());
    std::filesystem::remove(path);
}

namespace {

// Run one .dc deck through both simulators and compare every signal at every
// sweep point.
void expect_dc_sweep_matches_ngspice47(const std::string& name, const std::string& text) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto& actual = std::get<DCSweepResult>(run.analysis);
    const auto cmp = compare_dc_sweep(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
    std::filesystem::remove(path);
}

// Harris MOV varistor subcircuit copied from movs.lib (corpus case
// movs.lib::V112CA60). BUPTURN and B3 use the C conditional a ? b : c.
const char* kV112ca60 = R"(.SUBCKT V112CA60 1 7
LIN 1 2 5.00E-009H
B1 5 0 V = (ABS(V(2)-V(3)))*9.42E-003
BUPTURN 100 0 V = ABS(I(VC)) < 8.80E+003 ? 23 : 23 - ((ABS(I(VC))/8.80E+003)-1)^2
B2 6 0 V = 1E-32 * (V(5)^V(100))
B3 2 3 I = V(2,3) > 0 ? V(6) : -1 * V(6)
ROFF 2 3 1G
C1 2 3 2.20E-009
RON 3 4 1.48E-002
VC 4 7
.ENDS
)";

} // namespace

// ngspice 47 B-source grammar (spicelib/parser/inpptree-parser.y) has
// exp '?' exp ':' exp, %right and below TOK_OR, built as ternary_fcn
// (PT_TERN). The baseline parser stopped before '?', reported "unexpected
// character '?'" and dropped BUPTURN and B3, so the varistor had no
// conduction path and the operating point did not converge. ngspice 47
// solves it with v(x1.100) = 23.
TEST(ParserPsaCompare, BsourceTernaryVaristorOpMatchesNgspice47) {
    expect_op_matches_ngspice47("ternary_mov_op", std::string("varistor .op\n") +
                                                      kV112ca60 + R"(X1 net_1 net_7 V112CA60
VSTIM stim 0 DC 5
RSTIM stim net_1 1k
R_7 net_7 0 100k
.op
.end
)");
}

// The DC sweep drives V(2,3) through zero, so B3 switches between its two
// branches, and up to the varistor knee, where V(6) and its Jacobian through
// the selected branch carry the current.
TEST(ParserPsaCompare, BsourceTernaryVaristorSweepMatchesNgspice47) {
    expect_dc_sweep_matches_ngspice47("ternary_mov_dc", std::string("varistor .dc\n") +
                                                            kV112ca60 + R"(X1 net_1 0 V112CA60
VSTIM stim 0 DC 0
RSTIM stim net_1 10
.dc VSTIM -300 300 25
.end
)");
}

// Chained conditionals in the else operand group to the right, a conditional
// in the middle operand needs no parentheses, the condition takes a whole
// relational and logical expression, and a conditional may be a function
// argument or a parenthesised factor.
TEST(ParserPsaCompare, BsourceNestedTernaryMatchesNgspice47) {
    expect_dc_sweep_matches_ngspice47("ternary_nested_dc", R"(nested conditionals
VA a 0 DC 0
RA a 0 1k
B1 o1 0 V = V(a) > 2 ? 3 : V(a) > 1 ? 2 : V(a) > 0 ? 1 : 0
R1 o1 0 1k
B2 o2 0 V = V(a) > 0 ? V(a) > 1.5 ? 5 : 6 : 7
R2 o2 0 1k
B3 o3 0 V = V(a) > -1 & V(a) < 1 ? 10*V(a) : -V(a)*V(a)
R3 o3 0 1k
B4 o4 0 V = 1 + max(V(a) > 0 ? V(a)*V(a) : 0, 0.5) * (V(a) < 0 ? 2 : 3)
R4 o4 0 1k
B5 o5 0 I = V(o5) > 1 ? V(o5)*V(o5) : V(o5)
R5 o5 a 1k
.dc VA -3 3 0.25
.end
)");
}

// ngspice 47 numparam (frontend/numparam/xpressn.c fetchoperator) gives '?'
// level 9 and ':' level 8, above OR, and formula() selects the middle
// operand when the condition is non-zero. The baseline numparam parser had
// no '?' at all.
TEST(ParserPsaCompare, NumparamTernaryMatchesNgspice47) {
    expect_op_matches_ngspice47("ternary_param", R"(numparam conditionals
.param a=2 b=1
.param p0={a>b?1:2} p1={a<b?1:2} p2={a<b ? 1 : b>0 ? 3 : 4}
.param p3={a<b ? 1 : b<0 ? 3 : 4} p4={1+(a==2?10:20)*2} p5={max(a>b?5:6, 1)}
.param p6={a>1 & b>1 ? 7 : 8} p7={a-b ? a*b : a+b}
.subckt sub o PARAMS: k=1
V1 o 0 {k>0 ? k*2 : 0-k}
R1 o 0 1k
.ends
V0 n0 0 {p0}
R0 n0 0 1k
V1 n1 0 {p1}
R1 n1 0 1k
V2 n2 0 {p2}
R2 n2 0 1k
V3 n3 0 {p3}
R3 n3 0 1k
V4 n4 0 {p4}
R4 n4 0 1k
V5 n5 0 {p5}
R5 n5 0 1k
V6 n6 0 {p6}
R6 n6 0 1k
V7 n7 0 {p7}
R7 n7 0 1k
X1 s1 sub PARAMS: k=3
X2 s2 sub PARAMS: k=-4
.op
.end
)");
}

// PSpice mode predefines TEMP, VT and GMIN (ngspice 47 inpcompat.c:687-693),
// and repeats TEMP and VT inside every .subckt (inpcompat.c:720-726).
// inp_fix_temper_in_param (inpcom.c:8018) turns TEMP, VT and every .param
// built on them into functions of TEMPER, so B sources follow the simulation
// temperature. The baseline had none of the names and evaluated them as 0.
// The quoted value shares its .param line with a plain parameter, which must
// stay a parameter. The spaced "VT = 2.5" is the switch model's own
// threshold, not a use of the predefined VT.
TEST(ParserPsaCompare, PspicePredefinedTempVtGminMatchNgspice47) {
    expect_op_matches_ngspice47("ps_predefined", R"(predefined parameters at a fixed temperature
.temp 85
.param kq='Temp+1' a=3
.model SW1 SW(VT = 2.5 VH=0.1 RON=1 ROFF=1MEG)
.subckt pair o
.param kb={VT*a}
B1 o 0 V={kb*1000 + gmin*1e12}
R1 o 0 1k
.ends
X1 n1 pair
B2 n2 0 V={kq*2}
R2 n2 0 1k
V3 n3 0 4
S1 n4 0 n3 0 SW1
R4 n3 n4 1k
V6 n6 0 {a}
R6 n6 0 1k
.op
.end
)");
}

// A .dc TEMP sweep re-evaluates the functions at every point, so TEMP and VT
// cannot be constants fixed when the deck is read. Each subcircuit body,
// nested ones included, gets its own TEMP and VT; a top-level parameter
// built on TEMP chains through a second one. The nested B source is a
// current source, which has no branch current to name.
TEST(ParserPsaCompare, PspicePredefinedTempVtFollowTemperatureSweep) {
    expect_dc_sweep_matches_ngspice47("ps_predefined_dc", R"(predefined temp sweep
.param kt={1+0.01*(TEMP-25)}
.param kv={VT*kt}
.subckt cell o
.param kc={2*Temp+1}
.subckt inner o
B1 0 o I={(VT*1000+TEMP)*1m}
R1 o 0 1k
.ends
X1 a inner
B2 o 0 V={kc+v(a)+gmin*1e12}
R2 o 0 1k
.ends
B3 n3 0 V={kt*kv*1000}
R3 n3 0 1k
X5 n5 cell
V1 n1 0 1
.dc temp -15 75 15
.end
)");
}

// Model parameters taken from .param values built on TEMP and VT become
// TEMPER expressions that the model evaluates at the circuit temperature
// (inp_temper_compat, inpcom.c:7463). AC at 60 C checks VJ, FC and M
// through the depletion capacitance.
TEST(ParserPsaCompare, PspicePredefinedParamsInModelCardMatchNgspice47) {
    expect_ac_matches_ngspice47("ps_predefined_model", R"(diode model from predefined parameters
.temp 60
.param vj0={0.7*(1-0.002*(TEMP-27))}
.param fc0={0.4+VT}
.MODEL DDS D(CJO=450p VJ={vj0} FC={fc0} M={0.3+0.001*TEMP})
V1 in 0 DC 2 AC 1
R1 in k 10k
D1 0 k DDS
.ac dec 5 1k 100meg
.end
)");
}

// In ps mode the VT that 47 defines in each subcircuit body names TEMPER, so
// inp_fix_temper_in_param turns it into a function and replaces {VT} on the
// .model line with the thermal voltage, although the body defines its own
// .param VT (relay-custom.lib RLY_SIG1NO). The switch threshold then follows
// the .dc TEMP sweep through inp_evaluate_temper, and the 28 mV control
// turns the switch off between 50 C and 75 C. The baseline refused the SW
// card ("temperature expressions for this model type are not implemented").
TEST(ParserPsaCompare, PspicePredefinedVtOnSubcircuitSwitchModelFollowsTemperature) {
    expect_dc_sweep_matches_ngspice47("ps_predefined_vt_switch", R"(predefined vt on a switch model
X1 a b c rel
V1 c 0 0.028
V2 a 0 1
R1 a b 1k
.subckt rel a b c VON=0.7 VOFF=0.3
.param VT=(VON+VOFF)/2
S1 b 0 c 0 swx
.model swx sw(ron=1 roff=1meg vt={VT} vh=0)
.ends
.dc temp 0 100 25
.end
)");
}

namespace {

// ngspice 47 stops while it translates the subcircuit and names the card.
// neospice must stop too, and give the same reason.
void expect_subckt_poly_rejected_by_ngspice47(const std::string& name,
                                              const std::string& text) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    std::string reason;
    bool rejected = false;
    try {
        ngspice.load(path);
        reason = ngspice.diagnostics();
        ngspice.command("run");
        rejected = !ngspice.read_dc().status.converged;
    } catch (const std::exception& e) {
        rejected = true;
        reason += e.what();
    }
    EXPECT_TRUE(rejected) << name;
    EXPECT_NE(reason.find("no left paren after POLY"), std::string::npos)
        << name << ": " << reason;
    Simulator sim;
    sim.set_pspice_compat(true);
    try {
        sim.parse(text);
        ADD_FAILURE() << name << ": neospice accepted the card";
    } catch (const std::exception& e) {
        EXPECT_NE(std::string(e.what()).find("no left paren after POLY"),
                  std::string::npos) << name << ": " << e.what();
    }
    std::filesystem::remove(path);
}

} // namespace

// SPICE2 POLY cards with a bare count and no parentheses (harris.lib,
// harhip.lib). Inside a subcircuit, ngspice 47 translate() (subckt.c) looks
// for a '(' after "poly" with get_l_paren and stops the run with
// "no left paren after POLY" when the card has none. neospice read the count
// as the first control name ("x1.2") and simulated without the source.
TEST(ParserPsaCompare, SubcktBarePolyCountIsRejectedLikeNgspice47) {
    expect_subckt_poly_rejected_by_ngspice47("subckt_bare_poly_e", R"(bare poly count in a subcircuit E card
.subckt amp in out
rin in m 1k
rm m 0 1k
e1 out 0 poly 2 in 0 m 0 0 1 0.5
rl out 0 1k
.ends
V1 a 0 1
X1 a b amp
R1 b 0 1k
.op
.end
)");
    expect_subckt_poly_rejected_by_ngspice47("subckt_bare_poly_f", R"(bare poly count in a subcircuit F card
.subckt mir in out
vs1 in m 0
rm m 0 1k
vs2 in n 0
rn n 0 2k
f1 out 0 poly 2 vs1 vs2 0 1 2
rl out 0 1k
.ends
V1 a 0 1
X1 a b mir
R1 b 0 1k
.op
.end
)");
}

// At the top level, ngspice 47 translates POLY cards with ENHtranslate_poly
// (xspice/enh/enhtrans.c). get_poly_dimension takes atoi() of the token after
// "poly", read with MIFgettok, which treats parentheses as whitespace, so the
// bare count is the dimension there. neospice read it as a control node.
TEST(ParserPsaCompare, TopLevelBarePolyCountMatchesNgspice47) {
    expect_op_matches_ngspice47("top_bare_poly", R"(bare poly count at the top level
V1 a 0 1
V2 b 0 0.5
R1 a 0 1k
R2 b 0 1k
e1 eo 0 poly 2 a 0 b 0 0.1 1 0.5 0.2 0.3
re eo 0 1k
g1 0 go poly 2 a 0 b 0 0 1e-3 2e-3 0 5e-4
rg go 0 1k
vs1 a c 0
rc c 0 2k
vs2 b d 0
rd d 0 3k
f1 0 fo poly 2 vs1 vs2 0 1 2
rf fo 0 1k
h1 ho 0 poly 2 vs1 vs2 0.1 1000 500 2e5
rh ho 0 1k
.op
.end
)");
}

// The parenthesised POLY(2) form of the same cards inside a subcircuit is
// translated by ngspice 47 and must match it.
TEST(ParserPsaCompare, SubcktParenthesisedPolyMatchesNgspice47) {
    expect_op_matches_ngspice47("subckt_poly_paren", R"(poly(2) cards in a subcircuit
.subckt blk a b eo fo
e1 eo 0 poly(2) a 0 b 0 0.1 1 0.5 0.2 0.3
re eo 0 1k
vs1 a c 0
rc c 0 2k
vs2 b d 0
rd d 0 3k
f1 0 fo poly(2) vs1 vs2 0 1 2
rf fo 0 1k
.ends
V1 a 0 1
V2 b 0 0.5
R1 a 0 1k
R2 b 0 1k
X1 a b eo fo blk
.op
.end
)");
}

// ngspice 47 reads POLY coefficients with MIFgettok (xspice/enh/enhtrans.c
// two2three_translate), which treats ',' as a delimiter like whitespace
// (xspice/mif/mifutil.c). "2.5M,-2.0M,-2.0M" (OpAmp_AD.lib, AD9617/AD9618)
// is therefore three coefficients. neospice parsed the whole token as one
// number and kept only the constant term.
TEST(ParserPsaCompare, TopLevelCommaPolyCoefficientsMatchNgspice47) {
    expect_op_matches_ngspice47("top_poly_comma", R"(comma-separated poly coefficients at the top level
V1 a 0 1
V2 b 0 0.5
R1 a 0 1k
R2 b 0 1k
e1 eo 0 poly(2) a 0 b 0 0.1,1,0.5,0.2,0.3
re eo 0 1k
g1 0 go poly(2) a 0 b 0 0,1e-3 2e-3,0 5e-4
rg go 0 1k
vs1 a c 0
rc c 0 2k
vs2 b d 0
rd d 0 3k
f1 0 fo poly(2) vs1 vs2 0 , 1 , 2
rf fo 0 1k
h1 ho 0 poly(2) vs1 vs2 0.1,1000,500,2e5
rh ho 0 1k
.op
.end
)");
}

// The same comma-separated coefficients inside a subcircuit, in the form the
// ADI macromodels use (GM1 12 9 POLY(2) 0 5 0 6 2.5M,-2.0M,-2.0M).
TEST(ParserPsaCompare, SubcktCommaPolyCoefficientsMatchNgspice47) {
    expect_op_matches_ngspice47("subckt_poly_comma", R"(comma-separated poly coefficients in a subcircuit
.subckt blk a b eo go fo ho
e1 eo 0 poly(2) a 0 b 0 0.1,1,0.5,0.2,0.3
re eo 0 1k
gm1 0 go poly(2) 0 a 0 b 2.5M,-2.0M,-2.0M
rg go 0 1k
vs1 a c 0
rc c 0 2k
vs2 b d 0
rd d 0 3k
f1 0 fo poly(2) vs1 vs2 0,1,2
rf fo 0 1k
h1 ho 0 poly(2) vs1 vs2 0.1,1000 500,2e5
rh ho 0 1k
.ends
V1 a 0 1
V2 b 0 0.5
R1 a 0 1k
R2 b 0 1k
X1 a b eo go fo ho blk
.op
.end
)");
}

// SPICE2G6 one-dimensional polynomials without the POLY keyword. ngspice 47
// inp_poly_2g6_compat (inpcom.c:9793) inserts "poly(1)" as the fourth token
// of an E, F, G or H card when more tokens follow the controls and the gain,
// unless the next one starts with "ic=" or "m=". The baseline read the F and
// H cards as linear and dropped every coefficient after the first, so
// "h1 h 0 vs -.8 93.3 5" gave V(h) = -0.8 * I(vs) instead of
// -0.8 + 93.3 * I(vs) + 5 * I(vs)^2.
TEST(ParserPsaCompare, ImplicitPolyControlledSourcesMatchNgspice47) {
    expect_op_matches_ngspice47("implicit_poly", R"(implicit one-dimensional poly sources
.subckt blk a h f e g f2
vs2 a c 0
rc c 0 2k
h1 h 0 vs2 0.2 -40 3e3
rh h 0 1k
f1 f 0 vs2 -0.05 1.5 20
rf f 0 1k
e1 e 0 a 0 0.3 0.7 -0.1 0.02
re e 0 1k
g1 g 0 a 0 {0.5m} 1m 0.25m
rg g 0 1k
f2 f2 0 vs2 {2*1.5} 0.5
rf2 f2 0 1k
.ends
v1 a 0 2
r1 a 0 1k
vs a b 0
rb b 0 1k
h1 h 0 vs -.8 93.3 5
rh h 0 1k
f1 f 0 vs 0.1 2 3
rf f 0 1k
e1 e 0 a 0 1 2 0.5
re e 0 1k
g1 g 0 a 0 1m 2m 3m
rg g 0 1k
f4 f4 0 vs 2 m=3
rf4 f4 0 1k
g4 g4 0 a 0 1m m=2
rg4 g4 0 1k
x1 a xh xf xe xg xf2 blk
.op
.end
)");
}

// Sborka.lib 4N40 (Bordodynovs Electronics Lib), the corpus case of the
// defect: H1 2 0 VLED -.8 93.3 is V(2) = -0.8 + 93.3 * I(VLED). First the
// source alone behind the LED, then the complete optocoupler in the corpus
// fixture's harness.
TEST(ParserPsaCompare, OptocouplerImplicitPolyCcvsMatchesNgspice47) {
    expect_op_matches_ngspice47("opto_h_equation", R"(4N40 H-source equation
.SUBCKT LEDH 17 18 2
.MODEL DLED D (IS=140P RS=520M N=2.63 BV=6 IBV=10U
+ CJO=50P VJ=.75 M=.333 TT=432N)
H1 2 0 VLED -.8 93.3
VLED 17 16 0
D1 16 18 DLED
.ENDS LEDH
VIN in 0 1.4
X1 in 0 out LEDH
RLOAD out 0 10k
.op
.end
)");
    expect_op_matches_ngspice47("opto_4n40", R"(Test subcircuit 4N40
.SUBCKT 4N40 17 18 1 3 2
* TERMINALS: LA LC A K G
QP 6 4 1 POUT; OFF
QN 4 6 5 NOUT; OFF
RF 6 4 16MEG
RR 1 4 10.6MEG
RGK 6 5 5.62K
RG 2 6 92.3
RK 3 5 .233
DF 6 4 ZF
DR 1 4 ZR
DGK 6 5 ZGK
.MODEL ZF D (IS=.12F IBV=5U BV=400 RS=2.4MEG)
.MODEL ZR D (IS=.12F IBV=5U BV=533)
.MODEL ZGK D (IS=.12F IBV=5U BV=6)
.MODEL POUT PNP (IS=120F BF=1 CJE=1.34P)
.MODEL NOUT NPN (IS=120F BF=100 RC=.933
+ CJE=1.34P CJC=268F TF=14.47U TR=637U)
.MODEL DLED D (IS=140P RS=520M N=2.63 BV=6 IBV=10U
+ CJO=50P VJ=.75 M=.333 TT=432N)
H1 2 0 VLED -.8 93.3
VLED 17 16 0
D1 16 18 DLED
.ENDS 4N40
VCC vcc_net 0 5
VEE vee_net 0 -5
X1 in_p in_m vcc_net vee_net out_net 4N40
VIN in_p 0 DC 0.5
RFB out_net in_m 10k
RIN in_m 0 10k
RLOAD out_net 0 10k
.op
.end
)");
}

// The inp_poly_2g6_compat walk stops the run with "not enough parameters"
// when an E or G card ends before its gain, or an F or H card ends before
// its gain or controlling source, wherever the card is used. A card in a
// subcircuit that nothing instantiates is already commented out
// (comment_out_unused_subckt_models), so 47 runs that deck.
TEST(ParserPsaCompare, ShortControlledSourceIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("short_e",
                                 "t\nv1 a 0 1\nr1 a 0 1k\ne1 b 0 a 0\nrb b 0 1k\n.op\n.end\n");
    expect_rejected_by_ngspice47("short_g",
                                 "t\nv1 a 0 1\nr1 a 0 1k\ng1 b 0 a\nrb b 0 1k\n.op\n.end\n");
    expect_rejected_by_ngspice47(
        "short_f", "t\nv1 a 0 1\nvs a c 0\nr1 c 0 1k\nf1 b 0 vs\nrb b 0 1k\n.op\n.end\n");
    expect_rejected_by_ngspice47(
        "short_h_subckt",
        "t\nv1 a 0 1\nvs a c 0\nr1 c 0 1k\n.subckt s o\nh1 o 0\nr o 0 1k\n.ends\n"
        "x1 a s\n.op\n.end\n");
    expect_op_matches_ngspice47(
        "short_h_unused_subckt",
        "t\nv1 a 0 1\nvs a c 0\nr1 c 0 1k\n.subckt s o\nh1 o 0\nr o 0 1k\n.ends\n"
        ".op\n.end\n");
}

namespace {

// ngspice 47 inp_compat (frontend/inpcom.c:6203-6330, G at 6530-6640) lowers
// an E or G TABLE card NAME into the nodes NAME_int1 and NAME_int2, a B source
// bNAME and an XSPICE pwl instance aNAME. neospice evaluates the card as one
// device, so these vectors have no counterpart. They are removed from the
// reference; every other 47 vector must be published by neospice and match.
void drop_table_lowering(DCResult& dc, const std::vector<std::string>& tables) {
    for (const auto& table : tables) {
        const size_t dot = table.rfind('.');
        const std::string prefix = dot == std::string::npos ? "" : table.substr(0, dot + 1);
        const std::string local = table.substr(prefix.size());
        EXPECT_EQ(dc.node_voltages.erase("v(" + table + "_int1)"), 1u) << table;
        dc.node_voltages.erase("v(" + table + "_int2)");
        for (const char* kind : {"b", "a"}) {
            const std::string device = prefix.empty()
                ? std::string(kind) + local
                : std::string(kind) + "." + prefix + kind + local;
            dc.branch_currents.erase("i(" + device + ")");
        }
    }
}

void expect_table_op_matches_ngspice47(const std::string& name, const std::string& text,
                                       const std::vector<std::string>& tables) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << name << ": " << ngspice.diagnostics();
    drop_table_lowering(expected, tables);
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged) << name;
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << name << ": " << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size()) << name;
    std::filesystem::remove(path);
}

// Compare the named signals of a corpus fixture with ngspice 47.
void expect_op_signals_match_ngspice47(const std::string& name, const std::string& text,
                                       const std::vector<std::string>& signals) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << name << ": " << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged) << name;
    DCResult want, got;
    want.status = expected.status;
    got.status = actual.status;
    for (const auto& signal : signals) {
        const bool voltage = signal.starts_with("v(");
        const auto& from = voltage ? expected.node_voltages : expected.branch_currents;
        const auto& to = voltage ? actual.node_voltages : actual.branch_currents;
        ASSERT_TRUE(from.contains(signal)) << name << ": ngspice 47 has no " << signal;
        ASSERT_TRUE(to.contains(signal)) << name << ": neospice has no " << signal;
        (voltage ? want.node_voltages : want.branch_currents)[signal] = from.at(signal);
        (voltage ? got.node_voltages : got.branch_currents)[signal] = to.at(signal);
    }
    const auto cmp = compare_dc(want, got, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << name << ": " << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signals.size(), cmp.signals.size()) << name;
    std::filesystem::remove(path);
}

std::string table_forms_deck(const std::string& bias) {
    return "E and G TABLE control and point forms\n"
           "V1 a 0 " + bias + "\n" + R"(R1 a 0 1k
Vid a b 0
Rb b 0 2k
* control continued onto the next line and glued to its points (Laser.lib)
E1 e1 0 TABLE {if(I(Vid)<0.2m,(2*V(a)),
+ (3*V(a)-0.1))}(0,0)(100,100)
Re1 e1 0 1k
* control, '=' and points in one token (Sborka.lib VCVS_LIMIT_1)
E2 e2 0 TABLE {ABS(V(a,0))}=(0.0,0.018)(1.8,0.095)(9,0.43)(64.9,4.0)
Re2 e2 0 1k
G1 0 g1 TABLE {V(a)*2}(0,0)(10,1m)
Rg1 g1 0 1k
G2 0 g2 TABLE {ABS(V(a,0))}=(0,0)(1,2m)
Rg2 g2 0 1k
* the keyword glued to '=' or to the control
E3 e3 0 TABLE={V(a)*3} (0,0) (2,4)
Re3 e3 0 1k
E4 e4 0 TABLE{V(a)*3}=(0,0)(2,4)
Re4 e4 0 1k
G3 0 g3 TABLE={V(a)*3} ((0,0)(2,4m))
Rg3 g3 0 1k
G4 0 g4 TABLE{V(a)*3}((0,0)(2,4m))
Rg4 g4 0 1k
* the same cards separated by whitespace, and the points continued
E5 e5 0 TABLE { V(a)*3 } =
+ (0,0)
+ (2,4)
Re5 e5 0 1k
G5 0 g5 TABLE { V(a)*3 } = ( (0,0) (2,4m) )
Rg5 g5 0 1k
.subckt blk a o1 o2 o3
E1 o1 0 TABLE={V(a)*3} (0,0) (2,4)
R1 o1 0 1k
G2 0 o2 TABLE{V(a)*3}((0,0)(2,4m))
R2 o2 0 1k
E3 o3 0 TABLE {ABS(V(a))}=(0,0.01)(5,0.5)
R3 o3 0 1k
.ends
X1 a x1 x2 x3 blk
.op
.end
)";
}

} // namespace

// ngspice 47 reads an E or G TABLE card as one statement: it takes the
// balanced {...} after the keyword with gettok_char and reads the points from
// the rest, whatever the whitespace (inpcom.c:6250-6317). neospice skipped a
// card whose control and points were one token ("TABLE VCVS requires control
// expression and table points") and did not recognise "TABLE=". Several bias
// points cover both if() branches, ABS() of a negative control, and points
// below, inside and above each table.
TEST(ParserPsaCompare, TableControlAndPointFormsMatchNgspice47) {
    const std::vector<std::string> tables = {"e1", "e2", "g1", "g2", "e3", "e4", "g3",
                                             "g4", "e5", "g5", "x1.e1", "x1.g2", "x1.e3"};
    for (const char* bias : {"-0.6", "0.1", "0.7", "1.5"})
        expect_table_op_matches_ngspice47(std::string("table_forms_") + bias,
                                          table_forms_deck(bias), tables);
}

// A control with nested parameter braces (smps_cb.lib BOOSTCM:
// "{ ((V(CONTROL)-I(VLM)*{RI})*{FS})/(...) }"). 47 takes the outermost group;
// in PSpice mode rem_double_braces (inpcompat.c) has already made the inner
// braces parentheses. neospice cut the control at the first '}' ("missing
// closing parenthesis"), and the G card ignored .param names.
TEST(ParserPsaCompare, TableNestedBraceControlMatchesNgspice47) {
    expect_table_op_matches_ngspice47("table_nested_subckt", R"(nested braces in a subcircuit
.subckt blk c o go PARAMS: RI=100 FS=2 MC=1.5
EDON o 0 TABLE { ((V(c)-0.1*{RI}/100)*{FS})/({MC}+0.5*{RI}/100) }
+ ( (10m,10m) (.999,.999) )
Ro o 0 1k
GD 0 go TABLE { V(c)*{FS} } ( (0,0) (10,1m) )
Rgo go 0 1k
.ends
V1 a 0 0.6
R1 a 0 1k
X1 a o go blk PARAMS: RI=50 FS=1.5 MC=2
.op
.end
)", {"x1.edon", "x1.gd"});
    expect_table_op_matches_ngspice47("table_nested_top", R"(nested braces at the top level
.param K=2 G0=1m
V1 a 0 0.7
R1 a 0 1k
E1 e 0 TABLE {V(a)*{K}} = (0,0) (4,8)
Re e 0 1k
G1 0 g TABLE {V(a)*{K}+{G0}} (0,0) (4,1m)
Rg g 0 1k
.op
.end
)", {"e1", "g1"});
}

// 47 stops the run with "bad syntax" when the card has no '{' or the control
// braces do not balance. A rejection detaches the shared library, so each
// case is its own test (ctest runs every test in its own process).
TEST(ParserPsaCompare, TableWithoutBracedControlIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47(
        "table_no_brace", "t\nV1 a 0 0.7\nR1 a 0 1k\nE1 e 0 TABLE V(a) (0,0) (2,4)\n"
                          "Re e 0 1k\n.op\n.end\n");
}

TEST(ParserPsaCompare, TableWithUnbalancedControlIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47(
        "table_unbalanced", "t\nV1 a 0 0.7\nR1 a 0 1k\nG1 0 g TABLE {V(a)*{2} (0,0) (2,4m)\n"
                            "Rg g 0 1k\n.op\n.end\n");
}

// The corpus fixtures of the defect. Laser.lib stm81004 glues its continued
// if() control to the points; neospice dropped Eop and gave v(out_net) = 0.094
// against 2.498. smps_cb.lib BOOSTCM has the nested-brace control; neospice
// failed to converge. Sborka.lib OPA192 uses VCVS_LIMIT_1/2, whose cards are
// one glued token; neospice dropped both and failed to converge.
TEST(ParserPsaCompare, TableCorpusFixturesMatchNgspice47) {
    expect_op_signals_match_ngspice47("table_stm81004", R"(Test subcircuit stm81004
.SUBCKT stm81004 PDC PDA LDC LDA OP
*  stm81004 from Siemens   * I-Team@Nikkel  12/23/00
Dld LDA I dlaser
Vid I LDC
Eop op 0 TABLE {if(I(Vid)<20m,(2.00E-03*I(Vid)+0),
+ (3.00E-02*I(Vid)-0.00059974))}(0,0)(100,100)
Rdummy op 0 1k
Gopd PDC PDA TABLE {V(op)} (0,0) (0.5m,550u)
Dpd PDA PDC pdetec
.model dlaser D  IS=300.25E-9 N=3.5824 RS=3.10024 IKF=7.8269 ISR=100.00E-12 BV=2 IBV=10u
.model pdetec D CJO=5p BV=10 IBV=10u ISR=4.0E-10
.ends
VCC vcc_net 0 5
VEE vee_net 0 -5
X1 in_p in_m vcc_net vee_net out_net stm81004
VIN in_p 0 DC 0.5
RFB out_net in_m 10k
RIN in_m 0 10k
RLOAD out_net 0 10k
.op
.end
)", {"v(out_net)", "i(vcc)"});
    expect_op_signals_match_ngspice47("table_boostcm", R"(Test subcircuit BOOSTCM
.SUBCKT BOOSTCM CONTROL IN OUT GND PARAMS: RI=100 FS=200k MC=1.5 L=2.5u RS=.02
GC IN GND VALUE = { I(VLM) }
ELM OUT1 GND VALUE = { -(V(DON)*V(GND,IN)+V(DOFF)*V(B,IN)) }
RM OUT1 5 {RS}
LM 5 8 {L}
VLM 8 GND
GB GND B VALUE = { V(DOFF)*I(VLM)/(V(DON)+V(DOFF)) }
D5 B OUT DBREAK
VCLP VC 0 9M
D2 VC DOFF DBREAK
D3 DOFF 6 DBREAK
R4 DOFF 7 10
EDOFFM 6 GND VALUE = { 1-V(DON)-9M }
EDOFF 7 GND VALUE = { 2*I(VLM)*{L}/({1/FS}*V(IN)*(V(DON)))-V(DON) }
EDON  DON GND TABLE { ((V(CONTROL)-I(VLM)*{RI})*{FS})/({MC}+((0.5*{RI}*V(IN))/{L})) }
+ ( (10m,10m) (.999,.999) )
.MODEL DBREAK D (TT=1N CJO=10P N=0.01)
.ENDS
VEE vee_net 0 -5
X1 net_control in_p out_net 0 BOOSTCM PARAMS: RI=100 FS=200k MC=1.5 L=2.5u RS=.02
VIN in_p 0 DC 0.5
RLOAD out_net 0 10k
R_control net_control 0 100k
.op
.end
)", {"v(x1.don)", "i(vin)"});
    expect_op_signals_match_ngspice47("table_opa192", std::string(R"(Test subcircuit OPA192
.include ")") + TEST_CIRCUITS_DIR + R"(/sborka_opa192.lib"
VCC vcc_net 0 5
VEE vee_net 0 -5
X1 in_p in_m vcc_net vee_net out_net OPA192
VIN in_p 0 DC 0.5
RFB out_net in_m 10k
RIN in_m 0 10k
RLOAD out_net 0 10k
.op
.end
)", {"v(out_net)", "v(in_m)", "v(x1.22)", "v(x1.23)", "i(vin)"});
}

// ngspice 47 translate() renames the controlling source of a subcircuit W
// with translate_inst_name, since numdevs() counts one source for W
// (frontend/subckt.c, "2 lines here added to fix w bug"). INP2W reads the
// nodes and the source with INPgetNetTok, so '(', ')' and ',' separate them.
// neospice left the name unprefixed, missed the flattened x1.vs and dropped
// the switch with a warning. Each control source is defined after its W line.
// The switches are well past It +/- Ih, on (Wt, X1, X3) and off (X2.W2).
TEST(ParserPsaCompare, SubcircuitCurrentSwitchControlMatchesNgspice47) {
    expect_op_matches_ngspice47("w_control_hierarchy", R"(W control source in subcircuits
.model sw CSW(Ron=1 Roff=1meg It=1m Ih=0.2m)
V1 a 0 5
R1 a c 1k
Wt c 0 Vt sw
Rp a p 1k
Wp (p,0) (Vt) sw
Vt a t 0
Rt t 0 1k
.subckt one in out
W1 (out,0) (Vs) sw
Ro in out 1k
Vs in m 0
Rm m 0 2k
.ends
.subckt two in out
X1 in out one
Rq in q 1k
W2 q 0 Vk sw
Vk in k 0
Rk k 0 10k
.ends
.subckt three in out
X2 in out two
Rr in r 1k
W3 r 0 Vr sw
Vr in rr 0
Rrr rr 0 1k
.ends
X1 a o1 one
X2 a o2 two
X3 a o3 three
Rl1 o1 0 1meg
Rl2 o2 0 1meg
Rl3 o3 0 1meg
.op
.end
)");
}

// The corpus fixture of the defect (Bordodynovs ScrB.sub SCRB): neospice
// dropped WSCR and gave v(net_g) = 1e-39 against 47's 4.18 mV.
TEST(ParserPsaCompare, ScrbCurrentSwitchFixtureMatchesNgspice47) {
    expect_op_matches_ngspice47("w_scrb", R"(Test subcircuit SCRB
.subckt SCRB A G C
D1 n1 G D
WSCR A n1 V1 Iswitch
V1 G C 0
.model D D
.model Iswitch CSW(Ron=0.1 Roff=1MEG It=1m)
.ends
X1 in_p net_g net_c SCRB
VIN in_p 0 DC 0.5
R_g net_g 0 100k
R_c net_c 0 100k
.op
.end
)");
}

// CSWsetup stops the run with "unknown controlling source" when no device of
// that name owns a branch. neospice dropped the switch with a warning and
// solved the rest. A rejection detaches the shared library, so each case is
// its own test.
TEST(ParserPsaCompare, CurrentSwitchUnknownControlIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47(
        "w_unknown_top", "t\n.model sw CSW(It=1m)\nV1 a 0 1\nR1 a b 1k\n"
                         "W1 b 0 Vnone sw\n.op\n.end\n");
}

// The control is resolved in the instance's scope: a top-level V1 does not
// satisfy x1.v1.
TEST(ParserPsaCompare, CurrentSwitchTopLevelControlInSubcircuitIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47(
        "w_unknown_subckt", "t\n.model sw CSW(It=1m)\nV1 a 0 1\nR1 a b 1k\n"
                            ".subckt s p\nW1 p 0 V1 sw\n.ends\nX1 b s\n.op\n.end\n");
}

// A resistor owns no branch, so it is not a controlling source in 47.
TEST(ParserPsaCompare, CurrentSwitchResistorControlIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47(
        "w_resistor_control", "t\n.model sw CSW(It=1m)\nV1 a 0 1\nR1 a b 1k\n"
                              "W1 b 0 R1 sw\n.op\n.end\n");
}

// ngspice 47 create_model (inpgmod.c) looks each .model keyword up in the
// model table first and then in the instance table. A settable instance
// parameter becomes a default for every instance of the model, applied before
// the element line's own parameters (INPdevParse, inpdpar.c), so an instance
// value overrides it. The baseline dropped W and L from a LEVEL=3 card with
// "unknown MOS3 parameter" and simulated W=L=100u (corpus case
// BST122/PLP). The deck covers MOS1/2/3/9 and BSIM4, NMOS and PMOS, an
// instance L overriding the card, AD/AS defaults and an explicit NRD=0
// against a card NRD with RSH (the given flag follows presence, not value).
TEST(ParserPsaCompare, ModelLineInstanceDefaultsMatchNgspice47) {
    expect_op_matches_ngspice47("model_instance_defaults", R"(MOS geometry defaults on the .model line
.subckt BSTX d g s
M1 d g s s MOST1
D1 s d DBODY
.model MOST1 NMOS (LEVEL=3 W=7.6m L=2u KP=10.33u VTO=1.9 RD=4 RS=0.5 THETA=0.05)
.model DBODY D (IS=1e-12)
.ends
X1 net_1 net_2 net_3 BSTX
VSTIM stim 0 DC 5
RSTIM stim net_1 1k
VG net_2 0 4.5
R_3 net_3 0 100k
Vdd vdd 0 5
Rp1 p1 0 10k
M2 p1 0 vdd vdd PM3 L=4u
.model PM3 PMOS (LEVEL=3 W=400u L=2u KP=5u VTO=-1)
Rn1 vdd n1 10k
M3 n1 net_2 0 0 NM1
.model NM1 NMOS (LEVEL=1 W=20u L=1u AD=40p AS=40p KP=20u VTO=0.7 CJ=1e-4 RSH=20)
Rn2 vdd n2 10k
M4 n2 net_2 0 0 NM2 W=10u
.model NM2 NMOS (LEVEL=2 W=20u L=2u KP=20u VTO=0.7 RSH=50 NRD=2)
Rn3 vdd n3 10k
M5 n3 net_2 0 0 NM9 NRD=0
.model NM9 NMOS (LEVEL=9 W=20u L=2u KP=20u VTO=0.7 RSH=500 NRD=3)
Rn4 vdd n4 10k
M6 n4 net_2 0 0 NB4
.model NB4 NMOS (LEVEL=14 VERSION=4.7.0 W=2u L=0.5u NRD=2 NRS=2 RSH=200 RDSMOD=1)
.op
.end
)");
}

// create_model's token walk (inpgmod.c:135-189): a keyword that no table
// knows is reported "unrecognized parameter - ignored" and the next token is
// read as a new name, so trailing prose with a double-quoted word solves
// (OpAmp_BB.lib OPA623X2, where the baseline evaluated "MACROMODEL" as an
// expression and aborted). A flag parameter is set by its presence whatever
// follows it (PMOS=0 selects PMOS, inpgval.c). An integer parameter rounds
// with floor(0.5 + x) (TLEV=1.6 is 2), and LEVEL rounds with (int)(x + 0.5)
// (2.6 selects MOS3) with an out-of-range level replaced by 1 (inpfindl.c).
TEST(ParserPsaCompare, ModelCardTokenWalkMatchesNgspice47) {
    expect_op_matches_ngspice47("model_token_walk", R"(model-card token walk
.options temp=75
V1 a 0 1
R1 a b 1k
D1 b 0 DT
.model DT D(IS=1e-14 N=1.2 TLEV=1.6 EG=1.0 XTI=5) * trailing AMPLIFIER "MACROMODEL" words
Vdd vdd 0 5
Vg g 0 2
Rk vdd k 10k
M1 k g 0 0 NK
.model NK NMOS(LEVEL=1 VTO=0.8 KP=30u W=20u L=2u)
Rq vdd q 10k
M2 q g 0 0 NQ
.model NQ NMOS(LEVEL=2.6 THETA=0.3 VTO=0.8 KP=30u W=20u L=2u)
Rr vdd r 10k
M3 r g 0 0 NR
.model NR NMOS(LEVEL=150 THETA=0.3 VTO=0.8 KP=30u W=20u L=2u)
Rs vdd s 10k
M4 s g 0 0 NS
.model NS NMOS(LEVEL=1 VTO=-0.8 KP=30u W=20u L=2u PMOS=0)
.op
.end
)");
}

// In PSpice compatibility mode inpcompat.c renames only the first of T_ABS,
// T_REL_GLOBAL and T_MEASURED on a .model line, here T_ABS to temp. For a
// JFET that is an instance parameter, so it becomes an instance default that
// an instance TEMP overrides, and T_MEASURED stays an unrecognized word. The
// baseline kept a JFET-only model temperature and also applied T_MEASURED.
TEST(ParserPsaCompare, JfetModelTAbsIsAnInstanceDefaultLikeNgspice47) {
    expect_op_matches_ngspice47("jfet_t_abs", R"(JFET T_ABS instance default
.model JT NJF(VTO=-2 BETA=1m IS=1e-12 T_ABS=120 T_MEASURED=60)
V1 a 0 1
R1 a g1 1k
J1 0 g1 0 JT
R2 a g2 1k
J2 0 g2 0 JT TEMP=27
.op
.end
)");
}

// .options DEFW, DEFL, DEFAD and DEFAS replace the 100u/100u/0/0 geometry of a
// MOS1/2/3/9 instance that gives none, neither on its line nor through the
// .model line (mos*temp.c, mos9set.c, cktinit.c). The baseline ignored them.
TEST(ParserPsaCompare, MosDefaultGeometryOptionsMatchNgspice47) {
    expect_op_matches_ngspice47("mos_def_options", R"(MOS default geometry options
.options defw=30u defl=3u defad=50p defas=60p
Vdd vdd 0 5
Vg g 0 2
R1 vdd d1 10k
M1 d1 g 0 0 N1
.model N1 NMOS(LEVEL=1 VTO=0.8 KP=30u CJ=1e-3 IS=1e-10)
R2 vdd d2 10k
M2 d2 g 0 0 N2
.model N2 NMOS(LEVEL=2 VTO=0.8 KP=30u)
R3 vdd d3 10k
M3 d3 g 0 0 N3
.model N3 NMOS(LEVEL=3 VTO=0.8 KP=30u)
R9 vdd d9 10k
M9 d9 g 0 0 N9
.model N9 NMOS(LEVEL=9 VTO=0.8 KP=30u)
.op
.end
)");
}

// HFET2 (Z card, LEVEL=6): element-line TEMP and .model-line instance
// defaults (L, W, TEMP) go through HFET2pTable as in INPdevParse. The
// baseline ignored TEMP on the Z line and dropped L/W/TEMP from the card.
TEST(ParserPsaCompare, Hfet2InstanceParametersMatchNgspice47) {
    expect_op_matches_ngspice47("hfet2_instance", R"(HFET2 instance temperature and model defaults
Vd d 0 2
Vg g 0 0.3
R1 d d1 100
Z1 d1 g 0 HF2 TEMP=80
R2 d d2 100
Z2 d2 g 0 HF2
R3 d d3 100
Z3 d3 g 0 HF2T
.model HF2 NHFET(LEVEL=6 VTO=0.15 L=1u W=10u)
.model HF2T NHFET(LEVEL=6 VTO=0.15 TEMP=60 W=20u)
.op
.end
)");
}

// ngspice 47 pspice_compat() (frontend/inpcompat.c) defines
//   .func limit(x, a, b) { ternary_fcn(a > b, max(min(x, a), b),
//                                      max(min(x, b), a)) }
// and expands it in B, E VALUE and .param lines alike. Either bound order
// clamps, so LIMIT(0.3,1,-1) is 0.3; the baseline returned the first bound
// (1) at run time and -1 from .param, both from min(max(x,lo),hi).
TEST(ParserPsaCompare, LimitValueMatchesNgspice47MacroForEitherBoundOrder) {
    expect_op_signals_match_ngspice47("limit_values", R"(limit with ordered and inverted bounds
V1 in 0 0.3
B1 l1 0 V=limit(v(in),1,-1)
R1 l1 0 1k
B2 l2 0 V=limit(v(in),-1,1)
R2 l2 0 1k
B3 l3 0 V=limit(5*v(in),1,-1)
R3 l3 0 1k
B4 l4 0 V=limit(-5*v(in),1,-1)
R4 l4 0 1k
E1 l5 0 VALUE={LIMIT(V(in),0.25,-0.25)}
R5 l5 0 1k
.param p1={limit(0,1,-1)} p2={limit(3,1,-1)} p3={limit(-3,-1,1)}
V2 q1 0 {p1}
Rq1 q1 0 1k
V3 q2 0 {p2}
Rq2 q2 0 1k
V4 q3 0 {p3}
Rq3 q3 0 1k
.op
.end
)", {"v(l1)", "v(l2)", "v(l3)", "v(l4)", "v(l5)", "i(v2)", "i(v3)", "i(v4)"});
}

// The macro's ternary differentiates its arms, and min/max take the second
// operand's gradient on a tie (inpptree.c PT_TERN, PTF_MIN, PTF_MAX). The
// bounds keep their gradients. x, the first bound and the second bound carry
// AC 1, 10 and 100, so each AC output names the partial that was stamped:
// in band, clamped to an inverted bound, clamped to an ordered bound, the
// x=a=b=0 tie (10), and x on the bound (10). The baseline evaluated the bounds
// without gradients and stamped 0 when clamped.
TEST(ParserPsaCompare, LimitJacobianMatchesNgspice47Macro) {
    expect_ac_matches_ngspice47("limit_jacobian", R"(limit partial derivatives
V1x x1 0 DC 0.3 AC 1
V1a a1 0 DC 1 AC 10
V1b b1 0 DC -1 AC 100
B1 o1 0 V=limit(v(x1),v(a1),v(b1))
R1 o1 0 1k
V2x x2 0 DC 2 AC 1
V2a a2 0 DC 1 AC 10
V2b b2 0 DC -1 AC 100
B2 o2 0 V=limit(v(x2),v(a2),v(b2))
R2 o2 0 1k
V3x x3 0 DC -2 AC 1
V3a a3 0 DC -1 AC 10
V3b b3 0 DC 1 AC 100
B3 o3 0 V=limit(v(x3),v(a3),v(b3))
R3 o3 0 1k
V4x x4 0 DC 0 AC 1
V4a a4 0 DC 0 AC 10
V4b b4 0 DC 0 AC 100
B4 o4 0 V=limit(v(x4),v(a4),v(b4))
R4 o4 0 1k
V5x x5 0 DC 1 AC 1
V5a a5 0 DC 1 AC 10
V5b b5 0 DC -1 AC 100
B5 o5 0 V=limit(v(x5),v(a5),v(b5))
R5 o5 0 1k
.ac lin 1 1k 1k
.end
)");
}

// ngspice 47 evaluates pow() with PTpower and ^/** with PTpowerH
// (spicelib/parser/ptfuncs.c): a negative base gives pow(a, round(b)) for an
// integer exponent and 0 otherwise. Under newcompat.ps pwr(x,a) is the macro
// pow(x,a). The baseline used pow(|x|, y) for pow, ^ and ** and the signed
// PTpwr for pwr, so pow(-2,3) was 8 and pwr(-2,0.5) was -1.414.
TEST(ParserPsaCompare, NegativeBasePowerValuesMatchNgspice47) {
    expect_op_signals_match_ngspice47("power_values", R"(negative base powers
V1 in 0 -2
B1 p1 0 V=pwr(v(in),3)
R1 p1 0 1k
B2 p2 0 V=pwr(v(in),0.5)
R2 p2 0 1k
B3 p3 0 V=pow(v(in),3)
R3 p3 0 1k
B4 p4 0 V=pow(v(in),0.5)
R4 p4 0 1k
B5 p5 0 V=v(in)**3
R5 p5 0 1k
B6 p6 0 V=v(in)^0.5
R6 p6 0 1k
B7 p7 0 V=pow(v(in)+2,-1)
R7 p7 0 1k
B8 p8 0 V=(v(in)+1.5)^2
R8 p8 0 1k
.op
.end
)", {"v(p1)", "v(p2)", "v(p3)", "v(p4)", "v(p5)", "v(p6)", "v(p7)", "v(p8)"});
}

// The derivative is the separate tree PTdifferentiate builds (inpptree.c
// PT_POWER, PTF_POW): b*pwr(a,b-1)*D(a) for a constant exponent, and
// pow(a,b)*(b*D(a)/a + D(b)*log(abs(a))) otherwise. At x=-2, y=3 (AC 1 and
// 10) pow(x,y) and x**y give 12 - 80*log(2); the baseline gave
// -12 + 80*log(2). Under ps, pwr(x,3) is pow(x,3) and stamps -12; the
// baseline's signed pwr stamped 12. pow(x+2,-1) at a zero base stamps 0.
TEST(ParserPsaCompare, PowerJacobianMatchesNgspice47) {
    expect_ac_matches_ngspice47("power_jacobian", R"(power partial derivatives
V6x x6 0 DC -2 AC 1
V6y y6 0 DC 3 AC 10
B6 o6 0 V=pow(v(x6),v(y6))
R6 o6 0 1k
B7 o7 0 V=v(x6)**v(y6)
R7 o7 0 1k
B8 o8 0 V=pwr(v(x6),3)
R8 o8 0 1k
B9 o9 0 V=pow(v(x6),3)
R9 o9 0 1k
B10 o10 0 V=pow(v(x6)+2,-1)
R10 o10 0 1k
B11 o11 0 V=pow(3,v(x6))
R11 o11 0 1k
.ac lin 1 1k 1k
.end
)");
}

// zaseries.lib MOV: at the all-zero start every E_non_lin term is 0 except
// limit(v(4)/a7*v(8),-v(8),v(8)). Its bounds are inverted at the tie, so the
// macro takes max(min(x,b),a) and stamps d/dV(8) = -1, which moves ngspice 47
// off the zero fixed point. The baseline stamped 0 and stayed at
// v(net_2) = 0.188 V; ngspice 47 ends at 11.2283 V.
TEST(ParserPsaCompare, VaristorLimitBoundGradientMatchesNgspice47) {
    expect_op_signals_match_ngspice47("limit_v8za05", R"(Test subcircuit V8ZA05
.SUBCKT MOV  1 2 PARAMS: T=1 C=1pF L=1nH a1=1 a2=0 a3=0 a4=0 a5=0 a6=100u a7=100u
E_non_lin   3 1     VALUE={(T)*(
+ 			a1+a2*(log10(limit(v(4),a7,1g))-3)
+			+a3/limit(v(4)*.001,a7/1e3,1g)
+			+a4*exp(-log10(limit(v(4),a7,1g))+3)
+ 			+a5*exp(log10(limit(v(4),a7,1g))-3)
+ 			-(a1+a2*(log10(-limit(v(4),-1g,-a7))-3)
+			-a3/limit(v(4)*.001,-1g,-a7/1e3)
+			+a4*exp(-log10(-limit(v(4),-1g,-a7))+3)
+ 			+a5*exp(log10(-limit(v(4),-1g,-a7))-3))
+ 			+limit(v(4)/a7*v(8),-v(8),v(8)))}
L_series	5 6  {L}
H_H1		4 0  VH_H1 1k
VH_H1		5 7 0V
R_R2		0 4  1G
R_series	6 2  {a6}
V_V1		3 7  0V
E_x_zero	8 0 	VALUE={a1+a2*(log10(a7/1e3))+a3/(a7/1e3)
+			+a4*exp(-log10(a7/1e3))+a5*exp(log10(a7/1e3))}
R_x_zero	8 0  1G
C_parallel	1 5 {C}
.ENDS
.SUBCKT V8ZA05 1 2 PARAMS: TOL=0
X1	1 2	MOV PARAMS: T={1+TOL/100} L=12nH C=1.4nF a1=9.66 a2=0.611 a3=2.244e-7 a4=-4.86e-3 a5=5.379
.ENDS
X1 net_1 net_2 V8ZA05 PARAMS: TOL=0
VSTIM stim 0 DC 5
RSTIM stim net_1 1k
R_2 net_2 0 100k
.op
.end
)", {"v(net_1)", "v(net_2)", "v(x1.x1.3)", "v(x1.x1.4)", "v(x1.x1.8)", "i(vstim)"});
}

// ngspice 47 PTexp (spicelib/parser/ptfuncs.c) continues exp(u) linearly as
// EXPMAX*(u - EXPARGMAX + 1) above EXPARGMAX = 14 under newcompat.ps, with
// EXPMAX = 1202604.284 (inpptree.h). At V(a)/0.23 = 17.4 and 26.1 the baseline's
// plain exp gave 6.8x and 13600x the 47 current. The constant B source is
// folded by mkf with the same PTexp. The self-biased gate
// diode is the EPCGaNLibrary.lib bgsdiode form dgs2*(exp(v/dgs4)-1) near
// v/dgs4 = 21.7, the bias of the corpus EPC2038 mismatch.
TEST(ParserPsaCompare, ExpLinearAboveFourteenMatchesNgspice47) {
    expect_op_matches_ngspice47("exp_ps_limit", R"(ps-mode exp limit
V2 a2 0 2
V4 a4 0 4
V6 a6 0 6
B2 0 o2 I=1e-13*exp(V(a2)/0.23)
R2 o2 0 1k
B4 0 o4 I=1e-13*exp(V(a4)/0.23)
R4 o4 0 1k
B6 0 o6 I=1e-13*exp(V(a6)/0.23)
R6 o6 0 1k
Bc 0 oc I=1e-6*exp(16)
Rc oc 0 1
VSTIM stim 0 DC 5
RSTIM stim g 1k
Bg g 0 I=1e-13*(exp(V(g)/0.23)-1)
.op
.end
)");
}

// ngspice 47 PTdifferentiate PTF_EXP (inpptree.c) builds the derivative
// ternary_fcn(gt0(u - EXPARGMAX), EXPMAX, exp(u)) under newcompat.ps, so the
// small-signal conductance above 14 is EXPMAX*1e-13/0.23 rather than exp(u).
TEST(ParserPsaCompare, ExpJacobianLinearAboveFourteenMatchesNgspice47) {
    expect_ac_matches_ngspice47("exp_ps_jacobian", R"(ps-mode exp derivative
V2 a2 0 DC 2 AC 1
V4 a4 0 DC 4 AC 1
B2 0 o2 I=1e-13*exp(V(a2)/0.23)
R2 o2 0 1k
B4 0 o4 I=1e-13*exp(V(a4)/0.23)
R4 o4 0 1k
.ac lin 1 1k 1k
.end
)");
}

// EPC2038 (EPCGaNLibrary.lib, corpus group g010) models its gate and output
// charges as C cards with Q=(...) across continuation lines. ngspice 47
// braces the value (inp_fix_param_values) and lowers each card to
// gC_CGS1/lC_CGS1/bC_CGS1 around the internal node C_CGS1_int1 (inp_compat,
// inpcom.c:6907-6950); the TEMP resistors become B sources too, because the
// predefined TEMP turns into TEMPER first. neospice dropped all three charge
// capacitors, so the switching waveforms lacked the nonlinear gate and
// output charge. The library's linear capacitors also carry "TC=0,0", which
// 47's pspice_compat rewrites to tc1/tc2 (inpcompat.c:906-980); neospice
// does not do that rewrite yet, so the zero coefficients are left out here.
// A sine gate drive switches the FET on and off without source breakpoints.
TEST(ParserPsaCompare, ChargeCapacitorGanFetTransientMatchesNgspice47) {
    expect_tran_matches_ngspice47("epc2038_tran", R"(EPC2038 switching
.subckt EPC2038 gatein drainin sourcein
.param aWg=3 A1=0.12 k2=2.6 k3=0.13375 rpara=1.6157 rpara_s_factor=0.21
 + aITc=0.00441 arTc=-0.0063 k2Tc=0.0006 x0_0=1.4954 x0_1=0 x0_1_TC=0
 + dgs1=4.3e-07 dgs2=2.6e-13 dgs3=0.8 dgs4=0.23 dgs5=2.5e-3
 + dgs6=-1.985 dgs7=8e-2
 + ags1=6.8435e-12 ags2=1.0152e-12 ags3=2.0494 ags4=0.14922
 + ags5=1.946e-14 ags6=-2.1782 ags7=0.026257
 + agd1=5.4952e-15 agd2=6.5996e-14 agd3=-0.038873 agd4=0.67311
 + agd5=5.3028e-13 agd6=-1.9623 agd7=5.7917
 + agd8=4.5932e-14 agd9=-6.0586 agd10=39.324
 + asd1=1.0863e-12 asd2=1.6683e-12 asd3=-22.288 asd4=4.8329
 + asd5=2.2545e-12 asd6=-0.084303 asd7=36.279 rg_value=4.8
rd drainin drain {((1-rpara_s_factor)*rpara*(1-arTc*(Temp-25)))}
rs sourcein source {(rpara_s_factor*rpara*(1-arTc*(Temp-25)))}
rg gatein gate {(rg_value)}
Rcsdconv drain source {100000Meg/aWg}
Rcgsconv gate source {100000Meg/aWg}
Rcgdconv gate drain {100000Meg/aWg}
bswitch drain source I=if(v(drain,source)>0,
+	(A1*(1-aITc*(Temp-25))*log(1.0+exp((v(gate,source)-(k2*(1-k2Tc*(Temp-25))))/k3))*
+	v(drain,source)/(1 + x0_0*v(drain,source))),
+	(-A1*(1-aITc*(Temp-25))*log(1.0+exp((v(gate,drain)-(k2*(1-k2Tc*(Temp-25))))/k3))*
+	v(source,drain)/(1 + x0_0*v(source,drain))))
bgsdiode gate source I=if( v(gate,source)>0,
+	(0.125*aWg/1077*(dgs1*(exp((v(gate,source))/dgs3)-1)+dgs2*(exp((v(gate,source))/dgs4)-1))),
+	(-dgs5*log(1+exp((-v(gate,source)+dgs6)/dgs7))))
bgddiode gate drain I=if( v(gate,drain)>10,
+	(0.125*aWg/1077*(dgs1*(exp((10.0)/dgs3)-1)+dgs2*(exp((10.0)/dgs4)-1))),
+	(0.125*aWg/1077*(dgs1*(exp((v(gate,drain))/dgs3)-1)+dgs2*(exp((v(gate,drain))/dgs4)-1))) )
C_GS gate source {ags1}
C_CGS1 gate source Q=(0.5*ags2*ags4*log(1+exp((v(gate,source)-ags3)/ags4))+
+	ags5*ags7*log(1+exp((v(source,drain)-ags6)/ags7)) )
C_GD gate drain {agd1}
C_CGD1 gate drain Q=(0.5*ags2*ags4*log(1+exp((v(gate,drain)-ags3)/ags4))+
+	agd2*agd4*log(1+exp((v(gate,drain)-agd3)/agd4))+
+	agd5*agd7*log(1+exp((v(gate,drain)-agd6)/agd7))+
+	agd8*agd10*log(1+exp((v(gate,drain)-agd9)/agd10)))
C_SD source drain {asd1}
C_CSD1 source drain Q=(asd2*asd4*log(1+exp((v(source,drain)-asd3)/asd4))+
+	asd5*asd7*log(1+exp((v(source,drain)-asd6)/asd7)) )
.ends
X1 g d s EPC2038
VG gs 0 sin(2.5 3 20meg)
RG gs g 10
VD dd 0 dc 20
RL dd d 100
VS s 0 0
.tran 0.1n 100n
.end
)", {1e-6, 1e-9});
}

// GaN_LTspice_GS61004B_L1V2.lib writes its gate charge as
//   C_GS1 gate source Q = ((4/120/2.18)*403*0.5*(... exp(ff5*(v(gate,source)-Igs3+
//   +  4.0)/0.9933)) ...
// with white space around '=' and inside the value. ngspice 47 removes the
// white space around '=' (inp_remove_excess_ws, inpcom.c:1118) before
// inp_fix_param_values braces the value up to the first white space outside
// parentheses (inpcom.c:5133), so inp_compat finds the {...} equation and
// lowers the card. neospice braced only an assignment written in one token,
// so "Q = (...)" had no braces and the lowering stopped with "mal formed
// capacitor instance". The same applies to a spaced "C = ..." value.
TEST(ParserPsaCompare, ChargeCapacitorSpacedAssignmentMatchesNgspice47) {
    expect_tran_matches_ngspice47("q_spaced_assign", R"(spaced charge capacitor
.subckt gan gate source drain
.param ff5=1.1 igs2=2e-12 igs3=1.5 igs4=0.3 igs5=1e-12 igs6=-1 igs7=0.05 ff6=1.2
C_GS1 gate source Q = ((4/120/2.18)*403*0.5*((0.5*Igs2*Igs4*log(1+exp(ff5*(v(gate,source)-Igs3+
+          4.0)/0.9933))-Igs5*Igs7*log(1+exp(ff6*(v(source,drain)-Igs6)/Igs7)))))
.ends
X1 g 0 d gan
VG gs 0 sin(1 3 20meg)
RG gs g 10
VD d 0 dc 5
.tran 0.1n 100n
.end
)", {1e-6, 1e-9});
}

// ngspice 47 inp_reorder_params_subckt (inpcom.c:5630) moves every .param of
// a subcircuit body ahead of its elements, and inp_sort_params (inpcom.c:5466)
// drops each earlier definition of a name defined again before it orders the
// rest by dependency. An element therefore sees the final value of every body
// parameter. The SOAtherm-HeatSink.lib pattern: depth_mm={Volume_mm3/...}
// names an undefined parameter but is replaced by the later Depth_mm=10, and
// r_per_mm depends on Area_Contact_mm2 from the last .param card. neospice
// evaluated body cards in card order, so the first definition failed and the
// elements before the last card found r_per_mm and depth_mm undefined.
// inp_add_params_to_subckt then appends the body parameters to the .subckt
// header, so an X card can set one by name (X2 k=7).
TEST(ParserPsaCompare, SubcktBodyParamsResolveBeforeElementsLikeNgspice47) {
    expect_op_matches_ngspice47("subckt_body_param_order", R"(subckt body params
.subckt sink tc tfin
R_theta tfin amb {rtheta}
V1 amb 0 {tamb}
.param depth_mm={Volume_mm3/Area_mm2}
.param r_per_mm={1/(0.22*Area_mm2)}
.param depth0=depth_mm/pow(2,3)
.param depth1=depth0*2
r0 tc n0 {r_per_mm*depth0}
r1 n0 tfin {r_per_mm*depth1}
rk tc 0 {k*1k}
.param k=1
.param Tamb=85 Depth_mm=10 Area_mm2=100 Rtheta=10
.param k=3
.ends
VSTIM stim 0 DC 5
RSTIM stim n1 1k
X1 n1 n2 sink
R2 n2 0 100k
X2 n1 n3 sink k=7
R3 n3 0 100k
.op
.end
)");
}

// A '{' in front of the first parameter name of a .subckt header, as cores.lib
// writes ".SUBCKT MP58270 1 2 10 {N=1 DCR=.1M IC=0 }". ngspice 47
// inp_fix_subckt (inpcom.c:3723) and inp_get_params (inpcom.c:4091) cut each
// assignment from the run before its '=' through its value and drop the lone
// '}' after the last one; nupa_subcktcall (xpressn.c:1568) names "{N=1" by the
// identifier N. An X card written the same way passes its values by name.
// neospice read the whole brace group as one value of a parameter "{n", so
// DCR and N were undefined in the body.
TEST(ParserPsaCompare, BraceLedSubcktParamNamesLikeNgspice47) {
    expect_op_matches_ngspice47("subckt_brace_led_params", R"(brace-led subckt params
.SUBCKT CORE 1 2 {N=2 DCR=.1M IC=0 }
R1 1 4 {DCR}
R2 4 2 {N*1k+IC}
.ENDS
VSTIM stim 0 DC 5
RSTIM stim a 1k
X1 a 0 CORE
X2 a b CORE PARAMS: {N=3 DCR=5 IC=0
Rb b 0 2k
X3 a c CORE DCR=7
Rc c 0 3k
.op
.end
)");
}

// ngspice 47 pspice_compat (inpcompat.c:910) rewrites "TC=a,b" in an R, L or C
// card to "tc1=a tc2=b" and cuts the card there, so text after the TC values
// is dropped (the TEMP=50 on R2 never reaches the resistor). A spaced
// "TC = a , b" is the same. neospice read neither a comma pair nor C/L TC=.
TEST(ParserPsaCompare, ResistorTcPairMatchesNgspice47) {
    expect_op_matches_ngspice47("psa_r_tc", R"(R TC=a,b in PSpice mode
.temp 80
V1 a 0 5
R1 a b 1k TC=1e-3,2e-6
R2 b c 2k TC = 3e-3 , 1e-6 TEMP=50
R3 c d 1k TC=2e-3
R4 d 0 1k tc1=1e-3 tc2=1e-6
.op
.end
)");
}

TEST(ParserPsaCompare, CapacitorInductorTcPairMatchesNgspice47) {
    expect_ac_matches_ngspice47("psa_cl_tc", R"(C and L TC=a,b in PSpice mode
.temp 80
V1 a 0 DC 0 AC 1
R1 a b 1k
C1 b 0 75p TC=0,0
C2 b 0 1n TC=1e-3,1e-5 IC=0
L1 b c 1m TC=2e-3,1e-6
R2 c 0 100
.ac dec 5 1k 1meg
.end
)");
}

// ngspice 47 inp_dodeck (inp.c:1486) prints a card error as a warning, and
// goes on, when the card text holds ".model". Corpus fairchild_NMOS.lib has
// "Rdgd 4 6 10meg.MODEL DGD D(...)": the resistor is 10meg, the keywords after
// the value are not read, and the run continues. neospice failed the parse.
TEST(ParserPsaCompare, ResistorCardWithModelTextWarnsLikeNgspice47) {
    expect_op_matches_ngspice47("psa_r_model_text", R"(R card holding .model text
V1 a 0 1
R1 a b 1k
Rdgd b 0 10meg.MODEL DGD D(M=0.54 CJO=620p VJ=0.214)
.op
.end
)");
}

// Compare the named signals of one .op deck; lowered E/G helper nodes (_int1)
// are internal and not compared.
void expect_named_op_matches_ngspice47(const std::string& name, const std::string& text,
                                       const std::vector<std::string>& nodes) {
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
    for (const auto& key : nodes) {
        ASSERT_TRUE(expected.node_voltages.count(key)) << key;
        ASSERT_TRUE(actual.node_voltages.count(key)) << key;
        EXPECT_NEAR(actual.node_voltages.at(key), expected.node_voltages.at(key), 1e-9) << key;
    }
    std::filesystem::remove(path);
}

// A B or G/E expression that holds several brace groups ("{a}*v(x)/{b}") is not
// one group: the first '{' and the last '}' do not belong together.
TEST(ParserPsaCompare, SeveralBraceGroupsInBExpressionMatchNgspice47) {
    expect_op_matches_ngspice47("b_brace_groups",
        "several brace groups in B cards\n"
        "V1 in 0 5\n"
        "X1 in out 0 stab\n"
        "R1 out 0 1k\n"
        ".subckt stab in out com vst=1.25 icc=2m\n"
        "B1 out com i={icc}*v(in,com)/{vst}\n"
        "B2 in com i={vst}+{icc}*(v(in,com))\n"
        ".ends\n"
        ".op\n"
        ".end\n");
}

TEST(ParserPsaCompare, SeveralBraceGroupsInGValueMatchNgspice47) {
    expect_named_op_matches_ngspice47("g_brace_groups",
        "several brace groups in G and E VALUE\n"
        "V1 in 0 5\n"
        "X1 in out 0 stab\n"
        "R1 out 0 1k\n"
        ".subckt stab in out com vst=2 drop=4\n"
        "G1 out com value={vst}*v(in,com)/{drop}\n"
        "E1 e1 com value={vst}*v(in,com)/{drop}\n"
        "R2 e1 com 1k\n"
        ".ends\n"
        ".op\n"
        ".end\n", {"v(out)", "v(x1.e1)"});
}

TEST(ParserPsaCompare, SemicolonCommentAfterClosingBraceMatchesNgspice47) {
    expect_named_op_matches_ngspice47("semicolon_after_brace",
        "comment glued to the closing brace\n"
        "V1 in 0 5\n"
        "X1 in out 0 stab\n"
        "R1 out 0 1k\n"
        ".subckt stab in out com\n"
        "G1 out com VALUE={(V(in,com)>1)*2m*( V(in,com)>0.1)}; * comment (text\n"
        ".ends\n"
        ".op\n"
        ".end\n", {"v(out)"});
}

namespace {

// E and G cards with a FREQ table. ngspice 47 replace_freq (inpcom.c) turns
// each into an XSPICE xfer instance a_gen_NAME (with a B source b_gen_NAME and
// the node gen_node_NAME when the expression is not a node or v(node)).
const char* const freq_forms_deck = R"(E and G FREQ tables
V1 a 0 DC 0.5 AC 1
Vb b 0 DC 0.2 AC 0.5
Ra a 0 1k
Rb b 0 1k
* v(node) input, magnitude and degrees
E1 e1 0 FREQ {V(a)} = MAG ( 1e3,0.5,30) ( 1e5,0.25,-45) ( 1e6,0.1,-120)
Re1 e1 0 1k
* bare node input, dB and radians, keywords in either order
E2 e2 0 FREQ {a} DB RAD ( 1e3,-6,0.5) ( 1e5,-12,-0.8) ( 1e6,-20,-2)
Re2 e2 0 1k
* differential input, real and imaginary
E3 e3 0 FREQ {V(a,b)} R_I ( 1e3,0.4,0.1) ( 1e5,0.2,-0.3) ( 1e6,0.05,0.2)
Re3 e3 0 1k
* an expression drives the input through a B source
E4 e4 0 FREQ {V(a)*2+V(b)*1} MAG ( 1e3,0.5,30) ( 1e6,0.1,-120)
Re4 e4 0 1k
* the default dB format, and DEG and a number list after '='
E5 e5 0 FREQ {V(a)} DEG ( 1e3,-6,30) ( 1e5,-12,-45)
Re5 e5 0 1k
E55 e55 0 FREQ {V(a)}= 1e3 -6 30 1e5 -12 -45
Re55 e55 0 1k
* frequencies that fall: cm_xfer rejects the table and the output stays 0
E56 e56 0 FREQ {V(a)} MAG ( 1e5,0.5,30) ( 1e3,0.25,-45)
Re56 e56 0 1k
* the G form drives a current
G6 0 g6 FREQ {V(a)} MAG ( 1e3,2m,30) ( 1e6,1m,-90)
Rg6 g6 0 1k
G7 g7 0 FREQ {V(a,b)} MAG ( 1e4,3m,0)
Rg7 g7 0 2k
.ac dec 2 100 1e7
.end
)";

} // namespace

TEST(ParserPsaCompare, FreqTableSourcesMatchNgspice47InAc) {
    expect_ac_matches_ngspice47("freq_forms_ac", freq_forms_deck);
}

// replace_freq takes an expression that starts with "v(" and ends with ")" as
// the input node text, so a sum of two v() terms gives the input "a)+v(b" and
// the A card is rejected.
TEST(ParserPsaCompare, FreqInputThatLooksLikeVoltageButIsAnExpressionIsRejected) {
    expect_rejected_by_ngspice47("freq_bad_input",
        "FREQ expression read as v(node)\n"
        "V1 a 0 1\n"
        "Vb b 0 2\n"
        "E1 e1 0 FREQ {V(a)+V(b)} MAG ( 1e3,0.5,30) ( 1e6,0.1,-120)\n"
        "Re1 e1 0 1k\n"
        ".op\n"
        ".end\n");
}

// Before replace_freq runs, inp_remove_ws drops the blanks around '=' and
// inp_fix_param_values braces the assignment's value up to the next blank
// outside parentheses. "{V(t0,200)} = ( 0, 13, 0) ( 150k, ..." thereby
// becomes "{V(t0,200)}={( 0, 13, 0)} ( 150k, ...": numparam evaluates the
// first row as the last part of its comma list, cm_xfer finds 3N-2 table
// values, reports "badly formed table" and leaves its output at 0. The
// LQ0 inductor of the KiCad other.lib converges that way in 47; read as a
// proper table its 4.47 gain stopped neospice's operating point.
TEST(ParserPsaCompare, FreqFirstRowBracedAfterEqualsMatchesNgspice47) {
    // The G VALUE card's internal node and the XSPICE branch are named
    // differently in neospice, so the node voltages are compared by name.
    expect_named_op_matches_ngspice47("freq_braced_lq0", R"(LQ0 from other.lib, driven
.subckt LQ0 t0 t1 params: h=2.53uH f0=10Meg, q=80
l00 200 t1 { h } ;inductance
ri0 t0 100 1m
rp0 100 200 1G
gr0 100 200 value = { v(20)*q/80*f0/10Meg }
rp1 20 0 1G
er0 20 0 freq {v(t0,200)} = ;coefficient
+ ( 0, 13, 0) ;DC
+ ( 150k, 12, 0)
+ ( 10Meg, -6, 0)
+ (100Meg, -16, 0)
+ ( 1G , -26, 0)
+ ( 10G , -36, 0)
.ends
X1 net_t0 net_t1 LQ0 PARAMS: h=2.53uH f0=10Meg, q=80
VSTIM stim 0 DC 5
RSTIM stim net_t0 1k
R_t1 net_t1 0 100k
.op
.end
)", {"v(stim)", "v(net_t0)", "v(net_t1)", "v(x1.20)", "v(x1.100)", "v(x1.200)"});
    expect_ac_matches_ngspice47("freq_braced_ac", R"(FREQ rows braced by inp_fix_param_values
V1 a 0 DC 0.5 AC 1
Vb b 0 DC 0.2 AC 0.5
Ra a 0 1k
Rb b 0 1k
* the first row becomes 0: a badly formed table
E1 e1 0 FREQ {V(a,b)} = ( 0, 13, 0) ( 150k, 12, 0) ( 10Meg, -6, 0)
Re1 e1 0 1k
* (f, mag) is its last part, 0.5
E2 e2 0 FREQ {V(a)} = ( 1e3, 0.5) ( 1e5, 0.25, -45) ( 1e6, 0.1, -120)
Re2 e2 0 1k
G3 0 g3 FREQ {V(a)*2} = ( 0, 1m, 0) ( 1e5, 2m, 30) ( 1e6, 3m, -90)
Rg3 g3 0 1k
* a braced keyword is read by replace_freq and the table stays whole
E4 e4 0 FREQ {V(a)} = DB ( 0, 13, 0) ( 150k, 12, 0) ( 10Meg, -6, 0)
Re4 e4 0 1k
.ac dec 2 100 1e7
.end
)");
}

// A first row with three commas fails numparam formula(): "Syntax error:
// letter [,]".
TEST(ParserPsaCompare, FreqFirstRowWithThreeCommasIsRejectedLikeNgspice47) {
    expect_rejected_by_ngspice47("freq_braced_commas",
        "FREQ row with four values\n"
        "V1 a 0 1\n"
        "Ra a 0 1k\n"
        "E1 e1 0 FREQ {V(a)} = ( 0, 13, 0, 1) ( 150k, 12, 0)\n"
        "Re1 e1 0 1k\n"
        ".op\n"
        ".end\n");
}

// numparam formula() reads a parenthesised comma list without a function
// name as its last part, and rejects a list with more than two commas.
TEST(ParserPsaCompare, NumparamCommaGroupMatchesNgspice47) {
    expect_op_matches_ngspice47("numparam_comma_group", R"(comma groups in numparam
.param x1={(1,2,3)} x2={(5, 7)} x3={2*(1,2,3)+1} x4={(1+1, 2*3, 4/2)}
V1 a 0 {x1}
R1 a 0 1k
V2 b 0 {x2}
R2 b 0 1k
V3 c 0 {x3}
R3 c 0 1k
V4 d 0 {x4}
R4 d 0 1k
.op
.end
)");
    expect_rejected_by_ngspice47("numparam_comma_group_four",
        "comma group with four parts\n"
        "V1 a 0 {(1,2,3,4)}\n"
        "R1 a 0 1k\n"
        ".op\n"
        ".end\n");
}

namespace {

// The ne97733 vendor macromodel: S-parameter tables on E cards, a negative
// resistor and three ports (Bordodynovs Electronics Lib ne97733_1V_5mA). All
// four tables use "{V(10,3)}= MAG" with the points on continuation lines.
const char* const freq_macromodel = R"(
.SUBCKT ne97733 1 2 3
R1N 1 10 -5.000000e+001
R1P 10 11 1.000000e+002
R2N 2 20 -5.000000e+001
R2P 20 21 1.000000e+002
E11 11 12 FREQ {V(10,3)}= MAG
+( 5.000000e+008, 4.280000e-001,-1.263000e+002)
+( 1.000000e+009, 3.740000e-001,-1.759000e+002)
+( 5.000000e+009, 5.740000e-001,-2.858000e+002)
E12 12 3 FREQ {V(20,3)}= MAG
+( 5.000000e+008, 1.010000e-001, 5.270000e+001)
+( 1.000000e+009, 1.540000e-001, 5.500000e+001)
+( 5.000000e+009, 5.990000e-001, 1.600000e+001)
E21 21 22 FREQ {V(10,3)}= MAG
+( 5.000000e+008, 4.899000e+000, 1.007000e+002)
+( 1.000000e+009, 2.813000e+000, 7.410000e+001)
+( 5.000000e+009, 8.590000e-001,-4.400000e+000)
E22 22 3 FREQ {V(20,3)}= MAG
+( 5.000000e+008, 4.170000e-001,-5.400000e+001)
+( 1.000000e+009, 2.720000e-001,-6.450000e+001)
+( 5.000000e+009, 2.180000e-001,-2.041000e+002)
.ENDS
)";

} // namespace

// The ne97733 test deck of the corpus has no source: every node is 0 V, and
// neospice stopped with "DC operating point failed to converge" because it
// read the FREQ cards as ordinary E cards with nodes named FREQ and {V.
TEST(ParserPsaCompare, FreqMacromodelWithoutSourcesMatchesNgspice47) {
    expect_op_matches_ngspice47("freq_macromodel_idle", std::string(
        "ne97733 undriven\n") + freq_macromodel + R"(X1 net_1 net_2 net_3 ne97733
R_1 net_1 0 100k
R_2 net_2 0 100k
R_3 net_3 0 100k
.op
.end
)");
}

// With driven ports the xfer instances load the circuit: DC output is
// table[0].real * input, one iteration behind the input, and the AC gain
// follows the table.
TEST(ParserPsaCompare, FreqMacromodelDrivenMatchesNgspice47) {
    const std::string deck = std::string("ne97733 driven\n") + freq_macromodel +
        R"(V1 net_1 0 DC 1 AC 1
V2 net_2 0 DC 0.5 AC 0.5
R_3 net_3 0 50
X1 net_1 net_2 net_3 ne97733
.OPERATING_POINT
.end
)";
    std::string op = deck;
    op.replace(op.find(".OPERATING_POINT"), 16, ".op");
    expect_op_matches_ngspice47("freq_macromodel_op", op);
    std::string ac = deck;
    ac.replace(ac.find(".OPERATING_POINT"), 16, ".ac dec 3 1e7 1e10");
    expect_ac_matches_ngspice47("freq_macromodel_ac", ac);
}

// A node-name input and a v() input inside a subcircuit take the instance
// prefix, as the lines replace_freq writes do once 47 expands the subcircuit.
TEST(ParserPsaCompare, FreqInsideSubcircuitMatchesNgspice47) {
    expect_ac_matches_ngspice47("freq_subckt", R"(FREQ in a subcircuit
.subckt blk in out1 out2 out3
E1 out1 0 FREQ {in} MAG ( 1e3,0.5,30) ( 1e6,0.1,-120)
R1 out1 0 1k
E2 out2 0 FREQ {V(in,0)*2} MAG ( 1e3,0.5,30) ( 1e6,0.1,-120)
R2 out2 0 1k
G3 0 out3 FREQ {V(in)} MAG ( 1e3,1m,30) ( 1e6,2m,-120)
R3 out3 0 1k
.ends
V1 a 0 DC 1 AC 1
Ra a 0 1k
X1 a o1 o2 o3 blk
X2 a p1 p2 p3 blk
.ac dec 2 100 1e7
.end
)");
}

// Transient analysis uses the DC branch of cm_xfer, table[0].real * input.
TEST(ParserPsaCompare, FreqTransientMatchesNgspice47) {
    expect_tran_matches_ngspice47("freq_tran", R"(FREQ tables in transient
V1 a 0 PULSE(0 1 1u 1u 1u 5u 12u)
Ra a 0 1k
E1 e1 0 FREQ {V(a)} MAG ( 1e3,0.5,30) ( 1e6,0.1,-120)
Re1 e1 0 1k
G2 0 g2 FREQ {V(a)*3} DB ( 1e3,-6,30) ( 1e6,-20,-120)
Rg2 g2 0 1k
.tran 0.5u 15u
.end
)", {1e-3, 1e-6});
}

// numparam splices every value it evaluates back into the card as text, with
// double_to_string's "% 23.15e" (xpressn.c), and the device parser then
// reads that text with INPevaluate. The digits that reach INPevaluate decide
// the double: "1.200000000000000e-08" gives 1.2e-08, while the shortest
// "1.2e-08" gives 12 * 1e-9 = 1.2000000000000002e-08. An X assignment goes
// into the instance dictionary as a double (nupa_subcktcall), so a value
// passed down two subcircuit levels is written out only where it is used.
// The baseline wrote "%.15g" and passed X values on as text. Its values
// differed from 47's in the last bit, which a tolerance compare cannot see.
// The SIOV varistor macromodels of siov.lib run OPtran down to 1e-22 s
// steps, where those last bits decide which state the operating point ends
// in. The values are checked for exact equality: a 12.0n source into 1 ohm,
// the SIOV E_SW constant, a value built from a .param expression of the
// subcircuit and a value passed through two X levels.
TEST(ParserPsaCompare, SubstitutedParameterValuesMatchNgspice47Exactly) {
    psa_configuration();
    const auto path = write_deck("numparam_digits", R"(numparam value digits
.subckt cell a k t PARAMS: RV=1 TOL=0 B1=1 B2=1 B3=0 B4=0
.param TV={1+TOL/100}
I1 0 a {RV}
R1 a 0 1
E_SW k 0 VALUE={PWR(10,(B1+B2*(-7)+B3*EXP(+7)+B4*EXP(-7)))}
R_SW k 0 1G
I2 0 t {TV*105p}
R2 t 0 1
.ends
X1 n1 k1 t1 cell PARAMS: RV=12.0n TOL=3 B1=2.4554440 B2=0.0470922 B3=-0.0003308 B4=0.0074814
.subckt inner a PARAMS: P=1
I1 0 a {P}
R1 a 0 1
.ends
.subckt outer a PARAMS: TOL=0
X1 a inner PARAMS: P=0.0074814
.ends
X2 n2 outer PARAMS: TOL=0
.op
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    for (const char* node : {"n1", "k1", "t1", "n2"}) {
        SCOPED_TRACE(node);
        EXPECT_EQ(actual.voltage(node), expected.voltage(node));
    }
    std::filesystem::remove(path);
}

// numparam fetchnumber (xpressn.c) reads a literal with sscanf "%lG" times
// parseunit(), so 0.0083472 is the correctly rounded double. The device
// parser's INPevaluate gives 0.008347199999999999, and once numparam writes
// the value back with "% 23.15e" the two stay one ulp apart. X-card values,
// .param values and literals inside braces are all numparam literals.
TEST(ParserPsaCompare, NumparamLiteralsMatchNgspice47Exactly) {
    psa_configuration();
    const auto path = write_deck("numparam_literals", R"(numparam literals
.subckt lit a b PARAMS: B4=0
I1 0 a {B4}
R1 a 0 1
E1 b 0 VALUE={B4*1k}
R2 b 0 1
.ends
X1 n1 n2 lit PARAMS: B4=0.0083472
.param PV=0.0083472
I3 0 n3 {PV}
R3 n3 0 1
I4 0 n4 {0.0083472*1}
R4 n4 0 1
.op
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    for (const char* node : {"n1", "n2", "n3", "n4"}) {
        SCOPED_TRACE(node);
        EXPECT_EQ(actual.voltage(node), expected.voltage(node));
    }
    std::filesystem::remove(path);
}

// PTdifferentiate (inpptree.c) gives log10(u) the derivative M_LOG10E / u,
// divided by PTdivide, times D(u). The baseline used 1 / (u * ln 10), which
// differs from it in the last bit at this bias. The small-signal gain of a B
// source is that derivative, so the AC output is compared exactly.
TEST(ParserPsaCompare, Log10DerivativeMatchesNgspice47Exactly) {
    psa_configuration();
    const auto path = write_deck("log10_derivative", R"(log10 derivative
Vin in 0 DC 654.75036826033295 AC 1
B1 out 0 V=log10(V(in))
Rl out 0 1k
.ac lin 1 1k 1k
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = std::get<ACResult>(sim.run(ckt).analysis);
    const auto ng = expected.voltage("out");
    const auto neo = actual.voltage("out");
    ASSERT_EQ(ng.size(), 1u);
    ASSERT_EQ(neo.size(), 1u);
    EXPECT_NE(ng[0].real(), 0.0);
    EXPECT_EQ(neo[0].real(), ng[0].real());
    EXPECT_EQ(neo[0].imag(), ng[0].imag());
    std::filesystem::remove(path);
}

// ngspice 47 inp_split_multi_param_lines (inpcom.c:5746) ends a .param value
// at white space only when no '(' is open, so "ags1=(scale*15.6E-12 + 13.1E-12)"
// is one value, as is "(2 + 1)*4" after a separate '='. A group left open at
// the end of a card carries on in the "+" continuation. EPCGaNLibrary.lib
// (EPC8004..EPC8009) writes ags1 this way and gives C_GS "TC=0,0" too. The
// baseline cut the group at the space ("Missing closing parenthesis") and left
// ags1 undefined.
TEST(ParserPsaCompare, ParenthesisedParamValueWithSpacesMatchesNgspice47) {
    expect_ac_matches_ngspice47("param_paren_spaces", R"(parenthesised param values
.param top=(2 + 1)*4 other = (1 +
+ 2) e1=5
.subckt gan g d s
.param scale=50.4/25
.param aWg=scale*25 k2=2.03
+      ags1=(scale*15.6E-12 + 13.1E-12) ags2=scale*8.875E-12 ags3=1.56
C_GS g s {ags1} TC=0,0
C_DS d s {ags2} TC=0,0
Rg g d {1e3/aWg}
.ends
V1 in 0 DC 0 AC 1
Rin in g 1k
X1 g d 0 gan
Rd d 0 {top*1k}
Ro g 0 {other*1k}
.ac lin 3 1e6 1e8
.end
)");
}

// numparam fetchnumber() (xpressn.c) reads a scale suffix as part of the
// number, so "1.25u" is 1.25e-6 even when a parameter is named u. neospice
// scanned the suffix letter as a reference to u, found u0 -> u -> u0 circular
// and left both undefined. coresat in Bordodynovs Sborka.lib defines
// "u0={1.25u}" and "u={u0*ur/...}" and uses a later-defined clamp in Cjo.
TEST(ParserPsaCompare, NumberSuffixIsNotParameterReferenceMatchesNgspice47) {
    expect_op_matches_ngspice47("param_suffix_name", R"(number suffix named like a parameter
.param u0={1.25u}
.param u={u0*8e5}
.param q={3*clamp}
.param clamp={250}
R1 a 0 {u*1k}
R2 a 0 {q*1k}
I1 0 a DC 1m
.op
.end
)");
}

// A number and its scale suffix are one token in ngspice 47, read before any
// parameter name is replaced: inp_modify_exp (inpcom.c) reads a B-source
// number with INPevaluate and skips the letters after it, numparam
// fetchnumber (xpressn.c) does the same for .param and instance values, and
// .func formals are replaced only after an operator, space, ',' or '='
// (search_func_arg). So "2n" stays 2e-9 even with a parameter named n.
// neospice replaced the suffix letters of B, E/G VALUE and .func bodies with
// the parameter's value ("N*1n" became N*11). Each deck defines one parameter
// named like a suffix (in upper case) and uses that suffix in one context.
// 47 reads 1mil as 25.4u in B, E and G (INPevaluate) and as 1m in .param and
// instance values (parseunit has no mil).
namespace {

struct ScaleSuffix {
    std::string s;        // the suffix, also the parameter name
    std::string inverse;  // brings s*2s back near 6
};

const std::vector<ScaleSuffix>& scale_suffixes() {
    static const std::vector<ScaleSuffix> all = {
        {"f", "1e15"}, {"p", "1e12"}, {"n", "1e9"},  {"u", "1e6"},
        {"m", "1e3"},  {"k", "1e-3"}, {"g", "1e-9"}, {"t", "1e-12"},
        {"meg", "1e-6"}, {"mil", "1e3"}, {"a", "1e18"}};
    return all;
}

std::string upper_case(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// One deck per suffix: ".param S=3", then `body` with "@" standing for the
// suffix and "#" for its inverse. Every signal is compared except the _int1
// helper nodes 47 adds when it lowers an E/G VALUE source, which neospice
// does not create (see LoweredValueSourceNamesMatchNgspice47).
void expect_scale_suffix_decks_match_ngspice47(const std::string& name,
                                               const std::string& body) {
    psa_configuration();
    for (const auto& [s, inverse] : scale_suffixes()) {
        SCOPED_TRACE(s);
        std::string text;
        for (const char c : body) {
            if (c == '@') text += s;
            else if (c == '#') text += inverse;
            else text += c;
        }
        const auto path = write_deck(name + "_" + s,
            "parameter named like the scale suffix " + s + "\n.param " + upper_case(s) +
            "=3\nV1 a 0 1\nR1 a 0 1k\n" + text + ".op\n.end\n");
        NgspiceRunner ngspice;
        auto expected = ngspice.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
        std::erase_if(expected.node_voltages, [](const auto& item) {
            return item.first.ends_with("_int1)");
        });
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
}

} // namespace

TEST(ParserPsaCompare, ScaleSuffixNamedParameterInBehavioralSourcesMatchesNgspice47) {
    expect_scale_suffix_decks_match_ngspice47("suffix_behavioral", R"(B1 b 0 V={@*2@*#}
Rb b 0 1
E1 e 0 VALUE={@*2@*#+1}
Re e 0 1
G1 0 g VALUE={@*2@*#+2}
Rg g 0 1
.subckt sub o
.param @=7
B1 o 0 V={@*2@*#}
E1 e 0 VALUE={@*3@*#}
Re e 0 1
G1 0 o VALUE={V(e)+@*4@*#}
Ro o 0 1
.ends
X1 x sub
)");
}

TEST(ParserPsaCompare, ScaleSuffixNamedParameterInParamAndInstanceValuesMatchesNgspice47) {
    expect_scale_suffix_decks_match_ngspice47("suffix_values", R"(.param ps={@*2@*#}
Vp p 0 {ps}
Rp p 0 1
Rv v 0 {@*2@*#*1k}
Iv 0 v 1m
.subckt sub o
.param @=7
R1 o 0 {@*1@*#*1k}
I1 0 o 1m
.ends
X1 x sub
)");
}

TEST(ParserPsaCompare, ScaleSuffixNamedFuncFormalMatchesNgspice47) {
    expect_scale_suffix_decks_match_ngspice47("suffix_func", R"(.func fs(@) {@*5@*#}
.param pf={fs(2)}
Bf f 0 V={fs(2)}
Rf f 0 1
Vp p 0 {pf}
Rp p 0 1
)");
}

// INPevaluate, which reads B-source numbers in ngspice 47, has the mil suffix
// (25.4e-6); numparam's parseunit has not, so a .param reads 2mil as 2m.
TEST(ParserPsaCompare, MilSuffixMatchesNgspice47) {
    expect_op_matches_ngspice47("mil_suffix", R"(mil suffix
.param q=1
.param pm={2mil*1e6}
B1 b 0 V={2mil*1e6}
Rb b 0 1
B2 c 0 V=2MIL*1e6
Rc c 0 1
B3 d 0 V={q*2mil*1e6+pm}
Rd d 0 1
Vp p 0 {pm}
Rp p 0 1
.op
.end
)");
}

// A reduced Infineon CoolMOS subcircuit (SPI11N60CFD_L0): a LEVEL=3 power
// MOSFET with LEVEL=1 auxiliary MOSFETs, diodes, inductors and an E-source
// gate-drain network. The operating point is reached by dynamic gmin
// stepping on a near-singular matrix, where the Markowitz pivot tie-breaks
// decide the answer. ngspice 47 sets up and loads Mos3 at DEVices index 39
// (dev.c static_devices[]), after Mos1 (37). Loading Mos3 before Mos1
// changes the pivot order and gives v(net_source) = 0.15625 instead of
// 47's 0.1544332 (Sparse and KLU in 47 agree). The operating point comes
// from dynamic gmin stepping, and 47 reports the iterate its final solve
// converged against (CKTrhsOld).
TEST(ParserPsaCompare, CoolmosMos3LoadOrderMatchesNgspice47) {
    psa_configuration();
    const std::string path =
        std::string(TEST_CIRCUITS_DIR) + "/coolmos_spi11n60cfd_mos3_order.cir";
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    EXPECT_NEAR(expected.voltage("net_source"), 0.1544332, 1e-7);
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

// ngspice 47 pspice_compat (inpcompat.c:1281-1285) turns a VSWITCH card with
// VON/VOFF into a pswitch whose r_off is 1e6 when ROFF is absent (not the
// 1e12 of ifspec.ifs). The divider node sits at 5 V * (1 ohm / r_off) above
// the switch that is off.
TEST(ParserPsaCompare, VswitchVonVoffDefaultsRoffToOneMegaohm) {
    expect_op_matches_ngspice47("vswitch_von_roff", R"(VSWITCH von/voff without ROFF
V1 in 0 5
S1 in x c 0 SWNO
S2 x 0 c2 0 SWNC
Vc c 0 0
Vc2 c2 0 3
.model SWNO vswitch (von=2.4 voff=0.8)
.model SWNC vswitch (von=0.8 voff=2.4)
.op
.end
)");
}

// cm_pswitch INIT (xtradev/pswitch/cfunc.mod) widens equal thresholds to
// cntl_on+0.001, cntl_off-0.001 and then uses the log-cubic form, so a control
// at the threshold sits inside the band (here 5 V*(1/r)/... at mid-band).
TEST(ParserPsaCompare, VswitchEqualVonVoffWidensBandOp) {
    for (const char* vc : {"0.9", "0.99", "0.9995", "1", "1.0003", "1.0008", "1.01", "1.2"}) {
        expect_op_matches_ngspice47(std::string("vswitch_equal_op_") + vc,
            std::string("VSWITCH von equal voff\nV1 in 0 5\nS1 in x c 0 SWE\n"
                        "R1 x 0 1k\nVc c 0 ") + vc +
            "\n.model SWE vswitch (von=1 voff=1 ron=10 roff=1e5)\n.op\n.end\n");
    }
}

TEST(ParserPsaCompare, VswitchEqualVonVoffDcSweepThroughBand) {
    expect_dc_sweep_matches_ngspice47("vswitch_equal_sweep", R"(VSWITCH equal sweep
V1 in 0 5
S1 in x c 0 SWE
R1 x 0 1k
Vc c 0 0
.model SWE vswitch (von=1 voff=1 ron=10 roff=1e5)
.dc Vc 0.99 1.01 0.0002
.end
)");
}

TEST(ParserPsaCompare, VswitchEqualVonVoffTransientCrossing) {
    expect_tran_matches_ngspice47("vswitch_equal_tran", R"(VSWITCH equal tran
V1 in 0 5
S1 in x c 0 SWE
R1 x 0 1k
C1 x 0 1u
Vc c 0 PWL(0 0.99 1m 1.01 2m 0.99)
.model SWE vswitch (von=1 voff=1 ron=10 roff=1e5)
.tran 10u 2m
.end
)", {1e-6, 1e-12});
}

// inpcompat.c:1527-1531: the ISWITCH form has the same r_off default.
TEST(ParserPsaCompare, IswitchIonIoffDefaultsRoffToOneMegaohm) {
    expect_op_matches_ngspice47("iswitch_ion_roff", R"(ISWITCH ion/ioff without ROFF
V1 in 0 5
W1 in x Vs1 SWN
R1 x 0 1k
W2 x y Vs2 SWN
R2 y 0 1k
Vs1 c 0 0
Rc c 0 1
Vs2 c2 0 0
Rc2 c2 0 1
.model SWN iswitch (ion=1m ioff=0.5m)
.op
.end
)");
}

// inpcompat.c:1223-1240: a VSWITCH card with VT or VH becomes the native SW
// with ron=1 and roff=1e12 written in, so the off conductance is 1e-12 and
// not CKTgmin. VON/VOFF on the same card are an unrecognized parameter of SW.
TEST(ParserPsaCompare, VswitchVtFormWritesRoffAndIgnoresVon) {
    expect_op_matches_ngspice47("vswitch_vt_roff", R"(VSWITCH vt form
.options gmin=1e-6
V1 in 0 5
S1 in x c 0 SWA
R1 x 0 1k
S2 x 0 c 0 SWB
Vc c 0 0
.model SWA vswitch (vt=1 vh=0.1)
.model SWB vswitch (vt=1 von=2 voff=0.5)
.op
.end
)");
}

// A card spelled SW is read natively: 47 does not translate it, so VON and VOFF
// are ignored and the off conductance is CKTgmin.
TEST(ParserPsaCompare, NativeSwIgnoresVonVoff) {
    expect_op_matches_ngspice47("sw_von_ignored", R"(SW with von/voff
.options gmin=1e-6
V1 in 0 5
S1 in x c 0 SWA
R1 x 0 1k
Vc c 0 0
.model SWA sw (von=2.4 voff=0.8)
.op
.end
)");
}

// A smooth ISWITCH becomes an aswitch XSPICE device, so cktdojob.c lowers
// trtol to 1 when the circuit holds it. The switch is held fully on (the
// control current is above ION), so the step control of the RC pulse response
// is the only thing that differs.
TEST(ParserPsaCompare, IswitchPresenceLowersTransientTrtol) {
    expect_tran_matches_ngspice47("iswitch_tran_trtol", R"(ISWITCH sets trtol 1
Vp in 0 PULSE(0 5 0.1m 0.2m 0.2m 0.5m 2m)
W1 in x Vs SWN
C1 x 0 1u
R1 x 0 2k
Vs c 0 0
Ic 0 c 2m
.model SWN iswitch (ion=1m ioff=0.2m ron=10 roff=1e5)
.tran 10u 3m
.end
)", {1e-6, 1e-12});
}

// inpcompat.c:1520-1568 turns an ISWITCH card with ION/IOFF into
// "aW1 %vnam(Vs) %gd(in x) aSWN" with an aswitch model, log=TRUE limit=TRUE.
// cm_aswitch (xtradev/aswitch/cfunc.mod) is log-linear,
// r = r_on*exp(ln(r_off/r_on)/(cntl_on-cntl_off)*(cntl_on-i)), clamped to
// [r_on, r_off], not the cubic of pswitch. With the control at 0.7 mA,
// r = 10*exp(9.2103*0.6) = 2512 ohm and v(x) = 1.4237 V. W2 runs the other
// way (ion < ioff).
TEST(ParserPsaCompare, IswitchInBandOperatingPointMatchesNgspice47) {
    expect_op_matches_ngspice47("iswitch_in_band_op", R"(ISWITCH in band op
V1 in 0 5
W1 in x Vs SWN
R1 x 0 1k
W2 x 0 Vs SWR
Vs c 0 0
Ic 0 c 0.7m
.model SWN iswitch (ion=1m ioff=0.5m ron=10 roff=1e5)
.model SWR iswitch (ion=0.4m ioff=0.9m ron=100 roff=1e4)
.op
.end
)");
}

// cm_aswitch raises r_on to 1e-3 but, unlike pswitch, does not cap r_off at
// 1e12: the switch that is off is 1e14 ohm, so v(x) = 5 V * 1e12/(1e14+1e12).
TEST(ParserPsaCompare, IswitchOffResistanceAboveTeraohmIsKept) {
    expect_op_matches_ngspice47("iswitch_roff_1e14", R"(ISWITCH roff above 1e12
V1 in 0 5
W1 in x Vs SWN
R1 x 0 1e12
Vs c 0 0
Ic 0 c 0.1m
.model SWN iswitch (ion=1m ioff=0.5m ron=10 roff=1e14)
.op
.end
)");
}

// With |ION-IOFF| < 1e-12 cm_aswitch prints its CONTROL error and returns, so
// MIFload loads the zeroed output and partials: the switch is open.
TEST(ParserPsaCompare, IswitchEqualOnOffCurrentsIsAnOpenSwitch) {
    expect_op_matches_ngspice47("iswitch_degenerate", R"(ISWITCH ion equal ioff
V1 in 0 5
W1 in x Vs SWN
R1 x 0 1k
R2 in x 1meg
Vs c 0 0
Ic 0 c 0.7m
.model SWN iswitch (ion=1m ioff=1m ron=10 roff=1e5)
.op
.end
)");
}

// A sweep of the control current from below IOFF to above ION, through both
// clamps and the log-linear band, for both orientations.
TEST(ParserPsaCompare, IswitchSweepThroughBandMatchesNgspice47) {
    expect_dc_sweep_matches_ngspice47("iswitch_band_sweep", R"(ISWITCH sweep through band
V1 in 0 5
W1 in x Vs SWN
R1 x 0 1k
W2 x 0 Vs SWR
Vs c 0 0
Ic 0 c 0
.model SWN iswitch (ion=1m ioff=0.5m ron=10 roff=1e5)
.model SWR iswitch (ion=0.4m ioff=0.9m ron=100 roff=1e4)
.dc Ic 0.2m 1.2m 0.02m
.end
)");
}

// The control current swings 0.55 mA to 0.95 mA, inside the band, while C1
// integrates the switch current. MIFload limits both analog inputs and starts
// each time point from their state1 values (MODEINITPRED).
TEST(ParserPsaCompare, IswitchInBandTransientMatchesNgspice47) {
    expect_tran_matches_ngspice47("iswitch_in_band_tran", R"(ISWITCH in band tran
V1 in 0 5
W1 in x Vs SWN
R1 x 0 1k
C1 x 0 1u
Vs c 0 0
Ic 0 c SIN(0.75m 0.2m 1k)
.model SWN iswitch (ion=1m ioff=0.5m ron=10 roff=1e5)
.tran 10u 3m
.end
)", {1e-6, 1e-12});
}

// ngspice 47 defect: cm_aswitch's MIF_AC branch sets AC_GAIN(out,out) =
// -1/r and AC_GAIN(out,cntl_in) = -pi_pcntl (aswitch/cfunc.mod), while its DC
// branch sets PARTIAL(out,out) = +1/r, and MIFload (mifload.c, MIF_VCIS and
// MIF_ICIS cases) stamps ac_gain and partial with the same sign (cm_gain uses
// the same sign for both). 47's .ac therefore sees a negative resistor:
// v(x) = -0.705 for this passive divider, although its own .op gives
// dv(x)/dv(in) = +0.285. neospice linearizes the switch (+1/r, and the control
// gain in the band), which is what 47 computes for the equivalent B source.
TEST(ParserPsaCompare, IswitchAcIsTheLinearizationNotNgspice47Negation) {
    psa_configuration();
    const auto original = write_deck("iswitch_ac", R"(ISWITCH in band ac
V1 in 0 dc 5 ac 1
W1 in x Vs SWN
R1 x 0 1k
Vs c 0 0
Ic 0 c dc 0.7m ac 1u
.model SWN iswitch (ion=1m ioff=0.5m ron=10 roff=1e5)
.ac dec 2 1 1k
.end
)");
    const auto equivalent = write_deck("iswitch_ac_equivalent", R"(ISWITCH as a B source
V1 in 0 dc 5 ac 1
B1 in x I = v(in,x) / min(max(10*exp(ln(1e5/10)/(1m-0.5m)*(1m-i(Vs))), 10), 1e5)
R1 x 0 1k
Vs c 0 0
Ic 0 c dc 0.7m ac 1u
.ac dec 2 1 1k
.end
)");
    NgspiceRunner ngspice;
    const auto ng_equivalent = ngspice.run_ac(equivalent);
    ASSERT_TRUE(ng_equivalent.status.converged) << ngspice.diagnostics();
    NgspiceRunner ngspice_original;
    const auto ng_original = ngspice_original.run_ac(original);
    ASSERT_TRUE(ng_original.status.converged) << ngspice_original.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(original);
    const auto neo = std::get<ACResult>(sim.run(ckt).analysis);
    const auto cmp = compare_ac(ng_equivalent, neo, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
    // 47 still has the defect on the original deck.
    EXPECT_NEAR(ng_original.voltage("x").front().real(), -0.7049982, 1e-6);
    EXPECT_NEAR(neo.voltage("x").front().real(), 0.3035056041, 1e-9);
    std::filesystem::remove(original);
    std::filesystem::remove(equivalent);
}

// ngspice 47 defect: cm_pswitch's MIF_AC branch (xtradev/pswitch/cfunc.mod)
// sets AC_GAIN(out,out) = -1/r and AC_GAIN(out,cntl_in) = -pi_pcntl, while the
// DC load takes cm_analog_auto_partial, whose out,out partial is +1/r, and
// MIFload stamps ac_gain and partial with the same sign. Its pi_pcntl also
// omits the factor 1/(cntl_on-cntl_off). 47's .ac therefore sees a negative
// resistor. neospice stamps the true linearization of the DC model (+1/r, the
// control gain inside the band, zero where r is clamped, no load on the
// control port), which is what 47 computes for the equivalent B source.
static void expect_vswitch_ac_is_linearization(const std::string& tag,
                                               const std::string& ctrl_dc,
                                               double ng_original_x_real,
                                               bool pin_original = true) {
    psa_configuration();
    const auto original = write_deck("vswitch_ac_" + tag,
        "VSWITCH ac " + tag + R"(
V1 in 0 dc 5 ac 1
S1 in x c 0 SWN
R1 x 0 1k
Vc c 0 dc )" + ctrl_dc + R"( ac 1m
.model SWN vswitch (von=2 voff=1 ron=10 roff=1e4)
.ac dec 2 1 1k
.end
)");
    // cm_pswitch with log=TRUE: r = exp(logmean + c1*m - c3*m^3), m the
    // control clamped to [voff, von], scaled to [-0.5, 0.5].
    const auto equivalent = write_deck("vswitch_ac_equivalent_" + tag,
        "VSWITCH as a B source " + tag + R"(
.param lr = {ln(10/1e4)}
.param lm = {ln(sqrt(10*1e4))}
V1 in 0 dc 5 ac 1
B1 in x I = v(in,x) / exp(lm + 1.5*lr*(min(max(v(c),1),2)-1.5) - 2*lr*(min(max(v(c),1),2)-1.5)*(min(max(v(c),1),2)-1.5)*(min(max(v(c),1),2)-1.5))
R1 x 0 1k
Vc c 0 dc )" + ctrl_dc + R"( ac 1m
.ac dec 2 1 1k
.end
)");
    NgspiceRunner ngspice;
    const auto ng_equivalent = ngspice.run_ac(equivalent);
    ASSERT_TRUE(ng_equivalent.status.converged) << ngspice.diagnostics();
    NgspiceRunner ngspice_original;
    const auto ng_original = ngspice_original.run_ac(original);
    ASSERT_TRUE(ng_original.status.converged) << ngspice_original.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(original);
    const auto neo = std::get<ACResult>(sim.run(ckt).analysis);
    const auto cmp = compare_ac(ng_equivalent, neo, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
    if (pin_original) {
        // 47 still has the defect on the original deck.
        EXPECT_NEAR(ng_original.voltage("x").front().real(),
                    ng_original_x_real, 1e-5);
    }
    std::filesystem::remove(original);
    std::filesystem::remove(equivalent);
}

TEST(ParserPsaCompare, VswitchAcInBandIsTheLinearizationNotNgspice47Negation) {
    expect_vswitch_ac_is_linearization("band", "1.5", 1.480679);
}

TEST(ParserPsaCompare, VswitchAcFullyOnIsTheLinearizationNotNgspice47Negation) {
    expect_vswitch_ac_is_linearization("on", "3", 1.010101);
}

TEST(ParserPsaCompare, VswitchAcFullyOffIsTheLinearizationNotNgspice47Negation) {
    expect_vswitch_ac_is_linearization("off", "0.2", -0.111111);
}

// ako_model() / find_model (inpcompat.c:190-331) take the AKO base from the
// enclosing subcircuit first and from the top level only when the subcircuit
// has no such model. The subcircuit's QON must inherit its local QN (BF=300),
// not the top-level QN (BF=20).
TEST(ParserPsaCompare, AkoBaseResolvesInEnclosingSubcircuitFirst) {
    expect_op_matches_ngspice47("ako_scope", R"(AKO scope
.model QN NPN(BF=20 IS=1e-14)
.model QTOP AKO:QN NPN(RC=1)
.subckt amp c b e
.model QN NPN(BF=300 IS=1e-14)
.model QON AKO:QN NPN(RC=2)
Q1 c b e QON
.ends
X1 c b 0 amp
Q2 c2 b 0 QTOP
VC c 0 5
VC2 c2 0 5
IB 0 b 10u
.op
.end
)");
}

namespace {
std::string mos_level_deck(const std::string& model_line, const std::string& title) {
    return title + "\nVdd d 0 1\nVg g 0 1.2\nM1 d g 0 0 nm W=10u L=1u\n" + model_line +
           "\n.op\n.end\n";
}
} // namespace

// ngspice 47 inpcompat.c:754-810 (pspice_compat) rewrites an NMOS/PMOS card
// with LEVEL=6 or 7 to "level=8 version=3.2.4 <text after the level token>",
// so both run as BSIM3v32. neospice used to refuse level 6 and run level 7 as
// a BSIM3 v3.3. Text before the level token is dropped by the rewrite.
TEST(ParserPsaCompare, MosLevel6And7RunAsBsim3v32LikeNgspice47) {
    expect_op_matches_ngspice47("mos_l7", mos_level_deck(".model nm NMOS level=7", "level 7"));
    expect_op_matches_ngspice47("mos_l6", mos_level_deck(".model nm NMOS level=6", "level 6"));
    expect_op_matches_ngspice47(
        "mos_l7_tail", mos_level_deck(".model nm NMOS level=7 vth0=0.35 u0=300", "level 7 tail"));
    expect_op_matches_ngspice47(
        "mos_l7_head", mos_level_deck(".model nm NMOS vth0=0.9 level=7 u0=300", "level 7 head"));
    expect_op_matches_ngspice47(
        "mos_l7_pmos", "level 7 pmos\nVdd d 0 -1\nVg g 0 -1.2\nM1 d g 0 0 nm W=10u L=1u\n"
                       ".model nm PMOS level=7\n.op\n.end\n");
}

// The same rewrite sends LEVEL=8 to level=14 version=4.5.0, which is BSIM4v5
// in 47 (inpdomod.c:297-300). neospice has no BSIM4v5 device and refuses the
// card, naming the version, instead of running it as BSIM3.
TEST(ParserPsaCompare, MosLevel8IsRefusedAsBsim4v5) {
    psa_configuration();
    const auto path = write_deck("mos_l8", mos_level_deck(".model nm NMOS level=8", "level 8"));
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    try {
        sim.load(path);
        ADD_FAILURE() << "neospice accepted a LEVEL=8 card in PSpice mode";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("Unsupported model VERSION"), std::string::npos)
            << e.what();
        EXPECT_NE(std::string(e.what()).find("BSIM4v5"), std::string::npos) << e.what();
    }
    std::filesystem::remove(path);
}

// Proven ngspice 47 defect, pinned so the corpus defect list stays honest.
// In PSpice mode 47 defines `.func pwrs(x, a) { sgn(x) * pow(x, a) }`
// (frontend/inpcompat.c:701), and pow is PTpower (spicelib/parser/ptfuncs.c),
// which returns pow(x, round(a)) for x < 0 and an integer a, and 0 otherwise.
// So pwrs(-2, 1) is +2 and pwrs(-2, 1.5) is 0. PSpice defines PWRS(x, y) as
// -|x|^y for x < 0 (PSpice User's Guide v10.2, Table 3-4); neospice evaluates
// that definition. pwr follows 47 in PSpice mode (pwr is pow there), so
// pwr(-2, 1.5) is 0 in both.
TEST(ParserPsaCompare, PwrsNegativeBaseIsPspiceNotNgspice47) {
    psa_configuration();
    const auto path = write_deck("pwrs_negative", R"(pwrs with a negative base
V1 a 0 -2
E1 s1 0 VALUE={PWRS(V(a),1)}
E2 s15 0 VALUE={PWRS(V(a),1.5)}
E3 p15 0 VALUE={PWR(V(a),1.5)}
R1 s1 0 1k
R2 s15 0 1k
R3 p15 0 1k
.op
.end
)");
    NgspiceRunner ngspice;
    const auto ng = ngspice.run_dc(path);
    ASSERT_TRUE(ng.status.converged) << ngspice.diagnostics();
    EXPECT_NEAR(ng.node_voltages.at("v(s1)"), 2.0, 1e-12);
    EXPECT_NEAR(ng.node_voltages.at("v(s15)"), 0.0, 1e-12);
    EXPECT_NEAR(ng.node_voltages.at("v(p15)"), 0.0, 1e-12);
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto neo = sim.run_dc(ckt);
    ASSERT_TRUE(neo.status.converged);
    EXPECT_NEAR(neo.node_voltages.at("v(s1)"), -2.0, 1e-12);
    EXPECT_NEAR(neo.node_voltages.at("v(s15)"), -std::pow(2.0, 1.5), 1e-12);
    EXPECT_NEAR(neo.node_voltages.at("v(p15)"), 0.0, 1e-12);
    std::filesystem::remove(path);
}

// ngspice 47 inp_read (inpcom.c:1817-1819) lowercases every input line except
// .lib/.include lines, so "A" and "a" name one node, "V1" and "v1" one
// instance, and every output vector name is lowercase.
TEST(ParserPsaCompare, NodeNamesAreCaseInsensitiveLikeNgspice47) {
    expect_op_matches_ngspice47("node_case_top", R"(node names fold case
V1 A 0 1
R1 a b 1k
R2 B 0 1k
.op
.end
)");
}

TEST(ParserPsaCompare, SubcircuitNodeNamesAreCaseInsensitiveLikeNgspice47) {
    expect_op_matches_ngspice47("node_case_subckt", R"(subcircuit names fold case
.subckt DIV IN Out
R1 in MID 1k
R2 mid OUT 1k
R3 out 0 2k
.ends Div
V1 Top 0 2
X1 top OUTX div
Xb TOP outb DIV
Rl outx 0 1meg
Rb OUTB 0 2meg
.op
.end
)");
}

TEST(ParserPsaCompare, ControllingSourceNamesAreCaseInsensitiveLikeNgspice47) {
    expect_op_matches_ngspice47("node_case_control", R"(controlling names fold case
Vsense IN 0 1
R1 in 0 1k
F1 0 A vSENSE 2
Ra a 0 1k
H1 B 0 VSENSE 1k
Rb b 0 1k
E1 C 0 A 0 2
Rc c 0 1k
G1 0 D a 0 1m
Rd d 0 1k
Bc E 0 I=I(vsense)*2
Re e 0 1k
.op
.end
)");
}

// The nodeset picks which of the two stable solutions the operating point
// takes; v(q) is 0 without it.
TEST(ParserPsaCompare, NodesetNodeNameIsCaseInsensitiveLikeNgspice47) {
    expect_op_matches_ngspice47("node_case_nodeset", R"(nodeset name folds case
B1 Q 0 V=tanh(4*v(q))
R1 q 0 1k
.nodeset V(Q)=-0.9
.op
.end
)");
}

TEST(ParserPsaCompare, IcNodeNameIsCaseInsensitiveLikeNgspice47) {
    expect_tran_matches_ngspice47("node_case_ic", R"(ic name folds case
V1 in 0 1
R1 in A 1k
C1 a 0 1u
R2 A 0 1k
.ic V(a)=0.3
.tran 10u 20u uic
.end
)", {1e-6, 1e-12});
}

TEST(ParserPsaCompare, CoupledInductorNamesAreCaseInsensitiveLikeNgspice47) {
    expect_tran_matches_ngspice47("node_case_k", R"(K names fold case
V1 in 0 sin(0 1 1k)
R1 in A 10
L1 a 0 1m
L2 B 0 1m
R2 b 0 100
K1 l1 L2 0.9
.tran 10u 100u
.end
)", {1e-6, 1e-12});
}

// .save keeps exactly the two named vectors under their lowercase names, the
// .print card names them in another case, and each .meas reads the node whatever case it is written in; the measurement
// names are lowercase.
TEST(ParserPsaCompare, SaveAndMeasNamesAreCaseInsensitiveLikeNgspice47) {
    const std::string text = R"(save and meas names fold case
V1 IN 0 pulse(0 1 0 1u 1u 10u 20u)
R1 in OUT 1k
C1 out 0 1n
.tran 0.1u 20u
.meas tran TRISE trig V(Out) val=0.1 rise=1 targ v(OUT) val=0.9 rise=1
.meas tran Vmax MAX V(out)
.meas tran Imax MAX I(V1)
.save V(Out) I(v1)
.print tran V(OUT) I(V1)
.end
)";
    expect_tran_matches_ngspice47("node_case_save", text, {1e-6, 1e-12});

    // 47 prints each result (measure.c:470-494) and keeps it only as a
    // numparam parameter; NGSPICE_MEAS_PRECISION sets the printed digits.
    psa_configuration();
    const auto path = write_deck("node_case_meas", text);
    ::setenv("NGSPICE_MEAS_PRECISION", "15", 1);
    NgspiceRunner ngspice;
    ASSERT_FALSE(ngspice.run_transient(path).time.empty()) << ngspice.diagnostics();
    ::unsetenv("NGSPICE_MEAS_PRECISION");
    std::map<std::string, double> expected;
    {
        std::istringstream out(ngspice.diagnostics());
        std::string line;
        while (std::getline(out, line)) {
            std::istringstream fields(line);
            std::string channel, name, eq;
            double value = 0;
            if (fields >> channel >> name >> eq >> value && channel == "stdout" && eq == "=")
                expected[name] = value;
        }
    }
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(run.measures.has_value());
    const auto& actual = run.measures->values;
    for (const char* name : {"trise", "vmax", "imax"}) {
        SCOPED_TRACE(name);
        ASSERT_TRUE(expected.count(name)) << "ngspice 47 has no vector " << name;
        ASSERT_TRUE(actual.count(name)) << "neospice has no measurement " << name;
        EXPECT_NEAR(actual.at(name), expected.at(name),
                    1e-6 * std::abs(expected.at(name)) + 1e-15);
    }
    // Callers may look a vector up in any case, as 47 findvec does.
    const auto& tran = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(&tran.voltage("OUT"), &tran.voltage("out"));
    EXPECT_EQ(&tran.current("V1"), &tran.current("v1"));
    EXPECT_NO_THROW((void)ckt.find_node("OuT"));
    std::filesystem::remove(path);
}
