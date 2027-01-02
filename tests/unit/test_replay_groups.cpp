// A refactorization updates columns by groups with the same rows. It repeats the
// operations of the factorization with pivoting, so equal values give equal bits.
#include "core/amd_lu_solver.hpp"
#include <gtest/gtest.h>

#include <cstring>
#include <random>
#include <vector>

using namespace neospice;

namespace {

constexpr int kSide = 24;
constexpr int kSize = kSide * kSide;

SparsityPattern grid_pattern() {
    SparsityBuilder builder(kSize);
    for (int i = 0; i < kSize; ++i) {
        builder.add(i, i);
        if (i % kSide + 1 < kSide) builder.add(i, i + 1), builder.add(i + 1, i);
        if (i + kSide < kSize) builder.add(i, i + kSide), builder.add(i + kSide, i);
    }
    return builder.build();
}

// Row `weak` has a tiny diagonal.
std::vector<double> grid_values(const SparsityPattern& pattern, unsigned seed, int weak = -1) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<double> value(0.5, 1.5);
    std::vector<double> values(pattern.nnz());
    for (double& v : values) v = -value(random);
    for (int i = 0; i < kSize; ++i)
        values[pattern.offset(i, i)] = i == weak ? 1e-9 : 4.0 + value(random);
    return values;
}

NumericMatrix matrix_of(const SparsityPattern& pattern, const std::vector<double>& values) {
    NumericMatrix mat(pattern);
    for (int p = 0; p < pattern.nnz(); ++p) mat.add(p, values[p]);
    return mat;
}

std::vector<double> complex_values(const SparsityPattern& pattern, unsigned seed) {
    const auto re = grid_values(pattern, seed), im = grid_values(pattern, seed + 100);
    std::vector<double> ax;
    for (int p = 0; p < pattern.nnz(); ++p) ax.push_back(re[p]), ax.push_back(0.3 * im[p]);
    return ax;
}

std::vector<double> right_side(int size) {
    std::vector<double> b(size);
    for (int i = 0; i < size; ++i) b[i] = 1.0 + i % 7;
    return b;
}

void expect_same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    ASSERT_EQ(a.size(), b.size());
    EXPECT_EQ(0, std::memcmp(a.data(), b.data(), a.size() * sizeof(double)));
}

std::vector<double> solved(AmdLuSolver& solver) {
    auto b = right_side(kSize);
    solver.solve(b);
    return b;
}

}  // namespace

TEST(ReplayGroups, RealFactorsHaveTheBitsOfTheFactorization) {
    const auto pattern = grid_pattern();
    AmdLuSolver replayed, fresh;
    replayed.symbolic(pattern);
    fresh.symbolic(pattern);
    replayed.numeric(pattern, matrix_of(pattern, grid_values(pattern, 1)));
    for (unsigned seed = 2; seed < 6; ++seed) {
        const auto mat = matrix_of(pattern, grid_values(pattern, seed));
        replayed.refactorize(mat);
        fresh.numeric(pattern, mat);
        expect_same_bits(solved(fresh), solved(replayed));
    }
    EXPECT_EQ(4, replayed.refactor_fast_count());
}

TEST(ReplayGroups, PivotingContinuesAfterARejectedPivot) {
    const auto pattern = grid_pattern();
    int rejected = 0;
    for (int weak = 0; weak < kSize; weak += 37) {
        AmdLuSolver replayed, fresh;
        replayed.symbolic(pattern);
        fresh.symbolic(pattern);
        replayed.numeric(pattern, matrix_of(pattern, grid_values(pattern, 1)));
        replayed.refactorize(matrix_of(pattern, grid_values(pattern, 2)));  // groups the columns
        const auto mat = matrix_of(pattern, grid_values(pattern, 3, weak));
        replayed.refactorize(mat);
        fresh.numeric(pattern, mat);
        expect_same_bits(solved(fresh), solved(replayed));
        rejected += replayed.refactor_fallback_count();
        // The replay after that has the new structure.
        replayed.refactorize(mat);
        expect_same_bits(solved(fresh), solved(replayed));
    }
    EXPECT_GT(rejected, 0);
}

TEST(ReplayGroups, ComplexFactorsHaveTheBitsOfTheFactorization) {
    const auto pattern = grid_pattern();
    AmdLuSolver replayed, fresh;
    replayed.symbolic(pattern);
    fresh.symbolic(pattern);
    replayed.numeric_complex(pattern, complex_values(pattern, 1));
    for (unsigned seed = 2; seed < 6; ++seed) {
        const auto ax = complex_values(pattern, seed);
        replayed.refactorize_complex(ax);
        fresh.numeric_complex(pattern, ax);
        auto a = right_side(2 * kSize), b = a;
        fresh.solve_complex(a);
        replayed.solve_complex(b);
        expect_same_bits(a, b);
        a = b = right_side(2 * kSize);
        fresh.solve_complex_transposed(a);
        replayed.solve_complex_transposed(b);
        expect_same_bits(a, b);
    }
}
