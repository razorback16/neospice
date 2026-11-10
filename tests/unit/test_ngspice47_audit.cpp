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

// Root cause device_model-recon-11. ngspice 47 applies a capacitor's or an
// inductor's m once: captemp.c leaves CAPcapac per device and capload.c and
// capacld.c multiply the stamp by CAPm; indload.c and indacld.c use
// INDinduct / INDm. neospice multiplied the capacitor's companion stamp by m
// a second time (m^2 * C) and divided the inductor's transient inductance by
// m a second time (L / m^2). The fixture's L1 (4m, m=4) and C1 (0.5n, m=2)
// therefore resonated at a different frequency than ngspice's 1m and 1n.
TEST_F(Ngspice47AuditTest, CapacitorAndInductorMultiplicityInTransient) {
    const auto cmp = transient("multiplicity47_cl_tran.cir");
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// The charge state is CAPcapac * IC per device and the flux state is
// INDinduct / INDm * IC (capload.c, indload.c), so the UIC start also uses m
// once.
TEST_F(Ngspice47AuditTest, CapacitorAndInductorMultiplicityWithUic) {
    const auto cmp = transient("multiplicity47_cl_tran_uic.cir");
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

TEST_F(Ngspice47AuditTest, CapacitorAndInductorMultiplicityInAc) {
    const auto path = circuit("multiplicity47_cl_ac.cir");
    const auto expected = ngspice_.run_ac(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(actual.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(actual.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;

    // m devices in parallel equal one device with m, and m inductors in
    // parallel equal L / m. The C and L values also report the m total.
    auto parallel = sim_.parse(
        "x\nV1 in 0 DC 0 AC 1\nR1 in n1 100\nL1a n1 n2 4m\nL1b n1 n2 4m\nL1c n1 n2 4m\n"
        "L1d n1 n2 4m\nC1a n2 0 0.5n\nC1b n2 0 0.5n\nR3 in n3 1k\nC3a n3 0 1n\n"
        "C3b n3 0 1n\nC3c n3 0 1n\n.ac dec 20 1k 100meg\n.end\n");
    const auto run = sim_.run(parallel);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto& lumped = std::get<ACResult>(actual.analysis);
    const auto& split = std::get<ACResult>(run.analysis);
    ASSERT_EQ(lumped.frequency.size(), split.frequency.size());
    for (const char* node : {"n2", "n3"}) {
        const auto& a = lumped.voltage(node);
        const auto& b = split.voltage(node);
        for (size_t i = 0; i < a.size(); ++i)
            EXPECT_NEAR(std::abs(a[i] - b[i]), 0.0, 1e-9 * std::abs(b[i])) << node << " " << i;
    }
    EXPECT_NEAR(*ckt.device_info("C1").value, 1e-9, 1e-24);
    EXPECT_NEAR(*ckt.device_info("C3").value, 3e-9, 1e-24);
}

// hsmhv2noi.c: the drain and source resistance noise is 4kT times
// HSMHV2drainConductance and HSMHV2sourceConductance, which hsmhv2eval.c
// already sets to Mfactor / R. neospice multiplied them by M again.
TEST_F(Ngspice47AuditTest, HisimHvResistanceNoiseUsesMultiplicityOnce) {
    const auto path = circuit("multiplicity47_hisimhv_rdrs_noise.cir");
    const auto expected = ngspice_.run_noise(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(actual.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(actual.analysis), {1e-6, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// TRAN-1 / TRAN-10. ngspice 47 traninit.c sets CKTmaxStep to TMAX when it is
// given, otherwise to TSTEP when TSTEP < (TSTOP-TSTART)/50 and the front-end
// variable nostepsizelimit is unset, otherwise to (TSTOP-TSTART)/50. It then
// sets CKTdelmin = 1e-11*CKTmaxStep. dctran.c:161-164 uses `.options minbreak`
// for CKTminBreak and 10*delmin only when it is zero. neospice dropped TMAX,
// minbreak and nostepsizelimit and ignored TSTART, using min(TSTEP, TSTOP/50).
// Each fixture's accepted time grid then differed from 47's (point counts
// 97, 1037, 11, 1037 and 1073 instead of 237, 79, 51, 99 and 1023).
namespace {

void expect_same_time_grid(NgspiceRunner& ngspice, Simulator& sim, const std::string& name) {
    const auto path = circuit(name);
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    ASSERT_EQ(actual.time.size(), expected.time.size()) << name;
    const double tstop = expected.time.back();
    for (size_t i = 0; i < expected.time.size(); ++i)
        ASSERT_NEAR(actual.time[i], expected.time[i], 1e-12 * tstop) << name << " point " << i;
    const auto cmp = compare_transient(expected, actual, {1e-5, 1e-9});
    ASSERT_FALSE(cmp.signals.empty());
    EXPECT_TRUE(cmp.passed) << name << " " << cmp.worst_signal << " " << cmp.worst_error;
}

}  // namespace

TEST_F(Ngspice47AuditTest, TranMaxStepPrecedenceFollowsTraninit) {
    // TMAX wins whether it is below or above TSTEP and (TSTOP-TSTART)/50.
    EXPECT_DOUBLE_EQ(transient_max_step(100e-6, 1e-3, 0, 5e-6, false), 5e-6);
    EXPECT_DOUBLE_EQ(transient_max_step(1e-6, 1e-3, 0, 100e-6, false), 100e-6);
    EXPECT_DOUBLE_EQ(transient_max_step(1e-6, 1e-3, 0, 100e-6, true), 100e-6);
    // Without TMAX: TSTEP when it is below (TSTOP-TSTART)/50 ...
    EXPECT_DOUBLE_EQ(transient_max_step(1e-6, 1e-3, 0, 0, false), 1e-6);
    // ... (TSTOP-TSTART)/50 under nostepsizelimit or for a larger TSTEP.
    EXPECT_DOUBLE_EQ(transient_max_step(1e-6, 1e-3, 0, 0, true), 1e-3 / 50.0);
    EXPECT_DOUBLE_EQ(transient_max_step(10e-6, 1e-3, 0.9e-3, 0, false),
                     (1e-3 - 0.9e-3) / 50.0);

    auto ckt = sim_.load(circuit("tran47_minbreak.cir"));
    EXPECT_DOUBLE_EQ(ckt.options.minbreak, 20e-9);
    EXPECT_FALSE(ckt.options.nostepsizelimit);
    ckt = sim_.load(circuit("tran47_nostepsizelimit.cir"));
    EXPECT_TRUE(ckt.options.nostepsizelimit);
    // cp_getvar(..., CP_BOOL, ...) is false for a numeric variable.
    ckt = sim_.parse("x\nV1 a 0 1\nR1 a 0 1\n.options nostepsizelimit=1\n.tran 1u 1m\n.end\n");
    EXPECT_FALSE(ckt.options.nostepsizelimit);
}

TEST_F(Ngspice47AuditTest, TranTmaxBelowTstopOver50) {
    expect_same_time_grid(ngspice_, sim_, "tran47_tmax_below.cir");
}

TEST_F(Ngspice47AuditTest, TranTmaxAboveTstopOver50) {
    expect_same_time_grid(ngspice_, sim_, "tran47_tmax_above.cir");
}

TEST_F(Ngspice47AuditTest, TranNonzeroTstartLimitsStep) {
    expect_same_time_grid(ngspice_, sim_, "tran47_tstart.cir");
}

TEST_F(Ngspice47AuditTest, TranNostepsizelimitOption) {
    expect_same_time_grid(ngspice_, sim_, "tran47_nostepsizelimit.cir");
}

TEST_F(Ngspice47AuditTest, TranMinbreakOption) {
    expect_same_time_grid(ngspice_, sim_, "tran47_minbreak.cir");
}
