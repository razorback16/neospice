// .options noopac against ngspice 47.
//
// ngspice 47 sets CKTnoopac = noopac && CKTisLinear (cktdojob.c:109), where
// CKTisLinear is the deck check of inp.c cktislinear: only r, l, c, i, v, e,
// g, f, h and k cards. AC (acan.c:133) and noise (noisean.c:199) skip CKTop
// only then; otherwise a failed operating point is an error of the analysis,
// and there is no zero-operating-point substitute.
//
// The failing deck holds a voltage source in parallel with an inductor: the
// DC matrix is singular for every CKTop stage once OPtran is deselected, and
// the AC matrix is regular at a nonzero frequency.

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

std::string write_deck(const std::string& text) {
    static std::atomic<int> counter{0};
    const auto dir = std::filesystem::temp_directory_path() /
                     ("neospice_noopac_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = dir / ("d" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

bool has(const std::string& text, const char* marker) {
    return text.find(marker) != std::string::npos;
}

const char* kRc = "noopac rc\nV1 in 0 dc 1 ac 1\nR1 in out 1k\nC1 out 0 1n\n";
const char* kDiode = "noopac diode\nV1 in 0 dc 5 ac 1\nR1 in a 1k\nD1 a 0 dmod\n"
                     ".model dmod d is=1e-14 cj0=1p rs=10\n";
const char* kFailing = "noopac failing op\nV1 in 0 dc 1 ac 1\nL1 in 0 1m\n"
                       "R1 in a 1k\nR2 a 0 1k\n";
// The same circuit with its inductor inside a subcircuit.
const char* kFailingSub = "noopac failing op subckt\nV1 in 0 dc 1 ac 1\nX1 in 0 ind\n"
                          "R1 in a 1k\nR2 a 0 1k\n.subckt ind p n\nL1 p n 1m\n.ends\n";
// A B source makes the deck nonlinear (cktislinear), whatever it computes.
const char* kFailingB = "noopac failing op b\nV1 in 0 dc 1 ac 1\nL1 in 0 1m\n"
                        "R1 in a 1k\nR2 a 0 1k\nB1 b 0 V=0.5\nR3 b 0 1k\n";

std::string deck(const char* body, bool noopac, const std::string& analysis) {
    std::string text = body;
    // Every deck but the diode one runs with the 'optran 0 0 0' command in 47
    // and gminsteps=0 srcsteps=0 here, which leaves only the first NIiter.
    // The diode deck keeps the default sequence.
    const bool stepping = body != kDiode;
    text += std::string(".options") + (stepping ? " gminsteps=0 srcsteps=0" : "") +
            (noopac ? " noopac" : "") + "\n";
    return text + analysis + "\n.end\n";
}

struct Ref {
    bool op_failed = false;
    std::string diag;
};

// Runs the analysis in 47 with OPtran deselected and reports whether CKTop
// failed; `cmd` is the analysis result reader.
template <class Read>
Ref run_reference(NgspiceRunner& ng, const std::string& path, bool deselect_optran,
                  Read read) {
    Ref ref;
    ng.load(path);
    struct Restore {
        NgspiceRunner& ng;
        ~Restore() { try { ng.command("optran 1 1 1 100n 10u 0"); } catch (...) {} }
    } restore{ng};
    if (deselect_optran) ng.command("optran 0 0 0 0 1u 0");
    try {
        ng.command("run");
    } catch (const std::exception&) {
    }
    ref.diag = ng.diagnostics();
    ref.op_failed = has(ref.diag, "operating point failed");
    if (!ref.op_failed) read();
    return ref;
}

// An analysis that fails in neospice either throws or returns an unconverged
// status.
template <class Result>
bool neospice_failed(Circuit& ckt, Simulator& sim, Result& out) {
    try {
        auto run = sim.run(ckt);
        if (!std::holds_alternative<Result>(run.analysis)) return true;
        out = std::get<Result>(run.analysis);
        return !out.status.converged;
    } catch (const std::exception&) {
        return true;
    }
}

void expect_ac(const char* body, bool noopac, bool expect_failure) {
    SCOPED_TRACE(std::string(body) + (noopac ? " noopac" : ""));
    const auto path = write_deck(deck(body, noopac, ".ac dec 3 1k 1meg"));
    NgspiceRunner ng;
    ACResult expected;
    const auto ref = run_reference(ng, path, body != kDiode, [&] { expected = ng.read_ac(); });
    EXPECT_EQ(ref.op_failed, expect_failure) << ref.diag;

    Simulator sim;
    auto ckt = sim.load(path);
    if (body != kDiode) ckt.options.optran = false;
    ACResult actual;
    EXPECT_EQ(neospice_failed(ckt, sim, actual), expect_failure);
    if (!expect_failure && !ref.op_failed) {
        const auto cmp = compare_ac(expected, actual, {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    }
}

void expect_noise(const char* body, bool noopac, bool expect_failure) {
    SCOPED_TRACE(std::string(body) + (noopac ? " noopac" : ""));
    const auto path = write_deck(deck(body, noopac, ".noise v(a) V1 dec 3 1k 1meg"));
    NgspiceRunner ng;
    NgspiceNoiseResult expected;
    const auto ref = run_reference(ng, path, body != kDiode, [&] { expected = ng.read_noise(); });
    EXPECT_EQ(ref.op_failed, expect_failure) << ref.diag;

    Simulator sim;
    auto ckt = sim.load(path);
    if (body != kDiode) ckt.options.optran = false;
    NoiseResult actual;
    EXPECT_EQ(neospice_failed(ckt, sim, actual), expect_failure);
    if (!expect_failure && !ref.op_failed) {
        const auto cmp = compare_noise(expected, actual, {1e-6, 1e-30});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    }
}

} // namespace

// A linear deck without noopac errors out on a failed operating point.
TEST(NoopacCompare, AcFailedOperatingPointIsAnError) {
    expect_ac(kFailing, false, true);
    expect_ac(kFailingSub, false, true);
}

// With noopac the linear deck skips CKTop and the AC analysis runs.
TEST(NoopacCompare, AcNoopacSkipsTheOperatingPointOfALinearDeck) {
    expect_ac(kFailing, true, false);
    expect_ac(kFailingSub, true, false);
    expect_ac(kRc, true, false);
}

// One B card makes the deck nonlinear: noopac is cleared and CKTop runs.
TEST(NoopacCompare, AcNoopacIsIgnoredForANonlinearDeck) {
    expect_ac(kFailingB, true, true);
    // The diode bias still comes from CKTop.
    expect_ac(kDiode, true, false);
}

TEST(NoopacCompare, NoiseFailedOperatingPointIsAnError) {
    expect_noise(kFailing, false, true);
}

TEST(NoopacCompare, NoiseNoopacSkipsTheOperatingPointOfALinearDeck) {
    expect_noise(kFailing, true, false);
    expect_noise(kFailingSub, true, false);
}

TEST(NoopacCompare, NoiseNoopacIsIgnoredForANonlinearDeck) {
    expect_noise(kFailingB, true, true);
}
