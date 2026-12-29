// Parameter expressions, {...} and '...', on the analysis cards and on
// .options cards against ngspice 47, where numparam evaluates them before
// inp2dot.c and INPdoOpts (inpdoopt.c) read the cards.
#include "framework/live_reference.hpp"

#include <filesystem>
#include <gtest/gtest.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace neospice;

namespace {

const std::string kCircuit =
    "card values\n"
    "V1 a 0 0.6 ac 1 sin(0.3 0.5 1meg)\nR1 a b 1k\nC1 b 0 100p\nD1 b 0 dm\n"
    "V2 c 0 1\nR2 c b 10k\n.model dm d is=1e-12 cjo=1p\n"
    ".param et=80 one=1 zero=0 ts=10n te=2u n=5 f1=1k f2=1meg\n";

// Both simulators stop on the deck; neospice names `message`.
void expect_refused(const std::string& cards, const std::string& message) {
    SCOPED_TRACE(cards);
    const std::string deck = kCircuit + cards + "\n.end\n";
    const std::string path = ::testing::TempDir() + "/neospice_cards_" +
                             std::to_string(::getpid()) + ".cir";
    std::ofstream(path) << deck;
    bool reference_runs = true;
    try {
        NgspiceRunner ngspice;
        reference_runs = ngspice.run_dc(path).status.converged;
    } catch (const std::exception&) {
        reference_runs = false;
    }
    std::remove(path.c_str());
    EXPECT_FALSE(reference_runs);
    Simulator sim;
    try {
        sim.parse(deck);
        ADD_FAILURE() << "neospice accepts the deck";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find(message), std::string::npos) << e.what();
    }
}

}  // namespace

TEST(ControlCardValues, AnalysisCardsMatchNgspice47) {
    for (const std::string card :
         {".tran {ts} {te}", ".tran 'ts' 'te'", ".tran {ts}{te}", ".tran {ts}, {te}",
          ".tran { ts * 1 } { te + 0 }", ".tran {ts} {te} {te/2}", ".tran 10n 2u {te/2} {ts/2}",
          ".tran {ts} {te} {zero} {ts/2} uic", ".tran {ts} {te} uic",
          ".dc V1 {zero} {one} {one/10}", ".dc V1 'zero' 'one' 'one/10'",
          ".dc V1 {one} {zero} {-one/4}", ".dc V1 0 1 {one/4} V2 {zero} {one*2} {one}",
          ".dc temp {et-60} {et} 20", ".ac dec {n} {f1} {f2}", ".ac lin 'n' 'f1' 'f2'",
          ".ac oct {n*0.5} {f1} {f2}", ".ac dec {zero} {f1} {f2}", ".ac dec {n} {-f1} {f2}",
          ".ac dec {n} {f2} {f1}", ".noise v(b) V1 dec {n} {f1} {f2}",
          ".noise v(b,c) V1 dec 'n' 'f1' 'f2'"})
        live::expect_match(kCircuit, card, {1e-12, 1e-18});
}

// INPgetValue rounds an integer value.
TEST(ControlCardValues, PointCountsAreRounded) {
    for (const std::string card :
         {".ac dec 2.5 1k 1meg", ".ac dec 2.4 1k 1meg", ".ac dec {n/2} 1k 1meg",
          ".noise v(b) V1 dec 2.5 1k 1meg"})
        live::expect_match(kCircuit, card, {1e-12, 1e-18});
}

TEST(ControlCardValues, OptionsMatchNgspice47) {
    for (const std::string card :
         {".options temp={et}", ".options temp='et'", ".options temp = {et}", ".option temp={et}",
          ".opt temp={et}", ".options TEMP={et} RELTOL={one/1000}", ".options tnom={et}",
          ".options temp={et} tnom={et-50}", ".options temp={et}, reltol=1m",
          ".options temp={et} 5", ".options (temp={et})", ".options gmin={one*1e-7}",
          ".options temp={et} abstol=1f gmin={1e-13} itl1={et}", ".options temp={et} noopac",
          // INPdoOpts reads these, then com_optran overwrites them.
          ".options noopiter={one} gminsteps={n} srcsteps={n}"})
        live::expect_match(kCircuit, card + "\n.op", {1e-12, 1e-18});
    for (const std::string card :
         {".options reltol={one/50}", ".options trtol={one}", ".options abstol={one*1u}",
          ".options chgtol={one*1e-10}", ".options xmu={0.3*one}", ".options maxord={0.6*one}",
          ".options method=gear maxord={2.4}"})
        live::expect_match(kCircuit, card + "\n.tran 10n 2u", {1e-12, 1e-18});
}

// A braced card is applied before .temp and before the cards without braces,
// whatever the order in the deck; of two braced cards the last one counts.
TEST(ControlCardValues, OptionPrecedenceMatchesNgspice47) {
    for (const std::string cards :
         {".options temp={et}\n.temp 50", ".temp 50\n.options temp={et}",
          ".options temp=60\n.options temp={et}", ".options temp={et}\n.options temp=60",
          ".options temp={et} temp=60", ".options temp={et}\n.options temp={et+10}",
          ".options temp={et+10}\n.options temp={et}", ".temp {et}\n.options tnom={et}",
          ".temp 50\n.options temp=60", ".options temp=60\n.temp 50", ".options temp=1 temp=60",
          ".options temp=1\n.options temp=60", ".options temp=60\n.options temp=1"})
        live::expect_match(kCircuit, cards + "\n.op", {1e-12, 1e-18});
}

// inp_getopts takes every card that starts with ".opt".
TEST(ControlCardValues, OptIsAnOptionsCard) {
    live::expect_match(kCircuit, ".opt temp=80\n.op", {1e-12, 1e-18});
    live::expect_match(kCircuit, ".opt reltol=0.02 abstol=1u\n.tran 10n 2u", {1e-12, 1e-18});
}

TEST(ControlCardValues, RefusalsMatchNgspice47) {
    expect_refused(".tran {nope} 1u", "nope");
    expect_refused(".op\n.ac dec {n} {nope} {f2}", "nope");
    expect_refused(".op\n.dc V1 {nope} 1 0.1", "nope");
    expect_refused(".options temp={nope}\n.op", "nope");
    // A braced card allows only the names of OPTtbl that 47 implements.
    expect_refused(".options foo={et}\n.op", "unknown option foo");
    expect_refused(".options temp={et} interp\n.op", "unknown option interp");
    expect_refused(".options temp={et} reltol=abc\n.op", "unknown option abc");
    expect_refused(".options temp={et} acct\n.op", "option acct is not implemented");
    expect_refused(".options method={one}\n.op", "can't set option method");
}

// `.param` values with TEMPER become functions (inp_fix_temper_in_param), so
// they follow the temperature however it is set. The value of a .param line
// with one assignment may contain spaces outside braces.
TEST(TemperParam, FollowsTheTemperature) {
    const std::string braced = ".param g={1+0.01*temper}\n";
    const std::string open =
        ".param fact = 0.05\n.param g = 1. + (TEMPER / 27. - 1.) * {fact}\n";
    for (const auto& param : {braced, open}) {
        const std::string sub = "X1 a q s\n.subckt s p q\n" + param;
        for (const std::string& body :
             {param + "V1 a 0 1\nR1 a 0 {1k*g}\n",
              param + "V1 a 0 1\nRq q 0 1k\nB1 q 0 v={v(a)*g}\n",
              param + "V1 a 0 1\nRq q 0 1k\nA1 a q am\n.model am gain(gain={g})\n",
              sub + "R1 p 0 {1k*g}\nR2 q 0 1\n.ends\nV1 a 0 1\n",
              sub + "R1 p 0 '1k*g'\nR2 q 0 1\n.ends\nV1 a 0 1\n",
              sub + "Rp p 0 1k\nRq q 0 1k\nB1 q 0 v={v(p)*g}\n.ends\nV1 a 0 1\n",
              sub + "Rp p 0 1k\nRq q 0 1k\nA1 p q am\n.model am gain(gain={g})\n.ends\nV1 a 0 1\n",
              sub + "D1 p 0 dm\nR2 q 0 1\n.model dm d is={1e-14*g} rs=1\n.ends\nV1 a 0 0.7\n",
              sub + "Q1 p b 0 qm\nIb 0 b 2u\nR2 q 0 1\n.model qm npn bf={100*g}\n.ends\nV1 a 0 1\n",
              sub + "M1 p p 0 0 mm\nR2 q 0 1\n.model mm nmos vto={g} kp=1e-4\n.ends\nV1 a 0 3\n"})
            for (const std::string cards :
                 {".op", ".options temp=1\n.op", ".options temp={2-1}\n.op", ".temp 1\n.op",
                  ".temp {2-1}\n.op", ".temp 50\n.options temp=1\n.op", ".dc temp -20 80 20",
                  ".options temp=1\n.dc temp -20 80 20", ".options temp=1\n.dc V1 0 1 0.25",
                  ".options temp=1\n.tran 1u 10u"})
                live::expect_match("t\n" + body, cards, {1e-9, 1e-18});
    }
}

// A TEMPER expression on the model of an A device: 47 takes it off the card
// and sets the value before each analysis (inp_evaluate_temper).
TEST(TemperParam, CodeModelParametersFollowTheTemperature) {
    for (const std::string& body : {
             std::string("A1 a q am\n.model am gain(gain={3*temper} out_offset={temper*0.5})\n"),
             std::string("A1 a q am\n.model am gain gain = '2.123456789*temper'\n"),
             std::string("A1 a q am\n.model am limit(gain={1+0.1*temper} out_upper_limit=5 "
                         "out_lower_limit=-3)\n"),
             // Outside the limits of the ifspec, and a boolean.
             std::string("A1 a q am\n.model am limit(out_lower_limit=-3 out_upper_limit=3 "
                         "limit_range={-temper})\n"),
             std::string("A1 a q am\n.model am limit(out_lower_limit=-3 out_upper_limit=3 "
                         "fraction={temper/50} limit_range=0.1)\n"),
             // Two instances of one model, and event models.
             std::string("A1 a q am\nA2 a r am\nRr r 0 1k\n.model am gain(gain={temper*2})\n"),
             std::string("A1 [a] [d] am\nA2 [d] [q] a2\n.model am adc_bridge(in_low={0.01*temper} "
                         "in_high={0.02*temper})\n.model a2 dac_bridge(out_low={0.1*temper} "
                         "out_high={3.3*temper} out_undef=1)\n")})
        for (const std::string cards :
             {".op", ".options temp=1\n.op", ".temp 60\n.op", ".dc temp 0 80 20",
              ".options temp=1\n.tran 1u 10u"})
            live::expect_match("t\nV1 a 0 1\nRq q 0 1k\n" + body, cards, {1e-9, 1e-18});
}

TEST(TemperParam, CodeModelRefusalsMatchNgspice47) {
    // The blanked card gives no value for a parameter without a default.
    expect_refused("A1 a q am\nRq q 0 1k\n.model am limit(out_lower_limit=-3 "
                   "out_upper_limit={temper})\n.op", "has no default");
}

// The first line of a file is its title, also when it is blank. Text from a
// caller may start with newlines before the title.
TEST(TitleLine, BlankFirstLineOfAFileIsTheTitle) {
    const std::string cards = "V1 a 0 3\nR1 a 0 1k\n.op\n.end\n";
    for (const std::string blank : {"\n", " \t\n", "\n\n", "\r\n"}) {
        const std::string path = ::testing::TempDir() + "/neospice_blank_title_" +
                                 std::to_string(::getpid()) + ".cir";
        std::ofstream(path) << blank << cards;
        Simulator sim;
        auto ckt = sim.load(path);
        std::filesystem::remove(path);
        EXPECT_EQ(ckt.title, "");
        EXPECT_EQ(std::get<DCResult>(sim.run(ckt).analysis).voltage("a"), 3.0);
        EXPECT_EQ(sim.parse(blank + "a title\n" + cards).title, "a title");
    }
}
