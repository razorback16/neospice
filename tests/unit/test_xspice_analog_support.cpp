// The MIF support that the XSPICE analog code models share, tested with the
// models int, d_dt and limit against the linked ngspice 47: cm_analog_integrate
// with MIFtrunc and MIFconvTest, the AC load at every frequency, breakpoint
// and ramptime handling without event instances, subcircuits, port types and
// circuits that mix analog and digital models.
#include "framework/live_reference.hpp"

#include "core/circuit.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "parser/netlist_parser.hpp"
#include "parser/xspice_a_card.hpp"

#include <cmath>
#include <set>
#include <string>

using namespace neospice;

namespace {

const std::string kInt = R"(* int transient
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 pulse(0 1 10u 1u 1u 100u 250u)
r1 in 0 1k
a1 in o1 i1
.model i1 int(in_offset=0.1 gain=1000 out_lower_limit=-1e12 out_upper_limit=1e12 limit_range=1e-9 out_ic=0.25)
r2 o1 0 1k
a2 %v p %i o2 i2
.model i2 int(gain=5000 out_lower_limit=-0.3 out_upper_limit=0.4 limit_range=0.05 out_ic=0.0)
r3 o2 0 1k
c3 o2 0 10n
)";

const std::string kDdt = R"(* int transient
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 pulse(0 1 10u 1u 1u 100u 250u)
r1 in 0 1k
a1 in o1 d1
.model d1 d_dt(gain=1e-4 out_lower_limit=-1e12 out_upper_limit=1e12)
r2 o1 0 1k
a2 %vd(in p) %id(o2 0) d2
.model d2 d_dt(out_offset=0.01 gain=1e-5 out_lower_limit=-0.3 out_upper_limit=0.4 limit_range=0.05)
r3 o2 0 1k
c3 o2 0 10n
)";

const std::string kLimit = R"(* int transient
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 pulse(0 1 10u 1u 1u 100u 250u)
r1 in 0 1k
a1 in o1 d1
.model d1 limit(gain=1.5 out_lower_limit=-0.5 out_upper_limit=1 limit_range=0.1 fraction=true)
r2 o1 0 1k
a2 %vnam(v1) o2 d2
.model d2 limit(in_offset=1m gain=300 out_lower_limit=-0.3 out_upper_limit=0.4 limit_range=0.05)
r3 o2 0 1k
c3 o2 0 10n
)";

const std::string kSubcircuit = R"(* subcircuit, all port types
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
r1 in 0 1k
.subckt blk a b params: g=100
vs a m 0
rm m 0 2k
a1 %vnam(vs) %v b bi
.model bi int(gain={g*1e4} out_lower_limit=-10 out_upper_limit=10)
a2 %vd(a b) %id(0 c) bl
.model bl limit(gain=1m out_lower_limit=-0.4m out_upper_limit=0.4m limit_range=0.1 fraction=true)
rc c 0 1k
rb b 0 1k
.ends
x1 in o1 blk g=50
x2 in o2 blk
a3 %vd(o1 o2) o3 bg
.model bg gain(gain=0.5)
a4 %v o1 %id(o3 o2) bg
a5 %i(q) %vd(q2 0) bh
.model bh gain(gain=10)
r5 in q 1k
r6 in q2 1k
a6 [%v in %vd o1 o2] s1 bs
.model bs summer(in_gain=[1 2] out_gain=0.3)
r7 s1 0 1k
)";

const std::string kHybrid = R"(* hybrid circuit
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
r1 in 0 1k
a1 in o1 i1
.model i1 int(gain=1e4 out_lower_limit=-3 out_upper_limit=3)
r2 o1 0 1k
aa [o1] [d1] adc
.model adc adc_bridge(in_low=0.4 in_high=0.6 rise_delay=1u fall_delay=2u)
ab d1 d2 inv
.model inv d_inverter(rise_delay=5u fall_delay=3u)
ac [d2] [o2] dac
.model dac dac_bridge(out_low=0 out_high=2 t_rise=1u t_fall=2u)
a2 o2 o3 dd
.model dd d_dt(gain=1e-6 out_lower_limit=-1 out_upper_limit=0.5 limit_range=0.1)
a3 o3 o4 ll
.model ll limit(gain=3 out_lower_limit=-0.4 out_upper_limit=0.6 limit_range=0.1)
r4 o4 0 1k
)";

const std::string kLoop = R"(* rlc with integrators and diode, uic, two loops
v1 in 0 dc 1 ac 1 pulse(0 1 10u 1n 1n 100u 200u)
a1 %vd(in x2) x1 i1
a2 x1 x2 i1
.model i1 int(gain=3e4 out_lower_limit=-5 out_upper_limit=5 out_ic=0.1)
r1 x1 a 100
d1 a 0 dm
.model dm d(is=1e-14 cjo=10p tt=5n)
r2 x2 b 100
r4 b 0 1k
r5 a 0 1k
q1 b a 0 qm
.model qm npn(bf=100 cje=1p cjc=2p tf=0.1n)
a3 a xl ll
.model ll limit(gain=10 out_lower_limit=0 out_upper_limit=4 limit_range=0.2)
rl xl 0 1k
cl xl 0 1n
)";

const std::string kOptran = R"(* op found by OPtran
v1 in 0 dc 1
a1 %vd(in fb) x lim
.model lim limit(gain=1e6 out_lower_limit=-10 out_upper_limit=10 limit_range=1e-6)
r1 x y 1k
d1 y z dm
d2 z fb dm
.model dm d(is=1e-15 n=1)
a2 fb w i1
.model i1 int(gain=1e4 out_lower_limit=-3 out_upper_limit=3 out_ic=0.2)
r2 fb 0 10k
r3 w 0 1k
)";

void expect_all_analyses(const std::string& circuit) {
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".dc v1 -1 1 0.1");
    live::expect_match(circuit, ".ac dec 5 1 1meg");
    live::expect_match(circuit, ".tran 5u 1m");
    live::expect_match(circuit, ".tran 1u 300u uic");
    live::expect_match(circuit, ".options reltol=1e-5 abstol=1e-13 convlimit convstep=0.1 "
                                "convabsstep=0.05\n.tran 2u 300u");
    live::expect_match(circuit, ".options ramptime=50u\n.tran 2u 300u");
}

}  // namespace

TEST(XspiceAnalogSupport, IntMatchesNgspice47) { expect_all_analyses(kInt); }
TEST(XspiceAnalogSupport, DdtMatchesNgspice47) { expect_all_analyses(kDdt); }
TEST(XspiceAnalogSupport, LimitMatchesNgspice47) { expect_all_analyses(kLimit); }
TEST(XspiceAnalogSupport, SubcircuitAndPortTypesMatchNgspice47) { expect_all_analyses(kSubcircuit); }
TEST(XspiceAnalogSupport, HybridCircuitMatchesNgspice47) { expect_all_analyses(kHybrid); }

// Integrators in a feedback loop with a diode and a bipolar transistor: the
// integrals' truncation error and convergence test decide the steps. r4 and r5
// keep the branch currents well above the rounding of the node voltages.
TEST(XspiceAnalogSupport, FeedbackLoopMatchesNgspice47) {
    live::expect_match(kLoop, ".op");
    live::expect_match(kLoop, ".dc v1 -1 1 0.05");
    live::expect_match(kLoop, ".ac dec 5 1 1meg");
    live::expect_match(kLoop, ".tran 1u 500u");
    live::expect_match(kLoop, ".tran 1u 300u uic");
    live::expect_match(kLoop, ".options reltol=1e-5 abstol=1e-13\n.tran 2u 300u");
}

// Gear order 2: neospice forms CKTag in closed form, ngspice 47 by solving a
// matrix (nicomcof.c), so the values differ by rounding, which d_dt magnifies.
TEST(XspiceAnalogSupport, GearMatchesNgspice47) {
    NgspiceRunner ngspice;
    for (const std::string* circuit : {&kInt, &kDdt, &kLimit}) {
        const std::string path = ::testing::TempDir() + "/neospice_live_gear_" +
                                 std::to_string(::getpid()) + ".cir";
        {
            std::ofstream f(path);
            f << *circuit << ".options method=gear\n.tran 5u 1m\n.end\n";
        }
        const auto expected = ngspice.run_transient(path);
        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        std::remove(path.c_str());
        const auto& actual = std::get<TransientResult>(run.analysis);
        ASSERT_EQ(actual.time.size(), expected.time.size());
        for (std::size_t i = 0; i < expected.time.size(); ++i)
            EXPECT_NEAR(actual.time[i], expected.time[i], 1e-12 * expected.time.back());
        const auto cmp = compare_transient(expected, actual, {1e-9, 1e-13});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }
}

// An operating point that only OPtran finds: its loads keep the analysis type
// MIF_DC, so the integrator stays at its initial condition.
TEST(XspiceAnalogSupport, OptranOperatingPointMatchesNgspice47) {
    live::expect_match(kOptran, ".options noopiter gminsteps=0 srcsteps=0\n.op");
}

// The analyses of one job share the INIT call; a second run is a new job.
TEST(XspiceAnalogSupport, RepeatedRunsStartFromInit) {
    Simulator sim;
    auto ckt = sim.parse(kInt + ".op\n.ac dec 2 1 1k\n.tran 5u 1m\n.end\n");
    const auto first = sim.run(ckt);
    const auto second = sim.run(ckt);
    const auto& a = std::get<TransientResult>(first.analysis);
    const auto& b = std::get<TransientResult>(second.analysis);
    EXPECT_EQ(a.time, b.time);
    EXPECT_EQ(a.voltages, b.voltages);
    EXPECT_EQ(a.currents, b.currents);
}

// Every model of analog.cm and xtradev.cm has its interface table, its own
// load slot, and either a translation or the message that names it.
TEST(XspiceAnalogSupport, EveryModelIsListed) {
    std::set<NgspiceDeviceType> types;
    int listed = 0;
    for (std::size_t i = 0; i < xspice::kLoweredCodeModelSpecCount; ++i) {
        const std::string name = xspice::kLoweredCodeModelSpecs[i]->spice_model_name;
        if (name == "spice2poly") continue;
        EXPECT_TRUE(xspice_analog::is_analog_model(name)) << name;
        EXPECT_NE(xspice_analog::device_type_for(name), NgspiceDeviceType::unknown) << name;
        EXPECT_TRUE(types.insert(xspice_analog::device_type_for(name)).second) << name;
        EXPECT_EQ(xspice_analog::make_model(name) != nullptr, xspice_analog::has_translation(name));
        ++listed;
    }
    EXPECT_EQ(listed, 42);
    EXPECT_FALSE(xspice_analog::is_analog_model("d_nand"));
    EXPECT_FALSE(xspice_analog::has_translation(""));
}

TEST(XspiceAnalogSupport, PoleZeroIsRefused) {
    Simulator sim;
    auto ckt = sim.parse(
        "pz\nv1 in 0 1\na1 in x g\n.model g gain(gain=2)\nr1 x out 1k\nc1 out 0 1n\n"
        ".pz in 0 out 0 vol pz\n.end\n");
    try {
        sim.run(ckt);
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("no pole-zero load"), std::string::npos) << e.what();
    }
}

// cmutil.c and cm.c functions no translated model of this file reaches.
TEST(XspiceAnalogSupport, SupportFunctions) {
    using event::CallContext;
    event::NodeTypeRegistry types;
    event::EventKernel kernel(types);
    event::MifInstance inst;
    event::MifCircuitData data;
    CallContext ctx(kernel, inst, data);

    const double x[] = {0.0, 1.0, 3.0, 4.0};
    const double y[] = {0.0, 2.0, 2.0, -1.0};
    double slope = 0.0;
    EXPECT_EQ(CallContext::smooth_pwl(0.25, x, y, 4, 0.1, &slope), 0.5);
    EXPECT_EQ(slope, 2.0);
    EXPECT_EQ(CallContext::smooth_pwl(1.5, x, y, 4, 0.1, &slope), 2.0);
    EXPECT_EQ(slope, 0.0);
    // The middle of the parabola around x = 1: half of the slope change over
    // a quarter of the domain below the corner.
    EXPECT_NEAR(CallContext::smooth_pwl(1.0, x, y, 4, 0.1, &slope), 2.0 - 2.0 * 0.1 / 4.0, 1e-14);
    EXPECT_NEAR(slope, 1.0, 1e-14);
    EXPECT_EQ(CallContext::smooth_pwl(5.0, x, y, 4, 0.1, &slope), -4.0);

    double out, dp, dl, du;
    ctx.climit_fcn(1.0, 0.0, 2.0, -2.0, 0.0, 0.0, 0.1, 5.0, false, &out, &dp, &dl, &du);
    EXPECT_EQ(out, 2.0);
    EXPECT_EQ(dp, 0.0);
    EXPECT_EQ(du, 1.0);
    EXPECT_TRUE(kernel.diagnostics().empty());
    ctx.climit_fcn(1.0, 0.0, -1.0, 1.0, 0.0, 0.0, 0.1, 5.0, false, &out, &dp, &dl, &du);
    ctx.climit_fcn(1.0, 0.0, -1.0, 1.0, 0.0, 0.0, 0.1, 5.0, false, &out, &dp, &dl, &du);
    ASSERT_EQ(kernel.diagnostics().size(), 1u);
    EXPECT_NE(kernel.diagnostics()[0].text.find("linear range less than zero"), std::string::npos);

    const std::complex<double> a(1.0, 2.0), b(3.0, -4.0);
    EXPECT_EQ(CallContext::complex_multiply(a, b), std::complex<double>(11.0, 2.0));
    EXPECT_EQ(ctx.complex_divide(a, b), std::complex<double>(-0.2, 0.4));
    EXPECT_EQ(ctx.complex_divide({1e-100, 0.0}, {0.0, 0.0}), std::complex<double>(0.0, 0.0));
    EXPECT_NE(kernel.diagnostics().back().text.find("divide by zero"), std::string::npos);

    // Outside a transient cm_analog_integrate only reports its error.
    double integral = 1.0, partial = 1.0;
    EXPECT_EQ(ctx.analog_integrate(1.0, &integral, &partial), event::kMifError);
    EXPECT_EQ(partial, 0.0);
    EXPECT_NE(std::string(ctx.errmsg()).find("non-transient"), std::string::npos);
    EXPECT_EQ(ctx.analog_ramp_factor(), 1.0);
}
