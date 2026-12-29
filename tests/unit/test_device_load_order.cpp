// Device setup/load order against ngspice 47.
//
// CKTsetup (cktsetup.c) and CKTload (cktload.c) walk DEVices[] in index
// order. The index is the device's slot in static_devices[]
// (src/spicelib/devices/dev.c); XSPICE code models follow at the indices
// spinit's `codemodel` commands append them to. Within one device type,
// every new model and every new instance is linked at the list head, so a
// type's models load in reverse creation order and each model's instances
// in reverse creation order.
//
// neospice builds its Sparse-1.3 internal row/column numbering from the
// first-touch order of device stamps, so this order decides the Markowitz
// pivot tie-breaks and the stamp summation order. Each expected list below
// is the order an env-gated print in the ngspice 47 CKTsetup loop dumped for
// the same deck (one line per instance: DEVices index, type, model,
// instance).

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "devices/device.hpp"
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

using namespace neospice;

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::vector<std::string> load_order(const std::string& netlist, bool psa = false) {
    Simulator sim;
    if (psa) sim.set_pspice_compat(true);
    Circuit ckt = sim.parse(netlist);
    ckt.finalize_if_needed();
    std::vector<std::string> names;
    for (const Device* dev : ckt.device_load_order())
        names.push_back(lower(dev->name()));
    return names;
}

}  // namespace

// One instance of most native families neospice implements. ngspice 47
// output (DEVices index, type, model, instance):
//   1 ASRC b1; 2 BJT q1; 3 BSIM1 m12; 4 BSIM2 m13; 5 BSIM3 m6; 8 BSIM3v32 m10; 10 BSIM4 m7;
//   13 BSIM4v7 m8; 17 Capacitor c2 c1; 18 CCCS f1; 19 CCVS h1;
//   21 CSwitch w1; 22 Diode d2 d1; 25 HICUM2 q3; 29 Inductor l2 l1; 30 mutual k1;
//   31 Isource i1; 32 JFET j1; 33 JFET2 j2; 35 MES z1; 37 Mos1 m1;
//   38 Mos2 m2; 39 Mos3 m4 m3; 40 Mos6 m11; 41 Mos9 m5; 42 Resistor rni ... r1;
//   44 Switch s1; 45 Tranline t1; 47 VBIC q2; 48 VCCS g1; 49 VCVS e1;
//   50 Vsource v1; 51 VDMOS m9
TEST(DeviceLoadOrder, NativeFamiliesFollowNgspice47DevicesArray) {
    const std::string netlist =
        "* device setup order probe\n"
        "V1 vdd 0 DC 5\n"
        "I1 0 ni 1m\n"
        "R1 vdd n1 1k\n"
        "R2 n1 0 2k\n"
        "C1 n1 0 1p\n"
        "C2 vdd 0 2p\n"
        "L1 n1 nl 1u\n"
        "L2 nl 0 2u\n"
        "K1 L1 L2 0.5\n"
        "D1 n1 0 dmod\n"
        "D2 vdd n1 dmod2\n"
        "Q1 n1 nb 0 qmod\n"
        "Q2 vdd nb 0 qvb\n"
        "Q3 vdd nb 0 qhic\n"
        "J1 n1 ng 0 jmod\n"
        "J2 n1 ng 0 jmod2\n"
        "M1 n1 ng 0 0 m1mod\n"
        "M2 n1 ng 0 0 m2mod\n"
        "M3 n1 ng 0 0 m3mod\n"
        "M4 n1 ng 0 0 m3mod\n"
        "M5 n1 ng 0 0 m9mod\n"
        "M6 n1 ng 0 0 b3mod L=1u W=10u\n"
        "M7 n1 ng 0 0 b4mod L=1u W=10u\n"
        "M8 n1 ng 0 0 b4mod47 L=1u W=10u\n"
        "M9 n1 ng 0 vdmod\n"
        "M10 n1 ng 0 0 b32mod L=1u W=10u\n"
        "M11 n1 ng 0 0 m6mod\n"
        "M12 n1 ng 0 0 b1mod\n"
        "M13 n1 ng 0 0 b2mod\n"
        "Z1 n1 ng 0 mesmod\n"
        "E1 ne 0 n1 0 2\n"
        "G1 0 ng n1 0 1m\n"
        "F1 0 nf V1 2\n"
        "H1 nh 0 V1 3\n"
        "B1 nbx 0 V=v(n1)*2\n"
        "S1 n1 0 ng 0 swmod\n"
        "W1 n1 0 V1 cswmod\n"
        "T1 n1 0 nt 0 Z0=50 TD=1n\n"
        "RT nt 0 50\n"
        "RE ne 0 1k\n"
        "RH nh 0 1k\n"
        "RF nf 0 1k\n"
        "RB nbx 0 1k\n"
        "RNB nb 0 10k\n"
        "RNG ng 0 10k\n"
        "RNI ni 0 1k\n"
        ".model dmod D(IS=1e-14)\n"
        ".model dmod2 D(IS=2e-14)\n"
        ".model qmod NPN(BF=100)\n"
        ".model qvb NPN(level=4)\n"
        ".model qhic NPN(level=8)\n"
        ".model jmod NJF(VTO=-2)\n"
        ".model jmod2 NJF(level=2 VTO=-2)\n"
        ".model m1mod NMOS(level=1 VTO=1)\n"
        ".model m2mod NMOS(level=2 VTO=1)\n"
        ".model m3mod NMOS(level=3 VTO=1)\n"
        ".model m9mod NMOS(level=9 VTO=1)\n"
        ".model m6mod NMOS(level=6 VTO=1)\n"
        ".model b1mod NMOS(level=4 VFB=-1)\n"
        ".model b2mod NMOS(level=5 VFB=-1)\n"
        ".model b3mod NMOS(level=49 version=3.3)\n"
        ".model b32mod NMOS(level=49 version=3.2.4)\n"
        ".model b4mod NMOS(level=14)\n"
        ".model b4mod47 NMOS(level=14 version=4.7)\n"
        ".model vdmod VDMOS(VTO=2)\n"
        ".model mesmod NMF(level=1 VTO=-2)\n"
        ".model swmod SW(VT=1)\n"
        ".model cswmod CSW(IT=1m)\n"
        ".op\n.end\n";
    const std::vector<std::string> expected = {
        "b1", "q1", "m12", "m13", "m6", "m10", "m7", "m8", "c2", "c1", "f1", "h1", "w1",
        "d2", "d1", "q3", "l2", "l1", "k1", "i1", "j1", "j2", "z1", "m1", "m2",
        "m4", "m3", "m11", "m5", "rni", "rng", "rnb", "rb", "rf", "rh", "re", "rt",
        "r2", "r1", "s1", "t1", "q2", "g1", "e1", "v1", "m9"};
    EXPECT_EQ(load_order(netlist), expected);
}

// Models load in reverse order of creation, and 47 creates a model when the
// first instance references it, not at its .model line. A family's default
// model (plain R, C) is created the same way, by its first instance.
// Subcircuit instances are created where the X line expands. ngspice 47:
//   17 Capacitor cm cy; 17 Capacitor C cx;
//   22 Diode da d.x1.ds1, d2; 22 Diode db d3, d1;
//   42 Resistor rm rb; 42 Resistor R rc, r.x1.rs1, ra; 50 Vsource v1
TEST(DeviceLoadOrder, ModelsAndInstancesFollowNgspice47HeadInsertion) {
    const std::string netlist =
        "* intra-family order probe\n"
        ".model dA D(IS=1e-14)\n"
        ".model dB D(IS=2e-14)\n"
        ".model dUnused D(IS=3e-14)\n"
        ".model rm R(TC1=0.001)\n"
        ".model cm C(TC1=0.001)\n"
        ".subckt sub a b\n"
        "Rs1 a b 1k\n"
        "Ds1 a b dA\n"
        ".ends\n"
        "V1 n1 0 DC 1\n"
        "Ra n1 n2 1k\n"
        "D1 n2 0 dB\n"
        "Rb n2 0 rm 2k\n"
        "D2 n1 n2 dA\n"
        "Cx n2 0 1p\n"
        "X1 n1 n2 sub\n"
        "D3 n2 0 dB\n"
        "Cy n1 0 cm 2p\n"
        "Rc n1 0 3k\n"
        ".op\n.end\n";
    const std::vector<std::string> expected = {
        "cy", "cx", "x1.ds1", "d2", "d3", "d1", "rb", "rc", "x1.rs1", "ra", "v1"};
    EXPECT_EQ(load_order(netlist), expected);
}

// PSpice-mode lowering to XSPICE code models, which spinit appends after the
// 52 native slots: spice2poly.cm first, then analog.cm, digital.cm,
// xtradev.cm, ... E TABLE becomes B be2 + E e2 + A ae2 (pwl), E FREQ
// becomes A a_gen_3 (xfer), ISWITCH becomes A aw1 (aswitch), VSWITCH
// becomes A as1 (pswitch). ngspice 47 (-D ngbehavior=psa):
//   1 ASRC be2; 42 Resistor ref ret rh rf rg re r1; 49 VCVS e2;
//   50 Vsource v1; 52 spice2poly a$poly$h1 a$poly$f1 a$poly$g1 a$poly$e1;
//   64 pwl ae2; 69 xfer a_gen_3; 109 aswitch aw1; 120 pswitch as1
TEST(DeviceLoadOrder, XspiceCodeModelsFollowNativeDevices) {
    const std::string netlist =
        "* xspice slot probe (psa)\n"
        "V1 n1 0 DC 1\n"
        "R1 n1 n2 1k\n"
        "E1 e 0 POLY(1) n1 0 0 1 0.1\n"
        "G1 0 g POLY(1) n1 0 0 1m\n"
        "F1 0 f POLY(1) V1 0 2\n"
        "H1 h 0 POLY(1) V1 0 3\n"
        "S1 n2 0 n1 0 smod\n"
        ".model smod VSWITCH(RON=1 ROFF=1e6 VON=1 VOFF=0)\n"
        "W1 n2 0 V1 wmod\n"
        ".model wmod ISWITCH(RON=1 ROFF=1e6 ION=1m IOFF=0)\n"
        "Re e 0 1k\n"
        "Rg g 0 1k\n"
        "Rf f 0 1k\n"
        "Rh h 0 1k\n"
        "E2 et 0 TABLE {V(n1)} = (0,0) (1,1) (2,4)\n"
        "Ret et 0 1k\n"
        "E3 ef 0 FREQ {V(n1)} = MAG ( 1e3,0.5,30) ( 1e5,0.25,-45)\n"
        "Ref ef 0 1k\n"
        ".op\n.end\n";
    const std::vector<std::string> expected = {
        "be2", "ref", "ret", "rh", "rf", "rg", "re", "r1", "e2", "v1",
        "h1", "f1", "g1", "e1", "ae2", "a_gen_3", "w1", "s1"};
    EXPECT_EQ(load_order(netlist, /*psa=*/true), expected);
}

// Several instances of each unmodeled family, with controlled sources whose
// controlling V source comes later, and POLY sources (which 47 lowers to
// spice2poly A instances, one model per instance). ngspice 47 dump without
// resistors (the same with and without -D ngbehavior=psa):
//   b2 b1 f2 f1 h2 h1 w2 w1 l4 l3 l2 l1 k2 k1 i2 i1 t2 t1 g2 g1 e2 e1 v2 v1
//   a$poly$h3 a$poly$f3 a$poly$g3 a$poly$e3
TEST(DeviceLoadOrder, UnmodeledInstancesLoadInReverseNetlistOrder) {
    const std::string netlist =
        "* multi-instance order probe\n"
        "V1 n1 0 DC 1\n"
        "H1 h1 0 V2 3\n"
        "F1 0 f1 V1 2\n"
        "E1 e1 0 n1 0 2\n"
        "W1 n1 w1 V2 cswmod\n"
        "G1 0 g1 n1 0 1m\n"
        "K1 L1 L2 0.5\n"
        "B1 b1 0 V=v(n1)*2\n"
        "L1 n1 l1 1u\n"
        "I1 0 i1 1m\n"
        "V2 n2 0 DC 2\n"
        "H2 h2 0 V1 4\n"
        "F2 0 f2 V2 1\n"
        "E2 e2 0 n2 0 3\n"
        "W2 n2 w2 V1 cswmod\n"
        "G2 0 g2 n2 0 2m\n"
        "L2 l1 0 2u\n"
        "K2 L3 L4 0.3\n"
        "L3 n2 l3 1u\n"
        "L4 l3 0 1u\n"
        "B2 b2 0 I=v(n2)*1m\n"
        "I2 0 i2 2m\n"
        "T1 n1 0 t1 0 Z0=50 TD=1n\n"
        "T2 n2 0 t2 0 Z0=75 TD=2n\n"
        "E3 e3 0 POLY(1) n1 0 0 1 0.1\n"
        "G3 0 g3 POLY(2) n1 0 n2 0 0 1m 1m\n"
        "F3 0 f3 POLY(1) V1 0 2\n"
        "H3 h3 0 POLY(1) V2 0 3\n"
        "Rh1 h1 0 1k\n"
        "Rh2 h2 0 1k\n"
        "Rh3 h3 0 1k\n"
        "Rf1 f1 0 1k\n"
        "Rf2 f2 0 1k\n"
        "Rf3 f3 0 1k\n"
        "Re1 e1 0 1k\n"
        "Re2 e2 0 1k\n"
        "Re3 e3 0 1k\n"
        "Rg1 g1 0 1k\n"
        "Rg2 g2 0 1k\n"
        "Rg3 g3 0 1k\n"
        "Rw1 w1 0 1k\n"
        "Rw2 w2 0 1k\n"
        "Rb1 b1 0 1k\n"
        "Rb2 b2 0 1k\n"
        "Ri1 i1 0 1k\n"
        "Ri2 i2 0 1k\n"
        "Rt1 t1 0 50\n"
        "Rt2 t2 0 75\n"
        ".model cswmod CSW(IT=1m)\n"
        ".op\n.end\n";
    const std::vector<std::string> expected = {
        "b2", "b1", "f2", "f1", "h2", "h1", "w2", "w1", "l4", "l3", "l2", "l1",
        "k2", "k1", "i2", "i1", "t2", "t1", "g2", "g1", "e2", "e1", "v2", "v1",
        "h3", "f3", "g3", "e3"};
    for (const bool psa : {false, true}) {
        std::vector<std::string> actual;
        for (const auto& name : load_order(netlist, psa))
            if (name[0] != 'r') actual.push_back(name);
        EXPECT_EQ(actual, expected) << (psa ? "psa" : "native");
    }
}

// Instances of two models interleaved, for each family with a default or
// named model. Within a type, the model created last loads first. ngspice 47:
//   c2 c3 c1 w2 w3 w1 l2 l3 l1 o2 o3 o1 r4 r2 r3 ro3 ro2 ro1 rl3 r1
//   s2 s3 s1 v1
TEST(DeviceLoadOrder, InterleavedModelsLoadModelByModel) {
    const std::string netlist =
        "* multi-model interleave probe\n"
        "V1 n1 0 DC 1\n"
        "R1 n1 n2 1k\n"
        "C1 n2 0 cm 1p\n"
        "C2 n2 0 2p\n"
        "C3 n1 0 cm 3p\n"
        "L1 n2 l1 lm 1u\n"
        "L2 l1 0 2u\n"
        "L3 n1 l3 lm 3u\n"
        "Rl3 l3 0 1\n"
        "S1 n2 0 n1 0 swa\n"
        "S2 n2 0 n1 0 swb\n"
        "S3 n2 0 n1 0 swa\n"
        "W1 n2 0 V1 cwa\n"
        "W2 n2 0 V1 cwb\n"
        "W3 n2 0 V1 cwa\n"
        "O1 n1 0 o1 0 ltra1\n"
        "O2 n1 0 o2 0 ltra2\n"
        "O3 n2 0 o3 0 ltra1\n"
        "Ro1 o1 0 50\n"
        "Ro2 o2 0 50\n"
        "Ro3 o3 0 50\n"
        "R2 n2 0 rm 1k\n"
        "R3 n1 0 2k\n"
        "R4 n2 0 rm 3k\n"
        ".model cm C(TC1=0.001)\n"
        ".model lm L(TC1=0.001)\n"
        ".model swa SW(VT=0.5)\n"
        ".model swb SW(VT=0.7)\n"
        ".model cwa CSW(IT=1m)\n"
        ".model cwb CSW(IT=2m)\n"
        ".model rm R(TC1=0.001)\n"
        ".model ltra1 LTRA(R=0.1 L=1e-7 C=1e-11 LEN=1)\n"
        ".model ltra2 LTRA(R=0.2 L=1e-7 C=1e-11 LEN=1)\n"
        ".op\n.end\n";
    const std::vector<std::string> expected = {
        "c2", "c3", "c1", "w2", "w3", "w1", "l2", "l3", "l1", "o2", "o3", "o1",
        "r4", "r2", "r3", "ro3", "ro2", "ro1", "rl3", "r1", "s2", "s3", "s1", "v1"};
    EXPECT_EQ(load_order(netlist), expected);
}

// The M and Z families 47 selects by level and VERSION prefix (inpdomod.c).
// ngspice 47:
//   6 BSIM3v0 m7; 7 BSIM3v1 m8; 8 BSIM3v32 m9; 9 B4SOI m3; 10 BSIM4 m6;
//   11 BSIM4v5 m4; 12 BSIM4v6 m5; 14 B3SOIPD m11; 15 B3SOIFD m12; 16 B3SOIDD m13;
//   23 HFET1 z1; 24 HFET2 z2; 26 HiSIM2 m1;
//   27 HiSIMHV1 m10; 28 HiSIMHV2 m2; 35 MES z3; 42 Resistor rng r1; 50 Vsource v1
TEST(DeviceLoadOrder, LevelAndVersionSelectTheNgspice47Type) {
    const std::string netlist =
        "* device setup order probe 2\n"
        "V1 vdd 0 DC 3\n"
        "R1 vdd n1 1k\n"
        "RNG ng 0 10k\n"
        "M1 n1 ng 0 0 hs2 L=1u W=10u\n"
        "M2 n1 ng 0 0 hshv L=1u W=10u\n"
        "M3 n1 ng 0 0 0 soi L=1u W=10u\n"
        "M4 n1 ng 0 0 b45 L=1u W=10u\n"
        "M5 n1 ng 0 0 b46 L=1u W=10u\n"
        "M7 n1 ng 0 0 b30 L=1u W=10u\n"
        "M8 n1 ng 0 0 b31 L=1u W=10u\n"
        "M10 n1 ng 0 0 hshv1 L=1u W=10u\n"
        "M6 n1 ng 0 0 b48 L=1u W=10u\n"
        "M11 n1 ng 0 0 sipd L=1u W=10u\n"
        "M12 n1 ng 0 0 sifd L=1u W=10u\n"
        "M13 n1 ng 0 0 sidd L=1u W=10u\n"
        "M9 n1 ng 0 0 b32 L=1u W=10u\n"
        "Z1 n1 ng 0 hf1\n"
        "Z2 n1 ng 0 hf2\n"
        "Z3 n1 ng 0 mz\n"
        ".model hs2 NMOS(level=68)\n"
        ".model hshv NMOS(level=73)\n"
        ".model hshv1 NMOS(level=73 version=1.2)\n"
        ".model soi NMOS(level=10)\n"
        ".model sipd NMOS(level=57)\n"
        ".model sifd NMOS(level=55)\n"
        ".model sidd NMOS(level=56)\n"
        ".model b45 NMOS(level=14 version=4.5.0)\n"
        ".model b46 NMOS(level=14 version=4.6.5)\n"
        ".model b48 NMOS(level=14 version=4.8.2)\n"
        ".model b30 NMOS(level=8 version=3.0)\n"
        ".model b31 NMOS(level=8 version=3.1)\n"
        ".model b32 NMOS(level=8 version=3.2)\n"
        ".model hf1 NHFET(level=5)\n"
        ".model hf2 NHFET(level=6)\n"
        ".model mz NMF(level=1)\n"
        ".op\n.end\n";
    const std::vector<std::string> expected = {
        "m7", "m8", "m9", "m3", "m6", "m4", "m5", "m11", "m12", "m13", "z1", "z2", "m1", "m10", "m2", "z3", "rng", "r1", "v1"};
    EXPECT_EQ(load_order(netlist), expected);
}

// A .model inside a subcircuit becomes one model per X instance (x1:dl,
// x2:dl), created when the expanded body first references it. ngspice 47
// (model/instance, the same with -D ngbehavior=psa):
//   x2:dl/d.x2.d3 x2:dl/d.x2.d1 x1:dl/d.x1.d3 x1:dl/d.x1.d1 dg/d.x2.d2
//   dg/d.x1.d2 dg/dt R/rn R/r.x2.r1 R/rm R/r.x1.r1 V/v1
TEST(DeviceLoadOrder, SubcircuitModelsArePerInstance) {
    const std::string netlist =
        "* subckt-local model probe\n"
        ".model dg D(IS=5e-14)\n"
        ".subckt cell a b\n"
        ".model dl D(IS=1e-14)\n"
        "D1 a b dl\n"
        "D2 a b dg\n"
        "D3 b 0 dl\n"
        "R1 a b 1k\n"
        ".ends\n"
        "V1 n1 0 DC 1\n"
        "Dt n1 0 dg\n"
        "X1 n1 n2 cell\n"
        "Rm n2 0 1k\n"
        "X2 n2 n3 cell\n"
        "Rn n3 0 1k\n"
        ".op\n.end\n";
    const std::vector<std::string> expected = {
        "x2.d3", "x2.d1", "x1.d3", "x1.d1", "x2.d2", "x1.d2", "dt",
        "rn", "x2.r1", "rm", "x1.r1", "v1"};
    EXPECT_EQ(load_order(netlist), expected);
    EXPECT_EQ(load_order(netlist, /*psa=*/true), expected);
}
