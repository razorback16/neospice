// The analyses of one deck against ngspice 47 batch mode.
//
// ngspice 47 runs every analysis card of a deck as one CKTdoJob
// (cktdojob.c:177-205). The jobs run by analysis type, in analInfo[] order
// (analysis.c:36): AC, DC transfer, OP, TRAN, PZ, TF, DISTO, NOISE, SENS.
// CKTnewAnal puts each new job at the head of the task's list
// (cktnewan.c:33-35), so jobs of one type run from the last card to the
// first. Each analysis writes its plot to the rawfile when it runs.
//
// State carries from one analysis to the next:
// - CKTdiagGmin. Only a CKTop stage changes it.
// - CKTrhsOld. NIreinit zeros it once per job. CKTic zeros only CKTrhs
//   (cktic.c:22-24), so each operating point starts from the vector the
//   analysis before it left:
//   - .op and .tf: the operating point.
//   - DC transfer: the last point.
//   - TRAN: the last accepted point.
//   - AC: the real part of the last frequency's solution, because NIacIter
//     swaps the solution into CKTrhsOld (niaciter.c:108).
//   - PZ: zeros, from the NIreinit in CKTpzSetup (cktpzset.c:153).
//
// The bistable deck below has two stable states and a metastable point at
// 2.5 V. Its B sources read CKTrhsOld in the first Newton iteration
// (asrcload.c:78), so the start vector decides which state an operating
// point reaches.
//
// The reference is the ngspice 47 shared library for values, and the
// ngspice 47 CLI (-b -r) for the rawfile plot sequence.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_lib.hpp"
#include "framework/ngspice_runner.hpp"
#include "output/raw_writer.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

std::filesystem::path deck_dir() {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_analysis_order_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    return dir;
}

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    const auto path = deck_dir() / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

std::string run_cli(const std::string& args) {
    const std::string cmd = "ngspice " + args + " 2>&1";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    std::string out;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) out += buffer;
    pclose(pipe);
    return out;
}

// (Plotname, No. Points) of every plot in a rawfile, in file order.
std::vector<std::pair<std::string, int>> raw_plots(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    std::vector<std::pair<std::string, int>> plots;
    static const std::regex header(R"(Plotname: ([^\n]*)\n(?:[^\n]*\n)*?No\. Points: *([0-9]+))");
    for (auto it = std::sregex_iterator(text.begin(), text.end(), header);
         it != std::sregex_iterator(); ++it)
        plots.emplace_back((*it)[1].str(), std::stoi((*it)[2].str()));
    return plots;
}

// The newest result of one type that a neospice run produced.
template <typename Result>
const Result* newest(const SimulationResult& run) {
    if (const auto* r = std::get_if<Result>(&run.analysis)) return r;
    for (auto it = run.earlier_analyses.rbegin(); it != run.earlier_analyses.rend(); ++it)
        if (const auto* r = std::get_if<Result>(&*it)) return r;
    return nullptr;
}

const char* kBistable = R"(bistable
Vin in 0 dc 0 ac 1 pwl(0 0 10u 5 20u 5 30u 0)
B1 a 0 V=2.5-2.5*tanh(V(b)+V(in)-2.5)
B2 b 0 V=2.5-2.5*tanh(V(a)-2.5)
R1 a 0 1k
R2 b 0 1k
C1 a 0 1n
C2 b 0 1n
)";

std::string bistable(const std::string& analyses) {
    return std::string(kBistable) + analyses + "\n.end\n";
}

// The .op of `analyses` matches ngspice 47 and reaches `state_b` at v(b).
void expect_op_matches(const std::string& name, const std::string& analyses, double state_b) {
    SCOPED_TRACE(analyses);
    const auto path = write_deck(name, bistable(analyses));
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.node_voltages.count("v(b)")) << ngspice.diagnostics();
    EXPECT_NEAR(expected.node_voltages.at("v(b)"), state_b, 1e-3);

    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    const auto* actual = newest<DCResult>(run);
    ASSERT_NE(actual, nullptr);
    const auto cmp = compare_dc(expected, *actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

// The .tf of `analyses` matches ngspice 47.
void expect_tf_matches(const std::string& name, const std::string& analyses,
                       double expected_gain) {
    SCOPED_TRACE(analyses);
    const auto path = write_deck(name, bistable(analyses));
    NgspiceRunner ngspice;
    ngspice.load(path);
    ngspice.command("run");
    const auto expected = ngspice.read_last_values("tf");
    ASSERT_TRUE(expected.count("transfer_function")) << ngspice.diagnostics();
    EXPECT_NEAR(expected.at("transfer_function"), expected_gain,
                1e-3 * std::abs(expected_gain));

    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    const auto* actual = newest<TFResult>(run);
    ASSERT_NE(actual, nullptr);
    const double want = expected.at("transfer_function");
    EXPECT_LT(std::abs(actual->transfer_function - want), 1e-6 * std::abs(want))
        << "neospice " << actual->transfer_function << ", ngspice 47 " << want;
}

} // namespace

// Five analyses listed against analInfo[] order, two of them of one type.
// neospice writes one plot per analysis in 47's run order with 47's point
// counts. SIN has no breakpoint state (vsrcacct.c:155), so the two
// transients are independent of each other.
TEST(AnalysisOrderCompare, PlotsFollowTheReferenceJobOrder) {
    const auto path = write_deck("order", R"(analysis order
V1 in 0 dc 1 ac 1 sin(0 1 10k)
R1 in out 1k
C1 out 0 1u
R2 out 0 10k
.options gshunt=1e-3 noopiter
.tran 20u 200u
.tran 1u 100u
.ac dec 2 1 1k
.op
.dc V1 0 1 0.5
.end
)");
    ASSERT_NE(run_cli("-v").find("ngspice-47"), std::string::npos)
        << "the ngspice on PATH must be the pinned ngspice 47 CLI";
    const std::string ng_raw = path + ".ng.raw";
    run_cli("-b " + path + " -r " + ng_raw);
    const auto expected = raw_plots(ng_raw);
    const std::vector<std::string> plotnames_47{
        "AC Analysis", "DC transfer characteristic", "Operating Point",
        "Transient Analysis", "Transient Analysis"};
    ASSERT_EQ(expected.size(), plotnames_47.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
        EXPECT_EQ(expected[i].first, plotnames_47[i]);

    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    const std::string neo_raw = path + ".neo.raw";
    write_raw(neo_raw, run, ckt.title);
    EXPECT_EQ(raw_plots(neo_raw), expected);

    // The transient that runs last is the first card, .tran 20u 200u.
    NgspiceRunner ngspice;
    const auto tran = ngspice.run_transient(path);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(actual.time.size(), tran.time.size());
    const auto cmp = compare_transient(tran, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// The .op runs after the DC sweep and starts from its last point
// (Vin = 5 V), so it keeps that stable state. Alone it finds 2.5 V.
TEST(AnalysisOrderCompare, OperatingPointStartsWhereTheDcSweepEnded) {
    expect_op_matches("dc_op", ".op", 2.5);
    expect_op_matches("dc_op", ".op\n.dc Vin 0 5 1", 4.96406);
}

// The .op runs after the AC analysis and starts from the real part of its
// last solution, which tips the circuit into the other stable state.
TEST(AnalysisOrderCompare, OperatingPointStartsFromTheAcSolution) {
    expect_op_matches("ac_op", ".op\n.ac lin 1 1k 1k", 0.0359403);
}

// The .tf runs after the transient and starts from its last point, the
// state the PWL pulse latched. PZ runs between them in the second deck and
// leaves zeros, so that .tf starts from the metastable point again.
TEST(AnalysisOrderCompare, TransferFunctionStartsFromThePreviousAnalysis) {
    expect_tf_matches("tf", ".tf v(b) Vin", -1.19048);
    expect_tf_matches("tran_tf", ".tf v(b) Vin\n.tran 1u 50u", 5.11888e-3);
    expect_tf_matches("tran_pz_tf", ".tf v(b) Vin\n.pz in 0 b 0 vol pz\n.tran 1u 50u",
                      -1.19048);
}

// A .tran uic listed before the .op still runs after it. The .op of the
// floating node needs dynamic gmin stepping, which leaves gshunt on the
// diagonal (cktop.c:252), and the uic transient keeps that diagonal.
TEST(AnalysisOrderCompare, UicTransientAfterTheOperatingPointKeepsItsDiagonal) {
    const auto path = write_deck("uic", R"(gshunt diagonal floating
V1 in 0 pulse(0 1 1u 1u 1u 1 2)
R1 in out 1k
C1 out 0 1u
R2 out 0 10k
C2 out f 1n
C3 f 0 1n
.options gshunt=1e-3
.tran 10u 2m uic
.op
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
    EXPECT_EQ(actual.time.size(), expected.time.size());
    const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// ngspice 47 defect, not copied: VSRCbreak_time is set to -1 only in
// VSRCsetup (vsrcset.c:34), once per job, and DCtran's restart block
// (dctran.c:116-197) does not reset it. A second transient in one job
// therefore schedules no PULSE corner before the time the first transient
// left there (vsrcacct.c:99). neospice starts every transient with fresh
// breakpoints, so the transient that runs second matches 47 running that
// .tran card alone.
TEST(AnalysisOrderCompare, SecondTransientStartsWithFreshSourceBreakpoints) {
    const std::string body = R"(two transients
V1 in 0 dc 0 pulse(0 1 1u 1u 1u 1 2)
R1 in out 1k
C1 out 0 1u
)";
    const auto alone = write_deck("tran_alone", body + ".tran 20u 200u\n.end\n");
    const auto pair = write_deck("tran_pair", body + ".tran 20u 200u\n.tran 1u 100u\n.end\n");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(alone);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    // In the pair 47 runs .tran 1u 100u first and the 20u 200u transient
    // misses the corners at 1, 2 and 3 us.
    const auto defective = ngspice.run_transient(pair);
    EXPECT_LT(defective.time.size(), expected.time.size());

    Simulator sim;
    auto ckt = sim.load(pair);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(actual.time.size(), expected.time.size());
    const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// A uic transient leaves MODEUIC in CKTmode (traninit.c:37), and the .tf
// that runs after it keeps the bit (tfanal.c:45). JFET2 then skips its
// convergence test in MODEINITFIX (jfet2load.c:276), so the .tf Newton
// takes another path: the output impedance moves by 2e-7 relative to the
// .tf alone, which the 1e-10 bound below resolves.
TEST(AnalysisOrderCompare, UicTransientLeavesModeUicForTheTransferFunction) {
    const std::string body = R"(uic carry
V1 in 0 dc 5
R1 in a 1k
D1 a b dmod
R2 b 0 2k
Q1 c b 0 qmod
Rc in c 4.7k
C1 c 0 1p
J1 c in 0 jmod
.model dmod d is=1e-14 rs=10
.model qmod npn bf=100 is=1e-15
.model jmod njf level=2 vto=-2 beta=1e-4
)";
    for (const char* analyses : {".tf v(c) V1\n", ".tf v(c) V1\n.tran 1n 10n uic\n"}) {
        SCOPED_TRACE(analyses);
        const auto path = write_deck("uic_tf", body + analyses + ".end\n");
        NgspiceRunner ngspice;
        ngspice.load(path);
        ngspice.command("run");
        const auto expected = ngspice.read_last_values("tf");
        ASSERT_TRUE(expected.count("transfer_function")) << ngspice.diagnostics();
        ASSERT_TRUE(expected.count("output_impedance_at_v(c)")) << ngspice.diagnostics();

        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        const auto* actual = newest<TFResult>(run);
        ASSERT_NE(actual, nullptr);
        const auto rel = [](double a, double b) {
            return std::abs(a - b) / std::max(std::abs(b), 1e-30);
        };
        EXPECT_LT(rel(actual->transfer_function, expected.at("transfer_function")), 1e-10);
        EXPECT_LT(rel(actual->output_impedance, expected.at("output_impedance_at_v(c)")), 1e-10)
            << "neospice " << actual->output_impedance << ", ngspice 47 "
            << expected.at("output_impedance_at_v(c)");
    }
}

// .sens runs after the transient. Its baseline operating point starts from
// the latched state (cktsens.c:174), and so does every perturbed solve of
// neospice's finite differences. 47's dV(b)/dVin is analytic, and the forward
// difference of neospice differs from it by 6e-4 relative on this nonlinear
// deck, inside the 1e-3 bound.
TEST(AnalysisOrderCompare, SensitivityStartsFromThePreviousAnalysis) {
    for (const auto& [analyses, gain] :
         std::vector<std::pair<std::string, double>>{{".sens v(b)", -1.19048},
                                                     {".sens v(b)\n.tran 1u 50u", 5.11888e-3}}) {
        SCOPED_TRACE(analyses);
        const auto path = write_deck("sens", bistable(analyses));
        NgspiceLib ng;
        ng.load_circuit(path);
        ng.run();
        ASSERT_NE(ng.cur_plot(), nullptr);
        const std::string plot = ng.cur_plot();
        ASSERT_TRUE(plot.starts_with("sens")) << plot;
        const auto* vin = ng.get_vec_info(plot + ".vin");
        ASSERT_NE(vin, nullptr);
        ASSERT_NE(vin->v_realdata, nullptr);
        const double expected = vin->v_realdata[0];
        EXPECT_NEAR(expected, gain, 1e-3 * std::abs(gain));

        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        const auto* actual = newest<SensResult>(run);
        ASSERT_NE(actual, nullptr);
        ASSERT_TRUE(actual->status.converged);
        const auto entry = std::find_if(actual->entries.begin(), actual->entries.end(),
                                        [](const auto& e) { return e.element == "vin"; });
        ASSERT_NE(entry, actual->entries.end());
        EXPECT_LT(std::abs(entry->sensitivity - expected), 1e-3 * std::abs(expected))
            << "neospice " << entry->sensitivity << ", ngspice 47 " << expected;
    }
}
