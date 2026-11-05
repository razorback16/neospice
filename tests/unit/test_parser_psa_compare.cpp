// Netlist-reading regressions compared live against ngspice 47 in PSpice
// compatibility mode (-D ngbehavior=psa), the mode the corpus runs in.
// Compatibility mode is process-global in the shared library, so these tests
// live in their own executable.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

using namespace neospice;

namespace {

void psa_configuration() {
    static NgspiceLib configuration;
    static const bool configured = [] {
        configuration.command("set ngbehavior=psa");
        return true;
    }();
    (void)configured;
}

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    const auto dir = std::filesystem::temp_directory_path() / "neospice_parser_psa";
    std::filesystem::create_directories(dir);
    const auto path = dir / (name + "_" + std::to_string(::getpid()) + "_" +
                             std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

// Run one .op deck through both simulators and compare every signal.
void expect_op_matches_ngspice47(const std::string& name, const std::string& text) {
    psa_configuration();
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
    std::filesystem::remove(path);
}

} // namespace

// ngspice 47 create_model (inpgmod.c) reads a parameter name with INPgetTok
// and its value with INPevaluate. Both skip '=', '(' and ',' as separators,
// so "IS 1e-14", "IS=1e-14" and "RB(1.17)" are the same assignment. A token
// that parses as a number in the name position (the stray "7") is dropped
// silently. A real parameter with no number after it (the trailing RS) is
// set to 0, not treated as a flag. The baseline read every spaced pair as two
// flags, leaving IS=BF=...=1 (corpus case Sborka.lib::BFU520W).
TEST(ParserPsaCompare, ModelParametersWithoutEqualsMatchNgspice47) {
    expect_op_matches_ngspice47("model_kv", R"(model parameters without equals signs
.model QK NPN
+ IS 71.49E-18 BF 133.81 NF 1.00 VAF 183.69
+ IKF 252.72m ISE 89.4f NE 2.50 RB(1.17) RC=3
.model JK NJF vto -2 beta 1.09m lambda 0.005 rs 2
.model DK D IS 1e-14 N 1.05 7 RS
Vcc c 0 5
Rc c cq 1k
Rb c bq 470k
Q1 cq bq 0 QK
Vd dd 0 -0.5
Rj c jd 1k
J1 jd dd 0 JK
Rd c dk 1k
D1 dk 0 DK
.op
.end
)");
}
