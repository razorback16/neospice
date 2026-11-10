// OPtran's minimum step against ngspice 47 in PSpice compatibility mode
// (-D ngbehavior=psa), the mode the corpus runs in. Compatibility mode is
// process-global in the shared library, so these tests live in their own
// executable.
//
// OPtran (optran.c) stops cutting its step only at CKTdelmin. cktdojob.c
// sets CKTdelmin from TSKdelmin, which no option sets (cktntask.c does not
// copy it), so it is 0 under .op: a failed step is divided by 8 for as long
// as NIiter fails. Only TRANinit sets 1e-11 * CKTmaxStep, before DCtran
// calls CKTop. neospice stopped every OPtran at 1e-11 * the OPtran step
// (1e-18 s) and went on to its own aids after 47's sequence.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <cmath>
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
    const auto dir = std::filesystem::temp_directory_path() / "neospice_optran_psa";
    std::filesystem::create_directories(dir);
    const auto path = dir / (name + "_" + std::to_string(::getpid()) + "_" +
                             std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

bool has(const std::string& text, const char* marker) {
    return text.find(marker) != std::string::npos;
}

// The SIOV varistor macromodel of the KiCad siov.lib (S+M ZnO varistors)
// with the B80K1100 parameters, between two 100k resistors to ground. The
// direct NIiter, both gmin methods and Gillespie source stepping fail. 47's
// OPtran fails its first step at every delta from 1n down to 1.2e-19 s and
// converges first at 1.455e-20 s; the endpoint is about 958 V.
const char* kVaristor = R"(siov varistor through optran
.SUBCKT SIOV 1 2 PARAMS: T=1 C=1pF L=1nH B1=1 B2=1 B3=0 B4=0
R_SERIES  1 3 100u
L_SERIES  3 4 {L}
V_I_SENSE 4 5 0V
H_I_SENSE 6 0 V_I_SENSE 10k
R_I_SENSE 6 0 1G
E_VAR     5 2 VALUE={(T)*(
+ PWR(10,
+ B1+B2*(LOG10(LIMIT(V(6),1m,100G))-4)+B3*EXP(-LOG10(LIMIT(V(6),1m,100G))+4)+B4*EXP(LOG10(LIMIT(V(6),1m,100G))-4)
+ )
+ -PWR(10,
+ B1+B2*(LOG10(-LIMIT(V(6),-100G,-1m))-4)+B3*EXP(-LOG10(-LIMIT(V(6),-100G,-1m))+4)+B4*EXP(LOG10(-LIMIT(V(6),-100G,-1m))-4)
+ )
+ +LIMIT((V(6)*1k*V(7)),-V(7),V(7))
+ )}
C_PAR    4 2 {C}
E_SW 7 0 VALUE={PWR(10,(B1+B2*(-7)+B3*EXP(+7)+B4*EXP(-7)))}
R_SW 7 0 1G
.ENDS
X1 n1 n2 SIOV PARAMS: T=1 C=3200pF L=30.0nH B1=3.3216835 B2=0.0150593 B3=-0.0012332 B4=0.0031011
R1 n1 0 100k
R2 n2 0 100k
.op
.end
)";

} // namespace

TEST(OptranPsaCompare, OperatingPointOptranHasNoMinimumStep) {
    psa_configuration();
    const auto path = write_deck("varistor", kVaristor);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    const auto ng_diag = ngspice.diagnostics();
    ASSERT_TRUE(has(ng_diag, "source stepping failed")) << ng_diag;
    ASSERT_TRUE(has(ng_diag, "Transient op finished successfully")) << ng_diag;
    ASSERT_TRUE(expected.status.converged) << ng_diag;

    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    ASSERT_FALSE(actual.status.warnings.empty());
    EXPECT_EQ(actual.status.warnings.front(), "op-transient (OPtran) used");
    EXPECT_GT(expected.voltage("n1"), 900.0);
    // 47 lowers each E VALUE source to a B source with an internal node, so
    // only the deck's own nodes are compared.
    for (const char* node : {"n1", "n2", "x1.3", "x1.4", "x1.5", "x1.6", "x1.7"}) {
        SCOPED_TRACE(node);
        const double ng = expected.voltage(node);
        EXPECT_NEAR(actual.voltage(node), ng, 1e-6 * std::abs(ng) + 1e-9);
    }
    std::filesystem::remove(path);
}
