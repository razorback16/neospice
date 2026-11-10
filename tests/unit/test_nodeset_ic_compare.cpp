// .nodeset and .ic against ngspice 47.
//
// ngspice 47 CKTic (spicelib/analysis/cktic.c) seeds CKTrhsOld with each
// node's .nodeset value and then its .ic value, for every analysis whose
// do_ic is set (all but .tf).  CKTload (cktload.c:121-175) then forces the
// rows: in MODEDC with MODEINITJCT or MODEINITFIX each .nodeset row, and in
// MODETRANOP without UIC each .ic row in every iteration.  ZeroNoncurRow
// zeros the row's node-voltage elements; a row with a branch-current element
// gets a 1e10 diagonal and a 1e10-scaled right-hand side, any other row a
// unit diagonal.  Both right-hand sides are scaled by CKTsrcFact.  NIiter
// (niiter.c:326-343) adds one MODEINITFLOAT iteration after MODEINITFIX when
// there are nodesets.  neospice only used the values as a start vector,
// let .nodeset win over .ic, and wrote the .ic values over the unconstrained
// transient operating point, so the other nodes and the capacitor history
// started from a point that does not satisfy the circuit equations.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <variant>

using namespace neospice;

namespace {

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    const auto dir = std::filesystem::temp_directory_path() /
                     ("neospice_nodeset_ic_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = dir / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

TransientResult expect_tran_matches(const std::string& name, const std::string& text) {
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    EXPECT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    EXPECT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    if (!std::holds_alternative<TransientResult>(run.analysis)) return {};
    const auto& actual = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(actual.time.size(), expected.time.size());
    const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
    return actual;
}

DCResult expect_op_matches(const std::string& name, const std::string& text) {
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    EXPECT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    EXPECT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
    return actual;
}

// Two cross-coupled NMOS inverters.  From the all-zero start, 47 and
// neospice settle at the symmetric point a = b = 3 V; the nodeset selects
// the state with a high.
const char* kLatch = R"(Vdd vdd 0 5 ac 1
R1 vdd a 10k
R2 vdd b 10k
M1 a b 0 0 nm
M2 b a 0 0 nm
Ca a 0 1p
Cb b 0 1p
.model nm nmos level=1 vto=1 kp=1e-4
.nodeset v(a)=5 v(b)=0
)";

} // namespace

// The transient operating point holds v(mid) at its .ic, so v(out), behind
// an open capacitor, is 0.2 V too and the supply delivers 0.8 mA.
TEST(NodesetIcCompare, TransientOperatingPointEnforcesIcLikeNgspice47) {
    const auto actual = expect_tran_matches("rc_ic", R"(rc divider with ic
V1 in 0 1
R1 in mid 1k
R2 mid 0 1k
R3 mid out 1k
C1 out 0 1n
.ic v(mid)=0.2
.tran 0.1u 2u
.end
)");
    ASSERT_FALSE(actual.time.empty());
    EXPECT_NEAR(actual.voltage("out")[0], 0.2, 1e-12);
    EXPECT_NEAR(actual.current("v1")[0], -0.8e-3, 1e-15);
}

// v(in) is a voltage-source node, so its row holds the V1 branch current:
// ZeroNoncurRow keeps that element and the row becomes
// 1e10*v(in) + i(V1) = 1e10*0.5, which with v(in) = 1 gives i(V1) = -5e9.
TEST(NodesetIcCompare, IcOnSourceNodeUsesLargeDiagonalRowLikeNgspice47) {
    const auto actual = expect_tran_matches("source_ic", R"(ic on a source-driven node
V1 in 0 1
R1 in mid 1k
R2 mid 0 1k
C1 mid 0 1n
.ic v(in)=0.5 v(mid)=0.3
.tran 0.1u 2u
.end
)");
    ASSERT_FALSE(actual.time.empty());
    EXPECT_NEAR(actual.current("v1")[0], -5e9, 1.0);
    EXPECT_NEAR(actual.voltage("mid")[0], 0.3, 1e-12);
}

// CKTic writes the .ic value after the .nodeset, and CKTload forces the .ic
// row after the nodeset row, so .ic wins on a node that has both.
TEST(NodesetIcCompare, IcWinsOverNodesetOnOneNodeLikeNgspice47) {
    const auto actual = expect_tran_matches("ic_and_nodeset", R"(ic and nodeset on one node
V1 in 0 1
R1 in mid 1k
R2 mid 0 1k
R3 mid out 1k
C1 out 0 1n
.nodeset v(mid)=0.7 v(out)=0.9
.ic v(mid)=0.2
.tran 0.1u 2u
.end
)");
    ASSERT_FALSE(actual.time.empty());
    EXPECT_NEAR(actual.voltage("mid")[0], 0.2, 1e-12);
    EXPECT_NEAR(actual.voltage("out")[0], 0.2, 1e-12);
}

TEST(NodesetIcCompare, NodesetSelectsLatchStateInOperatingPointLikeNgspice47) {
    const auto actual =
        expect_op_matches("latch_op", std::string("latch op\n") + kLatch + ".op\n.end\n");
    EXPECT_GT(actual.voltage("a"), 4.9);
    EXPECT_LT(actual.voltage("b"), 1.2);
}

TEST(NodesetIcCompare, NodesetSelectsLatchStateInTransientLikeNgspice47) {
    const auto actual = expect_tran_matches(
        "latch_tran", std::string("latch tran\n") + kLatch + ".tran 1n 50n\n.end\n");
    ASSERT_FALSE(actual.time.empty());
    EXPECT_GT(actual.voltage("a")[0], 4.9);
}

// Under UIC there is no operating point; the nodesets are start values only.
TEST(NodesetIcCompare, NodesetSeedsLatchUnderUicLikeNgspice47) {
    expect_tran_matches("latch_uic",
                        std::string("latch uic\n") + kLatch + ".tran 1n 50n uic\n.end\n");
}

TEST(NodesetIcCompare, NodesetSelectsLatchBiasForAcLikeNgspice47) {
    const auto path =
        write_deck("latch_ac", std::string("latch ac\n") + kLatch + ".ac dec 2 1k 1meg\n.end\n");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-6, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}

// The DC sweep has do_ic set, so CKTic seeds v(a) = 1 before the first
// point.  The B source reads that start value, and Newton reaches the
// v(a) = 2 V solution instead of the v(a) = 0 V one an all-zero start gives.
TEST(NodesetIcCompare, DcSweepStartsFromIcValuesLikeNgspice47) {
    const auto path = write_deck("sweep_ic", R"(bistable sweep with ic start
V1 x 0 0
R0 x a 1meg
R1 a 0 1
B1 0 a I=2*tanh(5*v(a))
.ic v(a)=1
.dc V1 0 1 0.5
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc_sweep(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto& actual = std::get<DCSweepResult>(run.analysis);
    const auto cmp = compare_dc_sweep(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
    ASSERT_FALSE(actual.voltages.at("v(a)").empty());
    EXPECT_GT(actual.voltages.at("v(a)").front(), 1.9);
}
