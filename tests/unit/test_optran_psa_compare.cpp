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

// The LTC1541 reference macromodel of the KiCad lin_tech.lib, its output
// driven from 5 V through 1k. 47 has no operating point for it: the direct
// NIiter, both gmin methods and Gillespie source stepping fail, and then on
// x86-64 OPtran fails with "Transient op failed, timestep too small", while
// on arm64 OPtran does not return (the corpus run timed out after 120 s with
// 47 inside OPtran's step loop, which has no interrupt test). The test
// therefore does not run 47 on this deck.
const char* kLtc1541 = R"(* Test subcircuit LTC1541_REF/LT
.MODEL DY D IS=8.0000e-016 RS=0 XTI=0 
.SUBCKT LTC1541_REF/LT 420 200 300
*
* reference
IREF1 300 400 1.0E-3
RREF1 400 300 1.0E3 
IREF2 300 401 1.0E-3
RREF2 401 300 1.0E3 TC=-1.5E-5
GREF 300 410 POLY(2) 400 300 400 401 1.2E-3 0 0 0 0 -1.0
RREF3 410 300 1.0E3
CREF 410 300 1.0E-11
*
* transient characteristic
CTRAN1 200 404 1.0E-9
RTRAN1 404 300 1.0E6
GTRAN1 405 300 POLY(1) 404 300 0 0 1.0E-4
RTRAN2 405 300 1.0E3
CTRAN2 405 300 3.0E-7
GTRAN2 410 300 405 300 -2.5E-6
*
DVCP 410 409 DY
EVCP 409 300 POLY(1) 200 300 -0.725 0.7
DVCN 408 410 DY
VVCN 408 300 DC 0.908
*
* output stage
EOUT 411 300 410 300 1.0
ROUT1 411 412 1.0
VSENS 412 420 DC 0
ROUT2 420 300 1.0E9
*
* The library's ".NODESET V(412)=1.2" is left out: 47 applies it as
* v(x1.412) (frontend/subckt.c:1231-1246) and then every stage fails.
*
* sourcing characteristic
FBGR1 300 421 VSENS 10
RBGR1 421 300 1.0E3
DBGR1 421 422 DY
RBGR2 422 300 1.0E4
DBGR2 421 423 DY
VBGR1 423 424 DC 23
RBGR3 424 300 1.0E4
*
* sinking characteristic
FBGR2 300 431 VSENS -360
RBGR4 431 300 1.0E3
DBGR3 431 432 DY
RBGR5 432 300  1.0E4
DBGR4 431 433 DY
VBGR2 433 434 DC 13.5
RBGR6 434 300 1.0E4
*
GDROP 410 300 POLY(2) 422 300 432 300 0 -2.30E-7 2.18E-7
GLIM  410 300 POLY(2) 424 300 434 300 0 0 0 -1.0E-3 0 1.0E-4
*
.MODEL DY D IS=8.0000e-016 RS=0 XTI=0 
*
.ENDS LTC1541_REF/LT
X1 net_420 net_200 net_300 LTC1541_REF/LT
VSTIM stim 0 DC 5
RSTIM stim net_420 1k
R_200 net_200 0 100k
R_300 net_300 0 100k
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

// After 47's CKTop sequence fails, neospice runs its own aids (gain
// stepping, pseudo-transient, an OPtran retry from their state, ...),
// deliberate post-47 exceptions. They must start from the state the
// reference stages left. A failed OPtran restored the solution and the
// device states but not the matrix: with CKTdelmin = 0 it had factored the
// circuit at every delta down to a denormal one with ag[0] = inf, and that
// pivot order and fill-in changed every aid after it. On the LTC1541 deck
// (without its .NODESET card) the aids then all failed; from the state
// before OPtran the OPtran retry converges.
TEST(OptranPsaCompare, AidsAfterAFailedOptranStartFromTheStateBeforeIt) {
    const auto path = write_deck("ltc1541", kLtc1541);
    Simulator sim;
    sim.set_pspice_compat(true);
    auto ckt = sim.load(path);
    ckt.options.no_throw = true;
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    ASSERT_FALSE(actual.status.warnings.empty());
    const std::string& stage = actual.status.warnings.front();
    if (stage == "op-transient (OPtran) used")
        GTEST_SKIP() << "the reference OPtran converged on this platform, so the "
                        "neospice-only aids were not reached";
    EXPECT_EQ(stage, "op-transient (continuation-seeded retry) used");
    // The point satisfies the deck's own elements.
    const double v_stim = actual.voltage("stim");
    const double v_out = actual.voltage("net_420");
    EXPECT_NEAR(v_stim, 5.0, 1e-9);
    EXPECT_NEAR(actual.current("vstim"), -(v_stim - v_out) / 1e3, 1e-9);
    std::filesystem::remove(path);
}
