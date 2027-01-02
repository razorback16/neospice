// A refactorization with several threads has the bits of one with a single
// thread, also when a reused pivot is rejected.
#include "core/amd_lu_solver.hpp"
#include "core/replay_schedule.hpp"
#include <gtest/gtest.h>

#include <complex>
#include <cstring>
#include <random>
#include <set>
#include <vector>

using namespace neospice;

namespace {

constexpr int kSide = 45;
constexpr int kSize = kSide * kSide;

SparsityPattern grid_pattern() {
    SparsityBuilder builder(kSize);
    for (int r = 0; r < kSide; ++r)
        for (int c = 0; c < kSide; ++c) {
            const int i = r * kSide + c;
            builder.add(i, i);
            if (c + 1 < kSide) builder.add(i, i + 1), builder.add(i + 1, i);
            if (r + 1 < kSide) builder.add(i, i + kSide), builder.add(i + kSide, i);
        }
    return builder.build();
}

// A grid with random values. Row `weak` has a tiny diagonal.
NumericMatrix grid_values(const SparsityPattern& pattern, unsigned seed, int weak = -1) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<double> value(0.5, 1.5);
    NumericMatrix mat(pattern);
    const auto add = [&](int i, int j, double v) { mat.add(pattern.offset(i, j), v); };
    for (int r = 0; r < kSide; ++r)
        for (int c = 0; c < kSide; ++c) {
            const int i = r * kSide + c;
            add(i, i, i == weak ? 1e-9 : 4.0 + value(random));
            if (c + 1 < kSide) add(i, i + 1, -value(random)), add(i + 1, i, -value(random));
            if (r + 1 < kSide) add(i, i + kSide, -value(random)), add(i + kSide, i, -value(random));
        }
    return mat;
}

struct Outcome {
    std::vector<double> solutions;
    int fast = 0, fallback = 0;
};

Outcome real_run(int threads, int weak) {
    const auto pattern = grid_pattern();
    AmdLuSolver solver;
    solver.set_threads(threads);
    solver.symbolic(pattern);
    EXPECT_FALSE(solver.numeric(pattern, grid_values(pattern, 1)));
    Outcome run;
    for (unsigned k = 2; k < 12; ++k) {
        EXPECT_FALSE(solver.refactorize(grid_values(pattern, k, k == 6 ? weak : -1), 1e-12));
        std::vector<double> b(kSize);
        for (int i = 0; i < kSize; ++i) b[i] = 1.0 + i % 7;
        solver.solve(b);
        run.solutions.insert(run.solutions.end(), b.begin(), b.end());
    }
    run.fast = solver.refactor_fast_count();
    run.fallback = solver.refactor_fallback_count();
    return run;
}

void expect_same(const Outcome& one, const Outcome& many) {
    EXPECT_EQ(one.fast, many.fast);
    EXPECT_EQ(one.fallback, many.fallback);
    ASSERT_EQ(one.solutions.size(), many.solutions.size());
    EXPECT_EQ(0, std::memcmp(one.solutions.data(), many.solutions.data(),
                             one.solutions.size() * sizeof(double)));
}

}  // namespace

TEST(ReplayThreads, RealFactorsHaveTheBitsOfOneThread) {
    const Outcome one = real_run(1, -1);
    EXPECT_EQ(10, one.fast);
    for (int threads : {2, 3, 8}) expect_same(one, real_run(threads, -1));
}

TEST(ReplayThreads, ARejectedPivotIsThatOfOneThread) {
    int rejected = 0;
    for (int weak : {0, 7, kSize / 3, kSize / 2, kSize - 1}) {
        const Outcome one = real_run(1, weak);
        rejected += one.fallback;
        for (int threads : {2, 8}) expect_same(one, real_run(threads, weak));
    }
    EXPECT_GT(rejected, 0);
}

TEST(ReplayThreads, ComplexFactorsHaveTheBitsOfOneThread) {
    const auto pattern = grid_pattern();
    const auto run = [&](int threads) {
        AmdLuSolver solver;
        solver.set_threads(threads);
        solver.symbolic(pattern);
        std::vector<double> all;
        for (unsigned k = 1; k < 8; ++k) {
            const auto re = grid_values(pattern, k), im = grid_values(pattern, k + 50);
            std::vector<double> ax(2 * static_cast<std::size_t>(pattern.nnz()));
            for (int p = 0; p < pattern.nnz(); ++p) {
                ax[2 * p] = re.value(p);
                ax[2 * p + 1] = 0.1 * k * im.value(p);
            }
            if (k == 1) solver.numeric_complex(pattern, ax);
            else EXPECT_FALSE(solver.refactorize_complex(ax));
            std::vector<double> b(2 * kSize, 1.0);
            solver.solve_complex(b);
            all.insert(all.end(), b.begin(), b.end());
        }
        return all;
    };
    const auto one = run(1);
    for (int threads : {2, 3, 8}) {
        const auto many = run(threads);
        ASSERT_EQ(one.size(), many.size());
        EXPECT_EQ(0, std::memcmp(one.data(), many.data(), one.size() * sizeof(double)));
    }
}

// L and U of an arrow: columns 0..n-2 are independent, the last needs them all.
TEST(ReplayThreads, TheScheduleHasEachColumnOnceAfterTheColumnsItNeeds) {
    const int n = 500;
    std::vector<int32_t> Lp{0}, Up{0}, Ui;
    for (int k = 0; k < n; ++k) {
        Lp.push_back(Lp.back() + (k + 1 < n ? 2 : 1));
        if (k % 10 == 9 && k + 1 < n)
            for (int j = k - 9; j < k; ++j) Ui.push_back(j);
        if (k + 1 == n)
            for (int j = 0; j < k; ++j) Ui.push_back(j);
        Ui.push_back(k);
        Up.push_back(static_cast<int32_t>(Ui.size()));
    }
    const ReplaySchedule schedule(Lp, Up, Ui);
    std::vector<int> task_of(n, -1);
    for (std::size_t t = 0; t < schedule.tasks().size(); ++t)
        for (int c = schedule.tasks()[t].begin; c < schedule.tasks()[t].end; ++c) {
            const int k = schedule.columns()[c];
            EXPECT_EQ(-1, task_of[k]);
            task_of[k] = static_cast<int>(t);
            for (int p = Up[k]; p < Up[k + 1] - 1; ++p) {
                EXPECT_GE(task_of[Ui[p]], 0);
                if (schedule.tasks()[t].subtree) {
                    EXPECT_EQ(static_cast<int>(t), task_of[Ui[p]]);
                }
            }
        }
    EXPECT_EQ(static_cast<std::size_t>(n), schedule.columns().size());
    EXPECT_GT(schedule.tasks().size(), 10u);
}

// Full L and U of n columns, about n^3/3 updates.
TEST(ReplayThreads, AShortFactorizationHasThreadsOnlyWhileTheHelpersAreAwake) {
    const auto full = [](int n) {
        std::vector<int32_t> Lp{0}, Up{0}, Ui;
        for (int k = 0; k < n; ++k) {
            Lp.push_back(Lp.back() + n - k);
            for (int j = 0; j <= k; ++j) Ui.push_back(j);
            Up.push_back(static_cast<int32_t>(Ui.size()));
        }
        return ReplaySchedule(Lp, Up, Ui);
    };
    EXPECT_EQ(1, full(20).useful_threads(4, true));
    EXPECT_EQ(4, full(80).useful_threads(4, true));
    EXPECT_EQ(1, full(80).useful_threads(4, false));
    EXPECT_EQ(4, full(150).useful_threads(4, false));
}
