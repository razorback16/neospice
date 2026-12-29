// The XSPICE analog code models hyst, slew, multi_input_pwl and astate
// against the linked ngspice 47.
#include "framework/live_reference.hpp"

#include <string>

using namespace neospice;

namespace {

const std::string kStateful = R"(* hyst slew gates astate
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 pulse(0 1 10u 1u 1u 100u 250u)
r1 in 0 1k
a1 in o1 h1
.model h1 hyst(in_low=0.1 in_high=0.7 hyst=0.3 out_lower_limit=-1 out_upper_limit=2 input_domain=0.05)
a2 %vd(in p) %id(o2 0) h2
.model h2 hyst(hyst=0.2 input_domain=0.02 fraction=false out_upper_limit=1m)
r2 o1 0 1k
r3 o2 0 1k
c3 o2 0 10n
a3 p o3 s1
.model s1 slew(rise_slope=5e4 fall_slope=2e4)
a4 in o4 s2
.model s2 slew(rise_slope=3e3 fall_slope=5e3)
r4 o3 0 1k
r5 o4 0 1k
a5 [%vd(in 0) %vd(p 0)] %vd(o5 0) g1
.model g1 multi_input_pwl(x=[0 0.3 1] y=[0 0.2 1])
a6 [%vd(in 0) %vd(p 0) %vd(o4 0)] %id(o6 0) g2
.model g2 multi_input_pwl(x=[0 0.3 1] y=[0 0.2m 1m] model="or")
r6 o5 0 1k
r7 o6 0 1k
c7 o6 0 1n
a7 in o7 as1
.model as1 astate
a8 in o8 as2
.model as2 astate(astate_no=2)
a9 in o9 as3
.model as3 astate(astate_no=3)
a10 in o10 as0
.model as0 astate(astate_no=0)
r8 o7 0 1k
r9 o8 0 1k
r10 o9 0 1k
r11 o10 0 1k
)";

void expect_all_analyses(const std::string& circuit) {
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".dc v1 -1 1.5 0.05");
    live::expect_match(circuit, ".dc v1 1.5 -1 -0.05");
    live::expect_match(circuit, ".ac dec 5 1 1meg");
    live::expect_match(circuit, ".tran 5u 1m");
    live::expect_match(circuit, ".tran 1u 300u uic");
    live::expect_match(circuit, ".options reltol=1e-5 abstol=1e-13 convlimit convstep=0.1 "
                                "convabsstep=0.05\n.tran 2u 300u");
}

}  // namespace

TEST(XspiceAnalogState, HystSlewGatesAstateMatchNgspice47) { expect_all_analyses(kStateful); }

// Hysteresis that oscillates through an RC, and a slewed output in a loop.
TEST(XspiceAnalogState, FeedbackLoopsMatchNgspice47) {
    const std::string circuit =
        "relaxation oscillator\nv1 in 0 dc 0 ac 1 pulse(0 1 5u 1u 1u 40u 90u)\n"
        "a1 x o h\n.model h hyst(in_low=0.4 in_high=0.6 hyst=0.2 out_lower_limit=1 "
        "out_upper_limit=0 input_domain=0.02)\nr1 o x 10k\nc1 x 0 1n\n"
        "a2 %vd(in s) d g\n.model g gain(gain=20)\na3 d s sl\n"
        ".model sl slew(rise_slope=2e5 fall_slope=1e5)\nr2 s 0 1k\n";
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".tran 1u 200u");
    live::expect_match(circuit, ".tran 1u 200u uic");
}

// 47 interpolates the reversed table of nand and nor with a slope that it
// never computes. The same gate is and/or with the y values in reverse.
TEST(XspiceAnalogState, InvertingGatesInterpolate) {
    const auto deck = [](const char* a, const char* o, const char* y) {
        return std::string("gates\nv1 a 0 dc 0.2 sin(0.2 1 1k)\nv2 b 0 0.6\n"
                           "a1 [%vd(a 0) %vd(b 0)] %vd(o1 0) m1\n"
                           "a2 [%vd(a 0) %vd(b 0)] %vd(o2 0) m2\n"
                           "r1 o1 0 1k\nr2 o2 0 1k\n"
                           ".model m1 multi_input_pwl(x=[0 0.25 1] y=[") + y + "] model=\"" + a +
               "\")\n.model m2 multi_input_pwl(x=[0 0.25 1] y=[" + y + "] model=\"" + o + "\")\n";
    };
    const std::string inverting = deck("nand", "nor", "0 1 5");
    const std::string plain = deck("and", "or", "5 1 0");
    live::expect_match(plain, ".dc v1 -0.5 1.5 0.05");
    live::expect_match(plain, ".tran 5u 1m");
    for (const char* analysis : {".dc v1 -0.5 1.5 0.05\n.end\n"}) {
        Simulator sim;
        auto a = sim.parse(inverting + analysis);
        auto b = sim.parse(plain + analysis);
        const auto ra = sim.run(a);
        const auto rb = sim.run(b);
        const auto& da = std::get<DCSweepResult>(ra.analysis);
        const auto& db = std::get<DCSweepResult>(rb.analysis);
        EXPECT_EQ(da.voltage("o1"), db.voltage("o1"));
        EXPECT_EQ(da.voltage("o2"), db.voltage("o2"));
    }
}

// 47 prints the message and exits with status 255.
TEST(XspiceAnalogState, UnknownGateEndsTheRun) {
    Simulator sim;
    auto ckt = sim.parse(
        "gate\nv1 a 0 1\na1 [%vd(a 0) %vd(a 0)] %vd(o 0) m\n"
        ".model m multi_input_pwl(x=[0 1] y=[0 1] model=\"xor\")\nr1 o 0 1k\n.op\n.end\n");
    try {
        sim.run(ckt);
        FAIL() << "expected the run to end";
    } catch (const RunTerminatedError& e) {
        EXPECT_EQ(e.exit_code(), 255);
        ASSERT_FALSE(e.messages().empty());
        EXPECT_NE(e.messages()[0].text.find("unknown gate model type 'xor'"), std::string::npos);
    }
}

TEST(XspiceAnalogState, GateTableSizesDiffer) {
    live::expect_match(
        "gate\nv1 a 0 1\na1 [%vd(a 0) %vd(a 0)] %vd(o 0) m\n"
        ".model m multi_input_pwl(x=[0 1 2] y=[0 1])\nr1 o 0 1k\n",
        ".dc v1 -1 3 0.25");
}
