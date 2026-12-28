// .options scale against ngspice 47.
//
// ngspice 47 inp.c inp_dodeck turns every .options word into a front-end
// variable before any device is parsed. The device parameter and setup code
// reads "scale" with cp_getvar and multiplies the geometry of the cards that
// follow: W and L of a semiconductor resistor or capacitor (resparam.c,
// capparam.c), W, L, AD, AS, PD, PS of the MOS devices (mos1par.c,
// b3par.c, b4par.c, hsm2par.c, ...) and the W/L area and perimeter of a
// level 3 diode (diosetup.c). Each device below is solved with and without
// the option by ngspice 47; the two answers must differ (the option acts),
// and neospice must give 47's answer.
//
// A word that is not a real number leaves scale at 1, the first card with a
// scale word decides, and a card with '{' is read by INPdoOpts, which has no
// scale option, so 47 rejects the deck.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/types.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

using namespace neospice;

namespace {

std::string write_deck(const std::string& name, const std::string& text) {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_options_scale_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    static std::atomic<int> counter{0};
    const auto path = dir / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

// The batch output of the ngspice 47 CLI for one deck (the CLI, because a
// deck error calls controlled_exit(), which detaches the shared library).
std::string run_cli(const std::string& args) {
    const std::string cmd = "ngspice " + args + " 2>&1";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    std::string out;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) out += buffer;
    pclose(pipe);
    return out;
}

std::string ngspice47_batch(const std::string& path) {
    static const bool is_47 = run_cli("-v").find("ngspice-47") != std::string::npos;
    EXPECT_TRUE(is_47) << "the ngspice on PATH must be the pinned ngspice 47 CLI";
    return run_cli("-b " + path);
}

// ngspice 47 solves the operating point of `text`.
DCResult ngspice_op(NgspiceRunner& ngspice, const std::string& name, const std::string& text) {
    const auto result = ngspice.run_dc(write_deck(name, text));
    EXPECT_TRUE(result.status.converged) << ngspice.diagnostics();
    return result;
}

void expect_op_matches(NgspiceRunner& ngspice, const std::string& name, const std::string& text) {
    const auto path = write_deck(name, text);
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << name << "\n" << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged) << name;
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << name << ": " << cmp.worst_signal << " " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size()) << name;
}

// The option must change 47's operating point, or the test proves nothing.
void expect_option_acts(NgspiceRunner& ngspice, const std::string& name,
                        const std::string& with, const std::string& without) {
    const auto a = ngspice_op(ngspice, name + "_with", with);
    const auto b = ngspice_op(ngspice, name + "_without", without);
    const auto cmp = compare_dc(a, b, {1e-3, 1e-12});
    EXPECT_FALSE(cmp.passed) << name << ": .options scale does not change ngspice 47's answer";
}

// `nodes` after the drain, gate and source: the bulk, or for SOI the
// substrate and the body, so that no internal body node is created.
std::string mos_deck(const std::string& options, const std::string& model,
                     const std::string& inst, const std::string& nodes = "b") {
    return "mos scale\n" + options + "\n" + model +
           "\nvd d 0 1\nvg g 0 1\nvs s 0 0\nvb b 0 0\nm1 d g s " + nodes + " mm " + inst +
           "\n.op\n.end\n";
}

const char* kGeom = "w=10 l=2 ad=10 as=10 pd=20 ps=20";

struct MosCase {
    const char* name;
    const char* model;
    const char* nodes;
};

const MosCase kMos[] = {
    {"mos1", ".model mm nmos level=1 vto=0.7 kp=1e-4 ld=0.2u js=1e-3 cj=1e-4 pb=0.8 cjsw=1e-10 rsh=10", "b"},
    {"mos2", ".model mm nmos level=2 vto=0.7 uo=600 tox=1e-7 ld=0.2u js=1e-3 cj=1e-4 rsh=10", "b"},
    {"mos3", ".model mm nmos level=3 vto=0.7 uo=600 tox=1e-7 ld=0.2u js=1e-3 cj=1e-4 rsh=10", "b"},
    {"bsim3", ".model mm nmos level=49", "b"},
    {"bsim3v32", ".model mm nmos level=8", "b"},
    {"bsim4", ".model mm nmos level=14 version=4.8 vth0=0.4 u0=0.04 toxe=2e-9 rsh=10 jss=1e-3", "b"},
    {"bsim4v5", ".model mm nmos level=14 version=4.5 vth0=0.4 u0=0.04 toxe=2e-9 rsh=10 jss=1e-3", "b"},
    {"bsim4v6", ".model mm nmos level=14 version=4.6 vth0=0.4 u0=0.04 toxe=2e-9 rsh=10 jss=1e-3", "b"},
    {"bsim4v7", ".model mm nmos level=14 version=4.7 vth0=0.4 u0=0.04 toxe=2e-9 rsh=10 jss=1e-3", "b"},
    {"bsimsoi", ".model mm nmos level=10", "b b"},
    {"hisim2", ".model mm nmos level=68", "b"},
    {"hisimhv", ".model mm nmos level=73", "b"},
};

} // namespace

// Every MOS device that reads scale in its parameter code.
TEST(OptionsScaleCompare, MosGeometry) {
    NgspiceRunner ngspice;
    for (const auto& c : kMos) {
        const auto with = mos_deck(".options scale=1u", c.model, kGeom, c.nodes);
        const auto without = mos_deck("*", c.model, kGeom, c.nodes);
        expect_option_acts(ngspice, c.name, with, without);
        expect_op_matches(ngspice, c.name, with);
    }
}

// vdmospar.c reads scale but applies it to no parameter.
TEST(OptionsScaleCompare, VdmosIgnoresScale) {
    NgspiceRunner ngspice;
    const std::string body =
        ".model qm vdmos vto=2 kp=1 rd=0 rs=0 rg=0\n"
        "vd d 0 1\nvg g 0 5\nvs s 0 0\nm1 d g s qm\n.op\n.end\n";
    const auto with = ngspice_op(ngspice, "vdmos_with", "vdmos\n.options scale=1u\n" + body);
    const auto without = ngspice_op(ngspice, "vdmos_without", "vdmos\n*\n" + body);
    EXPECT_TRUE(compare_dc(with, without, {1e-12, 1e-15}).passed);
    expect_op_matches(ngspice, "vdmos", "vdmos\n.options scale=1u\n" + body);
}

// resparam.c scales W and L; the model's DEFW is not scaled.
TEST(OptionsScaleCompare, SemiconductorResistor) {
    NgspiceRunner ngspice;
    const auto deck = [](const std::string& options) {
        return "res scale\n" + options +
               "\n.model rm r rsh=100 narrow=0.5u short=0.1u defw=3u\n"
               "v1 a 0 1\nr1 a 0 rm w=2 l=10\nr2 a 0 rm l=7\n.op\n.end\n";
    };
    expect_option_acts(ngspice, "res", deck(".options scale=1u"), deck("*"));
    expect_op_matches(ngspice, "res", deck(".options scale=1u"));
}

// capparam.c scales W and L of the semiconductor capacitor.
TEST(OptionsScaleCompare, SemiconductorCapacitor) {
    NgspiceRunner ngspice;
    const auto deck = [](const std::string& options) {
        return "cap scale\n" + options +
               "\n.model cm c cj=1e-3 cjsw=1e-9 narrow=0.2u short=0.1u\n"
               "v1 a 0 dc 0 ac 1\nr1 a b 1k\nc1 b 0 cm w=10 l=5\n.ac lin 1 1meg 1meg\n.end\n";
    };
    NgspiceRunner& ng = ngspice;
    const auto with_path = write_deck("cap_with", deck(".options scale=1u"));
    const auto without_path = write_deck("cap_without", deck("*"));
    const auto expected = ng.run_ac(with_path);
    const auto unscaled = ng.run_ac(without_path);
    EXPECT_FALSE(compare_ac(expected, unscaled, {1e-3, 1e-12}).passed)
        << ".options scale does not change ngspice 47's answer";
    Simulator sim;
    auto ckt = sim.load(with_path);
    const auto actual = sim.run_ac(ckt, ACMode::LIN, 1, 1e6, 1e6);
    const auto cmp = compare_ac(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// diosetup.c scales the W/L area and perimeter of a level 3 diode.
TEST(OptionsScaleCompare, DiodeLevel3) {
    NgspiceRunner ngspice;
    const auto deck = [](const std::string& options) {
        return "diode scale\n" + options +
               "\n.model dl d level=3 is=1e-14 rs=1 isr=1e-12 cjo=1e-12 jsw=1e-12\n"
               "v1 a 0 0.6\nd1 a 0 dl w=10 l=2\n.op\n.end\n";
    };
    expect_option_acts(ngspice, "diode", deck(".options scale=1u"), deck("*"));
    expect_op_matches(ngspice, "diode", deck(".options scale=1u"));
}

// How the option words are read, observed through a resistor's W and L.
TEST(OptionsScaleCompare, OptionWordSemantics) {
    NgspiceRunner ngspice;
    const auto deck = [](const std::string& options) {
        return "words\n" + options +
               "\n.model rm r rsh=100 narrow=0.5u\n"
               "v1 a 0 1\nr1 a 0 rm w=2 l=10\n.op\n.end\n";
    };
    const char* cards[] = {
        ".options scale=1u",
        ".options scale=1u scale=2u",              // last word of a card wins
        ".options scale=2u scale=1u",
        ".options scale=1u\n.options scale=2u",    // first card wins
        ".options scale=2u\n.options scale=1u",
        ".options scale = 2u",
        ".options scale= 2u",
        ".options scale =2u",
        ".options scale=abc",                      // not a number: scale stays 1
        ".options scale",
        ".options scale\n.options scale=1u",       // the first card decides
        ".options scale=abc\n.options scale=1u",
        ".options scale=1u\n.options scale=abc",
        ".options scale=1m",
        ".options SCALE=1m",
        ".options scale=1.5m",
        ".options scale=1mil",                     // 25.4 mil factor
        ".options scale=1meg",
        ".options scale=1_u",                      // underscore ends the number
        ".options scale=1uzz",                     // trailing letters are skipped
        ".options scale=0.5u",
        ".options scale=\"1m\"",
        ".options reltol=1e-3 scale=2u",
        ".options scale=1m reltol=1e-3",
        ".subckt s1 p\nr1 p 0 1\n.options scale=1u\n.ends\nx1 a s1",
    };
    for (const char* card : cards) {
        SCOPED_TRACE(card);
        expect_op_matches(ngspice, "words", deck(card));
    }
}

// A card with '{' reaches INPdoOpts, which rejects the unknown option scale.
TEST(OptionsScaleCompare, BracedScaleIsRejected) {
    const auto body = std::string(".model rm r rsh=100 narrow=0.5u\n"
                                  "v1 a 0 1\nr1 a 0 rm w=2 l=10\n.op\n.end\n");
    const char* cards[] = {
        ".options scale={1u}",
        ".options scale='1u'",
        ".options scale=1u reltol={1m}",
        ".options scale=1u\n.options scale={1u}",
        ".options scale={1u}\n.options scale=2u",
    };
    for (const char* card : cards) {
        SCOPED_TRACE(card);
        const auto path = write_deck("braced", std::string("braced\n") + card + "\n" + body);
        const std::string ng = ngspice47_batch(path);
        EXPECT_NE(ng.find("unknown option scale"), std::string::npos) << ng;
        EXPECT_EQ(ng.find("Node                                  Voltage"), std::string::npos) << ng;
        Simulator sim;
        EXPECT_THROW(sim.load(path), ParseError);
    }
    // A braced card that does not name scale is an ordinary option card.
    const auto path = write_deck("braced_other",
                                 "braced\n.options reltol={1m}\n" + body);
    Simulator sim;
    EXPECT_NO_THROW(sim.load(path));
}
