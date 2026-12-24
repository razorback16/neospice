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

// Every reference stage fails on this deck for a structural reason, not
// by rounding. KCL at x is x^3 - 2x + 2 = 0 (I1 2 A, R1 1 ohm, G1 x^3 - 3x).
// Newton from x = 0 cycles exactly between 0 and 1, both gmin methods fail,
// and source stepping meets the fold of x^3 - 2x + 2s = 0 near s = 0.54. No
// capacitor touches x, so every OPtran delta repeats a failing Newton down to
// a denormal delta (47 fails here in every order of the deck's lines). The RC
// network is linear and independent of x. Its floating capacitors enter
// OPtran's factorizations with ag[0] up to inf, which changes the fill-ins:
// without the restore below, its voltages differ in the last bits.
const char* kNoReferenceStage = R"(cubic with a newton cycle
I1 x 0 DC 2
R1 x 0 1
G1 x 0 POLY(1) x 0 0 -3 0 1
V1 a 0 DC 1
RA a b 3
RB b c 7
RC c d 11
RD d 0 13
RE b d 17
RF d e 5
RG e 0 19
RH c e 23
C1 b c 1n
C2 c d 2n
C3 d e 3n
C4 b e 4n
C5 a c 5n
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
// stepping, pseudo-transient, an OPtran retry, ...), deliberate post-47
// exceptions. They must start from the state the reference stages left
// before OPtran. A failed OPtran restores the solution and the device
// states; ckt_op restores the solver and the integrator coefficients. The
// matrix otherwise keeps the fill-ins of OPtran's factorizations, and the
// fresh ordering of the next aid starts from that structure. With OPtran
// deselected the aids start from the same state, so both runs must give
// bit-identical results. On this deck 47 has no operating point, and gain
// stepping (G1 from 0, where x = -2) reaches the root x = -1.769292.
TEST(OptranPsaCompare, AidsAfterAFailedOptranStartFromTheStateBeforeIt) {
    psa_configuration();
    const auto path = write_deck("no_reference_stage", kNoReferenceStage);
    NgspiceRunner ngspice;
    ngspice.load(path);
    try {
        ngspice.command("op");
    } catch (const std::exception&) {
        // The failed operating point may also fail the command.
    }
    const auto ng_diag = ngspice.diagnostics();
    ASSERT_TRUE(has(ng_diag, "source stepping failed")) << ng_diag;
    ASSERT_TRUE(has(ng_diag, "Transient op failed, timestep too small")) << ng_diag;
    ASSERT_TRUE(has(ng_diag, "operating point could not be simulated")) << ng_diag;

    auto run = [&](bool optran) {
        Simulator sim;
        sim.set_pspice_compat(true);
        auto ckt = sim.load(path);
        ckt.options.no_throw = true;
        ckt.options.optran = optran;
        return sim.run_dc(ckt);
    };
    const auto after_optran = run(true);
    const auto without_optran = run(false);
    ASSERT_TRUE(after_optran.status.converged);
    ASSERT_FALSE(after_optran.status.warnings.empty());
    EXPECT_EQ(after_optran.status.warnings.front(), "gain stepping used");
    // The root to the Newton convergence test (reltol * |x| + vntol).
    EXPECT_NEAR(after_optran.voltage("x"), -1.7692923542386314, 1e-3 * 1.77 + 1e-6);

    ASSERT_TRUE(without_optran.status.converged);
    EXPECT_EQ(after_optran.status.warnings, without_optran.status.warnings);
    EXPECT_EQ(after_optran.status.iterations, without_optran.status.iterations);
    ASSERT_EQ(after_optran.node_voltages.size(), without_optran.node_voltages.size());
    for (const auto& [name, value] : after_optran.node_voltages) {
        SCOPED_TRACE(name);
        EXPECT_EQ(value, without_optran.voltage(name));
    }
    ASSERT_EQ(after_optran.branch_currents.size(), without_optran.branch_currents.size());
    for (const auto& [name, value] : after_optran.branch_currents) {
        SCOPED_TRACE(name);
        EXPECT_EQ(value, without_optran.current(name));
    }
    std::filesystem::remove(path);
}
