// ngspice 47 comparisons for the November 2026 translation-audit findings
// (docs/device-migration-status.md): items that followed ngspice 42 or
// differed from both versions.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_lib.hpp"
#include <map>
#include <cmath>
#include <string>
#include <variant>

using namespace neospice;

namespace {

std::string circuit(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

class Ngspice47AuditTest : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    // Tight point-wise comparison: these fixtures use identical time grids.
    CompareResult transient(const std::string& name, Tolerance tol = {1e-5, 1e-9}) {
        const auto path = circuit(name);
        const auto expected = ngspice_.run_transient(path);
        auto ckt = sim_.load(path);
        const auto actual = sim_.run(ckt);
        EXPECT_TRUE(std::holds_alternative<TransientResult>(actual.analysis));
        return compare_transient(expected, std::get<TransientResult>(actual.analysis), tol);
    }
};

}  // namespace

// Item 1. ngspice 47 vsrcload.c: exactly five values give PW = 0, an explicit
// PW = 0 stays 0 (42 used CKTfinalTime for both), and the eighth value is the
// number of pulses. VSRCaccept schedules the corners.
TEST_F(Ngspice47AuditTest, VoltagePulseWidthRulesAndPulseCount) {
    const auto cmp = transient("pulse47_vsrc.cir");
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// Item 1. isrcload.c has the same parameter rules. ISRCaccept keeps the older
// corner rule (CKTbreak and SAMETIME with TIMETOL*PW); with PW = 0 it is exact.
TEST_F(Ngspice47AuditTest, CurrentPulseWidthRulesAndCornerSchedule) {
    const auto cmp = transient("pulse47_isrc.cir");
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// Item 2. ngspice 47 SFFM: TD, PHASEM and PHASEC, the MDI clamp to [0, FC/FM],
// the 5/T, 90 and 500/T defaults, and zero output until TD has passed.
TEST_F(Ngspice47AuditTest, SffmDelayPhasesAndModulationIndexClamp) {
    const auto cmp = transient("sffm47.cir");
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// Item 3. vsrc/isrc PWL `td=` and `r=` (vsrcpar.c, vsrcload.c, vsrcacct.c).
TEST_F(Ngspice47AuditTest, PwlRepeatAndDelayOnVoltageAndCurrentSources) {
    const auto cmp = transient("pwl47_repeat_delay.cir");
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

TEST_F(Ngspice47AuditTest, PwlRepeatMustMatchATimePointBeforeTheLast) {
    // vsrcpar.c returns E_PARMVAL for both cases.
    EXPECT_THROW(sim_.parse("x\nV1 a 0 PWL(0 0 1u 1) r=1u\nR1 a 0 1\n.tran 1n 1u\n.end\n"),
                 ParseError);
    EXPECT_THROW(sim_.parse("x\nI1 a 0 PWL(0 0 1u 1 2u 0) r=0.5u\nR1 a 0 1\n.tran 1n 1u\n.end\n"),
                 ParseError);
    // r < -0.5 disables repetition.
    EXPECT_NO_THROW(sim_.parse("x\nV1 a 0 PWL(0 0 1u 1) r=-1\nR1 a 0 1\n.tran 1n 1u\n.end\n"));
}

// The token after a source function's closing parenthesis was dropped, so a
// trailing `AC 1` (or `r=`/`td=`) was lost.
TEST_F(Ngspice47AuditTest, TokenAfterSourceFunctionIsParsed) {
    const auto path = circuit("source_after_paren_ac.cir");
    const auto expected = ngspice_.run_ac(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(actual.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(actual.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// Item 4. ngspice 47 resparam.c: |R| < RESMIN = 1e-12 becomes +/-RESMIN. The
// 42 rule turned 0 into 1 mOhm; neospice also kept values below RESMIN.
TEST_F(Ngspice47AuditTest, ZeroResistorBecomesResMin) {
    const auto path = circuit("resistor47_zero.cir");
    const auto expected = ngspice_.run_dc(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
    EXPECT_NEAR(actual.voltage("c"), 1e-9, 1e-18);
    // A resistor card without a value still gets restemp.c's 1 mOhm.
    auto model_only = sim_.parse("x\nI1 0 a 1\nR1 a 0 rmod\n.model rmod R\n.op\n.end\n");
    EXPECT_NEAR(sim_.run_dc(model_only).voltage("a"), 1e-3, 1e-12);
}

// Item 5. ngspice 47 b4v7.c has the instance parameter `dtemp` (stored, not
// used); `temp` is still not a BSIM4v7 instance parameter.
TEST_F(Ngspice47AuditTest, Bsim4v7AcceptsInstanceDtemp) {
    const auto path = circuit("bsim4v7_dtemp47.cir");
    const auto expected = ngspice_.run_dc(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
    EXPECT_GT(std::abs(actual.current("vd")), 1e-4);
    EXPECT_THROW(sim_.parse("x\nVD d 0 1\nM1 d d 0 0 nch W=1u L=0.1u temp=60\n"
                            ".model nch nmos level=14 version=4.7\n.op\n.end\n"),
                 ParseError);
}

// Item 6. ngspice 47 inpdomod.c selects the Z-card device by LEVEL only, for
// any NMF, PMF, NHFET or PHFET card. A type name the selected device does not
// know is an ignored flag, so the polarity stays N.
TEST_F(Ngspice47AuditTest, ZCardDeviceFollowsLevelOnly) {
    const auto path = circuit("zcard47_level_selection.cir");
    const auto expected = ngspice_.run_dc(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

TEST_F(Ngspice47AuditTest, ZCardMesaLevelsAreUnsupported) {
    for (const char* level : {"2", "3", "4"}) {
        SCOPED_TRACE(level);
        const std::string deck = std::string("x\nVD d 0 1\nZ1 d 0 0 MM\n.model MM nmf level=") +
                                 level + "\n.op\n.end\n";
        try {
            sim_.parse(deck);
            ADD_FAILURE() << "LEVEL " << level << " must not be simulated as another model";
        } catch (const ParseError& error) {
            EXPECT_NE(std::string(error.what()).find("MESA is not implemented"), std::string::npos)
                << error.what();
        }
    }
    EXPECT_THROW(sim_.parse("x\nVD d 0 1\nZ1 d 0 0 MM\n.model MM nhfet level=7\n.op\n.end\n"),
                 ParseError);
}

// Item 7. ngspice 47 hfetload.c, hfet2load.c and jfet2load.c evaluate the
// gate charges during a DC sweep (MODEDCTRANCURVE) but skip NIintegrate, so
// the curves are unchanged and the charges are set. The exact charge values
// also depend on the dctrcurv.c state rotation, which src/core/dc.cpp does
// not yet follow (see the disabled MES sweep-charge test), so only their
// presence and sign are compared here.
TEST_F(Ngspice47AuditTest, FetChargesAreEvaluatedInDcSweep) {
    const auto path = circuit("fet47_dc_sweep_charges.cir");
    const auto expected = ngspice_.run_dc_sweep(path);
    std::map<std::string, double> reference;
    {
        NgspiceLib lib;
        for (const char* dev : {"z1", "z2", "j3"}) {
            const auto info = lib.get_vec_info(std::string("@") + dev + "[qgs]");
            ASSERT_TRUE(info && info->v_length == 1 && info->v_realdata) << dev;
            reference[dev] = info->v_realdata[0];
            ASSERT_GT(std::fabs(reference[dev]), 1e-16) << dev;
        }
    }
    auto ckt = sim_.load(path);
    const auto actual = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(actual.analysis));
    for (const auto& dev : ckt.devices()) {
        std::string name = dev->name();
        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto it = reference.find(name);
        if (it == reference.end()) continue;
        const auto q = dev->query_param("qgs");
        ASSERT_TRUE(q.has_value()) << name;
        EXPECT_GT(std::fabs(*q), 1e-16) << name << ": charge not evaluated in the sweep";
        EXPECT_EQ(*q > 0, it->second > 0) << name << " " << *q << " vs " << it->second;
        reference.erase(it);
    }
    EXPECT_TRUE(reference.empty());
}

// Item 4. resnoise.c: thermal noise at the instance TEMP, or CKTtemp + DTEMP.
TEST_F(Ngspice47AuditTest, ResistorNoiseUsesInstanceTemperature) {
    const auto path = circuit("resistor47_noise_temp.cir");
    const auto expected = ngspice_.run_noise(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(actual.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(actual.analysis), {1e-6, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// Item 7. ngspice 47 dctran.c and optran.c raise the order from 1 to 2 only
// when maxord > 1, and never above 2, so cktterr.c's order-3 cbrt() branch is
// not reached by a transient. `.options maxord` was ignored.
TEST_F(Ngspice47AuditTest, MaxordOneKeepsBackwardEuler) {
    // The time grids agree point for point. The step times differ only by a
    // last-bit rounding drift (2.6e-23 s first, at point 23) that this
    // backward-Euler run carries to ~2.6e-7 V, so the check is the point
    // count and the absolute error. Without maxord neospice took 317 points
    // instead of 668 and was 1.3e-3 V off.
    const auto path = circuit("maxord1_47.cir");
    const auto expected = ngspice_.run_transient(path);
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(actual.time.size(), expected.time.size());
    const auto cmp = compare_transient(expected, actual, Tolerance{});
    ASSERT_FALSE(cmp.signals.empty());
    for (const auto& signal : cmp.signals)
        EXPECT_LT(signal.max_absolute_error, 1e-6) << signal.name;
    auto clamped = sim_.parse("x\nV1 a 0 1\nR1 a 0 1\n.options maxord=0\n.tran 1n 1u\n.end\n");
    EXPECT_EQ(clamped.options.maxord, 1);
    clamped = sim_.parse("x\nV1 a 0 1\nR1 a 0 1\n.options maxord=9\n.tran 1n 1u\n.end\n");
    EXPECT_EQ(clamped.options.maxord, 6);
}

// Item 7. ngspice 47 dctran.c (lines 317, 452, 911) and optran.c (487) clear
// CKTag[0] and CKTag[1] so a later analysis on the same circuit does not see
// the last transient step's integration coefficients. No ngspice output
// exposes CKTag, so this checks the state directly.
TEST_F(Ngspice47AuditTest, TransientClearsIntegrationCoefficients) {
    auto ckt = sim_.parse("x\nV1 in 0 PULSE(0 1 1n 1n 1n 5n 10n)\nR1 in a 1k\nC1 a 0 1p\n"
                          ".tran 0.1n 20n\n.end\n");
    const auto result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(result.analysis));
    EXPECT_EQ(ckt.integrator_ctx.ag[0], 0.0);
    EXPECT_EQ(ckt.integrator_ctx.ag[1], 0.0);
}

// Item 7. The pinned ngspice 47 build has no PREDICTOR (config.h), so
// cktsopt.c ignores `.options newtrunc` with a warning.
TEST_F(Ngspice47AuditTest, NewtruncIsIgnored) {
    const auto cmp = transient("newtrunc_ignored47.cir");
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
    EXPECT_FALSE(sim_.load(circuit("newtrunc_ignored47.cir")).options.newtrunc);
}

// Item 7. ngspice 47 jfet2par.c stores DTEMP in JFET2dtemp (42 wrote it into
// JFET2temp), and TEMP, DTEMP and OFF reach the device through JFET2pTable.
TEST_F(Ngspice47AuditTest, Jfet2InstanceTempDtempAndOff) {
    const auto path = circuit("jfet2_47_instance_temp.cir");
    const auto expected = ngspice_.run_dc(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}
