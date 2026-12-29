// The XSPICE analog code models climit, divide, mult and ilimit against the
// linked ngspice 47, and the points where neospice does not copy a defect of
// 47 (see the head of each model file in src/devices/xspice_analog).
#include "framework/live_reference.hpp"

#include <cmath>
#include <string>

using namespace neospice;

namespace {

const std::string kFunctions = R"(* climit divide mult
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 up 0 dc 1 ac 0.2 0 sin(1 0.3 3k)
v3 lo 0 dc -0.6 pulse(-0.6 -0.2 100u 10u 10u 200u 500u)
r1 in 0 1k
a1 in up lo o1 c1
.model c1 climit(gain=1.5 upper_delta=0.05 lower_delta=0.1 limit_range=0.1 fraction=true)
a2 %vd(in lo) %vnam(v2) lo %id(o2 0) c2
.model c2 climit(gain=2 in_offset=0.2 limit_range=0.01)
r2 o2 0 1k
r3 o1 0 1k
a3 in up o3 d1
.model d1 divide(num_offset=0.1 num_gain=2 den_offset=-0.8 den_gain=1.5 den_lower_limit=0.2 den_domain=0.05 out_gain=0.3 out_offset=0.01)
r4 o3 0 1k
a4 o3 %i(q) %i(o4) d2
.model d2 divide(den_lower_limit=1m den_domain=0.3 fraction=true out_gain=1u)
r5 up q 500
r6 o4 0 1k
c6 o4 0 10n
a5 [%v in %vd(up lo) %v o4] o5 m1
.model m1 mult(in_offset=[0.1 0 1] in_gain=[2 0.5 1] out_gain=0.7 out_offset=0.02)
r7 o5 0 1k
)";

const std::string kIlimit = R"(* ilimit
v1 in 0 dc 0.5 ac 1 sin(0.5 6 1k)
vp vp 0 5
vn vn 0 -5
r1 in 0 1k
a1 in vp vn o1 i1
.model i1 ilimit(in_offset=0.01 gain=2 r_out_source=10 r_out_sink=10 i_limit_source=5m i_limit_sink=3m v_pwr_range=0.2 i_source_range=0.3m i_sink_range=0.3m)
r2 o1 0 1k
c2 o1 0 100n
.model i2 ilimit(r_out_source=20 r_out_sink=50 i_limit_source=4m i_limit_sink=5m i_source_range=1n i_sink_range=1n)
r3 o2 0 1k
r4 o3 0 470
c4 o3 0 1n
)";

const std::string kIlimitOneSupply = R"(* ilimit
v1 in 0 dc 0.5 ac 1 sin(0.5 6 1k)
vp vp 0 5
vn vn 0 -5
r1 in 0 1k
.model i1 ilimit(in_offset=0.01 gain=2 r_out_source=10 r_out_sink=10 i_limit_source=5m i_limit_sink=3m v_pwr_range=0.2 i_source_range=0.3m i_sink_range=0.3m)
r2 o1 0 1k
c2 o1 0 100n
.model i2 ilimit(r_out_source=20 r_out_sink=50 i_limit_source=4m i_limit_sink=5m i_source_range=1n i_sink_range=1n)
r3 o2 0 1k
a3 %vd(in o2) %gd(vp o1) null %gd(o3 0) i1
r4 o3 0 470
c4 o3 0 1n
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

template <class Result>
Result run_as(const std::string& deck) {
    Simulator sim;
    auto ckt = sim.parse(deck);
    return std::get<Result>(sim.run(ckt).analysis);
}

}  // namespace

TEST(XspiceAnalogFunctions, ClimitDivideMultMatchNgspice47) { expect_all_analyses(kFunctions); }
TEST(XspiceAnalogFunctions, IlimitMatchesNgspice47) { expect_all_analyses(kIlimit); }

// 47 ends with a segmentation fault in AC when one power port is null.
TEST(XspiceAnalogFunctions, IlimitWithOneSupplyMatchesNgspice47) {
    live::expect_match(kIlimitOneSupply, ".op");
    live::expect_match(kIlimitOneSupply, ".dc v1 -1 1.5 0.05");
    live::expect_match(kIlimitOneSupply, ".tran 5u 1m");
    const auto ac = run_as<ACResult>(kIlimitOneSupply + ".ac dec 1 1 10\n.end\n");
    EXPECT_TRUE(ac.status.converged);
}

// No linear range: the output is zero and the model prints its message.
TEST(XspiceAnalogFunctions, ClimitWithoutLinearRangeMatchesNgspice47) {
    const std::string circuit =
        "climit range error\nv1 in 0 dc 1 sin(1 1 1k)\nv2 up 0 0.5\nv3 lo 0 0.4\n"
        "a1 in up lo o1 c1\n.model c1 climit(limit_range=0.2)\nr1 o1 0 1k\n";
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".dc v2 0 2 0.1");
    live::expect_match(circuit, ".tran 10u 100u");
    const auto tran = run_as<TransientResult>(circuit + ".tran 10u 100u\n.end\n");
    ASSERT_FALSE(tran.status.warnings.empty());
    EXPECT_NE(tran.status.warnings[0].find("CLIMIT function linear range less than zero"),
              std::string::npos);
}

// A negative denominator mirrors a positive one, also inside the smoothing
// domain, where 47 uses the slopes of the positive side.
TEST(XspiceAnalogFunctions, DivideSmoothsNegativeDenominators) {
    const std::string deck =
        "divide\nv1 d 0 0.1\ne1 dn 0 d 0 -1\nv2 n 0 1\n"
        "a1 n d o1 m\na2 n dn o2 m\n.model m divide(den_lower_limit=0.1 den_domain=0.05)\n"
        "r1 o1 0 1k\nr2 o2 0 1k\n";
    // The positive side equals 47.
    std::string positive = deck;
    positive.replace(positive.find("a2 n dn"), 7, "a2 n d");
    live::expect_match(positive, ".dc v1 0.01 0.3 0.01");
    const auto dc = run_as<DCSweepResult>(deck + ".dc v1 0.01 0.3 0.01\n.end\n");
    ASSERT_EQ(dc.sweep_values.size(), 30u);
    for (std::size_t i = 0; i < dc.sweep_values.size(); ++i)
        EXPECT_DOUBLE_EQ(dc.voltage("o2")[i], -dc.voltage("o1")[i]) << dc.sweep_values[i];
}

// The AC gain of an input that is zero at the operating point is the product
// of the other inputs. 47 divides zero by zero.
TEST(XspiceAnalogFunctions, MultAcGainWithZeroInput) {
    const std::string deck =
        "mult\nv1 a 0 dc 0 ac 1\nv2 b 0 2\nv3 c 0 -3\na1 [a b c] o m\n"
        ".model m mult(in_gain=[1 3 1] out_gain=0.5)\nr1 o 0 1k\n";
    const auto ac = run_as<ACResult>(deck + ".ac dec 1 1 10\n.end\n");
    EXPECT_DOUBLE_EQ(ac.voltage("o")[0].real(), 2.0 * -3.0 * 3.0 * 0.5);
    EXPECT_EQ(ac.voltage("o")[0].imag(), 0.0);
    std::string nonzero = deck;
    nonzero.replace(nonzero.find("dc 0 ac"), 7, "dc 1 ac");
    live::expect_match(nonzero, ".ac dec 1 1 10");
}

// Source and sink resistances that differ: the operating point is the divider
// r1/(r1 + r_out_source), which 47 finds in a sweep but not in .op, where its
// derivative of the output current is wrong.
TEST(XspiceAnalogFunctions, IlimitWithTwoResistances) {
    const std::string circuit =
        "ilimit\nv1 in 0 dc 0.5 ac 1\na1 in null null o m\n"
        ".model m ilimit(r_out_source=20 r_out_sink=50 i_limit_source=4m i_limit_sink=5m)\n"
        "r1 o 0 1k\n";
    live::expect_match(circuit, ".dc v1 -1 1.5 0.05");
    const auto op = run_as<DCResult>(circuit + ".op\n.end\n");
    EXPECT_NEAR(op.voltage("o"), 0.5 * 1000 / 1020, 1e-9);
    const auto ac = run_as<ACResult>(circuit + ".ac dec 1 1 10\n.end\n");
    EXPECT_NEAR(ac.voltage("o")[0].real(), 1000.0 / 1020, 1e-9);
}

// The output current is continuous and never above the limit when the two
// smoothing ranges differ; 47 jumps from 8 mA to -1 mA at the start of the
// sourcing range. The tight reltol makes every point a full solution.
TEST(XspiceAnalogFunctions, IlimitWithTwoSmoothingRanges) {
    const auto dc = run_as<DCSweepResult>(
        "ilimit\nv1 in 0 0\na1 in null null o m\n"
        ".model m ilimit(r_out_source=100 r_out_sink=100 i_limit_source=10m i_limit_sink=10m "
        "i_source_range=2m i_sink_range=0.1m)\nv2 o 0 0\n.options reltol=1e-9 abstol=1e-15\n.dc v1 0 2 0.01\n.end\n");
    const auto& i = dc.current("v2");
    for (std::size_t k = 1; k < i.size(); ++k) {
        EXPECT_GE(i[k] - i[k - 1], -1e-15) << dc.sweep_values[k];
        EXPECT_LE(i[k] - i[k - 1], 1.0001e-4) << dc.sweep_values[k];
        EXPECT_LE(i[k], 10e-3 + 1e-12);
    }
}
