// Forms of card values that ngspice 47 reads, each against the ngspice 47
// library: assignments with blanks around '=', `ac=1` on sources, `&&` and `||`
// in B sources, parameters on analysis cards and bare node names on .save.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/live_reference.hpp"

#include <string>
#include <variant>

using namespace neospice;
using live::expect_match;

namespace {

std::string source_deck(const std::string& card) {
    return "source\n" + card + "\nR1 a b 1k\nC1 b 0 1n\n";
}

}  // namespace

TEST(CardValues, UndefinedStringParameterIsAnError) {
    EXPECT_THROW(Simulator().parse(R"(undefined
.param a="01"
.subckt s 1 t="00"
R1 1 0 1k
.ends
X1 1 s t=nosuch
.op
.end
)"), ParseError);
}

// examples/various/alterparam.sp
TEST(CardValuesCompare, SubcircuitParametersWithBlanksAroundTheEqualSign) {
    for (const std::string values :
         {"rint = 7 rint1 = 9", "rint =7 rint1= 9", "rint= 7 rint1 =9", "rint=7 rint1=9"})
        expect_match("blanks\n.param vv = 1\n.param rr = 'vv + 1'\nR1 a 0 {rr + 1}\nv1 a 0 1\n"
                     ".subckt subr in out rint1 = 6\n.param rint = 5\n.param rint2 = 8\n"
                     "R0 in out 'rint'\nR1 in out 'rint1'\nR2 in out 'rint2'\n.ends\n"
                     ".subckt outer in out\nXr in out subr " + values + "\n.ends\n"
                     "Xr b 0 subr " + values + "\nXo c 0 outer\nv2 b 0 1\nv3 c 0 1\n",
                     ".op");
}

// examples/inductive-systems/positive-definite-4.cir, examples/various/tmp-noise-2.cir
TEST(CardValuesCompare, SourceVectorsWithAnEqualSign) {
    for (const std::string card :
         {"V1 a 0 dc=0 ac=1", "V1 a 0 ac = 3 90", "V1 a 0 ac= 3", "V1 a 0 ac =3", "V1 a 0 ac=",
          "V1 a 0 ac= dc=2", "V1 a 0 ac=.5", "V1 a 0 ac=-1", "V1 a 0 ac=1,90",
          "I1 0 a dc=1m ac=1m 90", "V1 a 0 ac=1 pulse(0 1)"})
        expect_match(source_deck(card), ".ac dec 3 1k 1meg");
    for (const std::string card :
         {"V1 a 0 pulse=0 1 1u 1n 1n 1u 5u", "V1 a 0 dc=1 sin = 0 1 1meg", "V1 a 0 pwl=0 0 3u 4"})
        expect_match(source_deck(card), ".tran 0.1u 6u");
}

TEST(CardValues, SourceVectorsThatNgspiceRejects) {
    for (const std::string card :
         {"V1 a 0 ac=(3 90)", "V1 a 0 ac=mag", "V1 a 0 pulse=(0 1 1u)", "V1 a 0 acx=1"})
        EXPECT_THROW(Simulator().parse(source_deck(card) + ".param mag=2\n.op\n.end\n"),
                     ParseError) << card;
}

// examples/xspice/ghdl/mc.cir
TEST(CardValuesCompare, LogicalOperatorsInBSources) {
    expect_match(R"(logical operators
Vmains live 0 SIN 0 250 50
Bcross cross 0 V=(V(live) > -2 && V(live) < 2) ? 5 : 0
Bor or 0 V=(V(live) > 200 || V(live) < -200) ? 5 : 0
Bboth both 0 V=V(live) > 0 && V(live) < 100 || V(live) < -100
R1 cross 0 1k
R2 or 0 1k
R3 both 0 1k
)", ".tran 50u 40m");
}

// examples/Monte_Carlo/OpWien.sp
TEST(CardValuesCompare, ParametersOnAnalysisCards) {
    const std::string deck = "parameters\n.param tt=6u n=3 f1='1k'\nV1 a 0 dc 1 ac 1 sin(0 1 1meg)\n"
                             "R1 a b 1k\nC1 b 0 1n\n";
    expect_match(deck, ".tran {tt/60} 'tt'");
    expect_match(deck, ".ac dec {n} {f1} '1000*f1'");
    expect_match(deck, ".dc V1 0 {n} {n/6}");
}

TEST(CardValues, UndefinedParameterOnAnAnalysisCardIsAnError) {
    EXPECT_THROW(Simulator().parse("t\nV1 a 0 1\nR1 a 0 1\n.tran 1u {nosuch}\n.end\n"), ParseError);
}

// copynode (breakp2.c): v(out) and out, i(v1) and v1#branch are one vector.
TEST(CardValuesCompare, SaveCardsWithBareNames) {
    expect_match("save\nV1 a 0 sin(0 1 1meg)\nR1 a out 1k\nR2 out x 1k\nC1 x 0 1n\n"
                 ".save out v1#branch V(x)\n", ".tran 0.1u 6u");
    Simulator sim;
    auto ckt = sim.parse("save\nV1 a 0 1\nR1 a out 1k\nR2 out 0 1k\n.save out v1#branch\n.op\n.end\n");
    const auto dc = std::get<DCResult>(sim.run(ckt).analysis);
    EXPECT_EQ(dc.node_voltages.size(), 1u);
    EXPECT_EQ(dc.branch_currents.size(), 1u);
    EXPECT_NEAR(dc.voltage("out"), 0.5, 1e-9);
}
