// The transient step loop against ngspice 47 DCtran (dctran.c), as built
// with XSPICE: the accepted-point block runs once per accepted point and the
// retry loop never limits delta again; the breakpoint table follows
// CKTsetBreak/CKTclrBreak; a step is rejected unless the truncation proposal
// exceeds 0.9*delta; Newton and truncation failures share one delmin rule;
// the run ends within 100 ULPs of the final time.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/transient.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include "parser/netlist_parser.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

std::string circuit(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

// Accepted times agree point for point. Device truncation estimates differ
// from ngspice in the last bits, so each time may differ by a tiny fraction
// of its local step, never by a different step choice.
void expect_same_time_grid(const std::vector<double>& expected,
                           const std::vector<double>& actual) {
    ASSERT_EQ(actual.size(), expected.size());
    for (std::size_t i = 1; i < expected.size(); ++i) {
        const double step = std::max(expected[i] - expected[i - 1],
                                     actual[i] - actual[i - 1]);
        ASSERT_LE(std::abs(actual[i] - expected[i]), 1e-7 * step)
            << "point " << i << ": neospice " << actual[i] << ", ngspice 47 "
            << expected[i];
    }
}

class Dctran47Compare : public ::testing::TestWithParam<const char*> {
protected:
    void SetUp() override { ngspice_ = std::make_unique<NgspiceRunner>(); }
    std::unique_ptr<NgspiceRunner> ngspice_;
};

}  // namespace

// Each deck reaches one dctran.c rule:
// - lte_retry_after_forced_break: a step forced onto a pulse corner is
//   rejected with a proposal of about 0.78 of the gap; 47 retries with it
//   (dctran.c:837-848), where re-limiting would halve the gap.
// - final_time_ulps_*: the last point lands a few ULPs short of the final
//   time and the run ends there (dctran.c:435).
// - diode_pwl_corners_*: rejected and failed steps between PWL corners.
// - minbreak_close_corners: two corners closer than minbreak, the later one
//   requested first, keep the earlier (cktsetbk.c:43-52).
// - long_run: 600000 accepted points; 47 has no attempt limit.
TEST_P(Dctran47Compare, AcceptedTimesMatchNgspice47) {
    const auto path = circuit(GetParam());
    const auto reference = ngspice_->run_transient(path);
    ASSERT_FALSE(reference.time.empty()) << ngspice_->diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = std::get<TransientResult>(sim.run(ckt).analysis);
    ASSERT_TRUE(actual.status.converged);
    expect_same_time_grid(reference.time, actual.time);
    const auto cmp = compare_transient(reference, actual);
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}

INSTANTIATE_TEST_SUITE_P(
    Decks, Dctran47Compare,
    ::testing::Values("dctran47_lte_retry_after_forced_break.cir",
                      "dctran47_final_time_ulps_gear.cir",
                      "dctran47_final_time_ulps_pwl.cir",
                      "dctran47_diode_pwl_corners_trap.cir",
                      "dctran47_diode_pwl_corners_gear.cir",
                      "dctran47_minbreak_close_corners.cir",
                      "dctran47_long_run.cir"),
    [](const ::testing::TestParamInfo<const char*>& info) {
        std::string name = info.param;
        name = name.substr(9, name.size() - 13);  // drop "dctran47_" and ".cir"
        std::erase(name, '_');
        return name;
    });

// These decks equal 47's results in every time point and to the last digits of
// every signal.
// - gear_exact: the coefficients come from the elimination of NIcomCof
//   (nicomcof.c) and the terms are summed from the oldest charge (niinteg.c).
// - optran_start*: OPtran returns before it rotates the state history
//   (optran.c:480-488, 657-661), so the transient starts from its last point.
class Dctran47Exact : public Dctran47Compare {};

TEST_P(Dctran47Exact, EqualsNgspice47) {
    const auto path = circuit(GetParam());
    const auto reference = ngspice_->run_transient(path);
    ASSERT_FALSE(reference.time.empty()) << ngspice_->diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = std::get<TransientResult>(sim.run(ckt).analysis);
    ASSERT_EQ(actual.time, reference.time);
    const auto cmp = compare_transient(reference, actual, {1e-14, 1e-24});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

INSTANTIATE_TEST_SUITE_P(
    Decks, Dctran47Exact,
    ::testing::Values("dctran47_gear_exact.cir", "dctran47_optran_start.cir",
                      "dctran47_optran_start_code_model.cir"),
    [](const ::testing::TestParamInfo<const char*>& info) {
        std::string name = info.param;
        name = name.substr(9, name.size() - 13);  // drop "dctran47_" and ".cir"
        std::erase(name, '_');
        return name;
    });

// A rejected or failed step leaves CKTrhsOld as NIiter left it: dctran.c
// (668-912) restores neither CKTrhsOld nor CKTrhs, so the retry's first load
// reads the last iterate of the rejected attempt. A B source reads its
// controlling voltages from CKTrhsOld (asrcload.c), so its first retry
// iteration, and from there the answer and the time grid, depend on that
// iterate. Each deck matches 47 bit for bit; the bounds only absorb the last
// bit.
// - asrc_retry_self, asrc_retry_source: LTE rejects at the pulse corner.
// - asrc_retry_newton_fail: Newton failures at the B threshold.
// - asrc_retry_first_step: Newton failures on the first step, which 47
//   retries in MODEINITTRAN from the failed iterate.
class Dctran47RetryCompare : public Dctran47Compare {};

TEST_P(Dctran47RetryCompare, RetryStartsFromTheRejectedAttemptsLastIterate) {
    const auto path = circuit(GetParam());
    const auto reference = ngspice_->run_transient(path);
    ASSERT_FALSE(reference.time.empty()) << ngspice_->diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = std::get<TransientResult>(sim.run(ckt).analysis);
    ASSERT_TRUE(actual.status.converged);
    EXPECT_GT(actual.rejected_steps, 0);
    ASSERT_EQ(actual.time.size(), reference.time.size());
    for (std::size_t i = 1; i < reference.time.size(); ++i) {
        const double step = reference.time[i] - reference.time[i - 1];
        const double ulps = 8 * std::numeric_limits<double>::epsilon() * reference.time[i];
        ASSERT_LE(std::abs(actual.time[i] - reference.time[i]), std::max(1e-12 * step, ulps))
            << "point " << i << ": neospice " << actual.time[i] << ", ngspice 47 "
            << reference.time[i];
    }
    const auto cmp = compare_transient(reference, actual, Tolerance{1e-12, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
    const auto vb = std::find_if(cmp.signals.begin(), cmp.signals.end(),
                                 [](const SignalComparison& s) { return s.name == "v(b)"; });
    ASSERT_NE(vb, cmp.signals.end());
    EXPECT_LE(vb->max_normalized_error, 1e-12);
}

INSTANTIATE_TEST_SUITE_P(
    Decks, Dctran47RetryCompare,
    ::testing::Values("dctran47_asrc_retry_self.cir",
                      "dctran47_asrc_retry_source.cir",
                      "dctran47_asrc_retry_newton_fail.cir",
                      "dctran47_asrc_retry_first_step.cir"),
    [](const ::testing::TestParamInfo<const char*>& info) {
        std::string name = info.param;
        name = name.substr(9, name.size() - 13);  // drop "dctran47_" and ".cir"
        std::erase(name, '_');
        return name;
    });

// A current switch that turns itself off again cannot pass 5 mA. 47 halves
// delta down to delmin on Newton failures and stops with "Timestep too
// small" (dctran.c:899-912) at the last accepted time, which neospice must
// also report, with the same accepted points.
TEST(Dctran47CompareFailure, TimestepTooSmallAtTheSameAcceptedTime) {
    const auto path = circuit("dctran47_timestep_too_small.cir");
    NgspiceRunner ngspice;
    ngspice.reset();
    ngspice.load(path);
    // The library reports the failed run; its plot keeps the accepted points.
    try {
        ngspice.command("run");
    } catch (const std::exception&) {
    }
    const auto reference = ngspice.read_transient();
    ASSERT_NE(ngspice.diagnostics().find("Timestep too small"), std::string::npos)
        << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    ckt.options.no_throw = true;
    const auto actual = std::get<TransientResult>(sim.run(ckt).analysis);
    EXPECT_FALSE(actual.status.converged);
    ASSERT_FALSE(actual.status.warnings.empty());
    EXPECT_EQ(actual.status.warnings.back(), "Timestep too small");
    expect_same_time_grid(reference.time, actual.time);
}

namespace {

// A one-node device with a scripted truncation limit.
class TruncProbe : public Device {
public:
    using Limit = double (*)(const IntegratorCtx&);
    TruncProbe(int32_t node, Limit limit) : Device("trunc_probe"), node_(node), limit_(limit) {}
    void stamp_pattern(SparsityBuilder& builder) const override { builder.add(node_, node_); }
    void assign_offsets(const SparsityPattern& pattern) override {
        off_ = pattern.offset(node_, node_);
    }
    void evaluate(const std::vector<double>&, NumericMatrix& mat, std::span<double> rhs) override {
        mat.add(off_, 1.0);
        rhs[node_] += 1.0;
    }
    double compute_trunc(const IntegratorCtx& ctx, const SimOptions&) const override {
        return limit_(ctx);
    }
private:
    int32_t node_;
    Limit limit_;
    MatrixOffset off_ = -1;
};

TransientResult run_probe(TruncProbe::Limit limit, bool no_throw = false) {
    Circuit circuit;
    const auto node = static_cast<int32_t>(circuit.node("probe"));
    circuit.add_device(std::make_unique<TruncProbe>(node, limit));
    circuit.finalize();
    circuit.options.no_throw = no_throw;
    // delta starts at 5e-5: points at 5e-5, then the 1e-4 candidate.
    return solve_transient(circuit, 0.01, 0.5);
}

}  // namespace

// The 1e-4 candidate: the second step, of the startup delta 5e-5.
bool second_candidate(const IntegratorCtx& ctx) {
    return ctx.current_time > 0.99e-4 && ctx.current_time < 1.01e-4 &&
           ctx.delta > 4.99e-5 && ctx.delta < 5.01e-5;
}

// dctran.c:801 accepts only when newdelta > .9 * delta. A proposal of
// exactly 0.9*delta for the 1e-4 candidate rejects it and retries with that
// proposal, landing at 9.5e-5.
TEST(Dctran47Rules, TruncationProposalOfExactlyNineTenthsRejects) {
    const auto result = run_probe([](const IntegratorCtx& ctx) {
        if (second_candidate(ctx)) return 0.9 * ctx.delta;
        return 2.0 * ctx.delta;
    });
    ASSERT_TRUE(result.status.converged);
    ASSERT_GE(result.time.size(), 3u);
    EXPECT_NEAR(result.time[1], 5e-5, 1e-18);
    EXPECT_NEAR(result.time[2], 9.5e-5, 1e-18);
    EXPECT_EQ(result.rejected_steps, 1);
}

// One ULP above 0.9*delta is accepted.
TEST(Dctran47Rules, TruncationProposalAboveNineTenthsAccepts) {
    const auto result = run_probe([](const IntegratorCtx& ctx) {
        if (second_candidate(ctx)) return std::nextafter(0.9 * ctx.delta, 1.0);
        return 2.0 * ctx.delta;
    });
    ASSERT_TRUE(result.status.converged);
    ASSERT_GE(result.time.size(), 3u);
    EXPECT_NEAR(result.time[2], 1e-4, 1e-18);
    EXPECT_EQ(result.rejected_steps, 0);
}

// dctran.c:899-912 applies to truncation rejections too: a limit that stays
// below delmin raises delta to delmin once, then ends the run with
// "Timestep too small" at the last accepted time.
TEST(Dctran47Rules, TruncationBelowDelminEndsWithTimestepTooSmall) {
    const auto result = run_probe([](const IntegratorCtx& ctx) {
        if (ctx.current_time > 0.2) return 1e-20;
        return 2.0 * ctx.delta;
    }, true);
    EXPECT_FALSE(result.status.converged);
    ASSERT_FALSE(result.status.warnings.empty());
    EXPECT_EQ(result.status.warnings.back(), "Timestep too small");
    ASSERT_FALSE(result.time.empty());
    EXPECT_LE(result.time.back(), 0.2);
    EXPECT_GT(result.time.back(), 0.1);
}
