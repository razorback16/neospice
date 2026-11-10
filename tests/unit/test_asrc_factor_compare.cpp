// ASRC (B source) output factor and instance parameters against ngspice 47.
//
// ngspice 47 asrcload.c and asrcacld.c scale the expression's value and
// derivatives by
//     factor = 1 + tc1*d + tc2*d^2,   d = (ASRCtemp + ASRCdtemp) - 300.15
// inverted when reciproctc=1, then multiplied by m or, when reciprocm=1,
// divided by m. The difference is measured from 300.15 K, not from TNOM.
// asrcload.c (non-XSPICE_EXP build) also multiplies the factor by CKTsrcFact
// in MODETRANOP only, so source stepping scales a B source in the transient
// operating point but not in .op. The B card parameters m, reciproctc and
// reciprocm end the expression like tc1, tc2, temp and dtemp (inpcom.c
// inp_modify_exp, inpptree.c PTlex) and are read by INPdevParse.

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
                     ("neospice_asrc_factor_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = dir / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

// TNOM=50 separates the 47 reference temperature (300.15 K) from TNOM.
const char* kFactorCircuit = R"(.options tnom=50
V1 in 0 dc 1 ac 1
B1 a 0 V=2*v(in) m=2
R1 a 0 1k
B2 b 0 V=2*v(in) m=2 reciprocm=1
R2 b 0 1k
B3 c 0 V=2*v(in) tc1=0.01
R3 c 0 1k
B4 d 0 V=2*v(in) tc1=0.01 reciproctc=1 temp=60
R4 d 0 1k
B5 e 0 I=1m*v(in)*v(in) m=3 tc1=0.01 tc2=1e-4 temp=50
R5 e 0 1k
B6 f 0 I = 1m*v(in) dtemp = 10 tc1 = 0.01 m = 0.5
R6 f 0 1k
B7 g 0 V=2*v(in) m=2 V=3*v(in) reciprocm=0.6 m=4
R7 g 0 1k
B8 h 0 V=v(in)>0.5 ? 2 : 1 temp=77 dtemp=5 tc1=0.01 m=2k
R8 h 0 1k
)";

} // namespace

TEST(AsrcFactorCompare, OperatingPointMatchesNgspice47) {
    const auto path = write_deck("asrc_factor_op",
        std::string("asrc factor op\n") + kFactorCircuit + ".op\n.end\n");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
    // B1 is scaled by m=2 and B3 is not scaled at 27 C although TNOM=50.
    EXPECT_NEAR(actual.voltage("a"), 4.0, 1e-12);
    EXPECT_NEAR(actual.voltage("c"), 2.0, 1e-12);
}

TEST(AsrcFactorCompare, AcMatchesNgspice47) {
    const auto path = write_deck("asrc_factor_ac",
        std::string("asrc factor ac\n") + kFactorCircuit + ".ac dec 3 1 1k\n.end\n");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_GE(cmp.signals.size(), 8u);
}

// A latch of two B voltage sources. Direct Newton and both gmin stepping
// methods fail, so ngspice 47 reaches gillespie_src. In the transient
// operating point the B sources are scaled with the independent sources and
// the latch settles; without that scaling the source stepping fails.
TEST(AsrcFactorCompare, TransientOperatingPointSourceSteppingMatchesNgspice47) {
    const auto path = write_deck("asrc_latch_tran", R"(asrc latch source stepping
V1 vdd 0 5
B1 q 0 V=2.5*(1-tanh(200*(v(qb)-2.5)))
B2 qb 0 V=2.5*(1-tanh(200*(v(q)-2.4)))
R1 q vdd 10k
R2 qb 0 1k
.tran 1n 2n
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    const auto cmp = compare_transient(expected, actual, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_NEAR(actual.voltage("q").front(), 5.0, 1e-9);
    EXPECT_NEAR(actual.voltage("qb").front(), 0.0, 1e-9);
}
