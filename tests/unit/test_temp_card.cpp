// The .temp card against ngspice 47 (inp.c inp_spsource): an optional '=' and
// one number or one parameter expression.
#include "framework/live_reference.hpp"

#include <gtest/gtest.h>

using namespace neospice;

namespace {
const std::string kCircuit =
    "temp card\nV1 a 0 0.6\nD1 a 0 dm\n.model dm d is=1e-12\n.param et=80\n";
}

TEST(TempCard, ValuesMatchNgspice47) {
    for (const std::string card : {".temp 80", ".temp {et}", ".temp 'et'", ".temp {et + 5}",
                                   ".temp { et*2 - 100 }", ".temp = 80", ".temp=80", ".temp = {et}",
                                   ".temp 8e1", ".temp -20"})
        live::expect_match(kCircuit, card + "\n.op");
}

// Not one plain number: a warning and 27 C.
TEST(TempCard, OtherTextGivesTheDefaultTemperature) {
    for (const std::string card : {".temp et", ".temp 80 90", ".temp 80c", ".temp 1k"})
        live::expect_match(kCircuit, card + "\n.op");
}

TEST(TempCard, UndefinedParameterIsAnError) {
    Simulator sim;
    EXPECT_THROW(sim.parse(kCircuit + ".temp {nope}\n.op\n.end\n"), ParseError);
}
