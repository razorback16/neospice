// The CKTop operating-point policy against ngspice 47.
//
// ngspice 47 CKTop (spicelib/analysis/cktop.c:25-110) runs one NIiter
// unless .options noopiter is set, then gmin stepping when gminsteps >= 1
// (1: dynamic_gmin and then new_gmin, or dynamic_gmin alone when the dyngmin
// variable is set; above 1: spice3_gmin), then source stepping when
// srcsteps >= 1 (1: gillespie_src; above 1: spice3_src), then OPtran, which
// returns at once when the 'optran' command has deselected it.  gminfactor
// is CKTgminFactor in the gmin stepping methods.  gillespie_src starts its
// zero-source gmin steps from CKTgshunt when that is positive.  The .op
// (dcop.c), the transient operating point (dctran.c:237), .tf (tfanal.c:44)
// and .pz (pzan.c:41) all call this one CKTop.
//
// Each stage leaves an unconditional note on the 47 side ("Dynamic gmin
// stepping completed", "Source stepping completed", ...), and neospice
// records the stage in its status, so each test checks which stage gave
// the operating point on both sides as well as the solution.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <algorithm>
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
                     ("neospice_cktop_policy_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = dir / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

bool has(const std::string& text, const char* marker) {
    return text.find(marker) != std::string::npos;
}

// The CKTop stage that produced the 47 operating point, from its notes.
std::string ngspice_stage(const std::string& diag) {
    if (has(diag, "Transient op finished successfully")) return "optran";
    if (has(diag, "Source stepping completed")) return "gillespie source";
    // spice3_src reports completion only under ngdebug.
    if (has(diag, "Starting source stepping") && !has(diag, "source stepping failed"))
        return "spice3 source";
    if (has(diag, "spice3 gmin stepping completed")) return "spice3 gmin";
    if (has(diag, "True gmin stepping completed")) return "true gmin";
    if (has(diag, "Dynamic gmin stepping completed")) return "dynamic gmin";
    if (has(diag, "operating point could not be simulated")) return "failed";
    return "direct";
}

// The same stage as neospice records it.
std::string neospice_stage(const SimStatus& status) {
    if (!status.converged) return "failed";
    for (const auto& w : status.warnings) {
        if (w == "op-transient (OPtran) used") return "optran";
        if (w == "source stepping used") return "gillespie source";
        if (w == "spice3 source stepping used") return "spice3 source";
        if (w == "spice3 gmin stepping used") return "spice3 gmin";
        if (w == "true gmin stepping used") return "true gmin";
        if (w == "dynamic gmin stepping used") return "dynamic gmin";
    }
    if (!status.warnings.empty()) return "neospice-only: " + status.warnings.front();
    return "direct";
}

// A diode-biased BJT stage: every CKTop stage reaches the same point.
const char* kStage = R"(cktop policy
V1 in 0 5
R1 in a 1k
D1 a b dmod
R2 b 0 2k
Q1 c b 0 qmod
Rc in c 4.7k
C1 c 0 1p
.model dmod d is=1e-14 rs=10
.model qmod npn bf=100 is=1e-15
)";

// Node f is reached only through capacitors, so the DC matrix is singular
// unless a stepping stage leaves CKTgshunt on the diagonal.
const char* kFloating = R"(floating node
V1 in 0 1
R1 in a 1k
R2 a 0 1k
C1 a f 1p
C2 f 0 1p
)";

std::string deck(const char* body, const std::string& options, const std::string& analysis) {
    std::string text = body;
    if (!options.empty()) text += ".options " + options + "\n";
    return text + analysis + "\n.end\n";
}

void expect_op_stage(const char* body, const std::string& options, const std::string& stage) {
    SCOPED_TRACE(".options " + options);
    const auto path = write_deck("op", deck(body, options, ".op"));
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    const auto ng_diag = ngspice.diagnostics();
    EXPECT_EQ(ngspice_stage(ng_diag), stage) << ng_diag;

    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    EXPECT_EQ(neospice_stage(actual.status), stage);
    const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

} // namespace

TEST(CktopPolicyCompare, DefaultOperatingPointIsDirectNewton) {
    expect_op_stage(kStage, "", "direct");
}

TEST(CktopPolicyCompare, NoopiterGoesDirectlyToGminStepping) {
    expect_op_stage(kStage, "noopiter", "dynamic gmin");
    expect_op_stage(kStage, "noopiter dyngmin", "dynamic gmin");
    expect_op_stage(kStage, "noopiter gminfactor=3", "dynamic gmin");
}

TEST(CktopPolicyCompare, GminstepsAboveOneRunSpice3Gmin) {
    expect_op_stage(kStage, "noopiter gminsteps=3", "spice3 gmin");
    expect_op_stage(kStage, "noopiter gminsteps=3 gminfactor=100", "spice3 gmin");
}

TEST(CktopPolicyCompare, GminstepsZeroSkipsToSourceStepping) {
    expect_op_stage(kStage, "noopiter gminsteps=0", "gillespie source");
    expect_op_stage(kStage, "noopiter gminsteps=0 srcsteps=4", "spice3 source");
}

TEST(CktopPolicyCompare, NoSteppingLeavesOptran) {
    expect_op_stage(kStage, "noopiter gminsteps=0 srcsteps=0", "optran");
}

// With 0 < gshunt < gmin the singular direct NIiter fails and dynamic gmin
// ends on CKTgshunt; gillespie_src starts its zero-source steps from
// CKTgshunt and steps the sources with CKTgshunt on the diagonal.
TEST(CktopPolicyCompare, GshuntBelowGminIsTheStepDiagonal) {
    expect_op_stage(kFloating, "gshunt=1e-13", "dynamic gmin");
    expect_op_stage(kFloating, "gshunt=1e-13 noopiter gminsteps=0", "gillespie source");
}

// The transient operating point is the same CKTop, from MODETRANOP.  NIiter
// floors itl1=5 at 100 iterations there too, so the first NIiter converges.
TEST(CktopPolicyCompare, TransientOperatingPointUsesTheSameSequence) {
    for (const auto& [options, stage] :
         std::vector<std::pair<std::string, std::string>>{
             {"itl1=5", "direct"},
             {"noopiter", "dynamic gmin"},
             {"noopiter gminsteps=0", "gillespie source"},
             {"noopiter gminsteps=3", "spice3 gmin"}}) {
        SCOPED_TRACE(".options " + options);
        const auto path = write_deck("tran", deck(kStage, options, ".tran 1n 20n"));
        NgspiceRunner ngspice;
        const auto expected = ngspice.run_transient(path);
        const auto ng_diag = ngspice.diagnostics();
        EXPECT_EQ(ngspice_stage(ng_diag), stage) << ng_diag;
        ASSERT_FALSE(expected.time.empty()) << ng_diag;

        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        EXPECT_EQ(neospice_stage(actual.status), stage);
        EXPECT_EQ(actual.time.size(), expected.time.size());
        const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }
}

// .tf takes its operating point from one CKTop call.
TEST(CktopPolicyCompare, TransferFunctionUsesTheSameSequence) {
    for (const auto& [options, stage] :
         std::vector<std::pair<std::string, std::string>>{
             {"", "direct"},
             {"noopiter", "dynamic gmin"},
             {"noopiter gminsteps=0", "gillespie source"},
             {"noopiter gminsteps=0 srcsteps=4", "spice3 source"}}) {
        SCOPED_TRACE(".options " + options);
        const auto path = write_deck("tf", deck(kStage, options, ".tf v(c) V1"));
        NgspiceRunner ngspice;
        ngspice.load(path);
        ngspice.command("run");
        const auto ng_diag = ngspice.diagnostics();
        EXPECT_EQ(ngspice_stage(ng_diag), stage) << ng_diag;
        const auto expected = ngspice.read_last_values("tf");

        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TFResult>(run.analysis));
        const auto& actual = std::get<TFResult>(run.analysis);
        EXPECT_EQ(neospice_stage(actual.status), stage);
        ASSERT_TRUE(expected.count("transfer_function")) << ng_diag;
        ASSERT_TRUE(expected.count("output_impedance_at_v(c)")) << ng_diag;
        ASSERT_TRUE(expected.count("v1#input_impedance")) << ng_diag;
        const auto rel = [](double a, double b) {
            return std::abs(a - b) / std::max(std::abs(b), 1e-30);
        };
        EXPECT_LT(rel(actual.transfer_function, expected.at("transfer_function")), 1e-6);
        EXPECT_LT(rel(actual.output_impedance, expected.at("output_impedance_at_v(c)")), 1e-6);
        EXPECT_LT(rel(actual.input_impedance, expected.at("v1#input_impedance")), 1e-6);
    }
}

// .pz takes its operating point from one CKTop call.
TEST(CktopPolicyCompare, PoleZeroUsesTheSameSequence) {
    for (const auto& [options, stage] :
         std::vector<std::pair<std::string, std::string>>{
             {"noopiter", "dynamic gmin"},
             {"noopiter gminsteps=0", "gillespie source"},
             {"noopiter gminsteps=3", "spice3 gmin"}}) {
        SCOPED_TRACE(".options " + options);
        const auto path = write_deck("pz", deck(kStage, options, ".pz b 0 c 0 vol pol"));
        NgspiceRunner ngspice;
        ngspice.load(path);
        ngspice.command("run");
        const auto ng_diag = ngspice.diagnostics();
        EXPECT_EQ(ngspice_stage(ng_diag), stage) << ng_diag;

        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<PZResult>(run.analysis));
        EXPECT_EQ(neospice_stage(std::get<PZResult>(run.analysis).status), stage);
    }
}

// 'optran 0 0 0 0 1u 0' sets noopiter, gminsteps=0, srcsteps=0 and
// deselects OPtran, so 47 has no stage left and reports that the operating
// point could not be simulated.  neospice runs the same empty reference
// sequence; only its post-47 aids, a recorded exception, then find a point.
TEST(CktopPolicyCompare, DeselectedOptranLeavesNoReferenceStage) {
    const auto path = write_deck("optran_off", deck(kStage, "", ".op"));
    NgspiceRunner ngspice;
    ngspice.load(path);
    struct RestoreOptran {
        NgspiceRunner& ng;
        ~RestoreOptran() {
            try { ng.command("optran 1 1 1 100n 10u 0"); } catch (...) {}
        }
    } restore{ngspice};
    ngspice.command("optran 0 0 0 0 1u 0");
    try {
        ngspice.command("op");
    } catch (const std::exception&) {
        // The failed operating point may also fail the command.
    }
    const auto ng_diag = ngspice.diagnostics();
    EXPECT_EQ(ngspice_stage(ng_diag), "failed") << ng_diag;
    EXPECT_FALSE(has(ng_diag, "Starting dynamic gmin stepping")) << ng_diag;
    EXPECT_FALSE(has(ng_diag, "Starting source stepping")) << ng_diag;
    EXPECT_FALSE(has(ng_diag, "Transient op started")) << ng_diag;

    Simulator sim;
    auto ckt = sim.load(path);
    ckt.options.noopiter = true;
    ckt.options.gminsteps = 0;
    ckt.options.srcsteps = 0;
    ckt.options.optran = false;
    ckt.options.no_throw = true;
    const auto actual = sim.run_dc(ckt);
    const auto stage = neospice_stage(actual.status);
    EXPECT_TRUE(stage == "failed" || stage.rfind("neospice-only: ", 0) == 0) << stage;
}

// OPtran (optran.c) keeps its time in the local optime and never sets
// CKTtime, which CKTdoJob leaves at 0 for .op. Every OPtran step therefore
// evaluates source waveforms, B-source TIME and the T-line delay history at
// time 0: the PULSE below stays at V1 although its edge is at 1u inside the
// 10u OPtran run, B1 stays at 1 V, and the T line's far end keeps its
// initial value instead of the 0.5 V that crosses it after TD = 1u.
// neospice advanced all three to the OPtran time. With noopiter,
// gminsteps=0 and srcsteps=0, OPtran is the only CKTop stage.
TEST(CktopPolicyCompare, OptranEvaluatesTimeDependentElementsAtCkttime) {
    const char* kPulse = R"(optran pulse source
V1 in 0 PULSE(0 1 1u 1n 1n 1 2)
R1 in out 1k
R2 out 0 1k
C1 out 0 1p
)";
    const char* kBsource = R"(optran b source time
B1 a 0 V={1+time*1e5}
R1 a b 1k
R2 b 0 1k
)";
    for (const char* body : {kPulse, kBsource}) {
        SCOPED_TRACE(body);
        expect_op_stage(body, "noopiter gminsteps=0 srcsteps=0", "optran");
    }

    // The T line's internal nodes and branches are named differently on the
    // two sides, so only the circuit nodes are compared.
    const auto path = write_deck("optran_line", deck(R"(optran transmission line
V1 in 0 1
R1 in a 50
T1 a 0 b 0 Z0=50 TD=1u
R2 b 0 50
)", "noopiter gminsteps=0 srcsteps=0", ".op"));
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    const auto ng_diag = ngspice.diagnostics();
    EXPECT_EQ(ngspice_stage(ng_diag), "optran") << ng_diag;
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    EXPECT_EQ(neospice_stage(actual.status), "optran");
    for (const char* node : {"in", "a", "b"}) {
        SCOPED_TRACE(node);
        EXPECT_NEAR(actual.voltage(node), expected.voltage(node), 1e-9);
    }
    EXPECT_NEAR(expected.voltage("b"), 0.0, 1e-9);
}

// CKTdiagGmin, the conductance NIiter adds to every diagonal at SMPluFac and
// SMPreorder (niiter.c:122,156,173), is 0 at circuit creation (cktinit.c:77)
// and changes only where a CKTop stage sets it: dynamic_gmin and spice3_gmin
// leave CKTgshunt (cktop.c:252,324), gillespie_src leaves CKTgmin once its
// zero-source point has converged (cktop.c:643).  Nothing resets it between
// analyses; CKTdoJob resets CKTgmin only (cktdojob.c:72).  A direct operating
// point therefore leaves .options gshunt without effect on the transient,
// and a stage that set it carries it into the analyses that follow.
namespace {

// R2 sinks 0.1 mS from out; gshunt=1e-3 on the diagonal would add 1 mS.
const char* kShuntRc = R"(gshunt diagonal
V1 in 0 pulse(0 1 1u 1u 1u 1 2)
R1 in out 1k
C1 out 0 1u
R2 out 0 10k
)";

// As kShuntRc, and node f reaches the circuit only through capacitors, so
// the .op needs a stepping stage that leaves CKTgshunt on the diagonal.
const char* kShuntRcFloating = R"(gshunt diagonal floating
V1 in 0 pulse(0 1 1u 1u 1u 1 2)
R1 in out 1k
C1 out 0 1u
R2 out 0 10k
C2 out f 1n
C3 f 0 1n
)";

void expect_tran_matches(const char* body, const std::string& options,
                         const std::string& analyses, const std::string& stage) {
    SCOPED_TRACE(".options " + options + " / " + analyses);
    const auto path = write_deck("gshunt", deck(body, options, analyses));
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    const auto ng_diag = ngspice.diagnostics();
    ASSERT_FALSE(expected.time.empty()) << ng_diag;
    if (!stage.empty()) EXPECT_EQ(ngspice_stage(ng_diag), stage) << ng_diag;

    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    if (!stage.empty()) EXPECT_EQ(neospice_stage(actual.status), stage);
    EXPECT_EQ(actual.time.size(), expected.time.size());
    const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

} // namespace

TEST(CktopPolicyCompare, GshuntStaysOffTheDiagonalAfterADirectOperatingPoint) {
    expect_tran_matches(kShuntRc, "gshunt=1e-3", ".tran 10u 2m", "direct");
    expect_tran_matches(kShuntRc, "gshunt=1e-3 gminsteps=3", ".tran 10u 2m", "direct");
}

TEST(CktopPolicyCompare, GshuntFollowsTheStageThatGaveTheOperatingPoint) {
    expect_tran_matches(kShuntRc, "gshunt=1e-3 noopiter", ".tran 10u 2m", "dynamic gmin");
    expect_tran_matches(kShuntRc, "gshunt=1e-3 noopiter gminsteps=3", ".tran 10u 2m",
                        "spice3 gmin");
    expect_tran_matches(kShuntRc, "gshunt=1e-3 noopiter gminsteps=0", ".tran 10u 2m",
                        "gillespie source");
    expect_tran_matches(kShuntRc, "gshunt=1e-3 noopiter gminsteps=0 srcsteps=3",
                        ".tran 10u 2m", "spice3 source");
}

// The transient operating point under UIC is one NIiter that only loads
// (niiter.c:40-46), so it leaves CKTdiagGmin where the earlier analyses left
// it: 0 alone, CKTgshunt after an .op that needed dynamic gmin stepping.
TEST(CktopPolicyCompare, GshuntDiagonalPersistsAcrossAnalyses) {
    expect_tran_matches(kShuntRc, "gshunt=1e-3", ".op\n.tran 10u 2m", "");
    expect_tran_matches(kShuntRcFloating, "gshunt=1e-3", ".tran 10u 2m uic", "");
    expect_tran_matches(kShuntRcFloating, "gshunt=1e-3", ".op\n.tran 10u 2m uic", "");
}
