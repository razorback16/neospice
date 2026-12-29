// The XSPICE code model spice2poly (ngspice 47 xspice/icm/spice2poly) on an A
// card against the linked ngspice 47: one to three inputs, voltage, current and
// source-current inputs, the multiplier m, and the AC gains from the DC
// partials. The POLY sources of E, F, G and H cards are tested with the
// controlled sources.
#include "framework/live_reference.hpp"

#include <cstdio>
#include <fstream>
#include <string>

using namespace neospice;

namespace {

const std::string kPoly = R"(* spice2poly on A cards
v1 in 0 dc 0.4 ac 1 sin(0.4 1.5 1k)
v2 b 0 dc -0.3 ac 0.5 pulse(-1 1.2 20u 100u 100u 300u 800u)
v3 c 0 dc 0.9 ac 0.25 sin(0.2 0.7 3.1k)
r1 in 0 1k
r2 b 0 1k
r3 c 0 1k
a1 [%vd(in 0)] %vd(o1 0) p1
.model p1 spice2poly(coef=[0.1 2 0.3 -0.2 0.05])
r4 o1 0 1k
a2 [%vd(in 0) %vd(b 0)] %vd(o2 0) p2
.model p2 spice2poly(coef=[0.5 1 -2 0.3 0.2 -0.1 0.07 0.01 -0.02 0.03] m=2)
r5 o2 0 1k
a3 [%vd(in 0) %vd(b 0) %vd(c 0)] %vd(o3 0) p3
.model p3 spice2poly(coef=[0.1 1 2 3 0.1 0.2 0.3 0.4 0.5 0.6 0.01 0.02 0.03 0.04 0.05 0.06 0.07 0.08 0.09 0.1])
r6 o3 0 1k
a4 [%vd(in b) %vd(c 0)] %id(o4 0) p4
.model p4 spice2poly(coef=[0 1m 2m 3m 4m 5m 6m] m=0.5)
r7 o4 0 1k
)";

const std::string kPolyCurrents = R"(* spice2poly with current and source-current inputs
v1 in 0 dc 0.4 ac 1 sin(0.4 1.5 1k)
vs a 0 0
r1 in a 1k
i1 0 ci dc 1m ac 1 sin(1m 2m 2k)
a1 [%vnam(vs)] %vd(o1 0) p1
.model p1 spice2poly(coef=[0.1 2k 0.3 -0.2 0.05])
r4 o1 0 1k
a2 [%id(ci 0)] %id(o2 0) p2
.model p2 spice2poly(coef=[0 1 5 7])
r5 o2 0 1k
i2 0 ci2 dc 0.5m ac 0.5 sin(0.5m 1m 1k)
a3 [%vd(in 0) %id(ci2 0)] %vd(o3 0) p3
.model p3 spice2poly(coef=[0.1 1 2k 0.1 3 0.2])
r6 o3 0 1k
)";

// The noise analysis of `circuit` (a deck without its analysis card) against
// ngspice 47.
void expect_noise(const std::string& circuit, const std::string& card) {
    SCOPED_TRACE(circuit.substr(0, circuit.find('\n')));
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_noise_" + std::to_string(::getpid()) +
                             "_" + std::to_string(serial++) + ".cir";
    std::ofstream(path) << circuit << card << "\n.end\n";
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_noise(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    std::remove(path.c_str());
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-13, 1e-30});
    EXPECT_FALSE(cmp.signals.empty());
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

}  // namespace

TEST(XspiceSpice2poly, ACardMatchesNgspice47) {
    live::expect_match(kPoly, ".op");
    live::expect_match(kPoly, ".dc v1 -2 2 0.1");
    live::expect_match(kPoly, ".dc v2 -1 1 0.2 v3 0 2 0.5");
    live::expect_match(kPoly, ".ac dec 5 1 1meg");
    live::expect_match(kPoly, ".tran 5u 1m");
}

TEST(XspiceSpice2poly, CurrentInputsMatchNgspice47) {
    live::expect_match(kPolyCurrents, ".op");
    live::expect_match(kPolyCurrents, ".dc v1 -2 2 0.1");
    live::expect_match(kPolyCurrents, ".ac dec 5 1 1meg");
    live::expect_match(kPolyCurrents, ".tran 5u 1m");
}

// An A card and the POLY sources of E, F, G and H cards in one circuit.
TEST(XspiceSpice2poly, ACardWithPolySources) {
    const std::string deck = kPoly + R"(e1 e1o 0 poly(2) in 0 b 0 0 1 2 3 4 5
r8 e1o 0 1k
g1 0 g1o poly(1) c 0 0 1m 1u
r9 g1o 0 1k
vs2 s2 0 0
r10 s2 0 1k
f1 0 f1o poly(1) vs2 0 1 0.5
r11 f1o 0 1k
h1 h1o 0 poly(1) vs2 0 0 2 0.1
r12 h1o 0 1k
)";
    live::expect_match(deck, ".op");
    live::expect_match(deck, ".dc v1 -2 2 0.1");
    live::expect_match(deck, ".ac dec 5 1 1meg");
    live::expect_match(deck, ".tran 5u 1m");
}

TEST(XspiceSpice2poly, UicAndNoise) {
    live::expect_match(kPoly, ".tran 5u 1m uic");
    expect_noise(kPoly, ".noise v(o3) v1 dec 3 1k 1meg");
}
