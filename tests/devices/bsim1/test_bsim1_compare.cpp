// ngspice 47 comparisons for the BSIM1 device (src/spicelib/devices/bsim1, the
// Berkeley Short-Channel IGFET Model, LEVEL=4). Each deck runs through the
// ngspice 47 library and through neospice, with equal time points and the
// strict default tolerance of live::expect_match.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/bsim1/bsim1_device.hpp"
#include "framework/comparator.hpp"
#include "framework/live_reference.hpp"
#include "framework/ngspice_runner.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <unistd.h>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

// The model card of ngspice 47 tests/bsim1/test.cir (NMOS), with xpart = 1.
const std::string kNma = R"(.model NMA NMOS
+ LEVEL=4 TOX=3.00000E-002 VDD=5.00000E+000 TEMP=2.70000E+001
+ DL=7.97991E-001 DW=4.77402E-001 VFB=-1.0087E+000 PHI=7.96434E-001
+ K1=1.31191E+000 K2=1.46640E-001 ETA=-1.0027E-003 MUZ=5.34334E+002
+ U0=4.38497E-002 U1=-5.7332E-002 X2E=-7.6911E-004 X3E=7.86777E-004
+ X2MZ=8.25434E+000 MUS=5.40612E+002 X2MS=-1.2992E+001 X3MS=-9.4035E+000
+ X2U0=1.06821E-003 X2U1=-1.9209E-002 X3U1=7.76925E-003
+ LVFB=-2.1402E-001 WVFB=3.44354E-001 LK1=3.23395E-001 WK1=-5.7698E-001
+ LK2=1.68585E-001 WK2=-1.8796E-001 LETA=-9.4847E-003 WETA=1.47316E-002
+ LU0=6.38105E-002 WU0=-6.1053E-002 LU1=1.01174E+000 WU1=1.62706E-002
+ LX2E=9.62411E-003 WX2E=-3.7951E-003 LX3E=7.35448E-004 WX3E=-1.7796E-003
+ LX2MZ=-2.4197E+001 WX2MZ=1.95696E+001 LMUS=6.21401E+002 WMUS=-1.9190E+002
+ LX2MS=-6.4900E+001 WX2MS=4.29043E+001 LX3MS=1.18239E+002 WX3MS=-2.9747E+001
+ LX2U0=-8.0958E-003 WX2U0=4.03379E-003 LX2U1=-7.4573E-002 WX2U1=1.47520E-002
+ LX3U1=-1.0940E-001 WX3U1=-8.3353E-003
+ N0=1.55 NB=0.09 ND=0.0 CGDO=2.7E-010 CGSO=2.7E-010 CGBO=1.4E-010
+ XPART=1.0 RSH=35.0 CJ=2.75E-4 CJSW=1.90E-10 JS=1.0E-8 PB=0.7 PBSW=0.8
+ MJ=0.5 MJSW=0.33 WDF=0.0
)";

// A PMOS with the same numbers and the 40/60 charge partition (the card gives
// XPART a value of 0; 47 reads XPART as a flag, so it is set either way).
std::string pmos_of_nma(const std::string& name, const std::string& extra = "") {
    std::string s = kNma;
    s.replace(s.find(".model NMA NMOS"), 15, ".model " + name + " PMOS");
    s.replace(s.find("XPART=1.0"), 9, "XPART=0.0");
    return s + extra + "\n";
}

// No series resistance, no xpart, the subthreshold, junction and noise terms
// of the model given, and length and width dependent coefficients.
const std::string kNmb = R"(.model NMB NMOS level=4 tox=0.025 vdd=3.3 dl=0.1 dw=0.05
+ vfb=-0.9 lvfb=-0.1 wvfb=0.2 phi=0.75 lphi=0.01 wphi=-0.02 k1=0.8 lk1=0.05 wk1=-0.03 k2=0.06 lk2=0.01 wk2=0.002
+ eta=0.02 leta=-0.005 weta=0.004 x2e=0.001 lx2e=0.0002 x3e=0.0015 lx3e=0.0001
+ muz=450 x2mz=3 lx2mz=-1 wx2mz=1 mus=500 lmus=5 wmus=-2 x2ms=-2 x3ms=-4
+ u0=0.03 lu0=0.01 wu0=-0.01 x2u0=0.002 u1=0.05 lu1=0.1 x2u1=-0.01 x3u1=0.004
+ n0=1.2 ln0=0.1 wn0=0.05 nb=0.05 lnb=0.01 nd=0.02 lnd=0.005 wnd=0.001
+ cgso=3e-10 cgdo=3.5e-10 cgbo=1e-10 js=2e-8 cj=3e-4 cjsw=2e-10 pb=0.8 pbsw=0.7 mj=0.4 mjsw=0.3
+ kf=3e-20 af=1.1 rsh=0
)";

const std::string kPma = R"(.model PMA PMOS level=4 tox=0.025 vdd=3.3 dl=0.1 dw=0.05
+ vfb=-0.8 phi=0.7 k1=0.7 k2=0.05 eta=0.01 muz=200 mus=220 u0=0.04 u1=0.03 x2mz=1 x3ms=-2 x2ms=-1
+ n0=1.4 nb=0.04 nd=0.01 rsh=25 xpart=0
+ cgso=3e-10 cgdo=3e-10 cgbo=1e-10 js=1e-8 cj=3e-4 cjsw=1e-10 pb=0.8 pbsw=0.7 mj=0.5 mjsw=0.33
)";

// A reference pair of the model with a flicker coefficient.
const std::string kPmk = R"(.model PMK PMOS level=4 tox=0.025 vdd=3.3 vfb=-0.8 phi=0.7 k1=0.7 k2=0.05
+ eta=0.01 muz=200 mus=220 u0=0.04 u1=0.03 n0=1.4 nb=0.04 nd=0.01 rsh=25 kf=2e-19 af=0.9
+ cgso=3e-10 cgdo=3e-10 js=1e-8 cj=3e-4 pb=0.8 mj=0.5
)";

std::string with_kf(const std::string& card, const std::string& name) {
    std::string s = card;
    s.replace(s.find(".model NMA"), 10, ".model " + name);
    return s + "+ KF=2e-21 AF=1.2\n";
}

std::string title(const std::string& t) { return t + "\n"; }

void expect_bsim1(const std::string& deck, int expected_devices) {
    Simulator sim;
    auto ckt = sim.parse(deck + ".op\n.end\n");
    int count = 0;
    for (const auto& d : ckt.devices())
        if (const auto* m = dynamic_cast<const BSIM1Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::bsim1);
            ++count;
        }
    EXPECT_EQ(count, expected_devices);
}

// Writes `text` to a deck file and returns the path.
std::string write_deck(const std::string& text) {
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_bsim1_" +
                             std::to_string(::getpid()) + "_" + std::to_string(serial++) + ".cir";
    std::ofstream(path) << text;
    return path;
}

// Runs `circuit` + one analysis card through ngspice 47 and neospice and
// compares every vector (strict tolerance, equal time points). The reference
// calls are spelled out here so that tools/support_matrix.py sees them.
void compare_deck(const std::string& circuit, const std::string& analysis,
                  Tolerance tol = {1e-12, 1e-18}) {
    SCOPED_TRACE(circuit.substr(0, circuit.find('\n')) + " / " + analysis);
    const std::string path = write_deck(circuit + analysis + "\n.end\n");
    const std::size_t card = analysis.rfind("\n.") == std::string::npos ? 0 : analysis.rfind("\n.") + 1;
    const std::string kind = analysis.substr(card, analysis.find_first_of(" \n", card) - card);
    NgspiceRunner ngspice;
    Simulator sim;
    const auto check = [&](const CompareResult& cmp) {
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    };
    if (kind == ".op") {
        const auto expected = ngspice.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
        auto ckt = sim.load(path);
        auto actual = std::get<DCResult>(sim.run(ckt).analysis);
        live::label_columns(actual, actual.node_voltages, actual.branch_currents);
        check(compare_dc(expected, actual, tol));
    } else if (kind == ".dc") {
        const auto expected = ngspice.run_dc_sweep(path);
        ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
        auto ckt = sim.load(path);
        auto actual = std::get<DCSweepResult>(sim.run(ckt).analysis);
        live::label_columns(actual, actual.voltages, actual.currents);
        EXPECT_EQ(actual.signal_names(), expected.signal_names());
        check(compare_dc_sweep(expected, actual, tol));
    } else if (kind == ".ac") {
        const auto expected = ngspice.run_ac(path);
        ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
        auto ckt = sim.load(path);
        auto actual = std::get<ACResult>(sim.run(ckt).analysis);
        live::label_columns(actual, actual.voltages, actual.currents);
        EXPECT_EQ(actual.signal_names(), expected.signal_names());
        check(compare_ac(expected, actual, tol));
    } else {
        ASSERT_EQ(kind, ".tran");
        const auto expected = ngspice.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
        auto ckt = sim.load(path);
        auto actual = std::get<TransientResult>(sim.run(ckt).analysis);
        live::label_columns(actual, actual.voltages, actual.currents);
        ASSERT_EQ(actual.time, expected.time);
        EXPECT_EQ(actual.signal_names(), expected.signal_names());
        check(compare_transient(expected, actual, tol));
    }
    std::remove(path.c_str());
}

}  // namespace

// LEVEL=4 cards select the BSIM1 device, in the 47 BSIM1 slot of DEVices.
TEST(Bsim1Compare, LevelFourSelectsBsim1) {
    expect_bsim1(title("bsim1 level 4") + kNma + pmos_of_nma("PMX") +
                 "M1 d g 0 0 NMA L=2u W=20u\nM2 d2 g 0 0 PMX L=2u W=20u\n"
                 "Vd d 0 1\nVd2 d2 0 -1\nVg g 0 1\n", 2);
}

// Series-resistance nodes (RSH, NRD and NRS), junction areas, a body bias,
// OFF, VDS/VGS/VBS, M=4 and the default W and L.
TEST(Bsim1Compare, OperatingPoint) {
    compare_deck(title("bsim1 op") + kNma + kNmb + R"(
M1 d g 0 b NMA L=2u W=20u AD=40p AS=40p PD=24u PS=24u
M2 d2 g 0 b NMA L=3u W=15u off
M3 d3 g 0 b NMB L=3u W=15u vds=3 vgs=2 vbs=-1 m=4
M4 d4 g 0 0 NMA L=2u W=20u nrd=0 nrs=0
M5 d5 g 0 0 NMA L=2u W=20u nrd=3 nrs=2
M6 d6 g 0 0 NMA
Vdd vdd 0 5
R1 vdd d 5k
R2 vdd d2 5k
R3 vdd d3 5k
R4 vdd d4 5k
R5 vdd d5 5k
R6 vdd d6 5k
Vg g 0 2
Vb b 0 -0.5
)", ".op");
}

// A PMOS with the 40/60 partition and the resistance nodes.
TEST(Bsim1Compare, PmosOperatingPointAndSweeps) {
    const std::string deck = title("bsim1 pmos") + kPma + pmos_of_nma("PMC") + R"(
M1 d g vdd vdd PMA L=2u W=20u AD=40p AS=40p PD=24u PS=24u
M2 d2 g vdd vdd PMC L=2u W=20u m=2
Vdd vdd 0 3.3
Rl d 0 5k
Rl2 d2 0 5k
Vg g 0 1.0
)";
    compare_deck(deck, ".op");
    compare_deck(deck, ".dc Vg 0 3.3 0.1");
}

// ngspice 47 tests/bsim1/test.cir: five devices at body biases 0 to -4 V.
TEST(Bsim1Compare, NgspiceTestDeck) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim1_ngspice_test.cir";
    NgspiceRunner ngspice;
    Simulator sim;
    auto expected = ngspice.run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
    std::erase_if(expected.voltages, [](const auto& i) { return i.first.find('#') != std::string::npos; });
    std::erase_if(expected.currents, [](const auto& i) { return i.first.find('#') != std::string::npos; });
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis), {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(std::get<DCSweepResult>(run.analysis).sweep_values.size(), 501u);
}

// Forward and reverse operation, a nested sweep, and a TEMP sweep: b1temp.c
// has no temperature dependence, so the sweep is flat in both programs.
TEST(Bsim1Compare, SweepsReverseModeAndTemperature) {
    const std::string rev = title("bsim1 reverse") + kNma + R"(
M1 d g s b NMA L=2u W=20u
Vd d 0 0.1
Vg g 0 2
Vs s 0 0
Vb b 0 0
)";
    compare_deck(rev, ".dc Vd 0 -3 -0.1");
    compare_deck(rev, ".dc Vd 0 3 0.1 Vg 1 3 1");
    compare_deck(title("bsim1 temp sweep") + kNmb + R"(
M1 d g 0 0 NMB L=2u W=20u
Vdd vdd 0 3.3
R1 vdd d 5k
Vg g 0 1.5
)", ".dc temp -20 100 20");
}

// .temp changes nothing for BSIM1 (b1temp.c, b1ld.c use no temperature).
TEST(Bsim1Compare, TempCardHasNoEffect) {
    compare_deck(title("bsim1 .temp") + kNmb + R"(
.temp 85
.options tnom=30
M1 d g 0 0 NMB L=2u W=20u m=2
Vdd vdd 0 3.3
R1 vdd d 5k
Vg g 0 1.5
)", ".dc Vg 0 3.3 0.3");
}

// AC: both partitions, the junction and overlap capacitances, M and the
// series-resistance nodes.
TEST(Bsim1Compare, Ac) {
    compare_deck(title("bsim1 ac") + kNma + kNmb + R"(
M1 d g 0 0 NMA L=2u W=20u AD=40p AS=40p PD=24u PS=24u
M2 d2 g2 0 0 NMB L=1.5u W=10u m=3
Vdd vdd 0 5
Rl vdd d 5k
Rl2 vdd d2 8k
Vg g 0 1.5 ac 1
Vg2 g2 0 1.2 ac 0.5
)", ".ac dec 5 1k 1G");
    compare_deck(title("bsim1 pmos ac") + kPma + R"(
M1 d g vdd vdd PMA L=2u W=20u AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 3.3
Rl d 0 5k
Vg g 0 1.0 ac 1
)", ".ac dec 5 1k 1G");
}

// Transient: 0/100 partition with resistances, 40/60 PMOS, Gear with UIC and
// the VDS and VGS initial values.
TEST(Bsim1Compare, Transient) {
    compare_deck(title("bsim1 tran xpart 1") + kNma + R"(
M1 d g 0 0 NMA L=2u W=20u AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 pulse(0 4 1n 1n 1n 10n 25n)
)", ".tran 0.2n 60n");
    compare_deck(title("bsim1 tran pmos") + kPma + R"(
M1 d g vdd vdd PMA L=2u W=30u AD=60p AS=60p PD=34u PS=34u
Vdd vdd 0 3.3
Rl d 0 2k
Cl d 0 0.5p
Vg g 0 pulse(3.3 0 1n 1n 1n 8n 20n)
)", ".tran 0.1n 45n");
    compare_deck(title("bsim1 tran gear uic") + kNmb + R"(
M1 d g 0 0 NMB L=1.5u W=10u m=2 AD=20p AS=20p PD=14u PS=14u vds=2 vgs=0.5
Vdd vdd 0 3.3
Rl vdd d 3k
Cl d 0 0.2p
Vg g 0 pulse(0 3 1n 0.3n 0.3n 4n 10n)
.options method=gear
)", ".tran 0.1n 30n uic");
}

// Instance defaults on the model card (W, L, AD, AS, PD, PS, NRD, NRS, M),
// .options scale, and .options defw/defl (not read for BSIM1: b1set.c uses
// 5u).
TEST(Bsim1Compare, ModelCardInstanceDefaultsScaleAndDefaultGeometry) {
    compare_deck(R"(bsim1 card defaults
.model NMX NMOS level=4 tox=0.03 vdd=5 dl=0.1 dw=0.1 vfb=-1 phi=0.8 k1=1.3 k2=0.15 eta=0 muz=530 mus=540 u0=0.04 u1=0.05 n0=1.5 nb=0.1 w=11u l=3u ad=2p as=3p pd=8u ps=9u nrd=2 nrs=3 m=2 rsh=20 js=1e-8 cj=1e-4 pb=0.7 mj=0.5 pbsw=0.8 mjsw=0.3 cjsw=1e-10
M1 d g 0 0 NMX
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 1.5
)", ".dc Vg 0 5 0.5");
    compare_deck(title("bsim1 scale") + kNma + R"(
.options scale=1e-6
M1 d g 0 0 NMA L=2 W=20 AD=40 AS=40 PD=24 PS=24
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 1.5
)", ".dc Vg 0 5 0.5");
    compare_deck(title("bsim1 defw") + kNma + R"(
.options defw=10u defl=3u defad=1p defas=1p
M1 d g 0 0 NMA
M2 d2 g 0 0 NMA W=7u
Vdd vdd 0 5
Rl vdd d 5k
Rl2 vdd d2 5k
Vg g 0 1.5
)", ".dc Vg 0 5 0.5");
}

// The device refuses what 47 refuses.
TEST(Bsim1Compare, Refusals) {
    Simulator sim;
    // b1.c lists IC as IF_VECTOR, which INPgetValue cannot read.
    EXPECT_THROW(sim.parse(title("ic") + kNma +
                           "M1 d g 0 0 NMA L=2u W=20u ic=1,2,3\nVd d 0 1\n.op\n.end\n"),
                 std::exception);
    // b1temp.c: an effective length or width of zero or less stops the run.
    for (const char* geometry : {"L=0.5u W=20u", "L=2u W=0.4u"}) {
        auto ckt = sim.parse(title("eff") + kNma + "M1 d g 0 0 NMA " + geometry +
                             "\nVd d 0 1\nVg g 0 1\n.op\n.end\n");
        EXPECT_THROW(sim.run(ckt), std::exception) << geometry;
    }
    // RSH is a model parameter, not an instance parameter.
    EXPECT_THROW(sim.parse(title("rsh") + kNma +
                           "M1 d g 0 0 NMA L=2u W=20u rsh=3\nVd d 0 1\n.op\n.end\n"),
                 std::exception);
}

// b1ask.c through the instance table of b1.c: input parameters only, the
// multiplier scales w, as, ad, ps, pd, nrs and nrd, and vds, vgs and vbs are
// the initial conditions.
TEST(Bsim1Compare, InstanceQueries) {
    Simulator sim;
    auto ckt = sim.parse(title("query") + kNma +
        "M1 d g 0 0 NMA L=2u W=20u AD=40p AS=30p PD=24u PS=22u nrd=3 nrs=2 m=3 vds=1 vgs=2 vbs=-1\n"
        "Vd d 0 1\nVg g 0 1\n.op\n.end\n");
    const Device* dev = nullptr;
    for (auto& d : ckt.devices())
        if (dynamic_cast<const BSIM1Device*>(d.get())) dev = d.get();
    ASSERT_NE(dev, nullptr);
    EXPECT_DOUBLE_EQ(*dev->query_param("l"), 2e-6);
    EXPECT_DOUBLE_EQ(*dev->query_param("w"), 20e-6 * 3);
    EXPECT_DOUBLE_EQ(*dev->query_param("m"), 3.0);
    EXPECT_DOUBLE_EQ(*dev->query_param("ad"), 40e-12 * 3);
    EXPECT_DOUBLE_EQ(*dev->query_param("as"), 30e-12 * 3);
    EXPECT_DOUBLE_EQ(*dev->query_param("pd"), 24e-6 * 3);
    EXPECT_DOUBLE_EQ(*dev->query_param("ps"), 22e-6 * 3);
    EXPECT_DOUBLE_EQ(*dev->query_param("nrd"), 9.0);
    EXPECT_DOUBLE_EQ(*dev->query_param("nrs"), 6.0);
    EXPECT_DOUBLE_EQ(*dev->query_param("vds"), 1.0);
    EXPECT_DOUBLE_EQ(*dev->query_param("vgs"), 2.0);
    EXPECT_DOUBLE_EQ(*dev->query_param("vbs"), -1.0);
    // gm and id are not in the instance table of 47.
    EXPECT_FALSE(dev->query_param("gm").has_value());
    EXPECT_FALSE(dev->query_param("id").has_value());
}

// ---------------------------------------------------------------------------
// Noise. b1noi.c does not evaluate the gm and cd it means: in bsim1def.h
// `B1gm` and `B1cd` are macros for the state-vector offsets (`B1states+ 7` and
// `B1states+ 4`), so `fabs(inst->B1gm * inst->B1m)` is
// `fabs(inst->B1states+ 7 * inst->B1m)` and `(double)inst->B1cd` is the state
// index plus 4. The channel and flicker noise of 47 follow the position of the
// device in the state vector, not its current. neospice uses the state values
// gm and cd.
//
// The expected spectra below come from an ngspice 47 CLI built from the
// unmodified 47 source with one change, in b1noi.c: `inst->B1gm` became
// `ckt->CKTstate0[inst->B1gm]` and `(double)inst->B1cd` became
// `ckt->CKTstate0[inst->B1cd]`. Every other source of the model is the stock
// one. They are onoise_spectrum values (V/sqrt(Hz)) at 1k, 3.16k, 10k, 31.6k
// and 100k.
// ---------------------------------------------------------------------------
namespace {

struct NoiseCase {
    const char* name;
    std::string deck;  // with the .noise card
    std::vector<double> golden;
};

std::vector<NoiseCase> noise_cases() {
    return {
        {"nmos without series resistance, flicker",
         title("bsim1 noise nmos") + kNmb + R"(
M1 d g 0 0 NMB L=2u W=20u AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 1.5 ac 1
.noise v(d) Vg dec 2 1k 1e5
.end
)",
         {357.36362408398566, 200.9603339420124, 113.00830049851137, 63.54923745345956,
          35.73636236852321}},
        {"pmos m=2 with series resistance, flicker",
         title("bsim1 noise pmos") + kPmk + R"(
Mp d3 g vdd vdd PMK L=2u W=20u m=2 AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 3.3
Rl3 d3 0 5k
Vg g 0 1.0 ac 1
.noise v(d3) Vg dec 2 1k 1e5
.end
)",
         {745.2187800413304, 419.0673163245557, 235.65887000248725, 132.5207212307644,
          74.52187788361508}},
        {"nmos m=2 with series resistance, flicker",
         title("bsim1 noise nmos m") + with_kf(kNma, "NMK") + R"(
M2 d2 g2 0 0 NMK L=2u W=20u m=2
Vdd vdd 0 5
Rl2 vdd d2 5k
Vg2 g2 0 1.6 ac 1
.noise v(d2) Vg2 dec 2 1k 1e5
.end
)",
         {85.97058140509887, 48.34481067471417, 27.1862849008164, 15.287971477683387,
          8.59705813773845}},
    };
}

}  // namespace

TEST(Bsim1Compare, NoiseMatchesTheReferenceWithTheStateOffsetsReplacedByGmAndCd) {
    for (const auto& c : noise_cases()) {
        SCOPED_TRACE(c.name);
        Simulator sim;
        auto ckt = sim.parse(c.deck);
        const auto run = sim.run(ckt);
        const auto actual = std::get<NoiseResult>(run.analysis).output_noise_sqrt();
        ASSERT_EQ(actual.size(), c.golden.size());
        for (std::size_t i = 0; i < actual.size(); ++i)
            EXPECT_NEAR(actual[i], c.golden[i], 1e-9 * c.golden[i]) << "point " << i;
    }
}

// The defect itself: ngspice 47 gives a different noise for the same deck
// when the device sits after another device in the state vector, because the
// terms use `B1states + 7` and `B1states + 4` as gm and cd. neospice gives
// both decks the same noise.
TEST(Bsim1Compare, NoiseOf47FollowsTheStateOffset) {
    const std::string body = title("bsim1 noise offset") + kNmb + R"(
M1 d g 0 0 NMB L=2u W=20u
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 1.5 ac 1
)";
    const std::string first = body + ".noise v(d) Vg dec 2 1k 1e5\n.end\n";
    // 47 lists the instances of a model newest first: M0, created after M1, takes
    // the first 35 states and moves M1 up by 35.
    const std::string second = title("bsim1 noise offset") + kNmb + R"(
M1 d g 0 0 NMB L=2u W=20u
M0 d0 g 0 0 NMB L=2u W=20u
R0 vdd d0 5k
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 1.5 ac 1
.noise v(d) Vg dec 2 1k 1e5
.end
)";
    NgspiceRunner ngspice;
    const auto a = ngspice.run_noise(write_deck(first));
    const auto b = ngspice.run_noise(write_deck(second));
    ASSERT_FALSE(a.onoise_spectrum.empty());
    ASSERT_EQ(a.onoise_spectrum.size(), b.onoise_spectrum.size());
    EXPECT_GT(std::abs(a.onoise_spectrum[0] - b.onoise_spectrum[0]), 1e-3 * a.onoise_spectrum[0]);

    Simulator sim;
    auto ckt1 = sim.parse(first);
    auto ckt2 = sim.parse(second);
    const auto n1 = std::get<NoiseResult>(sim.run(ckt1).analysis).output_noise_sqrt();
    const auto n2 = std::get<NoiseResult>(sim.run(ckt2).analysis).output_noise_sqrt();
    ASSERT_EQ(n1.size(), n2.size());
    for (std::size_t i = 0; i < n1.size(); ++i) EXPECT_NEAR(n1[i], n2[i], 1e-9 * n1[i]);
}
