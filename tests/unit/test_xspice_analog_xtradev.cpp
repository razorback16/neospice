// The XSPICE analog code models of ngspice 47's xtradev directory that model
// parts: capacitor (capacitoric), inductor (inductoric), core, lcouple,
// cmeter, lmeter, memristor, potentiometer, seegenerator (seegen), sidiode and
// zener. Each runs .op, .dc, .ac and .tran against the linked ngspice 47.
// Where 47 has a defect that neospice does not copy, the test compares with an
// equivalent circuit without the defect (docs/source-compatibility.md).
#include "framework/live_reference.hpp"

#include "core/circuit.hpp"
#include "event/kernel.hpp"
#include "parser/netlist_parser.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <initializer_list>
#include <string>
#include <vector>

using namespace neospice;

namespace {

void expect_all(const std::string& circuit, std::initializer_list<const char*> analyses) {
    for (const char* a : analyses) live::expect_match(circuit, a);
}

struct Deck {
    std::string path;
    explicit Deck(const std::string& text) {
        static int serial = 0;
        path = ::testing::TempDir() + "/neospice_xtradev_" + std::to_string(::getpid()) + "_" +
               std::to_string(serial++) + ".cir";
        std::ofstream(path) << text << "\n.end\n";
    }
    ~Deck() { std::remove(path.c_str()); }
};

template <class Result>
Result run_neospice(const std::string& text) {
    Deck deck(text);
    Simulator sim;
    auto ckt = sim.load(deck.path);
    auto run = sim.run(ckt);
    auto r = std::get<Result>(run.analysis);
    if constexpr (requires { r.voltages; }) live::label_columns(r, r.voltages, r.currents);
    return r;
}

// Every voltage and current of the AC analysis of `circuit` against ngspice
// 47's run of `reference`; with `conjugate`, against its complex conjugate.
void expect_ac(const std::string& circuit, const std::string& reference, const std::string& card,
               const std::vector<std::string>& signals, bool conjugate = false,
               double tol = 1e-11) {
    Deck deck(reference + card);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(deck.path);
    const auto actual = run_neospice<ACResult>(circuit + card);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
    ASSERT_EQ(actual.frequency.size(), expected.frequency.size());
    for (const std::string& s : signals) {
        const auto& e = s[0] == 'v' ? expected.voltages.at(s) : expected.currents.at(s);
        const auto& a = s[0] == 'v' ? actual.voltages.at(s) : actual.currents.at(s);
        for (std::size_t i = 0; i < e.size(); ++i) {
            const std::complex<double> want = conjugate ? std::conj(e[i]) : e[i];
            EXPECT_LE(std::abs(a[i] - want), tol * std::abs(want) + 1e-18)
                << s << " at " << expected.frequency[i] << ": " << a[i] << " / " << want;
        }
    }
}

// Runs the deck and expects cm_cexit(1) after the given messages.
void expect_exit1(const std::string& text, const std::string& message) {
    SCOPED_TRACE(message);
    Deck deck(text);
    Simulator sim;
    Circuit ckt = sim.load(deck.path);
    try {
        (void)sim.run(ckt);
        FAIL() << "the run did not end";
    } catch (const RunTerminatedError& e) {
        EXPECT_EQ(e.exit_code(), 1);
        std::string all;
        for (const auto& m : e.messages()) all += m.text;
        EXPECT_NE(all.find(message), std::string::npos) << all;
    }
}

const std::string kCapacitor = R"(* capacitoric
v1 in 0 dc 1 ac 1 sin(0.5 1 1k)
v2 p 0 pulse(0 2 10u 1u 1u 100u 250u)
r1 in a 1k
a1 a 0 c1
.model c1 capacitoric(c=0.1u ic=0.3)
r2 p b 2k
a2 %hd(b 0) c2
.model c2 capacitoric(c=20n)
r3 b c 500
a3 %hd c a c3
.model c3 capacitoric(c=5n ic=-0.2)
)";

const std::string kInductor = R"(* inductoric
v1 in 0 dc 1 ac 1 sin(0.5 1 1k)
v2 p 0 pulse(0 2 10u 1u 1u 100u 250u)
r1 in a 1k
r1p a 0 5k
a1 a 0 l1
.model l1 inductoric(l=50m ic=0.3m)
r2 p b 200
r2p b 0 1k
a2 %gd(b 0) l2
.model l2 inductoric(l=10m)
r3 b c 500
r3p c a 500
a3 %gd c a l3
.model l3 inductoric(l=3m ic=-0.2m)
)";

const std::string kRing = R"(* capacitoric and inductoric ring, native elements and a diode
v1 in 0 dc 1 ac 1 pulse(0 1 10u 1n 1n 100u 200u)
r1 in a 50
a1 a b l1
rl a b 10k
.model l1 inductoric(l=1m ic=1m)
a2 b 0 c1
.model c1 capacitoric(c=10n ic=0.2)
r2 b 0 5k
d1 b c dm
.model dm d(is=1e-14 cjo=10p tt=5n)
c2 c 0 1n
r3 c 0 10k
)";

const std::string kCorePwl = R"(* transformer, pwl core
v1 in 0 dc 0.1 ac 1 sin(0 5 1k)
r1 in p 10
a1 (p 0) (m 0) w1
.model w1 lcouple(num_turns=50)
a2 (m n) cr
a3 (s 0) (n 0) w2
.model w2 lcouple(num_turns=25)
r2 s 0 100
rm m 0 1meg
rn n 0 1meg
.model cr core(h_array=[-1000 -500 -375 -250 -188 -125 -63 0 63 125 188 250 375 500 1000]
+ b_array=[-3.13e-3 -2.63e-3 -2.33e-3 -1.93e-3 -1.5e-3 -6.25e-4 -2.5e-4 0 2.5e-4 6.25e-4 1.5e-3 1.93e-3 2.33e-3 2.63e-3 3.13e-3]
+ area=0.01 length=0.01)
)";

const std::string kCoreHysteresis = R"(* transformer, hysteresis core
v1 in 0 dc 0.1 ac 1 sin(0 5 1k)
r1 in p 10
a1 (p 0) (m 0) w1
.model w1 lcouple(num_turns=50)
a2 (m n) cr
a3 (s 0) (n 0) w2
.model w2 lcouple(num_turns=25)
r2 s 0 100
rm m 0 1meg
rn n 0 1meg
.model cr core(h_array=[-1 1] b_array=[-1 1] area=1 length=1 mode=2 in_low=-7 in_high=7 hyst=2.3
+ out_lower_limit=-2.5e-4 out_upper_limit=2.5e-4)
)";

const std::string kCoreModes = R"(* core alone, absolute smoothing, two points, several modes
v1 a 0 dc 0.7 ac 1 sin(0 6 1k)
a1 (a b) c1
.model c1 core(h_array=[-2 -1 1 2.5] b_array=[-2 -1.5 1 1.2] area=2 length=1.5 input_domain=0.3 fraction=false)
r1 b 0 0.1
a2 %g a c2
.model c2 core(h_array=[-1 2] b_array=[-3 2 5] area=1 length=2)
v3 a d 0
a3 %gd d 0 c3
.model c3 core(h_array=[-1 0 1] b_array=[-1 0 1] area=1 length=1 mode=2 hyst=0.5 in_low=-1 in_high=2 out_lower_limit=-3 out_upper_limit=4 input_domain=0.2 fraction=false)
v4 a e 0
a4 %gd e 0 c4
.model c4 core(h_array=[-3 -1 1 3] b_array=[-1 -0.8 0.8 1] area=1 length=1 mode=7 input_domain=0.9)
)";

const std::string kMeters = R"(* cmeter and lmeter
v1 in 0 dc 1 ac 1 sin(0 1 1k)
r1 in a 1k
c1 a 0 1n
c2 b a 2.2n
vz a b 0
c3 b c 3.3n
c4 0 b 4.7p
.model cm c(tc1=1e-3 tc2=1e-5 cap=7n)
c5 a c cm tc1=2m
c6 a c cm 5n m=3
vy d a dc 0
c7 d 0 1p
vx a e dc 0 ac 1
c8 e 0 1.1p
vp a f dc 0 pulse(0 1 1m)
c9 f 0 100n
vq a g dc 1n
c10 g 0 200n
rs a h 0.001
c11 h 0 300n
cc a a 13p
a1 a oc m1
.model m1 cmeter(gain=1e6)
a2 %vd(c a) %id(oc2 0) m2
.model m2 cmeter(gain=1e6)
roc oc2 0 1k
a3 0 oc3 m1
rc c 0 1k
l1 a x1 1m
rx1 x1 0 1k
l2 x2 a 2.2m
rx2 x2 0 1k
l3 b x3 3.3m
rx3 x3 0 1k
.model lm l(tc1=1e-3 ind=4m)
l4 a x4 lm
rx4 x4 0 1k
l5 a x5 lm 5m m=2
rx5 x5 0 1k
vl x1 x6 0
l6 0 x7 7m
rx7 x7 x6 1
k1 l1 l2 0.5
a4 a ol m4
.model m4 lmeter(gain=1e3)
a5 %vd(x1 a) %i ol2 m5
.model m5 lmeter
rol ol2 0 1k
a6 ol olx m4
)";

const std::string kPotentiometer = R"(* potentiometer
v1 n1 0 dc 2 ac 1 sin(0.5 3 1k)
a1 n1 w1 0 p1
.model p1 potentiometer(position=0.3 r=10k)
r1 w1 0 1k
a2 n1 w2 0 p2
.model p2 potentiometer(position=0.7 r=20k log=true log_multiplier=2)
r2 w2 0 1k
a3 n1 w3 w1 p3
.model p3 potentiometer(position=0 r=1k)
r3 w3 0 1k
a4 n1 w4 w1 p4
.model p4 potentiometer(position=1.5)
r4 w4 0 1k
c4 w4 0 10n
a5 n1 w5 0 p5
.model p5 potentiometer
r5 w5 0 1k
)";

const std::string kSidiode = R"(* sidiode
v1 n1 0 dc 0.7 ac 1 sin(0 12 1k)
r1 n1 a 1
a1 a 0 d1
.model d1 sidiode(ron=0.1 roff=1e6 vfwd=0.7 vrev=6 rrev=0.2)
r2 n1 b 2
a2 b 0 d2
.model d2 sidiode(ron=0.3 roff=1e4 vfwd=0.4 vrev=8 rrev=0.5 epsilon=0.4 revepsilon=0.3 ilimit=5 revilimit=3)
r3 n1 c 1k
a3 c 0 d3
.model d3 sidiode
r4 n1 d 10
a4 %gd(0 d) d4
.model d4 sidiode(ron=1 roff=1e9 vfwd=0.2 ilimit=0.2 epsilon=0.1)
c4 d 0 1u
)";

const std::string kZener = R"(* zener
v1 n1 0 dc -3 ac 1 sin(0 15 1k)
r1 n1 a 1k
a1 a 0 z1
.model z1 zener(v_breakdown=8.2)
r2 n1 b 100
a2 %gd(0 b) z2
.model z2 zener(v_breakdown=5.1 i_breakdown=5m r_breakdown=10 i_sat=1e-10 n_forward=1.5 i_rev=1u)
r3 n1 c 1k
a3 c 0 z3
.model z3 zener(v_breakdown=1.2 i_breakdown=20m r_breakdown=1 i_sat=1e-8 n_forward=1)
r4 n1 d 1k
a4 d 0 z4
.model z4 zener(v_breakdown=0.5 i_breakdown=0.1 r_breakdown=100 i_sat=1e-12)
c4 d 0 10n
)";

const std::string kSeegenSequence = R"(* seegen sequence
v1 d 0 dc 1 ac 1
r1 a d 1k
r2 b d 2k
c1 a 0 1f
c2 b 0 2f
r3 c b 1k
rm mon 0 1k
a1 null mon [%id(a 0) %id(0 b) %i c] s1
.model s1 seegen(tdelay=20p tperiod=1.2n tfall=200p trise=10p let=5)
a2 null mo2 [a b] s2
rm2 mo2 0 1k
.model s2 seegen(tdelay=50p tperiod=0.6n tfall=100p trise=15p inull=30u perlim=false)
)";

const std::string kSeegenControl = R"(* seegen control and scaling
v1 d 0 dc 1 ac 1
r1 a d 1k
r2 b d 2k
c1 a 0 1f
c2 b 0 2f
r3 c b 1k
rm mon 0 1k
vc ctl 0 pulse(0 1 100p 10p 10p 2n 4n)
a1 ctl mon [a b] s1
.model s1 seegen(tdelay=20p tperiod=1.2n tfall=200p trise=10p let=5 cdepth=2 angle=0.5)
a2 %vd(ctl a) mo2 [%id(a c)] s2
rm2 mo2 0 1k
.model s2 seegen(tdelay=30p tperiod=1n tfall=100p trise=15p inull=30u perlim=false ctrlthres=0.1)
a3 null mo3 [a %id(0 b) %i c] s3
rm3 mo3 0 1k
.model s3 seegen(tdelay=30p tfall=100p trise=15p inull=60u scaling=[0.2 0.5 1] scdelay=[0 100p 700p])
a4 %i(cc) mo4 [a] s4
rm4 mo4 0 1k
rcc ctl cc 1k
.model s4 seegen(tperiod=2n ctrlthres=0.3m tfall=300p)
)";

const std::string kSubcircuit = R"(* subcircuits with every model
v1 in 0 dc 1 ac 1 sin(0.5 1 1k)
.subckt blk a b params: c=10n n=20
a1 a m cc
.model cc capacitoric(c={c} ic=0.1)
rm m b 1k
a2 b w 0 pp
.model pp potentiometer(position={n/50} r=5k)
a3 w 0 dd
.model dd sidiode(ron=10 roff=1e6 vfwd=0.3 epsilon=0.2 ilimit=1m)
a4 b 0 zz
.model zz zener(v_breakdown=0.6 limit_switch=true)
c1 a 0 {c}
a5 a cm mm
.model mm cmeter(gain=1e6)
a6 b 0 mr
.model mr memristor(rinit=50k rmax=100k beta=1e6)
r9 b 0 1k
.ends
x1 in o1 blk c=22n
x2 o1 o2 blk n=30
rl in 0 1k
)";

const std::string kHybrid = R"(* analog and digital models
v1 in 0 dc 1 ac 1 sin(0.5 1 1k)
r1 in a 1k
a1 a 0 cc
.model cc capacitoric(c=50n ic=0.1)
aa [a] [d1] adc
.model adc adc_bridge(in_low=0.4 in_high=0.6 rise_delay=1u fall_delay=2u)
ab d1 d2 inv
.model inv d_inverter(rise_delay=5u fall_delay=3u)
ac [d2] [o2] dac
.model dac dac_bridge(out_low=0 out_high=2 t_rise=1u t_fall=2u)
r2 o2 z 100
az z 0 zz
.model zz zener(v_breakdown=5)
r3 o2 p 10
a3 (p 0) (m 0) w1
.model w1 lcouple(num_turns=20)
a4 (m 0) cr
.model cr core(h_array=[-10 -1 1 10] b_array=[-1.5m -1m 1m 1.5m] area=1 length=1)
rm m 0 1meg
)";

const std::string kRamp = R"(* ramptime
a1 n1 0 cap
.model cap capacitoric (c=1000uf ic=1)
r1 n1 0 1k
a2 n2 0 ind
.model ind inductoric (l=1H ic=1)
r2 n2 0 1.0
v1 n3 0 1.0
r3 n3 0 1k
a3 n3 n4 c2
.model c2 capacitoric (c=100uf ic=-0.5)
i1 n4 0 1e-3
r4 n4 0 1k
v2 n5 0 0.0  sin(0 1 0.3 0 0 45.0)
r5 n5 0 1k
)";

const std::string kMemristor = R"(* memristor
v1 n1 0 dc 0.1 ac 1 sin(0 4.2 100meg)
rl n1 n11 1k
a1 n11 n2 memr
.model memr memristor(rmin=1k rmax=10k rinit=7k alpha=0 beta=2e12 vt=1.6)
vg n2 0 0
)";

const std::string kMemristorPulse = R"(* memristor, pulse
v1 in 0 dc 0.5 ac 1 pulse(0.1 4 1n 0.5n 0.5n 3n 20n)
r1 in a 1k
a1 %gd(a 0) m1
.model m1 memristor(rmin=1k rmax=10k rinit=7k alpha=1e10 beta=2e12 vt=1)
)";

}  // namespace

TEST(XspiceAnalogXtradev, CapacitorMatches47) {
    expect_all(kCapacitor, {".op",
                   ".dc v1 -1 1 0.1",
                   ".ac dec 5 10 1meg",
                   ".tran 5u 1m",
                   ".tran 2u 400u uic",
                   ".options reltol=1e-5\n.tran 2u 300u"});
}

TEST(XspiceAnalogXtradev, InductorMatches47) {
    expect_all(kInductor, {".op",
                   ".dc v1 -1 1 0.1",
                   ".tran 5u 1m",
                   ".tran 2u 400u uic",
                   ".options reltol=1e-5\n.tran 2u 300u"});
}

TEST(XspiceAnalogXtradev, RingOfCapacitorAndInductorMatches47) {
    expect_all(kRing, {".op",
                   ".dc v1 -1 1 0.1",
                   ".tran 1u 500u",
                   ".tran 1u 300u uic"});
}

TEST(XspiceAnalogXtradev, CoreTableAndWindingsMatch47) {
    expect_all(kCorePwl, {".op",
                   ".dc v1 -0.5 0.5 0.05",
                   ".tran 10u 2m",
                   ".tran 10u 1m uic",
                   ".options reltol=1e-5\n.tran 5u 1m"});
}

TEST(XspiceAnalogXtradev, CoreHysteresisAndWindingsMatch47) {
    expect_all(kCoreHysteresis, {".op",
                   ".dc v1 -3 3 0.1",
                   ".tran 10u 2m",
                   ".tran 10u 1m uic"});
}

TEST(XspiceAnalogXtradev, CoreModesAndSmoothingMatch47) {
    expect_all(kCoreModes, {".op",
                   ".dc v1 -6 6 0.05",
                   ".dc v1 6 -6 -0.1",
                   ".ac dec 5 10 1meg",
                   ".tran 10u 2m",
                   ".tran 10u 1m uic"});
}

TEST(XspiceAnalogXtradev, MetersFollowTheNetlistAs47Does) {
    expect_all(kMeters, {".op",
                   ".temp 77\n.op",
                   ".dc v1 -1 1 0.5",
                   ".dc vz 0 1 0.5",
                   ".dc vz 1 0 -0.5",
                   ".dc vq 0 1 0.5",
                   ".ac dec 2 10 1k",
                   ".tran 50u 1m",
                   ".options temp=-20 tnom=50\n.op"});
}

TEST(XspiceAnalogXtradev, MemristorMatches47) {
    expect_all(kMemristor, {".op", ".ac dec 5 10 1meg", ".tran 0.1n 4n", ".tran 0.1n 30n uic"});
    expect_all(kMemristorPulse, {".op", ".tran 0.1n 40n", ".options autopartial\n.op"});
}

TEST(XspiceAnalogXtradev, PotentiometerMatches47) {
    expect_all(kPotentiometer, {".op",
                   ".dc v1 -5 5 1",
                   ".ac dec 5 10 1meg",
                   ".tran 10u 2m",
                   ".tran 10u 1m uic"});
}

TEST(XspiceAnalogXtradev, SidiodeMatches47) {
    expect_all(kSidiode, {".op",
                   ".dc v1 -12 12 0.25",
                   ".ac dec 5 10 1meg",
                   ".tran 10u 2m",
                   ".tran 10u 1m uic"});
}

TEST(XspiceAnalogXtradev, ZenerMatches47) {
    expect_all(kZener, {".op",
                   ".dc v1 -15 15 0.5",
                   ".ac dec 5 10 1meg",
                   ".tran 10u 2m",
                   ".tran 10u 1m uic"});
    std::string limited = kZener;
    for (const char* v : {"v_breakdown=8.2", "v_breakdown=5.1", "v_breakdown=1.2"})
        limited.insert(limited.find(v), "limit_switch=true ");
    expect_all(limited, {".op",
                   ".dc v1 -15 15 0.5",
                   ".ac dec 5 10 1meg",
                   ".tran 10u 2m",
                   ".tran 10u 1m uic"});
}

TEST(XspiceAnalogXtradev, SeegenMatches47) {
    expect_all(kSeegenSequence, {".op",
                   ".dc v1 0 1 0.5",
                   ".ac dec 2 10 1k",
                   ".tran 10p 5n",
                   ".tran 10p 5n uic"});
    expect_all(kSeegenControl, {".op",
                   ".dc v1 0 1 0.5",
                   ".ac dec 2 10 1k",
                   ".tran 10p 6n",
                   ".tran 10p 6n uic"});
}

TEST(XspiceAnalogXtradev, SubcircuitMatches47) {
    expect_all(kSubcircuit, {".op",
                   ".ac dec 5 10 1meg",
                   ".tran 5u 1m",
                   ".tran 5u 1m uic"});
}

TEST(XspiceAnalogXtradev, HybridCircuitMatches47) {
    expect_all(kHybrid, {".op",
                   ".dc v1 -1 1 0.1",
                   ".ac dec 5 10 1meg",
                   ".tran 5u 2m",
                   ".tran 5u 1m uic"});
}

TEST(XspiceAnalogXtradev, RampTimeMatches47) {
    expect_all(kRamp, {".options ramptime=0.2\n.tran 0.1 5",
                   ".options ramptime=0.2\n.op",
                   ".options ramptime=0.2\n.tran 0.1 5 uic",
                   ".options ramptime=0.2\n.ac dec 2 1 10"});
}

TEST(XspiceAnalogXtradev, ExampleDecksOf47Match) {
    // examples/xspice/original-examples/analog_models{2,3,4}_*.deck without the
    // instances of other models.
    live::expect_match(R"(Code Model Test - Transient: int, d_dt, s_xfer, core, lcouple
v1 n1 0 DC PWL(0 0 10 10)
v2 n2 0 DC PWL(0 0 0.1 0.1 0.2 0.9 0.3 1.0 10 1.0)
a1 n1 n10 int1
.model int1 int (in_offset=0.0 gain=2.0 out_lower_limit=-1.0e6 out_upper_limit=1.0e6
+ limit_range=1.0e-6 out_ic=0.0)
a2 n1 n20 d_dt1
.model d_dt1 d_dt (out_offset=0.0 gain=1.0 out_lower_limit=-1.0e6 out_upper_limit=1.0e6
+ limit_range=1.0e-6)
a4 n40 n45 core1
.model core1 core (H_array=[-2.0 -1.0 1.0 2.0] B_array=[-2.0 -1.0 1.0 2.0] area=1.0
+ length=1.0 input_domain=1.0e-6 fraction=TRUE mode=1 in_low=-1.0 in_high=1.0 hyst=0.5
+ out_lower_limit=-1.0 out_upper_limit=1.0)
r5 n1 n50 100.0
a5 (n50 0) (n40 n45) inductor1
.model inductor1 lcouple (num_turns=10)
r1 n1 0 1k
r2 n2 0 1k
r10 n10 0 1k
r20 n20 0 1k
r40 n40 0 1k
r50 n50 0 1k
)", ".tran .1s 10s");
    live::expect_match(R"(Code Model Test - Swept DC: int, d_dt, s_xfer, core, lcouple
v1 n1 0 DC 2
a1 n1 n10 int1
.model int1 int (in_offset=0.0 gain=2.0 out_lower_limit=-1.0e6 out_upper_limit=1.0e6
+ limit_range=1.0e-6 out_ic=0.0)
a2 n1 n20 d_dt1
.model d_dt1 d_dt (out_offset=0.0 gain=1.0 out_lower_limit=-1.0e6 out_upper_limit=1.0e6
+ limit_range=1.0e-6)
v40 n45 n46 0.0
a4 n40 n45 core1
.model core1 core (H_array=[-2.0 -1.0 1.0 2.0] B_array=[-2.0 -1.0 1.0 2.0] area=1.0
+ length=1.0 input_domain=1.0e-6 fraction=TRUE mode=1 in_low=-1.0 in_high=1.0 hyst=0.5
+ out_lower_limit=-1.0 out_upper_limit=1.0)
r5 n1 n50 100.0
a5 (n50 0) (n40 n46) inductor1
.model inductor1 lcouple (num_turns=10)
r1 n1 0 1k
r10 n10 0 1e12
r20 n20 0 1e12
r40 n40 0 1e12
r45 n45 0 1e12
r50 n50 0 1e12
)", ".dc v1 .1 10 .5");
    live::expect_match(R"(Code Model Test - DC: int, d_dt, s_xfer, core, lcouple
v1 n1 0 DC 1.0
a1 n1 n10 int1
.model int1 int (in_offset=0.0 gain=2.0 out_lower_limit=-1.0e6 out_upper_limit=1.0e6
+ limit_range=1.0e-6 out_ic=0.0)
a2 n1 n20 d_dt1
.model d_dt1 d_dt (out_offset=0.0 gain=1.0 out_lower_limit=-1.0e6 out_upper_limit=1.0e6
+ limit_range=1.0e-6)
a4 n40 n45 core1
.model core1 core (H_array=[-2.0 -1.0 1.0 2.0] B_array=[-2.0 -1.0 1.0 2.0] area=1.0
+ length=1.0 input_domain=1.0e-6 fraction=TRUE mode=1 in_low=-1.0 in_high=1.0 hyst=0.5
+ out_lower_limit=-1.0 out_upper_limit=1.0)
r5 n1 n50 100.0
a5 (n50 0) (n40 n45) inductor1
.model inductor1 lcouple (num_turns=10)
r1 n1 0 1k
r10 n10 0 1k
r20 n20 0 1k
r40 n40 0 1k
r50 n50 0 1k
)", ".op");
    live::expect_match(R"(Code Model Test - Transient: hyst, limit, ilimit, climit, cmeter, lmeter
v1 n1 0 DC PWL(0 0 15 15)
v2 n2 0 DC 10.0
v3 n3 0 DC -10.0
a2 n1 n20 limit1
.model limit1 limit (in_offset=0.0 gain=1.0 out_lower_limit=-1.0e6
+ out_upper_limit=1.0e6 limit_range=1.0e-6 fraction=FALSE)
c5 n51 0 1.0e-6
a5 n51 n50 cmeter1
.model cmeter1 cmeter (gain=1.0)
l6 n61 0 1.0e-6
a6 n61 n60 lmeter1
.model lmeter1 lmeter (gain=1.0)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r20 n20 0 10k
r50 n50 0 10k
r51 n51 0 10k
r60 n60 0 10k
r61 n61 0 10k
)", ".tran .1s 15s");
    live::expect_match(R"(Code Model Test - DC: hyst, limit, ilimit, climit, cmeter, lmeter
v1 n1 0 DC 1.0
v2 n2 0 DC 10.0
v3 n3 0 DC -10.0
a2 n1 n20 limit1
.model limit1 limit (in_offset=0.0 gain=1.0 out_lower_limit=-1.0e6
+ out_upper_limit=1.0e6 limit_range=1.0e-6 fraction=FALSE)
c5 n51 0 1.0e-6
a5 n51 n50 cmeter1
.model cmeter1 cmeter (gain=1.0)
l6 n61 0 1.0e-6
a6 n61 n60 lmeter1
.model lmeter1 lmeter (gain=1.0)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r20 n20 0 10k
r50 n50 0 10k
r51 n51 0 10k
r60 n60 0 10k
r61 n61 0 10k
)", ".dc v1 .1 15 .5");
    live::expect_match(R"(Code Model Test - DC: hyst, limit, ilimit, climit, cmeter, lmeter
v1 n1 0 DC 1.0
v2 n2 0 DC 10.0
v3 n3 0 DC -10.0
a2 n1 n20 limit1
.model limit1 limit (in_offset=0.0 gain=1.0 out_lower_limit=-1.0e6
+ out_upper_limit=1.0e6 limit_range=1.0e-6 fraction=FALSE)
c5 n51 0 1.0e-6
a5 n51 n50 cmeter1
.model cmeter1 cmeter (gain=1.0)
l6 n61 0 1.0e-6
a6 n61 n60 lmeter1
.model lmeter1 lmeter (gain=1.0)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r20 n20 0 10k
r50 n50 0 10k
r51 n51 0 10k
r60 n60 0 10k
r61 n61 0 10k
)", ".op");
    live::expect_match(R"(Code Model Test - AC: hyst, limit, ilimit, climit, cmeter, lmeter
v1 n1 0 1.0 AC 1.0 0.0
v2 n2 0 DC 10.0
v3 n3 0 DC -10.0
a2 n1 n20 limit1
.model limit1 limit (in_offset=0.0 gain=1.0 out_lower_limit=-1.0e6
+ out_upper_limit=1.0e6 limit_range=1.0e-6 fraction=FALSE)
c5 n51 0 1.0e-6
a5 n51 n50 cmeter1
.model cmeter1 cmeter (gain=1.0)
l6 n61 0 1.0e-6
a6 n61 n60 lmeter1
.model lmeter1 lmeter (gain=1.0)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r20 n20 0 10k
r50 n50 0 10k
r51 n51 0 10k
r60 n60 0 10k
r61 n61 0 10k
)", ".ac dec 10 10 1000");
    live::expect_match(R"(Code Model Test - Transient: sine, triangle, aswitch, zener, oneshot
v1 n1 0 DC 0.0 PWL(0 0 2e-3 2)
v2 n2 0 DC 0.0 PWL(0 0 2e-3 10)
v3 n3 0 DC 0.0 PWL(0 0.0 0.9e-3 0.0 1e-3 1.0 1.9e-3 1.0 2e-3 0.0 2.9e-3 0.0)
v4 n4 0 DC 1.0
rzener n2 n40 100
a4 (0 n40) zener1
.model zener1 zener (v_breakdown=9.0 i_breakdown=2.0e-2 r_breakdown=1.0 i_rev=1.0e-6
+ i_sat=1.0e-12 n_forward=1.0 limit_switch=FALSE)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r4 n4 0 10k
r40 n40 0 10k
)", ".tran .01ms 2ms");
    live::expect_match(R"(Code Model Test - Swept DC: sine, triangle, aswitch, zener, oneshot
v1 n1 0 DC 1.0
v2 n2 0 DC 1.0
v3 n3 0 DC 1.0
r4 n1 n40 100
a4 (0 n40) zener1
.model zener1 zener (v_breakdown=8.0 i_breakdown=2.0e-2 r_breakdown=1.0 i_rev=1.0e-6
+ i_sat=1.0e-12 n_forward=1.0 limit_switch=FALSE)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r40 n40 0 10k
)", ".dc v1 .1 15 .5");
    live::expect_match(R"(Code Model Test - DC: sine triangle aswitch zener oneshot
v1 n1 0 DC 1.0
v2 n2 0 DC 1.0
v3 n3 0 DC 1.0
r4 n1 n40 10K
a4 (n40 0) zener1
.model zener1 zener (v_breakdown=10.0 i_breakdown=2.0e-2 r_breakdown=1.0 i_rev=1.0e-6
+ i_sat=1.0e-12 n_forward=1.0 limit_switch=FALSE)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r40 n40 0 10k
)", ".op");
    live::expect_match(R"(Code Model Test - DC: sine, triangle, aswitch, zener, oneshot
v1 n1 0 1.0 AC 1.0 0.0
v2 n2 0 DC 1.0
v3 n3 0 DC 1.0
r4 n1 n40 10K
a4 (n40 0) zener1
.model zener1 zener (v_breakdown=10.0 i_breakdown=2.0e-2 r_breakdown=1.0 i_rev=1.0e-6
+ i_sat=1.0e-12 n_forward=1.0 limit_switch=FALSE)
r1 n1 0 10k
r2 n2 0 10k
r3 n3 0 10k
r40 n40 0 10k
)", ".ac dec 10 10 1000");
}

// examples/various/transformers1.cir.

TEST(XspiceAnalogXtradev, ExampleTransformerOf47Matches) {
    expect_all(R"(* two windings on a reluctance and a transformer of inductors
v1 n1 0 dc 0 ac 1 sin(0 1 1k)
x1 n1 0 n12 0 tr2
x2 n1 0 n2 0 tr1
r1 n12 0 1k
r2 n2 0 1k
.subckt tr2 p1 p2 s1 s2
rp1 p1 pint1 1m
rs1 s1 sint1 1m
a1 (pint1 pint2) (mc1 0) primary1
.model primary1 lcouple(num_turns=120)
a2 (sint1 s2) (0 mc2) secondary1
.model secondary1 lcouple(num_turns=240)
rreluctance mc1 mc2 1000
lleak pint2 p2 1u
.ends
.subckt tr1 p1 p2 s1 s2
rp1 p1 pint1 1m
rs1 s1 sint1 1m
l1 pint1 p2 1m
l2 sint1 s2 4m
k1 l1 l2 0.98
.ends
)", {".op", ".tran 1u 3m", ".tran 1u 1m uic"});
}

// examples/xspice/see/seegen_cm1.cir.

TEST(XspiceAnalogXtradev, ExampleSeegenOf47Matches) {
    live::expect_match(R"(* seegen
aseegen1 null mon [%id(n1 p1) %id(n2 p2) %id(n3 p3)] seemod1
.model seemod1 seegen (tdelay=5n tperiod=4.5n)
rsee1 n1 0 1
vmeas1 p1 0 0
rsee2 n2 0 1
vmeas2 p2 0 0
rsee3 n3 0 1
vmeas3 p3 0 0
rmon mon 0 1k
)", ".tran 10p 35n");
}

// 47 gives an inductoric port the AC gain +jwL (volts per ampere, the wrong
// way round for a conductance port); the reference is the same circuit with
// native inductors.
TEST(XspiceAnalogXtradev, InductorAcMatchesANativeInductor) {
    const std::string rest = R"(
v1 in 0 dc 1 ac 1
r1 in a 1k
r1p a 0 5k
r3 a b 200
c1 b 0 10n
r4 b 0 10k
)";
    expect_ac("* inductoric" + rest + "a1 a 0 l1\n.model l1 inductoric(l=50m)\n" +
                  "a2 %gd(b a) l2\n.model l2 inductoric(l=3m)\n",
              "* native" + rest + "l1 a 0 50m\nl2 b a 3m\n", ".ac dec 5 10 1meg",
              {"v(a)", "v(b)", "i(v1)"});
}

// 47 gives the winding voltage the AC gain +jwN where the transient has
// -N d/dt, so a winding is a negative inductance. A winding of N turns on a
// linear core of slope mu*area/length is an inductor of N^2 mu area/length.
TEST(XspiceAnalogXtradev, WindingAcMatchesANativeInductor) {
    const std::string rest = R"(
v1 in 0 dc 0 ac 1
r1 in a 100
c1 a 0 1u
)";
    expect_ac("* winding" + rest + R"(a1 (a 0) (m 0) w
.model w lcouple(num_turns=50)
a2 (m 0) cr
.model cr core(h_array=[-1000 0 1000] b_array=[-2 0 2] area=1e-3 length=0.1)
)",
              "* native" + rest + "l1 a 0 50m\n", ".ac dec 5 10 100k", {"v(a)", "i(v1)"});
}

// Circuits of resistors, windings and cores only: 47's sign turns every
// result into its complex conjugate.
TEST(XspiceAnalogXtradev, TransformerAcIsTheConjugateOf47) {
    const std::vector<std::string> signals = {"v(p)", "v(m)", "v(n)", "v(s)", "i(v1)"};
    expect_ac(kCorePwl, kCorePwl, ".ac dec 5 10 1meg", signals, true);
    expect_ac(kCoreHysteresis, kCoreHysteresis, ".ac dec 5 10 1meg", signals, true);
}

// In the limited region of a sidiode 47 reports the slope of the unlimited
// curve times 1 - tanh^2 and leaves out 1 - id/ilimit. The AC current must be
// the slope of the DC curve, here a fourth-order difference of operating
// points of 47.
TEST(XspiceAnalogXtradev, SidiodeAcIsTheSlopeOfTheDcCurve) {
    const auto circuit = [](double v) {
        char source[64];
        std::snprintf(source, sizeof source, "v1 a 0 dc %.17g ac 1\n", v);
        return std::string("* sidiode, limited\n") + source +
               "a1 a 0 d1\n.model d1 sidiode(ron=1 roff=1e6 vfwd=0.3 vrev=5 rrev=2 epsilon=0.2\n"
               "+ ilimit=0.5 revilimit=0.4)\n";
    };
    NgspiceRunner ngspice;
    const auto current = [&](double v) {
        Deck deck(circuit(v) + ".op");
        return ngspice.run_dc(deck.path).branch_currents.at("i(v1)");
    };
    for (double v : {0.35, 0.6, 1.0, 1.6, -4.9, -5.6, -6.2}) {
        SCOPED_TRACE(v);
        const double h = 0.01;
        const double slope = (current(v - 2 * h) - 8.0 * current(v - h) + 8.0 * current(v + h) -
                              current(v + 2 * h)) /
                             (12.0 * h);
        const auto ac = run_neospice<ACResult>(circuit(v) + ".ac lin 1 1k 1k");
        const std::complex<double> i = ac.currents.at("i(v1)")[0];
        EXPECT_NEAR(i.real(), slope, 1e-5 * std::fabs(slope) + 1e-12);
        EXPECT_EQ(i.imag(), 0.0);
    }
}

// 47 writes the initial resistance on the first call only, so a .dc divides
// by zero from its second point on. The reference has a resistor of rinit.
TEST(XspiceAnalogXtradev, MemristorDcSweepUsesTheInitialResistance) {
    const std::string sweep = ".dc v1 -1 1 0.1";
    Deck reference("* resistor\nv1 1 0 0\nr1 1 0 7k\n" + sweep);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc_sweep(reference.path);
    const auto actual = run_neospice<DCSweepResult>(
        "* memristor\nv1 1 0 0\na1 1 0 m1\n.model m1 memristor(rinit=7k)\n" + sweep);
    ASSERT_EQ(actual.sweep_values, expected.sweep_values);
    const auto& e = expected.currents.at("i(v1)");
    const auto& a = actual.currents.at("i(v1)");
    ASSERT_EQ(e.size(), 21u);
    for (std::size_t i = 0; i < e.size(); ++i)
        EXPECT_NEAR(a[i], e[i], 1e-14 * std::fabs(e[i])) << i;
}

// With `.options autopartial` 47 clears its analysis-start flag after the
// first instance of a type, and the integrals of the others never start. Both
// integrators must do what 47 gives for one alone.
TEST(XspiceAnalogXtradev, AutopartialRunsEveryInstance) {
    const std::string rest = R"(
.model i1 int(gain=1000 out_lower_limit=-10 out_upper_limit=10)
v1 in 0 dc 1
a2 in o2 i1
r2 o2 0 1k
.options autopartial
)";
    const std::string card = ".tran 10u 1m";
    Deck reference("* one integrator" + rest + card);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(reference.path);
    const auto actual = run_neospice<TransientResult>("* two integrators" + rest +
                                                      "a1 in o1 i1\nr1 o1 0 1k\n" + card);
    ASSERT_GT(expected.time.size(), 50u);
    EXPECT_EQ(actual.time, expected.time);
    EXPECT_EQ(actual.voltages.at("v(o1)"), expected.voltages.at("v(o2)"));
    EXPECT_EQ(actual.voltages.at("v(o2)"), expected.voltages.at("v(o2)"));
}

// The ifspec allows a null monitor port, but 47 writes to it and crashes. The
// reference has the monitor connected.
TEST(XspiceAnalogXtradev, SeegenRunsWithoutAMonitor) {
    const std::string rest = R"(
.model s seegen(tdelay=0.1n trise=10p tfall=200p tperiod=2n)
r1 a 0 1k
r2 b 0 2k
c1 a 0 1p
)";
    const std::string card = ".tran 10p 5n";
    Deck reference("* monitor" + rest + "a1 null m [%id(0 a) %id(0 b)] s\nrm m 0 1k\n" + card);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(reference.path);
    const auto actual = run_neospice<TransientResult>("* no monitor" + rest +
                                                      "a1 null null [%id(0 a) %id(0 b)] s\n" + card);
    ASSERT_GT(expected.time.size(), 100u);
    EXPECT_EQ(actual.time, expected.time);
    EXPECT_EQ(actual.voltages.at("v(a)"), expected.voltages.at("v(a)"));
    EXPECT_EQ(actual.voltages.at("v(b)"), expected.voltages.at("v(b)"));
}

TEST(XspiceAnalogXtradev, SeegenErrorsEndTheRun) {
    const auto deck = [](const std::string& params) {
        return "* seegen\nr1 a 0 1k\nr2 b 0 2k\nrm m 0 1k\na1 null m [%id(0 a) %id(0 b)] s\n"
               ".model s seegen(" +
               params + ")\n.tran 10p 2n";
    };
    expect_exit1(deck("scaling=[1] scdelay=[0 1n]"),
                 "Error: Number of Output ports and Scaling don't match");
    expect_exit1(deck("scaling=[1 2] scdelay=[0]"),
                 "Error: Number of Output ports and SCdelay don't match");
    expect_exit1(deck("scaling=[0 0] scdelay=[0 1n]"), "Error: Scaling parameters are zero");
    expect_exit1(deck("tperiod=1n"),
                 "Error: tperiod should be at least 5 times the sum of trise and tfall");
    expect_exit1(deck(""), "Error: tperiod should be at least 5 times the sum of trise and tfall");
}

TEST(XspiceAnalogXtradev, CoreChecksItsTable) {
    const std::string circuit = R"(* core
v1 in 0 sin(0 5 1k)
r1 in p 10
a1 (p 0) (m 0) w1
.model w1 lcouple(num_turns=50)
a2 (m 0) cr
)";
    // A violated 50% rule is a message; the core then gives no flux.
    const std::string wide =
        circuit + ".model cr core(h_array=[-0.5 0 0.5] b_array=[-1 0 1] fraction=false "
                  "input_domain=0.4 area=0.01 length=0.1)\n";
    live::expect_match(wide, ".tran 10u 1m");
    Deck deck(wide + ".op");
    Simulator sim;
    Circuit ckt = sim.load(deck.path);
    (void)sim.run(ckt);
    ASSERT_NE(ckt.event_kernel(), nullptr);
    const auto& messages = ckt.event_kernel()->diagnostics();
    EXPECT_TRUE(std::any_of(messages.begin(), messages.end(), [](const auto& m) {
        return m.text.find("CORE: Violation of 50% rule in breakpoints!") != std::string::npos;
    }));

    // 47 reads past the end of a short b_array.
    try {
        NetlistParser().parse(circuit + ".model cr core(h_array=[-10 0 10] b_array=[-1 0] "
                                        "area=0.01 length=0.1)\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("b_array has fewer values than h_array"),
                  std::string::npos)
            << e.what();
    }
}

// Values outside the ifspec limits are clipped, as in 47.
TEST(XspiceAnalogXtradev, ParameterLimitsClipAs47Does) {
    live::expect_match(
        "* position\nv1 p 0 1\na1 p w 0 pt\nrw w 0 1k\n"
        ".model pt potentiometer(position=1.5 r=1k)\n",
        ".op");
    live::expect_match(
        "* ron\nv1 p 0 1\nr1 p a 1k\na1 a 0 z\n.model z sidiode(ron=1e-9 roff=1e-3 rrev=0)\n",
        ".op");
}

// Behavioural capacitors and inductors, the multiplier, an input at ground
// and inputs with nothing to measure.
TEST(XspiceAnalogXtradev, MeterCornerCasesMatch47) {
    const std::string source = "* meters\nv1 p 0 1\nr1 p a 1k\nro o 0 1k\n";
    const std::string c = ".model cmt cmeter(gain=1e9)\n";
    const std::string l = ".model lmt lmeter(gain=1e3)\n";
    for (const std::string& body :
         {"c1 a 0 c='1n*(1+v(p))'\nc2 a 0 2n\na1 a o cmt\n" + c,
          "c1 a 0 1n m=3\nc2 a p 2n\na1 a o cmt\n" + c, "c1 a 0 1n\na1 0 o cmt\n" + c,
          "c1 a 0 1n\nc2 p 0 3n\na1 %vd(a p) o cmt\n" + c, "a1 a o cmt\n" + c,
          "l1 a 0 l='1m*2'\nl2 a b 3m\nr2 b 0 1\na1 a o lmt\n" + l,
          "l1 a 0 1m\na1 0 o lmt\n" + l, "a1 a o lmt\n" + l})
        live::expect_match(source + body, ".op");
}

// Ports and parameters that 47 refuses.
TEST(XspiceAnalogXtradev, CardErrorsOf47) {
    const auto message = [](const std::string& body) {
        try {
            NetlistParser().parse("* error\nv1 p 0 1\nr1 p a 1k\n" + body + "\n.op\n.end\n");
        } catch (const std::exception& e) {
            return std::string(e.what());
        }
        return std::string("no error");
    };
    const auto has = [&](const std::string& body, const std::string& text) {
        const std::string m = message(body);
        EXPECT_NE(m.find(text), std::string::npos) << m;
    };
    has("a1 a 0 c\n.model c capacitoric(ic=1)", "Null not allowed for parameter 'c' on model 'c'");
    has("a1 %vd(a 0) c\n.model c capacitoric(c=1n)", "Port type vd is invalid");
    has("a1 a 0 c\n.model c inductoric()", "Null not allowed for parameter 'l' on model 'c'");
    has("a1 a 0 z\n.model z zener()", "Null not allowed for parameter 'v_breakdown' on model 'z'");
    has("a1 a 0 c\n.model c core(h_array=[-1 1] b_array=[-1 1])",
        "Null not allowed for parameter 'area' on model 'c'");
}
