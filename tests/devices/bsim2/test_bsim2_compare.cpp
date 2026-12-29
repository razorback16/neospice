// ngspice 47 comparisons for the BSIM2 device (src/spicelib/devices/bsim2, the
// Berkeley Short-Channel IGFET Model 2, LEVEL=5). Each deck runs through the
// ngspice 47 library and through neospice, with equal time points and the
// strict default tolerance of live::expect_match.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/bsim2/bsim2_device.hpp"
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

// The model card of ngspice 47 tests/bsim2/test.cir (NMOS, XPART=0, TEMP=27,
// VDD=VGG=5, VBB=-3).
const std::string kB2a = R"(
.model B2A nmos level=5
+ vfb =  -0.7919 lvfb =  -0.0266 wvfb =   0.0000
+ phi =   0.8039  lphi =   0.0042  wphi =   0.0000
+ k1  =   0.7286  lk1  =   0.0309  wk1  =   0.0000
+ k2  =  -0.0506  lk2  =   0.0786  wk2  =   0.0000
+ mu0 = 453.2926  dl =   0.1553  dw =   0.0000
+ mu0b =  -5.4925  lmu0b =  -1.9192  wmu0b =   0.0000
+ mus0 = 781.7117  lmus0 =  25.2769  wmus0 =   0.0000
+ musb =  25.5724  lmusb = -10.0060  wmusb =   0.0000
+ mu20 =   0.9390  lmu20 =  -0.0840  wmu20 =   0.0000
+ mu2b =   0.0753  lmu2b =  -0.0148  wmu2b =   0.0000
+ mu2g =   0.1804  lmu2g =   0.0181  wmu2g =   0.0000
+ mu30 =  44.9689  lmu30 =  -0.0933  wmu30 =   0.0000
+ mu3b =   0.5871  lmu3b =   1.0793  wmu3b =   0.0000
+ mu3g = -11.6723  lmu3g =   0.6804  wmu3g =   0.0000
+ mu40 =   0.2682  lmu40 =   2.3969  wmu40 =   0.0000
+ mu4b =  -0.3179  lmu4b =   0.1264  wmu4b =   0.0000
+ mu4g =  -0.2654  lmu4g =  -0.5702  wmu4g =   0.0000
+ ua0 =   0.0441  lua0 =   0.2283  wua0 =   0.0000
+ uab =  -0.0045  luab =  -0.0105  wuab =   0.0000
+ ub0 =   0.0125  lub0 =  -0.0051  wub0 =   0.0000
+ ubb =  -0.0015  lubb =   0.0010  wubb =   0.0000
+ u10 =   0.1262  lu10 =   0.5563  wu10 =   0.0000
+ u1d =  -0.2967  lu1d =  -0.0062  wu1d =   0.0000
+ u1b =   0.0960  lu1b =  -0.0345  wu1b =   0.0000
+ eta0 =  -0.0373  leta0 =   0.0271  weta0 =   0.0000
+ etab =   0.0004  letab =  -0.0041  wetab =   0.0000
+ n0 =   0.8032  ln0 =   0.1734  wn0 =   0.0000
+ nd =   0.0105  lnd =  -0.0091  wnd =   0.0000
+ nb =   0.5978  lnb =  -0.1638  wnb =   0.0000
+ vof0 =   1.4977  lvof0 =  -0.1766  wvof0 =   0.0000
+ vofd =   0.1795  lvofd =  -0.1247  wvofd =   0.0000
+ vofb =   0.8368  lvofb =  -0.3432  wvofb =   0.0000
+ ai0 =  32.0150  lai0 =   8.2816  wai0 =   0.0000
+ aib = -19.5396  laib =   4.9347  waib =   0.0000
+ bi0 =  37.6044  lbi0 =  -1.8713  wbi0 =   0.0000
+ bib =  -2.5109  lbib =   0.7903  wbib =   0.0000
+ vghigh =   0.2342  lvghigh =  -0.0007  wvghigh =   0.0000
+ vglow =  -0.1023  lvglow =   0.0038  wvglow =   0.0000
+ tox = 0.0150 temp = 27 vdd = 5.0 vgg = 5.0 vbb =  -3.0
+ cgdo = 1.0e-10 cgso = 1.0e-10 cgbo = 2.5e-11
+ xpart = 0
+ rsh = 0 cj = 0.0002 cjsw = 1.0e-10
+ js = 5e-5 pb = 0.7 pbsw = 0.8
+ mj = 0.5 mjsw = 0.33 wdf = 0
+ dell = 0
)";

// A PMOS with a series resistance and a model temperature of 60 C.
const std::string kB2p = R"(
.model B2P pmos level=5
+ vfb =  -0.7919 lvfb =  -0.0266 wvfb =   0.0000
+ phi =   0.8039  lphi =   0.0042  wphi =   0.0000
+ k1  =   0.7286  lk1  =   0.0309  wk1  =   0.0000
+ k2  =  -0.0506  lk2  =   0.0786  wk2  =   0.0000
+ mu0 = 453.2926  dl =   0.1553  dw =   0.0000
+ mu0b =  -5.4925  lmu0b =  -1.9192  wmu0b =   0.0000
+ mus0 = 781.7117  lmus0 =  25.2769  wmus0 =   0.0000
+ musb =  25.5724  lmusb = -10.0060  wmusb =   0.0000
+ mu20 =   0.9390  lmu20 =  -0.0840  wmu20 =   0.0000
+ mu2b =   0.0753  lmu2b =  -0.0148  wmu2b =   0.0000
+ mu2g =   0.1804  lmu2g =   0.0181  wmu2g =   0.0000
+ mu30 =  44.9689  lmu30 =  -0.0933  wmu30 =   0.0000
+ mu3b =   0.5871  lmu3b =   1.0793  wmu3b =   0.0000
+ mu3g = -11.6723  lmu3g =   0.6804  wmu3g =   0.0000
+ mu40 =   0.2682  lmu40 =   2.3969  wmu40 =   0.0000
+ mu4b =  -0.3179  lmu4b =   0.1264  wmu4b =   0.0000
+ mu4g =  -0.2654  lmu4g =  -0.5702  wmu4g =   0.0000
+ ua0 =   0.0441  lua0 =   0.2283  wua0 =   0.0000
+ uab =  -0.0045  luab =  -0.0105  wuab =   0.0000
+ ub0 =   0.0125  lub0 =  -0.0051  wub0 =   0.0000
+ ubb =  -0.0015  lubb =   0.0010  wubb =   0.0000
+ u10 =   0.1262  lu10 =   0.5563  wu10 =   0.0000
+ u1d =  -0.2967  lu1d =  -0.0062  wu1d =   0.0000
+ u1b =   0.0960  lu1b =  -0.0345  wu1b =   0.0000
+ eta0 =  -0.0373  leta0 =   0.0271  weta0 =   0.0000
+ etab =   0.0004  letab =  -0.0041  wetab =   0.0000
+ n0 =   0.8032  ln0 =   0.1734  wn0 =   0.0000
+ nd =   0.0105  lnd =  -0.0091  wnd =   0.0000
+ nb =   0.5978  lnb =  -0.1638  wnb =   0.0000
+ vof0 =   1.4977  lvof0 =  -0.1766  wvof0 =   0.0000
+ vofd =   0.1795  lvofd =  -0.1247  wvofd =   0.0000
+ vofb =   0.8368  lvofb =  -0.3432  wvofb =   0.0000
+ ai0 =  32.0150  lai0 =   8.2816  wai0 =   0.0000
+ aib = -19.5396  laib =   4.9347  waib =   0.0000
+ bi0 =  37.6044  lbi0 =  -1.8713  wbi0 =   0.0000
+ bib =  -2.5109  lbib =   0.7903  wbib =   0.0000
+ vghigh =   0.2342  lvghigh =  -0.0007  wvghigh =   0.0000
+ vglow =  -0.1023  lvglow =   0.0038  wvglow =   0.0000
+ tox = 0.0150 temp = 60 vdd = 5.0 vgg = 5.0 vbb =  -3.0
+ cgdo = 1.0e-10 cgso = 1.0e-10 cgbo = 2.5e-11
+ xpart = 0
+ rsh = 40 cj = 0.0002 cjsw = 1.0e-10
+ js = 5e-5 pb = 0.7 pbsw = 0.8
+ mj = 0.5 mjsw = 0.33 wdf = 0
+ dell = 0
)";

// Width-dependent coefficients, XPART=1, VDD=VGG=3.3, VBB=-2, a series
// resistance, a model temperature of -10 C and a flicker coefficient.
const std::string kB2w = R"(
.model B2W nmos level=5
+ vfb =  -0.7919 lvfb =  -0.0266 wvfb =   0.0400
+ phi =   0.8039  lphi =   0.0042  wphi =   0.0000
+ k1  =   0.7286  lk1  =   0.0309  wk1  =   0.0200
+ k2  =  -0.0506  lk2  =   0.0786  wk2  =   0.0000
+ mu0 = 453.2926  dl =   0.1553  dw = 0.0500
+ mu0b =  -5.4925  lmu0b =  -1.9192  wmu0b =   0.3
+ mus0 = 781.7117  lmus0 =  25.2769  wmus0 =   0.0000
+ musb =  25.5724  lmusb = -10.0060  wmusb =   0.0000
+ mu20 =   0.9390  lmu20 =  -0.0840  wmu20 =   0.0000
+ mu2b =   0.0753  lmu2b =  -0.0148  wmu2b =   0.0000
+ mu2g =   0.1804  lmu2g =   0.0181  wmu2g =   0.0000
+ mu30 =  44.9689  lmu30 =  -0.0933  wmu30 =   0.0000
+ mu3b =   0.5871  lmu3b =   1.0793  wmu3b =   0.0000
+ mu3g = -11.6723  lmu3g =   0.6804  wmu3g =   0.0000
+ mu40 =   0.2682  lmu40 =   2.3969  wmu40 =   0.0000
+ mu4b =  -0.3179  lmu4b =   0.1264  wmu4b =   0.0000
+ mu4g =  -0.2654  lmu4g =  -0.5702  wmu4g =   0.0000
+ ua0 =   0.0441  lua0 =   0.2283  wua0 =   0.0000
+ uab =  -0.0045  luab =  -0.0105  wuab =   0.0000
+ ub0 =   0.0125  lub0 =  -0.0051  wub0 =   0.0000
+ ubb =  -0.0015  lubb =   0.0010  wubb =   0.0000
+ u10 =   0.1262  lu10 =   0.5563  wu10 =   0.02
+ u1d =  -0.2967  lu1d =  -0.0062  wu1d =   0.0000
+ u1b =   0.0960  lu1b =  -0.0345  wu1b =   0.0000
+ eta0 =  -0.0373  leta0 =   0.0271  weta0 =   0.0000
+ etab =   0.0004  letab =  -0.0041  wetab =   0.0000
+ n0 =   0.8032  ln0 =   0.1734  wn0 =   0.05
+ nd =   0.0105  lnd =  -0.0091  wnd =   0.0000
+ nb =   0.5978  lnb =  -0.1638  wnb =   0.0000
+ vof0 =   1.4977  lvof0 =  -0.1766  wvof0 =   0.1
+ vofd =   0.1795  lvofd =  -0.1247  wvofd =   0.0000
+ vofb =   0.8368  lvofb =  -0.3432  wvofb =   0.0000
+ ai0 =  32.0150  lai0 =   8.2816  wai0 =   0.5
+ aib = -19.5396  laib =   4.9347  waib =   0.0000
+ bi0 =  37.6044  lbi0 =  -1.8713  wbi0 =   0.0000
+ bib =  -2.5109  lbib =   0.7903  wbib =   0.0000
+ vghigh =   0.2342  lvghigh =  -0.0007  wvghigh =   0.0000
+ vglow =  -0.1023  lvglow =   0.0038  wvglow =   0.0000
+ tox = 0.0150 temp = -10 vdd = 3.3 vgg = 3.3 vbb =  -2.0
+ cgdo = 1.0e-10 cgso = 1.0e-10 cgbo = 2.5e-11
+ xpart = 1
+ rsh = 30 cj = 0.0002 cjsw = 1.0e-10
+ js = 5e-5 pb = 0.7 pbsw = 0.8
+ mj = 0.5 mjsw = 0.33 wdf = 0
+ dell = 0 dw = 0.05 kf=2e-25 af=1.1
)";

const std::string kB2k = R"(
.model B2K pmos level=5 vfb=-0.8 lvfb=-0.02 phi=0.8 lphi=0.004 k1=0.7 lk1=0.03 k2=-0.05 lk2=0.07
+ mu0=300 dl=0.1 mus0=700 lmus0=20 musb=20 mu20=0.9 mu2g=0.2 mu30=40 mu3g=-10 mu40=0.3
+ ua0=0.05 ub0=0.01 u10=0.12 u1d=-0.2 u1b=0.09 eta0=-0.03 n0=0.8 nd=0.01 nb=0.6 vof0=1.5
+ vofd=0.18 vofb=0.8 ai0=30 aib=-19 bi0=37 bib=-2.5 vghigh=0.23 vglow=-0.1 tox=0.015 temp=27
+ vdd=3.3 vgg=3.3 vbb=-3 cgdo=1e-10 cgso=1e-10 rsh=25 js=5e-5 cj=2e-4 kf=3e-20 af=0.9
)";

std::string title(const std::string& t) { return t + "\n"; }

void expect_bsim2(const std::string& deck, int expected_devices) {
    Simulator sim;
    auto ckt = sim.parse(deck + ".op\n.end\n");
    int count = 0;
    for (const auto& d : ckt.devices())
        if (const auto* m = dynamic_cast<const BSIM2Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::bsim2);
            ++count;
        }
    EXPECT_EQ(count, expected_devices);
}

// Writes `text` to a deck file and returns the path.
std::string write_deck(const std::string& text) {
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_bsim2_" +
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

// LEVEL=5 cards select the BSIM2 device, in the 47 BSIM2 slot of DEVices.
TEST(Bsim2Compare, LevelFiveSelectsBsim2) {
    expect_bsim2(title("bsim2 level 5") + kB2a + kB2p +
                 "M1 d g 0 0 B2A L=2u W=20u\nM2 d2 g 0 0 B2P L=2u W=20u\n"
                 "Vd d 0 1\nVd2 d2 0 -1\nVg g 0 1\n", 2);
}

// Series-resistance nodes (RSH, NRD and NRS), junction areas, a body bias,
// OFF, VDS/VGS/VBS, M=4, the default W and L and three model temperatures.
TEST(Bsim2Compare, OperatingPoint) {
    compare_deck(title("bsim2 op") + kB2a + kB2p + kB2w + R"(
M1 d g 0 b B2A L=2u W=20u off
M2 d2 g 0 b B2W L=3u W=15u vds=3 vgs=2 vbs=-1 m=4
M3 d3 g 0 0 B2A L=2u W=20u nrd=0 nrs=0
M4 d4 g 0 0 B2P L=2u W=20u nrd=3 nrs=2
M5 d5 g 0 0 B2A
M6 d6 g 0 b B2W L=2u W=20u AD=40p AS=40p PD=24u PS=24u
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

TEST(Bsim2Compare, PmosOperatingPointAndSweeps) {
    const std::string deck = title("bsim2 pmos") + kB2p + R"(
M1 d g vdd vdd B2P L=2u W=20u AD=40p AS=40p PD=24u PS=24u
M2 d2 g vdd vdd B2P L=2u W=20u m=2
Vdd vdd 0 3.3
Rl d 0 5k
Rl2 d2 0 5k
Vg g 0 1.0
)";
    compare_deck(deck, ".op");
    compare_deck(deck, ".dc Vg 0 3.3 0.1");
}

// ngspice 47 tests/bsim2/test.cir: five devices at body biases 0 to -4 V.
TEST(Bsim2Compare, NgspiceTestDeck) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/bsim2_ngspice_test.cir";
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

// Reverse mode, a nested sweep and a TEMP sweep (the temperature of the model
// is the TEMP parameter of its card; the circuit temperature changes nothing).
TEST(Bsim2Compare, SweepsReverseModeAndTemperature) {
    const std::string rev = title("bsim2 reverse") + kB2a + R"(
M1 d g s b B2A L=2u W=20u
Vd d 0 0.1
Vg g 0 2
Vs s 0 0
Vb b 0 0
)";
    compare_deck(rev, ".dc Vd 0 -3 -0.1");
    compare_deck(rev, ".dc Vd 0 3 0.1 Vg 1 3 1");
    compare_deck(title("bsim2 temp sweep") + kB2w + R"(
M1 d g 0 0 B2W L=2u W=20u
Vdd vdd 0 3.3
R1 vdd d 5k
Vg g 0 1.5
)", ".dc temp -20 100 20");
}

TEST(Bsim2Compare, TempCardHasNoEffect) {
    compare_deck(title("bsim2 .temp") + kB2w + R"(
.temp 85
.options tnom=30
M1 d g 0 0 B2W L=2u W=20u m=2
Vdd vdd 0 3.3
R1 vdd d 5k
Vg g 0 1.5
)", ".dc Vg 0 3.3 0.3");
}

TEST(Bsim2Compare, Ac) {
    compare_deck(title("bsim2 ac") + kB2a + kB2w + R"(
M1 d g 0 0 B2A L=2u W=20u AD=40p AS=40p PD=24u PS=24u
M2 d2 g2 0 0 B2W L=1.5u W=10u m=3 AD=20p AS=20p PD=14u PS=14u
Vdd vdd 0 5
Rl vdd d 5k
Rl2 vdd d2 8k
Vg g 0 1.5 ac 1
Vg2 g2 0 1.2 ac 0.5
)", ".ac dec 5 1k 1G");
    compare_deck(title("bsim2 pmos ac") + kB2p + R"(
M1 d g vdd vdd B2P L=2u W=20u AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 3.3
Rl d 0 5k
Vg g 0 1.0 ac 1
)", ".ac dec 5 1k 1G");
}

TEST(Bsim2Compare, Transient) {
    compare_deck(title("bsim2 tran") + kB2a + R"(
M1 d g 0 0 B2A L=2u W=20u AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 pulse(0 4 1n 1n 1n 10n 25n)
)", ".tran 0.2n 60n");
    compare_deck(title("bsim2 tran pmos") + kB2p + R"(
M1 d g vdd vdd B2P L=2u W=30u AD=60p AS=60p PD=34u PS=34u
Vdd vdd 0 3.3
Rl d 0 2k
Cl d 0 0.5p
Vg g 0 pulse(3.3 0 1n 1n 1n 8n 20n)
)", ".tran 0.1n 45n");
    compare_deck(title("bsim2 tran gear uic") + kB2w + R"(
M1 d g 0 0 B2W L=1.5u W=10u m=2 AD=20p AS=20p PD=14u PS=14u vds=2 vgs=0.5
Vdd vdd 0 3.3
Rl vdd d 3k
Cl d 0 0.2p
Vg g 0 pulse(0 3 1n 0.3n 0.3n 4n 10n)
.options method=gear
)", ".tran 0.1n 30n uic");
}

// XPART is a real parameter in b2.c that b2mpar.c reads through the integer
// member of the value union. The flag it sets is 0 or 1, and b2eval.c treats
// both alike, so every XPART value gives the same circuit.
TEST(Bsim2Compare, XpartValues) {
    for (const char* xpart : {"xpart=0", "xpart=1", "xpart=0.4", "xpart=-2"}) {
        SCOPED_TRACE(xpart);
        compare_deck(title("bsim2 xpart") +
                     ".model B2X nmos level=5 vfb=-0.8 phi=0.8 k1=0.7 k2=-0.05 " + xpart +
                     " vdd=5 vgg=5 vbb=-3 tox=0.015\n" + R"(
M1 d g 0 0 B2X L=2u W=20u
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 pulse(0 4 1n 1n 1n 10n 25n)
)", ".tran 0.2n 40n");
    }
}

// Instance defaults on the model card, .options scale, and .options
// defw/defl (not read for BSIM2: b2set.c uses 5u).
TEST(Bsim2Compare, ModelCardInstanceDefaultsScaleAndDefaultGeometry) {
    compare_deck(R"(bsim2 card defaults
.model B2X nmos level=5 vfb=-0.8 phi=0.8 k1=0.7 k2=-0.05 vdd=5 vgg=5 vbb=-3 tox=0.015 w=11u l=3u ad=2p as=3p pd=8u ps=9u nrd=2 nrs=3 m=2 rsh=20 js=1e-8 cj=1e-4 pb=0.7 mj=0.5 pbsw=0.8 mjsw=0.3 cjsw=1e-10
M1 d g 0 0 B2X
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 1.5
)", ".dc Vg 0 5 0.5");
    compare_deck(title("bsim2 scale") + kB2a + R"(
.options scale=1e-6
M1 d g 0 0 B2A L=2 W=20 AD=40 AS=40 PD=24 PS=24
Vdd vdd 0 5
Rl vdd d 5k
Vg g 0 1.5
)", ".dc Vg 0 5 0.5");
    compare_deck(title("bsim2 defw") + kB2a + R"(
.options defw=10u defl=3u defad=1p defas=1p
M1 d g 0 0 B2A
M2 d2 g 0 0 B2A W=7u
Vdd vdd 0 5
Rl vdd d 5k
Rl2 vdd d2 5k
Vg g 0 1.5
)", ".dc Vg 0 5 0.5");
}

// Instances of one size share the size-dependent parameters (b2temp.c);
// other sizes get their own.
TEST(Bsim2Compare, SharedAndDistinctSizes) {
    compare_deck(title("bsim2 sizes") + kB2w + R"(
M1 d1 g 0 0 B2W L=2u W=20u
M2 d2 g 0 0 B2W L=2u W=20u m=2
M3 d3 g 0 0 B2W L=3u W=20u
M4 d4 g 0 0 B2W L=2u W=10u
Vdd vdd 0 3.3
R1 vdd d1 5k
R2 vdd d2 5k
R3 vdd d3 5k
R4 vdd d4 5k
Vg g 0 1.5
)", ".dc Vg 0 3.3 0.3");
}

// The device refuses what 47 refuses.
TEST(Bsim2Compare, Refusals) {
    Simulator sim;
    // b2.c lists IC as IF_VECTOR, which INPgetValue cannot read.
    EXPECT_THROW(sim.parse(title("ic") + kB2a +
                           "M1 d g 0 0 B2A L=2u W=20u ic=1,2,3\nVd d 0 1\n.op\n.end\n"),
                 std::exception);
    // b2temp.c: an effective length or width of zero or less stops the run.
    for (const char* geometry : {"L=0.1u W=20u", "L=2u W=0.01u"}) {
        auto ckt = sim.parse(title("eff") + kB2w + "M1 d g 0 0 B2W " + geometry +
                             "\nVd d 0 1\nVg g 0 1\n.op\n.end\n");
        EXPECT_THROW(sim.run(ckt), std::exception) << geometry;
    }
    // RSH is a model parameter, not an instance parameter.
    EXPECT_THROW(sim.parse(title("rsh") + kB2a +
                           "M1 d g 0 0 B2A L=2u W=20u rsh=3\nVd d 0 1\n.op\n.end\n"),
                 std::exception);
}

// b2ask.c through the instance table of b2.c: input parameters only.
TEST(Bsim2Compare, InstanceQueries) {
    Simulator sim;
    auto ckt = sim.parse(title("query") + kB2a +
        "M1 d g 0 0 B2A L=2u W=20u AD=40p AS=30p PD=24u PS=22u nrd=3 nrs=2 m=3 vds=1 vgs=2 vbs=-1\n"
        "Vd d 0 1\nVg g 0 1\n.op\n.end\n");
    const Device* dev = nullptr;
    for (auto& d : ckt.devices())
        if (dynamic_cast<const BSIM2Device*>(d.get())) dev = d.get();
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
    EXPECT_FALSE(dev->query_param("gm").has_value());
    EXPECT_FALSE(dev->query_param("id").has_value());
}

// ---------------------------------------------------------------------------
// Noise. b2noi.c is the BSIM1 routine under another prefix and has the same
// defect: in bsim2def.h `B2gm` and `B2cd` are macros for the state-vector
// offsets (`B2states+ 7` and `B2states+ 4`), so `fabs(inst->B2gm * inst->B2m)`
// is `fabs(inst->B2states+ 7 * inst->B2m)` and `(double)inst->B2cd` is the
// state index plus 4. neospice uses the state values gm and cd.
//
// The expected spectra below come from an ngspice 47 CLI built from the
// unmodified 47 source with one change, in b2noi.c: `inst->B2gm` became
// `ckt->CKTstate0[inst->B2gm]` and `(double)inst->B2cd` became
// `ckt->CKTstate0[inst->B2cd]`. They are onoise_spectrum values (V/sqrt(Hz))
// at 1k, 3.16k, 10k, 31.6k and 100k.
// ---------------------------------------------------------------------------
namespace {

struct NoiseCase {
    const char* name;
    std::string deck;  // with the .noise card
    std::vector<double> golden;
};

std::vector<NoiseCase> noise_cases() {
    return {
        {"nmos with series resistance, flicker",
         title("bsim2 noise nmos") + kB2w + R"(
M1 d g 0 0 B2W L=2u W=20u AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 3.3
Rl vdd d 5k
Vg g 0 1.5 ac 1
.noise v(d) Vg dec 2 1k 1e5
.end
)",
         {0.59103335365981, 0.33236247932864693, 0.18690115706861368, 0.10510224434213625,
          0.059103335344502496}},
        {"pmos m=2 with series resistance, flicker",
         title("bsim2 noise pmos") + kB2k + R"(
Mp d3 g vdd vdd B2K L=2u W=20u m=2 AD=40p AS=40p PD=24u PS=24u
Vdd vdd 0 3.3
Rl3 d3 0 5k
Vg g 0 1.0 ac 1
.noise v(d3) Vg dec 2 1k 1e5
.end
)",
         {47.93278074359362, 26.954583443405095, 15.157676173486264, 8.523787706024272,
          4.7932780732338784}},
    };
}

}  // namespace

TEST(Bsim2Compare, NoiseMatchesTheReferenceWithTheStateOffsetsReplacedByGmAndCd) {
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
// when the device sits after another device in the state vector. neospice
// gives both decks the same noise.
TEST(Bsim2Compare, NoiseOf47FollowsTheStateOffset) {
    const std::string first = title("bsim2 noise offset") + kB2w + R"(
M1 d g 0 0 B2W L=2u W=20u
Vdd vdd 0 3.3
Rl vdd d 5k
Vg g 0 1.5 ac 1
.noise v(d) Vg dec 2 1k 1e5
.end
)";
    // 47 lists the instances of a model newest first: M0, created after M1,
    // takes the first 35 states and moves M1 up by 35.
    const std::string second = title("bsim2 noise offset") + kB2w + R"(
M1 d g 0 0 B2W L=2u W=20u
M0 d0 g 0 0 B2W L=2u W=20u
R0 vdd d0 5k
Vdd vdd 0 3.3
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
