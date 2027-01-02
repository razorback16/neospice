// Names of results as ngspice 47 writes them: the scale of a DC sweep, and the
// devices of nested subcircuit calls. Every expected name is from ngspice 47.
#include "api/neospice.hpp"
#include "output/raw_writer.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

using namespace neospice;

namespace {

// s2 is defined inside s1, and inner at the top level.
const std::string kNested = R"(nested names
.subckt inner a b
v1 a m 0
r1 m b rmod 1k
.model rmod r tc1=0
.ends
.subckt s1 a b
.subckt s2 a b
v1 a m 0
r1 m b mi 1k
f1 b 0 v1 2
.model mi r tc1=0
.ends
x2 a k s2
x3 k b inner
.ends
v1 in 0 1
x1 in out s1
rl out 0 1k
)";

std::filesystem::path temporary(const std::string& name) {
    return std::filesystem::temp_directory_path() /
           (std::string("neospice_names_") +
            ::testing::UnitTest::GetInstance()->current_test_info()->name() + name);
}

// "<name> <type>" of every vector of the raw file.
std::set<std::string> raw_variables(const std::string& deck) {
    Simulator sim;
    auto circuit = sim.parse(deck);
    const auto result = sim.run(circuit);
    const auto path = temporary(".raw");
    std::visit([&](const auto& analysis) {
        if constexpr (requires { write_raw(path.string(), analysis, "t"); })
            write_raw(path.string(), analysis, "t");
    }, result.analysis);
    std::ifstream in(path, std::ios::binary);
    std::set<std::string> names;
    bool variables = false;
    for (std::string line; std::getline(in, line) && line != "Binary:";) {
        if (line == "Variables:") { variables = true; continue; }
        if (!variables) continue;
        std::istringstream fields(line);
        std::string index, name, type;
        fields >> index >> name >> type;
        names.insert(name + " " + type);
    }
    in.close();
    std::filesystem::remove(path);
    return names;
}

}  // namespace

TEST(NgspiceNames, TheScaleOfADcSweepSaysWhatIsSwept) {
    const std::string r = "r1 a 0 1k\n";
    const auto has = [](const std::string& deck, const std::string& name) {
        return raw_variables(deck).count(name) == 1;
    };
    EXPECT_TRUE(has("t\nv1 a 0 1\n" + r + ".dc v1 0 1 0.5\n.end\n", "v(v-sweep) voltage"));
    EXPECT_TRUE(has("t\ni1 0 a 1m\n" + r + ".dc i1 0 1m 0.5m\n.end\n", "i(i-sweep) current"));
    EXPECT_TRUE(has("t\nv1 a 0 1\n" + r + ".dc r1 1k 2k 1k\n.end\n", "res-sweep res-sweep"));
    EXPECT_TRUE(has("t\nv1 a 0 1\n" + r + ".dc temp 0 50 25\n.end\n", "temp-sweep temp-sweep"));
}

TEST(NgspiceNames, AGroupOfANestedCallStartsAtADefinitionInsideTheCaller) {
    for (const char* analysis : {".op", ".dc v1 0 1 0.5", ".tran 1u 2u", ".ac dec 1 1 10"}) {
        const auto names = raw_variables(kNested + analysis + "\n.end\n");
        EXPECT_EQ(1u, names.count("i(v.x1.v.x2.v1) current")) << analysis;
        EXPECT_EQ(1u, names.count("i(v.x1.x3.v1) current")) << analysis;
        EXPECT_EQ(1u, names.count("i(v1) current")) << analysis;
        EXPECT_EQ(0u, names.count("i(v.x1.x2.v1) current")) << analysis;
    }
}

TEST(NgspiceNames, SaveTakesTheInstanceNameAndTheNameOfNgspice) {
    for (const char* name : {"i(x1.x2.v1)", "i(v.x1.v.x2.v1)"}) {
        const auto names = raw_variables(kNested + ".save " + name + "\n.op\n.end\n");
        EXPECT_EQ(1u, names.count("i(v.x1.v.x2.v1) current")) << name;
        EXPECT_EQ(0u, names.count("i(v1) current")) << name;
    }
}

TEST(NgspiceNames, TheExpandedListingHasTheSameNames) {
    const auto path = temporary(".cir");
    std::ofstream(path) << kNested << ".op\n.end\n";
    Simulator sim;
    const std::string out =
        sim.dump_stage(path.string(), Simulator::FrontEndStage::Expand);
    std::filesystem::remove(path);
    for (const char* card : {" : v.x1.v.x2.v1 x1.in", " : r.x1.v", " : v.x1.x2.v1"})
        EXPECT_EQ(std::string::npos, out.find(card)) << card << "\n" << out;
    for (const char* card : {"v.x1.v.x2.v1 in x1.x2.m 0", "r.x1.r.x2.r1 x1.x2.m x1.k x1:x2:mi 1k",
                             "f.x1.f.x2.f1 x1.k 0 v.x1.v.x2.v1 2",
                             "r.x1.x3.r1 x1.x3.m out x1.x3:rmod 1k"})
        EXPECT_NE(std::string::npos, out.find(card)) << card << "\n" << out;
}

TEST(NgspiceNames, ADistortionCardStopsTheRun) {
    Simulator sim;
    try {
        sim.parse("t\nv1 a 0 1 distof1 1\nr1 a 0 1k\n.op\n.disto dec 5 1k 1meg\n.end\n");
        FAIL() << "accepted";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string::npos, std::string(e.what()).find("Line 5: .disto"));
    }
}
