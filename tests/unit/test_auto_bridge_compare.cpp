// The vcc and family of automatic bridges (evtcheck_nodes.c, find_bridge)
// against the linked ngspice 47: parameters of the subcircuits around the
// bridged node, and family bridges that are subcircuits in a file.
#include "framework/live_reference.hpp"

#include <cstdio>
#include <fstream>
#include <string>

using namespace neospice;

namespace {

const std::string kBody = R"(.model buf d_buffer
vin in 0 sin(1.5 1.5 100k)
rload out 0 10k
)";

void expect_tran(const std::string& title, const std::string& cards) {
    live::expect_match(title + "\n" + cards + kBody, ".tran 100n 30u");
}

}  // namespace

TEST(AutoBridgeCompare, VccOfTheSubcircuit) {
    expect_tran("header and X card", R"(.param vcc=5
.subckt buffer in out vcc=3
abuf in out buf
.ends
xb1 in mid buffer
xb2 mid out buffer vcc=6
)");
    expect_tran("body parameter", R"(.subckt buffer in out k=2
.param vcc={k*1.25}
abuf in out buf
.ends
xb1 in out buffer
)");
}

TEST(AutoBridgeCompare, VccOfAnEnclosingSubcircuit) {
    expect_tran("outer only", R"(.param vcc=5
.subckt inner in out
abuf in out buf
.ends
.subckt outer in out vcc=4
xi in out inner
.ends
xb1 in out outer vcc=2
)");
    expect_tran("inner from outer", R"(.param vcc=5
.subckt inner in out vcc=1
abuf in out buf
.ends
.subckt outer in out vcc=4
xi in out inner vcc={vcc*0.75}
.ends
xb1 in out outer vcc=2.4
)");
    expect_tran("the deepest device decides", R"(.subckt a1 in out vcc=2.5
abuf in m buf
x2 m out a2
.ends
.subckt a2 in out vcc=1.8
abuf in out buf
.ends
x1 in out a1 vcc=2.9
)");
}

TEST(AutoBridgeCompare, FamilyBridgeSubcircuit) {
    const std::string family = "fam" + std::to_string(::getpid());
    const std::string path = ::testing::TempDir() + "/bridge_" + family + "_d_in.subcir";
    std::ofstream(path) << "* divider and adc_bridge\n.subckt bridge_" << family
                        << "_d_in in out vcc=3.3\nr1 in in2 1k\nr2 in2 0 1k\n"
                           "adc [ in2 ] [ out ] lv_adc\n"
                           ".model lv_adc adc_bridge in_low={vcc/4} in_high={vcc/4}\n.ends\n";
    expect_tran("global family", ".param vcc=5 family=\"" + family + "\"\nabuf in out buf\n");
    expect_tran("family of a subcircuit", ".subckt buffer in out vcc=3 family=\"" + family + R"("
abuf in out buf
.ends
vin2 in2 0 sin(1 1 200k)
xb1 in out buffer
xb2 in2 out2 buffer vcc=4
xb3 in2 out3 buffer vcc=4 family="other"
r2 out2 0 10k
r3 out3 0 10k
)");
    std::remove(path.c_str());
}
