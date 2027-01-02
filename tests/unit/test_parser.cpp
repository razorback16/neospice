#include <gtest/gtest.h>
#include "parser/netlist_parser.hpp"
#include "api/neospice.hpp"
#include "devices/vcvs.hpp"
#include "devices/vccs.hpp"
#include "devices/vcvs_nonlinear.hpp"
#include "devices/vccs_nonlinear.hpp"
#include "devices/cccs_nonlinear.hpp"
#include "devices/ccvs_nonlinear.hpp"
#include "devices/switch.hpp"

using namespace neospice;

TEST(Parser, ModelExpressionsPreserveGroupingAndParameters) {
    const auto card = parse_model_card({".model", "QM",
        "NPN (BF={2 * (50 + 10)}, IS='10 * 1e-15') VAF={voltage}"},
        {{"voltage", 80.0}});
    EXPECT_DOUBLE_EQ(card.params.at("bf"), 120.0);
    EXPECT_DOUBLE_EQ(card.params.at("is"), 1e-14);
    EXPECT_DOUBLE_EQ(card.params.at("vaf"), 80.0);
    EXPECT_EQ(card.params.size(), 3u);
    EXPECT_TRUE(card.temperature_expressions.empty());
}

TEST(Parser, InvalidModelExpressionsCannotUseDefaults) {
    for (const std::string value : {"{missing}", "{1 / 0}", "{2*(3+4)", "'2*(3+4)"}) {
        SCOPED_TRACE(value);
        EXPECT_THROW(parse_model_card({".model", "QM", "NPN BF=" + value}), ParseError);
    }
}

TEST(Parser, ModelTemperatureExpressionRemainsDeferred) {
    const auto card = parse_model_card({".model", "POWER",
        "VDMOS(Vto={base - slope * (TEMPER - 25)} Kp={2*10m})"},
        {{"base", 0.65}, {"slope", 0.0016}});
    EXPECT_FALSE(card.params.contains("vto"));
    ASSERT_EQ(card.temperature_expressions.size(), 1u);
    EXPECT_EQ(card.temperature_expressions.front().first, "vto");
    EXPECT_DOUBLE_EQ(card.params.at("kp"), 0.02);
    const auto numeric_override = parse_model_card({".model", "POWER",
        "VDMOS(Vto={TEMPER/100} Vto=0.7)"});
    ASSERT_EQ(numeric_override.temperature_expressions.size(), 1u);
    EXPECT_EQ(numeric_override.temperature_expressions.front().first, "vto");
    EXPECT_DOUBLE_EQ(numeric_override.params.at("vto"), 0.7);
}

TEST(Parser, ModelTempAliasRequiresPspiceCompatibility) {
    const std::string deck = "Temperature alias\nVd d 0 2\nVg g 0 1\n"
        "M1 d g 0 POWER\n.model POWER VDMOS(Vto={TEMP/100})\n.end\n";
    NetlistParser parser;
    parser.set_force_pspice_compat(false);
    EXPECT_THROW(parser.parse(deck), ParseError);
    parser.set_force_pspice_compat(true);
    EXPECT_NO_THROW(parser.parse(deck));
}

TEST(Parser, UnsupportedModelTemperatureUpdatesFailExplicitly) {
    NetlistParser parser;
    for (const std::string deck : {
        "Diode topology update\nD1 d 0 DM\n.model DM D(RS={TEMPER})\n.end\n",
        "MOS topology update\nM1 d g 0 POWER\n.model POWER VDMOS(RD={TEMPER})\n.end\n",
        "LTRA model update\nO1 a 0 b 0 LT\nR1 a 0 50\nR2 b 0 50\n"
        ".model LT LTRA(R={TEMPER} L=1u C=1n LEN=1)\n.end\n"}) {
        SCOPED_TRACE(deck);
        EXPECT_THROW(parser.parse(deck), ParseError);
    }
}

TEST(Parser, ModelTemperatureErrorIsReportedAndCircuitCanRecover) {
    Simulator sim;
    auto ckt = sim.parse("Temperature error recovery\n"
        "Vd d 0 2\nVg g 0 1\nM1 d g 0 FIRST\n"
        ".model FIRST VDMOS(Vto={TEMPER/100} Kp=.44)\n"
        "Vd2 d2 0 2\nVg2 g2 0 1\nM2 d2 g2 0 SECOND\n"
        ".model SECOND VDMOS(Vto=.5 Kp={1/(60-TEMPER)})\n.op\n.end\n");
    const auto original = sim.run_dc(ckt);
    ckt.options.temp = 333.15;
    EXPECT_THROW(sim.run_dc(ckt), ParseError);
    EXPECT_EQ(ckt.operating_point(), nullptr);
    ckt.options.temp = 300.15;
    const auto recovered = sim.run_dc(ckt);
    EXPECT_NEAR(recovered.current("vd"), original.current("vd"), 1e-12);
    EXPECT_NEAR(recovered.current("vd2"), original.current("vd2"), 1e-12);
}

TEST(Parser, ModelParametersBeforeInsideAndAfterParentheses) {
    for (const std::string body : {
             "NPN(LEVEL=4 IS=1e-14 TD=2n BF=120)",
             "NPN LEVEL=4 IS=1e-14 TD=2n BF=120",
             "NPN LEVEL=4(IS=1e-14 TD=2n) BF=120",
             "NPN LEVEL=4 (IS=1e-14 TD=2n) BF=120",
             "NPN (LEVEL=4) IS=1e-14 (TD=2n BF=120)",
             "NPN (LEVEL=4, IS=1e-14) TD=2n BF=120"}) {
        SCOPED_TRACE(body);
        const auto card = parse_model_card({".model", "QM", body});
        EXPECT_EQ(card.type, "npn");
        ASSERT_TRUE(card.params.contains("level"));
        ASSERT_TRUE(card.params.contains("is"));
        ASSERT_TRUE(card.params.contains("td"));
        ASSERT_TRUE(card.params.contains("bf"));
        EXPECT_DOUBLE_EQ(card.params.at("level"), 4.0);
        EXPECT_DOUBLE_EQ(card.params.at("is"), 1e-14);
        EXPECT_DOUBLE_EQ(card.params.at("td"), 2e-9);
        EXPECT_DOUBLE_EQ(card.params.at("bf"), 120.0);
    }
}

TEST(Parser, ResistorDivider) {
    std::string netlist = R"(
Resistor Divider
V1 in 0 DC 10
R1 in mid 1k
R2 mid 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.num_nodes(), 2); // in, mid
    EXPECT_EQ(ckt.devices().size(), 3u); // V1, R1, R2
    EXPECT_EQ(ckt.analyses.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<OpCmd>(ckt.analyses[0]));
}

TEST(Parser, TransientAnalysis) {
    std::string netlist = R"(
RC Circuit
V1 in 0 PULSE(0 5 0 1n 1n 10u 20u)
R1 in out 1k
C1 out 0 1u
.tran 0.1u 50u
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 3u);
    ASSERT_EQ(ckt.analyses.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<TranCmd>(ckt.analyses[0]));
    auto& tran = std::get<TranCmd>(ckt.analyses[0]);
    EXPECT_NEAR(tran.tstep, 0.1e-6, 1e-12);
    EXPECT_NEAR(tran.tstop, 50e-6, 1e-12);
}

TEST(Parser, ACAnalysis) {
    std::string netlist = R"(
AC Test
V1 in 0 DC 0 AC 1
R1 in out 1k
C1 out 0 1n
.ac dec 10 1 1g
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    ASSERT_EQ(ckt.analyses.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<ACCmd>(ckt.analyses[0]));
    EXPECT_EQ(std::get<ACCmd>(ckt.analyses[0]).npoints, 10);
}

// Found by fuzzing: an incomplete second .dc group read past the token list,
// and an out-of-range AC point count was cast to int.
TEST(Parser, MalformedSweepCountsAreRejectedSafely) {
    NetlistParser parser;
    auto dc = parser.parse("t\nV1 a 0 1\nV2 b 0 1\nR1 a b 1k\n.dc V1 0 1 0.1 V2 0 1\n.end\n");
    ASSERT_EQ(dc.analyses.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<DCSweepCmd>(dc.analyses[0]));
    EXPECT_EQ(std::get<DCSweepCmd>(dc.analyses[0]).params.size(), 1u);

    NetlistParser parser2;
    auto ac = parser2.parse("t\nV1 a 0 AC 1\nR1 a 0 1k\n.ac dec 1e13 1 10\n.end\n");
    EXPECT_TRUE(ac.analyses.empty());
}

TEST(Parser, DiodeWithModel) {
    std::string netlist = R"(
Diode Test
V1 in 0 5
R1 in out 1k
D1 out 0 MYDIODE
.model MYDIODE D(Is=1e-14 N=1.0 Cj0=1p Vj=0.7)
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 3u);
}

TEST(Parser, BElementVoltageMode) {
    // B element (behavioral voltage source) should parse without throwing.
    std::string netlist = R"(
B Element Test
V1 in 0 DC 2.0
R1 out 0 1k
B1 out 0 V={V(in)*2}
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    // V1 + R1 + B1 = 3 devices
    EXPECT_EQ(ckt.devices().size(), 3u);
}

TEST(Parser, BElementCurrentMode) {
    // B element (behavioral current source) should parse without throwing.
    std::string netlist = R"(
B Element Current Test
V1 in 0 DC 1.0
R1 out 0 1k
B1 out 0 I={V(in)*1m}
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 3u);
}

TEST(Parser, VCVSElement) {
    // E element should parse without throwing
    std::string netlist = R"(
VCVS Test
V1 in 0 DC 2.0
E1 out 0 in 0 3.0
R1 out 0 1k
.op
.end
)";
    NetlistParser parser;
    // Should not throw
    EXPECT_NO_THROW(parser.parse(netlist));
}

TEST(Parser, Options) {
    std::string netlist = R"(
Options Test
V1 in 0 5
R1 in 0 1k
.options reltol=1e-4 abstol=1e-15
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_NEAR(ckt.options.reltol, 1e-4, 1e-10);
    EXPECT_NEAR(ckt.options.abstol, 1e-15, 1e-20);
}

TEST(Parser, InductorElement) {
    std::string netlist = R"(
Inductor Test
V1 in 0 5
L1 in out 10m
R1 out 0 100
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 3u);
}

// ============================================================
// .func directive support
// ============================================================

TEST(Parser, FuncInParam) {
    // .func used in .param expression
    std::string netlist = R"(
Func in Param
.func square(x) {x*x}
.param myval=square(3)
V1 out 0 DC 1
R1 out 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 2u);
}

TEST(Parser, FuncMultipleDefinitions) {
    // Multiple .func definitions
    std::string netlist = R"(
Multiple Funcs
.func square(x) {x*x}
.func double(x) {2*x}
.param a=square(3)
.param b=double(a)
V1 out 0 DC 1
R1 out 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 2u);
}

TEST(Parser, StepParamParsing) {
    Simulator sim;
    auto ckt = sim.parse(R"(
Test step
R1 1 0 1k
V1 1 0 1
.step param rval 100 10k 100
.op
.end
)");
    ASSERT_EQ(ckt.step_commands.size(), 1u);
    EXPECT_EQ(ckt.step_commands[0].kind, StepCommand::PARAM);
    EXPECT_EQ(ckt.step_commands[0].name, "rval");
    EXPECT_DOUBLE_EQ(ckt.step_commands[0].start, 100.0);
    EXPECT_DOUBLE_EQ(ckt.step_commands[0].stop, 10e3);
    EXPECT_DOUBLE_EQ(ckt.step_commands[0].step, 100.0);
}

TEST(Parser, StepSourceParsing) {
    Simulator sim;
    auto ckt = sim.parse(R"(
Test step
R1 1 0 1k
V1 1 0 1
.step V1 0 5 0.1
.op
.end
)");
    ASSERT_EQ(ckt.step_commands.size(), 1u);
    EXPECT_EQ(ckt.step_commands[0].kind, StepCommand::SOURCE);
    EXPECT_EQ(ckt.step_commands[0].name, "v1");
}

TEST(Parser, StepTempParsing) {
    Simulator sim;
    auto ckt = sim.parse(R"(
Test step
R1 1 0 1k
V1 1 0 1
.step temp -40 125 5
.op
.end
)");
    ASSERT_EQ(ckt.step_commands.size(), 1u);
    EXPECT_EQ(ckt.step_commands[0].kind, StepCommand::TEMP);
}

TEST(Parser, EElementValueWithoutEquals) {
    std::string netlist = R"(
E VALUE without equals
V1 in 0 DC 1
E1 out 0 VALUE {V(in)*2}
R1 out 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 4u);
}

TEST(Parser, GElementValueWithoutEquals) {
    std::string netlist = R"(
G VALUE without equals
V1 in 0 DC 1
G1 out 0 VALUE {V(in)*0.001}
R1 out 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    EXPECT_EQ(ckt.devices().size(), 4u);
}

TEST(Parser, AKOCrossScopeResolution) {
    std::string netlist = R"(
AKO cross-scope test
.subckt mybjt C B E
.model QON NPN(BF=100 IS=1e-14)
.model QP AKO:QON NPN(BF=200)
Q1 C B E QP
.ends
X1 col base 0 mybjt
VCC col 0 5
VBB base 0 0.7
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    bool has_bjt = false;
    for (const auto& dev : ckt.devices()) {
        if (dev->name().find("q1") != std::string::npos)
            has_bjt = true;
    }
    EXPECT_TRUE(has_bjt);
}

// ============================================================
// Parenthesized control node pairs in E and G elements
// ============================================================

TEST(Parser, EElementParenthesizedControlNodes) {
    // E1 2 0 (3,4) 2.0 — linear VCVS with parenthesized control pair
    std::string netlist = R"(
VCVS paren control nodes
V1 3 0 DC 1
E1 2 0 (3,4) 2.0
R1 2 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    // V1, E1, R1 = 3 devices
    EXPECT_EQ(ckt.devices().size(), 3u);
    bool found_vcvs = false;
    for (const auto& dev : ckt.devices()) {
        if (dynamic_cast<const VCVS*>(dev.get()) != nullptr) {
            found_vcvs = true;
        }
    }
    EXPECT_TRUE(found_vcvs) << "Expected VCVS device to be parsed correctly";
}

TEST(Parser, GElementParenthesizedControlNodes) {
    // G1 2 0 (3,4) 1e-3 — linear VCCS with parenthesized control pair
    std::string netlist = R"(
VCCS paren control nodes
V1 3 0 DC 1
G1 2 0 (3,4) 1e-3
R1 2 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    // V1, G1, R1 = 3 devices
    EXPECT_EQ(ckt.devices().size(), 3u);
    bool found_vccs = false;
    for (const auto& dev : ckt.devices()) {
        if (dynamic_cast<const VCCS*>(dev.get()) != nullptr) {
            found_vccs = true;
        }
    }
    EXPECT_TRUE(found_vccs) << "Expected VCCS device to be parsed correctly";
}

TEST(Parser, SElementParenthesizedNodePairsTopLevel) {
    // S1 (n+,n-) (nc+,nc-) model — fully parenthesized form at top level.
    // Tokenizes to 4 whitespace tokens; must not be rejected by the size guard.
    std::string netlist = R"(
VSWITCH paren node pairs
V1 10 0 DC 10
V40 40 0 DC 8
S1 (10,11) (40,0) SwModel
RL 11 0 1k
.MODEL SwModel VSWITCH (Ron=1 Roff=1MEG Von=5 Voff=0)
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    bool found_vswitch = false;
    for (const auto& dev : ckt.devices()) {
        if (dynamic_cast<const VSwitch*>(dev.get()) != nullptr) {
            found_vswitch = true;
        }
    }
    EXPECT_TRUE(found_vswitch) << "Expected VSwitch device to be parsed from fully-paren form";
}

TEST(Parser, SElementMixedFlatAndParenNodes) {
    // S1 n+ n- (nc+,nc-) model — flat output, parenthesized control pair.
    std::string netlist = R"(
VSWITCH mixed node forms
V1 10 0 DC 10
V40 40 0 DC 8
S1 10 11 (40,0) SwModel
RL 11 0 1k
.MODEL SwModel VSWITCH (Ron=1 Roff=1MEG Von=5 Voff=0)
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    bool found_vswitch = false;
    for (const auto& dev : ckt.devices()) {
        if (dynamic_cast<const VSwitch*>(dev.get()) != nullptr) {
            found_vswitch = true;
        }
    }
    EXPECT_TRUE(found_vswitch) << "Expected VSwitch device from mixed flat/paren form";
}

TEST(Parser, EElementPolyParenthesizedNodes) {
    // EREF 98 0 POLY(2) (99,0) (50,0) 0 0.5 0.5 — POLY VCVS with parenthesized pairs
    std::string netlist = R"(
VCVS POLY paren control nodes
V1 99 0 DC 1
V2 50 0 DC 1
EREF 98 0 POLY(2) (99,0) (50,0) 0 0.5 0.5
R1 98 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    // V1, V2, EREF, R1 = 4 devices
    EXPECT_EQ(ckt.devices().size(), 4u);
    bool found_poly_vcvs = false;
    for (const auto& dev : ckt.devices()) {
        if (dynamic_cast<const NonlinearVCVS*>(dev.get()) != nullptr) {
            found_poly_vcvs = true;
        }
    }
    EXPECT_TRUE(found_poly_vcvs) << "Expected NonlinearVCVS device to be parsed correctly";
}

TEST(Parser, EElementPolyStrayLeadingParen) {
    // Some ADI macromodels (OP191/OP291/OP491 in OpAmp_AD.lib) glue a stray
    // '(' onto the POLY keyword: "E4 97 22 (POLY(1) (99,98) -0.765 1".
    // The leading '(' must not defeat POLY detection (which previously dropped
    // the device, leaving floating nodes and a singular DC system).
    std::string netlist = R"(
VCVS stray-paren POLY
R97 97 0 1k
R22 22 0 1k
R99 99 0 1k
R98 98 0 1k
E4 97 22 (POLY(1) (99,98) -0.765 1
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    const NonlinearVCVS* poly = nullptr;
    for (const auto& dev : ckt.devices()) {
        if (auto* p = dynamic_cast<const NonlinearVCVS*>(dev.get())) {
            poly = p;
            break;
        }
    }
    ASSERT_NE(poly, nullptr) << "E4 (POLY(1) was dropped instead of parsed";

    // external_nodes() returns {np, nn, ctrl_pos, ctrl_neg, ...}.
    auto nodes = poly->external_nodes();
    ASSERT_EQ(nodes.size(), 4u);
    EXPECT_EQ(nodes[0], ckt.node_index("97"));  // np
    EXPECT_EQ(nodes[1], ckt.node_index("22"));  // nn
    EXPECT_EQ(nodes[2], ckt.node_index("99"));  // ctrl pos
    EXPECT_EQ(nodes[3], ckt.node_index("98"));  // ctrl neg
}

TEST(Parser, FElementPolyCommaGluedVsenseName) {
    // TI macromodels (TLC3702/TLC3704 in tex_inst.lib) write the F-source
    // POLY form with the sensing VSource name comma-glued onto the POLY
    // token: "FOUT 30 5 POLY(1),(V1) 4E-3 -40". ngspice's MIFgettok treats
    // ( ) , as whitespace and resolves V1; neospice previously consumed the
    // first coefficient ("4E-3") as the VS name and dropped the element.
    std::string netlist = R"(
F POLY comma-glued Vsense
V1 10 11 DC 0
R1 11 0 1k
FOUT 30 5 POLY(1),(V1) 4E-3 -40
R2 30 0 1k
R3 5 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    const NonlinearCCCS* poly = nullptr;
    for (const auto& dev : ckt.devices()) {
        if (auto* p = dynamic_cast<const NonlinearCCCS*>(dev.get())) {
            poly = p;
            break;
        }
    }
    ASSERT_NE(poly, nullptr)
        << "FOUT POLY(1),(V1) was dropped instead of resolving Vsense V1";
}

TEST(Parser, FElementPolySpaceSeparatedParenVsenseName) {
    // ti.lib writes the space-separated parenthesised form:
    // "FOUT 30 5 POLY(1) (V1) 4E-3 -40". The "(V1)" token must yield V1.
    std::string netlist = R"(
F POLY space-paren Vsense
V1 10 11 DC 0
R1 11 0 1k
FOUT 30 5 POLY(1) (V1) 4E-3 -40
R2 30 0 1k
R3 5 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    const NonlinearCCCS* poly = nullptr;
    for (const auto& dev : ckt.devices()) {
        if (auto* p = dynamic_cast<const NonlinearCCCS*>(dev.get())) {
            poly = p;
            break;
        }
    }
    ASSERT_NE(poly, nullptr)
        << "FOUT POLY(1) (V1) was dropped instead of resolving Vsense V1";
}

TEST(Parser, FElementPolyCommaGluedVsenseInSubckt) {
    // Same comma-glued POLY form inside a subckt: the Vsense name must be
    // prefixed with the instance hierarchy (x1.v1) during expansion so the
    // deferred F-source resolves against the prefixed VSource device.
    std::string netlist = R"(
F POLY comma-glued Vsense in subckt
.SUBCKT BUF a b
V1 10 11 DC 0
R1 11 0 1k
FOUT a b POLY(1),(V1) 4E-3 -40
.ENDS
X1 30 5 BUF
R2 30 0 1k
R3 5 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    const NonlinearCCCS* poly = nullptr;
    for (const auto& dev : ckt.devices()) {
        if (auto* p = dynamic_cast<const NonlinearCCCS*>(dev.get())) {
            poly = p;
            break;
        }
    }
    ASSERT_NE(poly, nullptr)
        << "Subckt FOUT POLY(1),(V1) was dropped — Vsense x1.v1 unresolved";
}

TEST(Parser, HElementPolyCommaGluedVsenseName) {
    // The H-source (CCVS) POLY parser shares the same code path; exercise the
    // comma-glued form for it too.
    std::string netlist = R"(
H POLY comma-glued Vsense
V1 10 11 DC 0
R1 11 0 1k
HOUT 30 5 POLY(1),(V1) 4E-3 -40
R2 30 0 1k
R3 5 0 1k
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    const NonlinearCCVS* poly = nullptr;
    for (const auto& dev : ckt.devices()) {
        if (auto* p = dynamic_cast<const NonlinearCCVS*>(dev.get())) {
            poly = p;
            break;
        }
    }
    ASSERT_NE(poly, nullptr)
        << "HOUT POLY(1),(V1) was dropped instead of resolving Vsense V1";
}

TEST(Parser, DigitalPrimitivesFailExplicitlyRatherThanBeingDropped) {
    // ngspice 47 simulates PSpice digital primitives under `ngbehavior=psa`.
    // neospice has no digital engine, so it must reject the deck: silently
    // dropping the card returned an analog operating point for a circuit
    // missing its devices, which is how 441 corpus cases mismatched.
    NetlistParser parser;
    const std::string deck =
        "* digital primitive\n"
        "V1 in 0 DC 3.3\n"
        "R1 in a 1k\n"
        "U1 INV DPWR DGND a y IO_STD\n"
        ".MODEL IO_STD UIO (drvh=96.4 drvl=104)\n"
        "Ry y 0 1k\n"
        ".op\n"
        ".end\n";
    EXPECT_THROW(parser.parse(deck), ParseError);
}

TEST(Parser, DigitalRejectionSurvivesSubcircuitExpansion) {
    // The corpus fixtures all instantiate the digital part through an X card,
    // so the rejection has to reach an expanded instance (`x1.u1`) and not only
    // a top-level one.
    NetlistParser parser;
    const std::string deck =
        "* digital primitive inside a subcircuit\n"
        "V1 in 0 DC 3.3\n"
        "X1 in out GATE\n"
        "Rl out 0 1k\n"
        ".subckt GATE a y\n"
        "U1 INV DPWR DGND a y IO_STD\n"
        ".ends\n"
        ".MODEL IO_STD UIO (drvh=96.4 drvl=104)\n"
        ".op\n"
        ".end\n";
    EXPECT_THROW(parser.parse(deck), ParseError);
}

TEST(Parser, UncommentedProseIsRejectedLikeNgspice47) {
    // ngspice 47 reads an uncommented "Use of this ..." line as a U card and
    // stops on it (test_parser_psa_compare.cpp checks the reference run).
    // The reason names the card, not digital simulation.
    NetlistParser parser;
    const std::string deck =
        "* prose that begins with the digital device letter\n"
        "Use of this model is subject to the terms below\n"
        "V1 in 0 DC 1\n"
        "R1 in 0 1k\n"
        ".op\n"
        ".end\n";
    try {
        parser.parse(deck);
        FAIL() << "expected a parse error";
    } catch (const ParseError& error) {
        EXPECT_EQ(std::string(error.what()).find("digital"), std::string::npos) << error.what();
    }
}

TEST(Parser, DigitalInterfaceDevicesFailExplicitly) {
    // PSpice digital interface devices are marked by DGTLNET. The `O` form
    // collides with the LTRA device letter: neospice resolved the model, saw
    // it was not an LTRA, warned and skipped, and solved the rest of the deck.
    // ngspice 47 calls that a model type mismatch and stops.
    NetlistParser parser;
    const std::string head =
        "* digital interface devices\n"
        "V1 a 0 DC 3.3\n"
        "R1 a b 1k\n"
        "Rb b 0 1k\n"
        ".MODEL IO_STD UIO (drvh=96.4 drvl=104)\n"
        ".MODEL DO74 DOUTPUT (s0name=\"0\" s0vlo=0.1 s0vhi=0.5)\n"
        ".MODEL DIN74 DINPUT (s0name=\"0\" s0tsw=3n)\n";
    const std::string tail = ".op\n.end\n";
    EXPECT_THROW(parser.parse(head + "N1 b DGND DPWR DIN74 DGTLNET=D IO_STD\n" + tail),
                 ParseError);
    EXPECT_THROW(parser.parse(head + "O0 b DGND DO74 DGTLNET=D IO_STD\n" + tail),
                 ParseError);
}

TEST(Parser, LossyLineStillParsesAgainstItsOwnModel) {
    // The O rejection must key on the model type, not on the letter: a real
    // LTRA card has to keep working.
    NetlistParser parser;
    auto ckt = parser.parse(
        "* lossy line\n"
        "V1 in 0 DC 1\n"
        "O1 in 0 out 0 TLINE\n"
        "Rl out 0 50\n"
        ".MODEL TLINE LTRA (R=0.2 L=9.13e-9 C=3.65e-12 LEN=1)\n"
        ".op\n.end\n");
    EXPECT_GT(ckt.devices().size(), 2u);
}

// Found by fuzzing: an out-of-range integer model parameter was cast to int.
TEST(Parser, OutOfRangeIntegerModelParameterIsRejected) {
    NetlistParser parser;
    EXPECT_THROW(parser.parse("t\nV1 d 0 1\nM1 d d 0 0 NMOD W=1u L=100n\n"
                              ".model NMOD NMOS LEVEL=14 MOBMOD=1e12\n.op\n.end\n"),
                 ParseError);
}

namespace {
std::string parse_error_of(const std::string& deck) {
    NetlistParser parser;
    try {
        parser.parse(deck);
    } catch (const ParseError& e) {
        return e.what();
    }
    return {};
}
}  // namespace

// ngspice 47 CKTcrtElt (spicelib/devices/cktcrte.c:30-36) looks every new
// instance name up in the circuit's one name table and stops the run with
// E_EXISTS_BAD, "device already exists, bail out", at the second card; the
// deck is lower case by then, so R_x and R_X are one name. Checked with the
// ngspice 47 CLI: "Error on line 3 or its substitute: ... device already
// exists, bail out", exit 1.
TEST(Parser, DuplicateInstanceNameStopsAsNgspice47Does) {
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nR_x a 0 1k\nR_X a 0 2k\n.op\n.end\n"),
              "Line 4: r_x: device already exists, bail out");
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nV1 a 0 2\nR1 a 0 1k\n.op\n.end\n"),
              "Line 3: v1: device already exists, bail out");
    // Inside a subcircuit body the expanded names collide.
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nX1 a s\n.subckt s n\nR1 n 0 1k\nr1 n 0 2k\n.ends\n"
                             ".op\n.end\n"),
              "Line 6: x1.r1: device already exists, bail out");
    // One name per card: the same body in two instances, and K, are fine
    // until a name repeats.
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nX1 a s\nX2 a s\n.subckt s n\nR1 n 0 1k\n.ends\n"
                             ".op\n.end\n"),
              "");
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nL1 a 0 1m\nL2 b 0 1m\nR1 b 0 1k\nK1 L1 L2 0.5\n"
                             "K1 L1 L2 0.4\n.op\n.end\n"),
              "Line 7: k1: device already exists, bail out");
}

// ngspice 47 translate() (frontend/subckt.c:1455-1463): a body X card with
// fewer tokens after its name than the called subcircuit has formals runs
// out of nodes before it reaches the subcircuit name.
TEST(Parser, BodyCallWithTooFewTokensStopsAsNgspice47Does) {
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nX1 a s\n.subckt s n\nxin n inner\n.ends\n"
                             ".subckt inner p q r\nR1 p q 1k\nR2 q r 1k\n.ends\n.op\n.end\n"),
              "Line 5: Error: too few nodes: xin n inner");
}

// ngspice 47 ENHtranslate_poly writes a POLY F card as an spice2poly model
// whose coef array holds every token after the controls; MIFgetMod stops at
// one that is not a real number (mifgetvalue.c:336-348). The PSpice
// 2G6 form of the Digital Logic libraries ("FAMILY TTLin TTLin ..." read as
// an F card) is the corpus case.
TEST(Parser, PolyCoefficientThatIsNotANumberStopsAsNgspice47Does) {
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nVs a b 0\nR1 b 0 1k\n"
                             "F1 c 0 POLY(1) Vs 0 1 ttl\nR2 c 0 1k\n.op\n.end\n"),
              "Line 5: MIF-ERROR - model: a$poly$f1 - Bad real value");
    EXPECT_EQ(parse_error_of("t\nV1 a 0 1\nVs a b 0\nR1 b 0 1k\n"
                             "F1 c 0 POLY(1) Vs 0 1 2m\nR2 c 0 1k\n.op\n.end\n"),
              "");
}

// A repeated name is found among many, whatever the case of its card.
TEST(Parser, ARepeatedInstanceNameAmongManyIsFoundInAnyCase) {
    std::string deck = "many\nv1 n0 0 1\n";
    for (int i = 0; i < 3000; ++i) {
        const std::string n = std::to_string(i);
        deck += (i % 2 ? "R" : "r") + n + " n" + n + " n" + std::to_string(i + 1) + " 1k\n";
    }
    neospice::NetlistParser parser;
    EXPECT_EQ(parser.parse(deck + "rl n3000 0 1k\n.op\n.end\n").devices().size(), 3002u);
    for (const char* name : {"R1234", "r1235", "r1235"}) {
        neospice::NetlistParser again;
        EXPECT_THROW(again.parse(deck + name + " n3000 0 1k\n.op\n.end\n"), neospice::ParseError)
            << name;
    }
}

// Behavioral R and C values are found in any case and spacing.
TEST(Parser, BehavioralPassiveValuesAreFoundInAnyCase) {
    for (const char* card : {"r2 b 0 r = {1k*(1+V(b)*0)}", "R2 B 0 R={1K+0*TEMPER}",
                             "r2 b 0 r={1k+0*Time}", "r2 b 0 {1k+0*i(v1)}"}) {
        neospice::NetlistParser parser;
        const auto circuit = parser.parse(std::string("t\nv1 a 0 1\nr1 a b 1k\n") + card +
                                          "\n.op\n.end\n");
        bool resistor = false;
        for (const auto& device : circuit.devices())
            resistor |= device->name() == "r2" &&
                        device->ngspice_device_type() == neospice::NgspiceDeviceType::res;
        EXPECT_FALSE(resistor) << card;
    }
}
