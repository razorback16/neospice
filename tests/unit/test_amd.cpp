#include <gtest/gtest.h>
#include <algorithm>
#include <stdexcept>
#include <vector>
#include "core/amd.hpp"
#include "core/matrix.hpp"

using namespace neospice;

TEST(AMD, IdentityOnDiagonal) {
    SparsityBuilder sb(3);
    sb.add(0, 0); sb.add(1, 1); sb.add(2, 2);
    auto pat = sb.build();
    auto csc = pat.to_csc();
    auto perm = amd_ordering(3, csc.col_ptr.data(), csc.row_idx.data());
    ASSERT_EQ(perm.size(), 3u);
    std::vector<int32_t> sorted = perm;
    std::sort(sorted.begin(), sorted.end());
    EXPECT_EQ(sorted, (std::vector<int32_t>{0, 1, 2}));
}

TEST(AMD, TridiagonalPermutationIsValid) {
    int32_t n = 10;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) { sb.add(i, i-1); sb.add(i-1, i); }
    }
    auto pat = sb.build();
    auto csc = pat.to_csc();
    auto perm = amd_ordering(n, csc.col_ptr.data(), csc.row_idx.data());
    ASSERT_EQ(static_cast<int32_t>(perm.size()), n);
    std::vector<int32_t> sorted = perm;
    std::sort(sorted.begin(), sorted.end());
    for (int32_t i = 0; i < n; ++i) EXPECT_EQ(sorted[i], i);
}

TEST(AMD, ArrowheadReducesFill) {
    int32_t n = 20;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) { sb.add(0, i); sb.add(i, 0); }
    }
    auto pat = sb.build();
    auto csc = pat.to_csc();
    auto perm = amd_ordering(n, csc.col_ptr.data(), csc.row_idx.data());
    int32_t pos_of_zero = -1;
    for (int32_t i = 0; i < n; ++i)
        if (perm[i] == 0) { pos_of_zero = i; break; }
    EXPECT_GE(pos_of_zero, n - 2) << "High-degree node should be ordered last";
}

TEST(AMD, BandedPermutationIsValid) {
    int32_t n = 50;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        for (int32_t d = -3; d <= 3; ++d) {
            int32_t j = i + d;
            if (j >= 0 && j < n) sb.add(i, j);
        }
    }
    auto pat = sb.build();
    auto csc = pat.to_csc();
    auto perm = amd_ordering(n, csc.col_ptr.data(), csc.row_idx.data());
    ASSERT_EQ(static_cast<int32_t>(perm.size()), n);
    std::vector<int32_t> sorted = perm;
    std::sort(sorted.begin(), sorted.end());
    for (int32_t i = 0; i < n; ++i) EXPECT_EQ(sorted[i], i);
}

namespace {

// CSC pattern of the 5-point Laplacian on an s-by-s grid, rows sorted.
void grid_pattern(int32_t s, std::vector<int32_t>& ap, std::vector<int32_t>& ai) {
    const int32_t n = s * s;
    ap.assign(1, 0);
    ai.clear();
    for (int32_t j = 0; j < n; ++j) {
        const int32_t r = j / s, c = j % s;
        if (r > 0) ai.push_back(j - s);
        if (c > 0) ai.push_back(j - 1);
        ai.push_back(j);
        if (c < s - 1) ai.push_back(j + 1);
        if (r < s - 1) ai.push_back(j + s);
        ap.push_back(static_cast<int32_t>(ai.size()));
    }
}

}  // namespace

// Expected permutations come from SuiteSparse amd_order (AMD 3.3, default
// controls) on the same inputs.
TEST(AMD, GridMatchesSuiteSparse) {
    std::vector<int32_t> ap, ai;
    grid_pattern(6, ap, ai);
    const std::vector<int32_t> expected = {
        5, 11, 4, 3, 10, 16, 9, 21, 35, 34, 29, 23, 28, 33, 14, 0, 6, 1,
        7, 30, 31, 24, 18, 25, 26, 19, 12, 13, 2, 15, 17, 20, 22, 27, 32, 8};
    EXPECT_EQ(amd_ordering(36, ap.data(), ai.data()), expected);
}

TEST(AMD, ArrowheadMatchesSuiteSparse) {
    const int32_t n = 20;
    std::vector<int32_t> ap{0}, ai;
    for (int32_t j = 0; j < n; ++j) {
        if (j == 0) {
            for (int32_t i = 0; i < n; ++i) ai.push_back(i);
        } else {
            ai.push_back(0);
            ai.push_back(j);
        }
        ap.push_back(static_cast<int32_t>(ai.size()));
    }
    std::vector<int32_t> expected(n);
    for (int32_t k = 0; k < n; ++k) expected[k] = n - 1 - k;
    EXPECT_EQ(amd_ordering(n, ap.data(), ai.data()), expected);
}

TEST(AMD, UnsymmetricPatternMatchesSuiteSparse) {
    // Upper triangular entries only; the ordering is of A+A'.
    const std::vector<int32_t> ap = {0, 1, 3, 5, 7, 9};
    const std::vector<int32_t> ai = {0, 0, 1, 1, 2, 0, 3, 2, 4};
    EXPECT_EQ(amd_ordering(5, ap.data(), ai.data()),
              (std::vector<int32_t>{4, 2, 1, 3, 0}));
}

TEST(AMD, JumbledInputMatchesSortedInput) {
    std::vector<int32_t> ap, ai;
    grid_pattern(9, ap, ai);
    const auto sorted = amd_ordering(81, ap.data(), ai.data());
    // Reverse each column and duplicate its first entry.
    std::vector<int32_t> jp{0}, ji;
    for (int32_t j = 0; j < 81; ++j) {
        for (int32_t p = ap[j + 1] - 1; p >= ap[j]; --p) ji.push_back(ai[p]);
        ji.push_back(ai[ap[j]]);
        jp.push_back(static_cast<int32_t>(ji.size()));
    }
    EXPECT_EQ(amd_ordering(81, jp.data(), ji.data()), sorted);
}

TEST(AMD, RejectsInvalidMatrix) {
    const std::vector<int32_t> ap = {0, 1, 2};
    const std::vector<int32_t> ai = {0, 2};  // row 2 out of range
    EXPECT_THROW(amd_ordering(2, ap.data(), ai.data()), std::invalid_argument);
}
