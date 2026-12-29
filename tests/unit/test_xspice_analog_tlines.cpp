// The XSPICE analog code models of ngspice 47's tlines directory: mlin, tline,
// cpline, cpmlin and msopen. Each runs .op, .ac and .tran (where its
// cfunc.mod has the branch) against the linked ngspice 47.
//
// 47 writes sqr(x) as (x*x) without parentheses in the microstrip formulas;
// for five arguments that is another expression than the square
// (docs/source-compatibility.md). neospice squares them, so the decks here
// stay on the paths without those arguments: mlin without the Yamashita
// dispersion (disp=2), cpmlin with the Kirschning-Jansen quasi-static model
// (model=1) or the defaults (model 2, 3) and the Getsinger or no dispersion
// (disp=4, 1). The other paths are tested for a finite result.
#include "framework/live_reference.hpp"

#include "api/neospice.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <variant>

using namespace neospice;

namespace {

std::string mlin_deck(int model, int disp, int tranmodel = 0, const std::string& extra = "") {
    return "* mlin model=" + std::to_string(model) + " disp=" + std::to_string(disp) +
           "\nV1 s 0 AC 1 DC 1\nR1 in s 50.0\nR2 out 0 80\n"
           "A1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) MLIN1\n"
           ".MODEL MLIN1 MLIN(w=0.8e-3 l=12e-3 er=4.4 h=0.5e-3 t=17e-6 tand=2e-3 rho=0.017e-6 "
           "d=0.3e-6 model=" +
           std::to_string(model) + " disp=" + std::to_string(disp) +
           " tranmodel=" + std::to_string(tranmodel) + " " + extra + ")\n";
}

std::string mlin_tran(int model, int disp, int tranmodel, const std::string& line) {
    return "* mlin tran\nV1 s d PULSE(0 1 1n 10p 10p 980p)\nV3 d 0 DC 1\nR1 out m 20.0\nV2 m 0 0\n"
           "R2 in s 1m\nA1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) MLIN1\n"
           ".MODEL MLIN1 MLIN(" +
           line + " model=" + std::to_string(model) + " disp=" + std::to_string(disp) +
           " tranmodel=" + std::to_string(tranmodel) + ")\n";
}

const char* kMlinLine = "w=1e-3 l=50e-3 er=9.8 h=1e-3 t=35e-6 tand=1e-3 rho=0.022e-6 d=0.15e-6";

std::string cpmlin_deck(int model, int disp, int tranmodel = 0) {
    return "* cpmlin model=" + std::to_string(model) + " disp=" + std::to_string(disp) +
           "\nV1 p1 0 dc 0 ac 1\nV2 p2 0 dc 0 ac 0.3\nV3 p3 0 dc 0 ac 0\nR1 p3 0 100\n"
           "V4 p4 0 dc 0 ac 0\n"
           "A1 %hd(p1 0) %hd(p2 0) %hd(p3 0) %hd(p4 0) %vd(p1 0) %vd(p2 0) %vd(p3 0) %vd(p4 0) "
           "CPMLIN1\n"
           ".MODEL CPMLIN1 CPMLIN(w=0.6e-3 l=15e-3 s=0.25e-3 er=6.5 h=0.635e-3 t=17e-6 "
           "tand=1e-3 rho=0.022e-6 d=0.15e-6 model=" +
           std::to_string(model) + " disp=" + std::to_string(disp) +
           " tranmodel=" + std::to_string(tranmodel) + ")\n";
}

const std::string kCoupledPorts =
    "A1 %hd(p1 0) %hd(p2 0) %hd(p3 0) %hd(p4 0) %vd(p1 0) %vd(p2 0) %vd(p3 0) %vd(p4 0) ";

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

TEST(XspiceTlines, MlinAcOverModelsAndDispersions) {
    for (const int model : {0, 2, 3})
        for (const int disp : {0, 1, 3, 4, 5, 6})
            live::expect_match(mlin_deck(model, disp), ".ac LIN 40 0.5e9 20e9");
}

TEST(XspiceTlines, MlinOperatingPointAndDefaults) {
    live::expect_match(mlin_deck(3, 5), ".op");
    live::expect_match(mlin_deck(0, 0), ".dc V1 0 2 0.5");
    // Default substrate, no strip thickness, decade sweep.
    live::expect_match(
        "* mlin defaults\nV1 s 0 AC 1 DC 1\nR1 in s 50.0\nR2 out 0 80\n"
        "A1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) MLIN1\n.MODEL MLIN1 MLIN(t=0 model=1 "
        "disp=1)\n",
        ".ac DEC 10 1e8 1e10");
    live::expect_match(
        "* mlin default parameters\nV1 s 0 AC 1 DC 1\nR1 in s 50.0\nR2 out 0 80\n"
        "A1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) MLIN1\n.MODEL MLIN1 MLIN\n",
        ".ac DEC 10 1e8 1e10");
}

TEST(XspiceTlines, MlinTransientDcModelAndDelayLine) {
    for (const int tranmodel : {0, 1}) {
        live::expect_match(mlin_tran(3, 5, tranmodel, kMlinLine), ".tran 10p 5n");
        live::expect_match(mlin_tran(0, 0, tranmodel, kMlinLine), ".tran 10p 5n");
    }
}

TEST(XspiceTlines, TlineOperatingPointAcAndTransient) {
    const std::string head =
        "* tline\nV1 s 0 dc 2 ac 1 PULSE(0 1 1n 100p 100p 3n 8n)\nR1 s in 30\nR2 out 0 100\n"
        "A1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) T1\n";
    live::expect_match(head + ".MODEL T1 TLINE(l=0.2 z=75 a=1.5)\n", ".op");
    live::expect_match(head + ".MODEL T1 TLINE(l=0.2 z=75 a=1.5)\n", ".ac lin 50 1e6 2e9");
    live::expect_match(head + ".MODEL T1 TLINE(l=0.2 z=75 a=1.5)\n", ".dc V1 0 3 1");
    live::expect_match(head + ".MODEL T1 TLINE(l=0.3 z=75 a=0)\n", ".tran 20p 12n");
    live::expect_match(head + ".MODEL T1 TLINE\n", ".ac dec 5 1e6 1e9");
    // A delay shorter than the step, so that a step is taken back: the history
    // is rolled back by one state.
    live::expect_match("* tline\nV1 s 0 SIN(0 1 400meg)\nR1 s in 50\nR2 out 0 50\nC1 out 0 3p\n"
                       "A1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) T1\n.MODEL T1 TLINE(l=0.1 "
                       "z=50)\n",
                       ".tran 50p 10n");
    live::expect_match("* tline lossy\nV1 s 0 PULSE(0 1 0.2n 50p 50p 2n 5n)\nR1 s in 50\n"
                       "R2 out 0 20\nA1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) T1\n"
                       ".MODEL T1 TLINE(l=0.15 z=60 a=3)\n",
                       ".tran 25p 6n");
}

TEST(XspiceTlines, CplineOperatingPointAcAndTransient) {
    const std::string op =
        "* cpline op\nV1 s 0 dc 1 ac 1\nR1 s p1 10\nV2 t 0 dc 0.2 ac 0.5\nR2 t p2 20\nR3 p3 0 50\n"
        "R4 p4 0 70\n" +
        kCoupledPorts + "CPLINE1\n";
    live::expect_match(op + ".MODEL CPLINE1 CPLINE(ze=90 zo=45 l=30e-3 ere=3.3 ero=2.6 ae=1 ao=2)\n",
                       ".op");
    live::expect_match(op + ".MODEL CPLINE1 CPLINE(ze=90 zo=45 l=30e-3 ere=3.3 ero=2.6 ae=1 ao=2)\n",
                       ".ac dec 10 1e8 5e9");
    live::expect_match(op + ".MODEL CPLINE1 CPLINE\n", ".ac lin 20 1e8 2e9");
    const std::string tran =
        "* cpline tran\nV1 s 0 PULSE(0 1 1n 10p 10p 980p)\nR2 p1 s 20\nR1 p4 0 50.0\n"
        "R3 p3 0 90.0\nR4 p2 0 30.0\n" +
        kCoupledPorts + "CPLINE1\n";
    live::expect_match(tran + ".MODEL CPLINE1 CPLINE(ze=100 zo=50 l=60e-3 ere=1 ero=1 ao=0 ae=0)\n",
                       ".tran 10p 4n");
    live::expect_match(tran + ".MODEL CPLINE1 CPLINE(ze=100 zo=40 l=100e-3 ere=1 ero=1)\n",
                       ".tran 10p 5n");
}

TEST(XspiceTlines, CpmlinKirschningAndDefaultModels) {
    // With model 2 or 3 the impedances are 47's defaults, and the Getsinger
    // dispersion then divides by zero in 47 and in neospice.
    for (const int disp : {1, 4}) live::expect_match(cpmlin_deck(1, disp), ".ac lin 25 0.2e9 8e9");
    for (const int model : {2, 3}) live::expect_match(cpmlin_deck(model, 1), ".ac lin 25 0.2e9 8e9");
    const std::string op =
        "* cpmlin op\nV1 s 0 dc 1\nR1 s p1 10\nV2 t 0 dc 0.2\nR2 t p2 20\nR3 p3 0 50\nR4 p4 0 70\n" +
        kCoupledPorts + "CPMLIN1\n";
    live::expect_match(op + ".MODEL CPMLIN1 CPMLIN(w=1e-3 l=50e-3 s=0.3e-3 er=9.8 h=1e-3 model=1 "
                            "disp=4)\n",
                       ".op");
    live::expect_match("* cpmlin no thickness\nV1 p1 0 dc 0 ac 1\nV2 p2 0 dc 0 ac 0\nV3 p3 0 dc 0 "
                       "ac 0\nV4 p4 0 dc 0 ac 0\n" +
                           kCoupledPorts +
                           "CPMLIN1\n.MODEL CPMLIN1 CPMLIN(w=1e-3 l=20e-3 s=0.1e-3 er=3.5 h=1e-3 "
                           "t=0 model=1 disp=4)\n",
                       ".ac lin 25 0.2e9 8e9");
    for (const int tranmodel : {0, 1}) {
        const std::string tran =
            "* cpmlin tran\nV1 s 0 PULSE(0 1 1n 10p 10p 980p)\nR2 p1 s 10\nR1 p4 0 50.0\n"
            "R3 p3 0 50.0\nR4 p2 0 50.0\n" +
            kCoupledPorts + "CPMLIN1\n.MODEL CPMLIN1 CPMLIN(w=1e-3 l=50e-3 s=0.3e-3 er=9.8 h=1e-3 "
                            "t=35e-6 model=1 disp=4 tranmodel=" +
            std::to_string(tranmodel) + ")\n";
        live::expect_match(tran, ".tran 10p 3n");
    }
}

TEST(XspiceTlines, MsopenAcOverModels) {
    for (const int open_model : {0, 1, 2})
        for (const int model : {0, 2, 3})
            for (const int disp : {0, 4}) {
                live::expect_match(
                    "* msopen\nV1 s 0 dc 0 ac 1\nR1 s p 50\nA1 %gd(p 0) MSO\n.MODEL MSO MSOPEN("
                    "w=0.8e-3 er=9.9 h=0.635e-3 t=10e-6 msopen_model=" +
                        std::to_string(open_model) + " model=" + std::to_string(model) +
                        " disp=" + std::to_string(disp) + ")\n",
                    ".ac lin 20 0.5e9 18e9");
            }
    // The Alexopoulos model warns for er other than 9.9.
    live::expect_match("* msopen er\nV1 s 0 dc 0 ac 1\nR1 s p 50\nA1 %gd(p 0) MSO\n.MODEL MSO "
                       "MSOPEN(w=0.5e-3 er=3.5 h=0.5e-3 msopen_model=2)\n",
                       ".ac lin 20 0.5e9 18e9");
}

TEST(XspiceTlines, MsopenHasNoDcOrTransientBranch) {
    const std::string deck =
        "* msopen\nV1 s 0 dc 1 pulse(0 1 1n 10p 10p 3n 8n)\nR1 s p 50\nA1 %gd(p 0) MSO\n.MODEL "
        "MSO MSOPEN\n";
    live::expect_match(deck, ".op");
    live::expect_match(deck, ".tran 100p 10n");
}

// The paths with the five squares that 47 writes without parentheses.
TEST(XspiceTlines, SquaredPathsRun) {
    const auto finite_ac = [](const std::string& circuit) {
        Simulator sim;
        auto ckt = sim.parse(circuit + ".ac lin 10 1e9 5e9\n.end\n");
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
        for (const auto& [name, values] : std::get<ACResult>(run.analysis).voltages)
            for (const auto& v : values) EXPECT_TRUE(std::isfinite(std::abs(v))) << name;
    };
    finite_ac(mlin_deck(0, 2));
    finite_ac(cpmlin_deck(0, 0));
    finite_ac(cpmlin_deck(1, 0));
    finite_ac(cpmlin_deck(0, 4));
}

TEST(XspiceTlines, UicAndNoise) {
    const std::string tline =
        "* tline\nV1 s 0 dc 1 ac 1 PULSE(0 1 1n 100p 100p 3n 8n)\nR1 s in 30\nR2 out 0 100\n"
        "A1 %hd(in 0) %hd(out 0) %vd(in 0) %vd(out 0) T1\n.MODEL T1 TLINE(l=0.2 z=75 a=1.5)\n";
    live::expect_match(tline, ".tran 20p 12n uic");
    expect_noise(tline, ".noise v(out) V1 dec 3 1e6 1e9");
    live::expect_match(mlin_tran(3, 5, 1, kMlinLine), ".tran 10p 5n uic");
    expect_noise(mlin_deck(3, 5), ".noise v(out) V1 dec 3 1e8 1e10");
    const std::string cpline =
        "* cpline\nV1 s 0 dc 1 ac 1 PULSE(0 1 1n 10p 10p 980p)\nR2 p1 s 20\nR1 p4 0 50.0\n"
        "R3 p3 0 90.0\nR4 p2 0 30.0\n" +
        kCoupledPorts +
        "CPLINE1\n.MODEL CPLINE1 CPLINE(ze=100 zo=50 l=60e-3 ere=1.5 ero=1.2 ae=1 ao=2)\n";
    live::expect_match(cpline, ".tran 10p 4n uic");
    expect_noise(cpline, ".noise v(p3) V1 dec 3 1e8 5e9");
}
