// `.options` rshunt, cshunt, epsmin, ramptime and bypass, and the spellings of
// an .options card, against ngspice 47. A transient must have the same time
// points bit for bit, and every analysis the same vectors.
#include "framework/live_reference.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <fstream>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

using namespace neospice;

namespace {

const std::string kParams = ".param big=10k ramp=20n eps=1e-11 cap=1n\n";

const std::string kDiode = "diode with internal nodes\n"
    "V1 a 0 0.6 ac 1 sin(0.3 0.5 1meg)\nR1 a b 1k\nD1 b 0 dm\nL1 b e 1u\nR3 e 0 50\n"
    "C1 e f 10p\nR4 f 0 1meg\n.model dm d is=1e-12 cjo=1p rs=5\n" + kParams;

const std::string kTransistors = "bjt and mos with internal nodes\n"
    "V1 a 0 0.7 ac 1 sin(0.65 0.1 1meg)\nVc c 0 5\nRc c d 1k\nQ1 d b 0 qm\nRb a b 1k\n"
    "M1 e d s 0 mm w=10u l=1u\nRd c e 1k\nRs s 0 1k\n"
    ".model qm npn bf=100 rb=50 rc=10 re=1 cje=1p cjc=1p tf=1n\n"
    ".model mm nmos level=1 vto=1 kp=1e-4 rd=10 rs=10 cgso=1n\n" + kParams;

// z has no DC path, y hangs on two capacitors.
const std::string kSources = "controlled sources and floating nodes\n"
    "V1 a 0 1 ac 1 sin(0 1 1meg)\nR1 a b 1k\nE1 c 0 b 0 2\nRc c 0 1k\nG1 0 d b 0 1m\n"
    "Rd d 0 1k\nB1 e 0 v=v(b)*v(b)+1\nRe e 0 1k\nF1 0 k V1 2\nRk k 0 1\nH1 m 0 V1 3\n"
    "Rm m 0 1\nC1 b y 1n\nC2 y 0 1n\nI1 0 z 1u\n" + kParams;

// 47 makes the equations i1 and i2 of a T and of an O line with CKTmkVolt.
const std::string kLines = "transmission lines\n"
    "V1 a 0 1 ac 1 pulse(0 1 10n 1n 1n 100n 400n)\nR1 a b 50\nT1 b 0 c 0 z0=50 td=10n\n"
    "R2 c d 50\nO1 d 0 e 0 lm\nRe e 0 50\n.model lm ltra r=1 l=9n c=20p len=1\n" + kParams;

const std::string kEvent = "event instances\n"
    "V1 a 0 1 ac 1 pulse(0 1 100n 10n 10n 500n 1u)\nR1 a b 1k\nA1 [b] [x] ad\nA2 x y inv\n"
    "A3 [y] [q] da\nRq q r 1k\nCq r 0 10p\n.model ad adc_bridge(in_low=0.3 in_high=0.7)\n"
    ".model inv d_inverter(rise_delay=5n fall_delay=5n)\n"
    ".model da dac_bridge(out_low=0 out_high=3)\n" + kParams;

const std::string kIndCap = "capacitoric and inductoric\n"
    "V1 a 0 dc 1 sin(0 1 1meg)\nR1 a b 1k\nA1 b 0 cm\nR2 a c 1k\nA2 c 0 lm\n"
    ".model cm capacitoric(c=1n ic=0.2)\n.model lm inductoric(l=1u ic=1m)\n" + kParams;

void expect_all(const std::string& circuit, const std::string& options,
                std::initializer_list<const char*> analyses) {
    for (const char* a : analyses)
        live::expect_match(circuit, options + "\n" + a, {1e-12, 1e-18}, false);
}

// eval_opt keeps the value in the front-end variable cshunt_value, which 47
// never clears: the next deck of the process would get the capacitors too.
void expect_all_cshunt(const std::string& circuit, const std::string& options,
                       std::initializer_list<const char*> analyses) {
    for (const char* a : analyses) {
        expect_all(circuit, options, {a});
        NgspiceRunner().command("unset cshunt_value");
    }
}

double op_voltage(const std::string& deck, const char* node) {
    Simulator sim;
    auto ckt = sim.parse(deck);
    return sim.run_dc(ckt).voltage(node);
}

std::string stderr_of(const std::string& deck) {
    ::testing::internal::CaptureStderr();
    Simulator sim;
    auto ckt = sim.parse(deck);
    (void)sim.run(ckt);
    return ::testing::internal::GetCapturedStderr();
}

std::size_t count(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++n;
    return n;
}

}  // namespace

TEST(ShuntOptions, RshuntMatchesNgspice47) {
    for (const char* options : {".options rshunt=1e4", ".options rshunt={big}"}) {
        expect_all(kDiode, options, {".op", ".dc V1 0 1 0.1", ".dc temp 0 50 25", ".tran 10n 2u",
                                     ".tran 10n 1u uic", ".ac dec 3 1k 100meg",
                                     ".noise v(b) V1 dec 2 1k 100meg"});
        expect_all(kTransistors, options, {".op", ".dc V1 0 1 0.1", ".tran 10n 2u",
                                           ".ac dec 3 1k 100meg", ".noise v(e) V1 dec 2 1k 100meg"});
        expect_all(kSources, options, {".op", ".dc V1 0 1 0.25", ".tran 10n 2u", ".tran 10n 1u uic",
                                       ".ac dec 3 1k 100meg", ".noise v(b) V1 dec 2 1k 100meg"});
        expect_all(kEvent, options, {".op", ".dc V1 0 1 0.25", ".tran 10n 2u",
                                     ".ac dec 3 1k 100meg"});
    }
    expect_all(kLines, ".options rshunt=1e4", {".op", ".noise v(e) V1 dec 3 1k 100meg"});
}

// CKTload adds the conductances before it applies .ic and .nodeset.
TEST(ShuntOptions, RshuntWithStartValues) {
    expect_all(kSources, ".ic v(b)=0.3 v(z)=1\n.options rshunt=1e4", {".op", ".tran 10n 1u",
                                                                      ".tran 10n 1u uic"});
    expect_all(kDiode, ".nodeset v(b)=0.5\n.options rshunt=1e3", {".op", ".tran 10n 1u"});
}

// The convergence aids load the same matrix.
TEST(ShuntOptions, RshuntWithConvergenceAids) {
    expect_all(kTransistors, ".options rshunt=1e5 noopiter", {".op", ".tran 10n 1u"});
    expect_all(kTransistors, ".options rshunt=1e5 noopiter gminsteps=0", {".op", ".tran 10n 1u"});
    expect_all(kTransistors, ".options rshunt=1e5 noopiter gminsteps=0 srcsteps=0",
               {".op", ".tran 10n 1u"});
}

// cktsopt.c:244-251
TEST(ShuntOptions, SmallRshuntIsIgnored) {
    for (const char* value : {"1e-30", "0", "-5"}) {
        const std::string options = std::string(".options rshunt=") + value;
        expect_all(kDiode, options, {".op", ".tran 10n 1u"});
        EXPECT_EQ(count(stderr_of(kDiode + options + "\n.op\n.end\n"),
                        "WARNING - Rshunt option too small.  Ignored."), 1u);
    }
    expect_all(kDiode, ".options rshunt=1e3 rshunt=1e5", {".op"});
    expect_all(kDiode, ".options rshunt=1e3\n.options rshunt=1e5", {".op"});
    expect_all(kDiode, ".options rshunt=1e5\n.options rshunt=0", {".op"});
}

// .tf uses the operating point's matrix. For a linear circuit the option is a
// resistor from each node to ground, also in .sens. CKTpzLoad has no rshunt.
TEST(ShuntOptions, RshuntInTheOtherAnalyses) {
    const std::string body = "divider\nV1 a 0 1 ac 1\nR1 a b 1k\nR2 b c 2k\nR3 c 0 3k\nC1 c 0 1n\n";
    const std::string shunts = "Ra a 0 10k\nRb b 0 10k\nRc c 0 10k\n";
    Simulator sim;
    auto option = sim.parse(body + ".options rshunt=10k\n.op\n.end\n");
    auto resistors = sim.parse(body + shunts + ".op\n.end\n");

    const auto tf = sim.run_tf(option, "v(c)", "v1");
    const auto tf_expected = sim.run_tf(resistors, "v(c)", "v1");
    EXPECT_NEAR(tf.transfer_function, tf_expected.transfer_function, 1e-13);
    EXPECT_NEAR(tf.input_impedance, tf_expected.input_impedance, 1e-9);
    EXPECT_NEAR(tf.output_impedance, tf_expected.output_impedance, 1e-9);

    const auto sens = sim.run_sens(option, "v(c)");
    const auto sens_expected = sim.run_sens(resistors, "v(c)");
    std::map<std::string, double> expected;
    for (const auto& e : sens_expected.entries) expected[e.element + ":" + e.parameter] = e.sensitivity;
    ASSERT_EQ(sens.entries.size(), 4u);
    for (const auto& e : sens.entries)
        EXPECT_NEAR(e.sensitivity, expected.at(e.element + ":" + e.parameter), 1e-9);

    const std::vector<std::string> outputs{"v(c)"}, parameters{"r1:resistance", "r3:resistance"};
    const auto gradient = sim.sensitivity(option, outputs, parameters);
    const auto gradient_expected = sim.sensitivity(resistors, outputs, parameters);
    const auto ac = sim.sensitivity_ac(option, outputs, parameters, {1e5});
    const auto ac_expected = sim.sensitivity_ac(resistors, outputs, parameters, {1e5});
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        EXPECT_NEAR(gradient.jacobian[0][i], gradient_expected.jacobian[0][i], 1e-15);
        EXPECT_LE(std::abs(ac.jacobian[0][0][i] - ac_expected.jacobian[0][0][i]), 1e-15);
    }

    const auto poles = [&](const std::string& options) {
        auto ckt = sim.parse(body + options + ".pz a 0 c 0 vol pz\n.end\n");
        return std::get<PZResult>(sim.run(ckt).analysis).poles;
    };
    const auto with = poles(".options rshunt=10k\n"), without = poles("");
    ASSERT_EQ(with.size(), without.size());
    for (std::size_t i = 0; i < with.size(); ++i)
        EXPECT_LE(std::abs(with[i] - without[i]), 1e-9 * std::abs(without[i]));
}

TEST(ShuntOptions, TfMatchesNgspice47) {
    for (const std::string* circuit : {&kDiode, &kTransistors, &kLines}) {
        const std::string path = ::testing::TempDir() + "/neospice_rshunt_tf_" +
                                 std::to_string(::getpid()) + ".cir";
        std::ofstream(path) << *circuit << ".options rshunt=1e4\n.tf v(b) v1\n.end\n";
        NgspiceRunner ngspice;
        ngspice.load(path);
        ngspice.command("run");
        const auto reference = ngspice.read_last_values("tf");
        Simulator sim;
        auto ckt = sim.load(path);
        std::remove(path.c_str());
        const auto tf = sim.run_tf(ckt, "v(b)", "v1");
        int found = 0;
        for (const auto& [name, value] : reference) {
            if (name.find("transfer_function") != std::string::npos) {
                EXPECT_NEAR(tf.transfer_function, value, 1e-9 * std::abs(value));
                ++found;
            } else if (name.find("input_impedance") != std::string::npos) {
                EXPECT_NEAR(tf.input_impedance, value, 1e-9 * std::abs(value));
                ++found;
            }
        }
        EXPECT_EQ(found, 2);
    }
}

// INPpas4 adds one capacitor for each node of the cards.
TEST(ShuntOptions, CshuntMatchesNgspice47) {
    for (const char* options : {".options cshunt=100p", ".option CSHUNT = 0.1n", ".opt cshunt=100p"}) {
        expect_all_cshunt(kDiode, options, {".op", ".tran 10n 2u", ".tran 10n 1u uic",
                                     ".ac dec 3 1k 100meg", ".noise v(b) V1 dec 2 1k 100meg"});
        expect_all_cshunt(kTransistors, options, {".tran 10n 2u", ".ac dec 3 1k 100meg"});
        expect_all_cshunt(kEvent, options, {".op", ".tran 10n 2u", ".ac dec 3 1k 100meg"});
    }
    expect_all_cshunt(kSources, ".options cshunt=100p rshunt=1e6", {".op", ".tran 10n 1u",
                                                             ".ac dec 3 1k 100meg"});
    // A subcircuit's nodes count, and .ic acts on the added capacitors.
    expect_all_cshunt("subcircuit\nV1 a 0 0 pulse(0 1 1n 1n 1n 50n 200n)\nX1 a b s\nRb b 0 1k\n"
               ".subckt s 1 2\nR1 1 3 100\nR2 3 2 100\nC1 2 0 1p\n.ends\n",
               ".ic v(b)=0.5\n.options cshunt=10p", {".tran 1n 300n", ".tran 1n 300n uic"});
}

// eval_opt (inp.c:427-490) reads the cards without braces, the first one last.
TEST(ShuntOptions, CshuntCards) {
    for (const char* options :
         {".options cshunt={cap}", ".options cshunt='cap'", ".options cshunt=0",
          ".options cshunt=-1p", ".options cshunt=\"1n\"",
          ".options cshunt=1p\n.options cshunt=1n", ".options cshunt=1n\n.options cshunt=1p",
          ".options cshunt=1p cshunt=1n", ".options cshunt=0\n.options cshunt=1n",
          ".options cshunt=1n\n.options cshunt=0", ".options cshunt={cap} rshunt=1e4",
          ".options cshunt=1n rshunt={big}"})
        expect_all_cshunt(kDiode, options, {".tran 10n 1u"});
    const auto message = [](const char* options) {
        return stderr_of(kDiode + options + "\n.op\n.end\n");
    };
    EXPECT_EQ(count(message(".options cshunt=1n"), "Option cshunt: 4 capacitors added with 1e-09 F each"), 1u);
    EXPECT_EQ(count(message(".options cshunt={cap}"), "cshunt"), 0u);
    EXPECT_EQ(count(message(".options cshunt=abc"), "capacitors added"), 0u);
    EXPECT_EQ(count(message(".options cshunt=0"), "to capacitor value, skipped!"), 1u);
}

// A deck device with the name of an added capacitor keeps its place.
TEST(ShuntOptions, CshuntNameClash) {
    const std::string circuit = "name clash\nV1 a 0 1 sin(0 1 1meg) ac 1\nR1 a b 1k\n"
                                "Capac2shunt b 0 5n\nR2 b c 1k\nC2 c 0 1n\n";
    expect_all_cshunt(circuit, ".options cshunt=1n", {".tran 10n 2u", ".ac dec 3 1k 100meg"});
    EXPECT_EQ(count(stderr_of(circuit + ".options cshunt=1n\n.op\n.end\n"),
                    "WARNING: non-cshunt instance capac2shunt already exists"), 1u);
}

// diosetup.c and vdmosset.c raise IS to epsmin. diosetup.c drops a smaller IKF
// or IKR.
// altermod, which a TEMPER expression uses, does not.
TEST(ShuntOptions, EpsminMatchesNgspice47) {
    const std::string dio = "knee currents\nV1 a 0 0.6 pulse(0 0.8 1n 10n 10n 100n 300n)\n"
        "R1 a b 1k\nD1 b 0 dm\nD2 a 0 dn\n.model dm d is=1e-12 cjo=1p\n"
        ".model dn d is=1e-14 ikf=1e-12 ikr=1e-12 cjo=1p\n" + kParams;
    const std::string vdmos = "body diode\nV1 g 0 4\nVd d 0 -0.6 pulse(0 -0.8 1n 10n 10n 100n 300n)\n"
        "M1 d g 0 vm\n.model vm vdmos vto=3 kp=5 is=1e-13 cjo=1p\n" + kParams;
    const std::string temper = "temperature model\nV1 a 0 0.6\nD1 a 0 dm\n"
        ".model dm d is={1e-13*(1+temper/100)} ikf=1e-12\n" + kParams;
    for (const char* options : {".options epsmin=1e-11", ".options epsmin={eps}",
                                ".options epsmin=0", ".options epsmin=-1"}) {
        expect_all(dio, options, {".op", ".dc temp 0 50 25", ".tran 1n 600n"});
        expect_all(vdmos, options, {".op", ".dc temp 0 50 25", ".tran 1n 600n"});
        expect_all(temper, options, {".op", ".dc temp 0 50 25"});
    }
}

// dctran.c:217-221 sets a breakpoint at ramptime; cm_analog_ramp_factor scales
// the initial conditions of the code models.
TEST(ShuntOptions, RamptimeMatchesNgspice47) {
    for (const char* options : {".options ramptime=37n", ".options ramptime={ramp}",
                                ".options ramptime=1", ".options ramptime=-1"}) {
        expect_all(kDiode, options, {".op", ".tran 10n 1u", ".tran 10n 1u uic"});
        expect_all(kIndCap, options, {".op", ".tran 10n 1u", ".tran 10n 1u uic"});
        expect_all(kEvent, options, {".tran 10n 1u"});
    }
}

TEST(ShuntOptions, BypassIsIgnoredWithOneWarning) {
    const std::string warning = "Option 'bypass' ignored";
    const auto times = [&](const char* options) {
        return count(stderr_of(kDiode + options + "\n.op\n.end\n"), warning);
    };
    EXPECT_EQ(times(".options bypass=1"), 1u);
    EXPECT_EQ(times(".options bypass={1}\n.options bypass=1"), 1u);
    EXPECT_EQ(times(".options bypass=0"), 0u);
    EXPECT_EQ(op_voltage(kDiode + ".options bypass=1\n.op\n.end\n", "b"),
              op_voltage(kDiode + ".op\n.end\n", "b"));
}

// Blanks around '=' and double quotes do not count.
TEST(ShuntOptions, OptionCardSpelling) {
    for (const char* options :
         {".options reltol = 1e-1", ".options reltol =1e-1", ".options reltol= 1e-1",
          ".options\n+ reltol =\n+ 1e-1", ".options reltol\t=\t1e-1", ".options reltol=\"1e-1\"",
          ".options reltol = \"1e-1\"", ".options method = gear", ".options method=\"gear\"",
          ".options temp = 80 tnom= 30", ".options noopiter reltol = 1e-2 keepopinfo",
          ".options maxord = 3 method = gear xmu= .4", ".options rshunt = 1e4",
          ".options reltol = '1e-1'"})
        expect_all(kDiode, options, {".tran 10n 1u"});
}
