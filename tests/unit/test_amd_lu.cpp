#include <gtest/gtest.h>
#include "core/amd_lu_solver.hpp"
#include "core/neo_solver.hpp"
#include "core/matrix.hpp"
#include <array>
#include <cmath>
#include <complex>
#include <random>
#include <stdexcept>
#include <vector>

using namespace neospice;

namespace {

// Build rhs = A * x_true using the matrix's stored entries.
std::vector<double> make_rhs(const SparsityPattern& pat, const NumericMatrix& mat,
                             const std::vector<double>& x_true) {
    std::vector<double> rhs(pat.size(), 0.0);
    for (auto& [r, c] : pat.entries())
        rhs[r] += mat.value(pat.offset(r, c)) * x_true[c];
    return rhs;
}

// Factor+solve with AmdLuSolver and assert it matches both x_true and NeoSolver.
void check_parity(const SparsityPattern& pat, const NumericMatrix& mat,
                  const std::vector<double>& x_true, double tol) {
    const int32_t n = pat.size();
    std::vector<double> rhs = make_rhs(pat, mat, x_true);

    // Reference solve with NeoSolver.
    std::vector<double> rhs_neo = rhs;
    NeoSolver neo;
    neo.symbolic(pat);
    bool neo_sing = neo.numeric(pat, mat);
    ASSERT_FALSE(neo_sing) << "NeoSolver reported singular for a nonsingular matrix";
    neo.solve(rhs_neo);

    // AmdLuSolver solve.
    std::vector<double> rhs_amd = rhs;
    AmdLuSolver amd;
    amd.symbolic(pat);
    bool amd_sing = amd.numeric(pat, mat);
    ASSERT_FALSE(amd_sing) << "AmdLuSolver reported singular for a nonsingular matrix";
    amd.solve(rhs_amd);

    for (int32_t i = 0; i < n; ++i) {
        EXPECT_NEAR(rhs_amd[i], x_true[i], tol) << "AmdLu vs x_true at " << i;
        EXPECT_NEAR(rhs_amd[i], rhs_neo[i], tol) << "AmdLu vs NeoSolver at " << i;
    }
}

}  // namespace

TEST(AmdLuSolver, Dense1x1) {
    SparsityBuilder sb(1);
    sb.add(0, 0);
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 3.0);
    check_parity(pat, mat, {7.0}, 1e-12);
}

TEST(AmdLuSolver, Dense2x2) {
    SparsityBuilder sb(2);
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) sb.add(i, j);
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 2.0);
    mat.add(pat.offset(1, 0), 1.0);
    mat.add(pat.offset(0, 1), 1.0);
    mat.add(pat.offset(1, 1), 3.0);
    check_parity(pat, mat, {1.6, 1.8}, 1e-10);
}

TEST(AmdLuSolver, DenseDiagDominant8x8) {
    int n = 8;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) sb.add(i, j);
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            mat.add(pat.offset(i, j), (i == j) ? 20.0 : 1.0);
    std::vector<double> x_true(n);
    for (int i = 0; i < n; ++i) x_true[i] = i + 1;
    check_parity(pat, mat, x_true, 1e-9);
}

TEST(AmdLuSolver, Tridiagonal60) {
    int n = 60;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i - 1);
        if (i < n - 1) sb.add(i, i + 1);
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    for (int i = 0; i < n; ++i) {
        mat.add(pat.offset(i, i), 4.0);
        if (i > 0) mat.add(pat.offset(i, i - 1), -1.0);
        if (i < n - 1) mat.add(pat.offset(i, i + 1), -1.0);
    }
    std::vector<double> x_true(n);
    for (int i = 0; i < n; ++i) x_true[i] = (i % 5) + 1;
    check_parity(pat, mat, x_true, 1e-9);
}

TEST(AmdLuSolver, Arrowhead) {
    // Hub node (0) connected to all others; classic AMD fill-reduction case.
    int n = 16;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) sb.add(i, i);
    for (int i = 1; i < n; ++i) { sb.add(0, i); sb.add(i, 0); }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    for (int i = 0; i < n; ++i) mat.add(pat.offset(i, i), (i == 0) ? 100.0 : 5.0);
    for (int i = 1; i < n; ++i) {
        mat.add(pat.offset(0, i), 1.0);
        mat.add(pat.offset(i, 0), 1.0);
    }
    std::vector<double> x_true(n);
    for (int i = 0; i < n; ++i) x_true[i] = (i % 3) + 0.5;
    check_parity(pat, mat, x_true, 1e-9);
}

TEST(AmdLuSolver, RandomSparseSPD) {
    int n = 80;
    std::mt19937 rng(12345);
    std::uniform_real_distribution<double> ud(-1.0, 1.0);

    // Build a symmetric sparse pattern, make SPD via diagonal dominance.
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) sb.add(i, i);
    std::uniform_int_distribution<int> nd(0, n - 1);
    for (int e = 0; e < 4 * n; ++e) {
        int i = nd(rng), j = nd(rng);
        if (i == j) continue;
        sb.add(i, j); sb.add(j, i);
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);

    // Off-diagonals symmetric, diagonal = sum of |row off-diag| + margin.
    std::vector<double> rowsum(n, 0.0);
    for (auto& [r, c] : pat.entries()) {
        if (r == c) continue;
        if (r < c) {
            double v = ud(rng);
            mat.add(pat.offset(r, c), v);
            mat.add(pat.offset(c, r), v);
            rowsum[r] += std::abs(v);
            rowsum[c] += std::abs(v);
        }
    }
    for (int i = 0; i < n; ++i)
        mat.add(pat.offset(i, i), rowsum[i] + 1.0);

    std::vector<double> x_true(n);
    for (int i = 0; i < n; ++i) x_true[i] = std::sin(0.3 * i) + 1.0;
    check_parity(pat, mat, x_true, 1e-7);
}

TEST(AmdLuSolver, RandomNonsymmetricDiagDominant) {
    int n = 70;
    std::mt19937 rng(987);
    std::uniform_real_distribution<double> ud(-1.0, 1.0);
    std::uniform_int_distribution<int> nd(0, n - 1);

    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) sb.add(i, i);
    for (int e = 0; e < 5 * n; ++e) {
        int i = nd(rng), j = nd(rng);
        if (i != j) sb.add(i, j);
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    std::vector<double> rowabs(n, 0.0);
    for (auto& [r, c] : pat.entries()) {
        if (r == c) continue;
        double v = ud(rng);
        mat.add(pat.offset(r, c), v);
        rowabs[r] += std::abs(v);
    }
    for (int i = 0; i < n; ++i)
        mat.add(pat.offset(i, i), rowabs[i] + 2.0);
    std::vector<double> x_true(n);
    for (int i = 0; i < n; ++i) x_true[i] = std::cos(0.2 * i) - 0.3;
    check_parity(pat, mat, x_true, 1e-7);
}

TEST(AmdLuSolver, IndefiniteNeedsPivoting) {
    // Tiny zero-diagonal matrix that forces a row pivot:
    // [0 1; 1 1] x = [1; 2] -> x = [1; 1]
    SparsityBuilder sb(2);
    sb.add(0, 1); sb.add(1, 0); sb.add(1, 1);
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 1), 1.0);
    mat.add(pat.offset(1, 0), 1.0);
    mat.add(pat.offset(1, 1), 1.0);
    check_parity(pat, mat, {1.0, 1.0}, 1e-12);
}

TEST(AmdLuSolver, ZeroDiagBlock4x4) {
    // Saddle-point-like: [[0 0 1 0],[0 0 1 1],[1 1 5 0],[0 1 0 3]]
    int n = 4;
    SparsityBuilder sb(n);
    auto E = [&](int r, int c) { sb.add(r, c); };
    E(0,2); E(1,2); E(1,3); E(2,0); E(2,1); E(2,2); E(3,1); E(3,3);
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    mat.add(pat.offset(0,2), 1.0);
    mat.add(pat.offset(1,2), 1.0);
    mat.add(pat.offset(1,3), 1.0);
    mat.add(pat.offset(2,0), 1.0);
    mat.add(pat.offset(2,1), 1.0);
    mat.add(pat.offset(2,2), 5.0);
    mat.add(pat.offset(3,1), 1.0);
    mat.add(pat.offset(3,3), 3.0);
    check_parity(pat, mat, {2.0, -1.0, 0.5, 1.5}, 1e-9);
}

TEST(AmdLuSolver, DiagGminApplied) {
    // Singular without gmin (zero diagonal), nonsingular with gmin on diagonal.
    // A = [[0 0],[0 0]] + gmin*I. With gmin=1e-3, A = 1e-3 I -> x = b/1e-3.
    SparsityBuilder sb(2);
    sb.add(0, 0); sb.add(1, 1);
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 0.0);
    mat.add(pat.offset(1, 1), 0.0);

    double gmin = 1e-3;
    std::vector<double> rhs = {1.0, 2.0};

    NeoSolver neo;
    neo.symbolic(pat);
    ASSERT_FALSE(neo.numeric(pat, mat, gmin));
    std::vector<double> rhs_neo = rhs;
    neo.solve(rhs_neo);

    AmdLuSolver amd;
    amd.symbolic(pat);
    ASSERT_FALSE(amd.numeric(pat, mat, gmin));
    std::vector<double> rhs_amd = rhs;
    amd.solve(rhs_amd);

    for (int i = 0; i < 2; ++i)
        EXPECT_NEAR(rhs_amd[i], rhs_neo[i], 1e-9) << "gmin parity at " << i;
}

TEST(AmdLuSolver, RefactorizeChangesValues) {
    int n = 40;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i - 1);
        if (i < n - 1) sb.add(i, i + 1);
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    for (int i = 0; i < n; ++i) {
        mat.add(pat.offset(i, i), 4.0);
        if (i > 0) mat.add(pat.offset(i, i - 1), -1.0);
        if (i < n - 1) mat.add(pat.offset(i, i + 1), -1.0);
    }

    AmdLuSolver amd;
    amd.symbolic(pat);
    ASSERT_FALSE(amd.numeric(pat, mat));

    // New values
    mat.clear();
    for (int i = 0; i < n; ++i) {
        mat.add(pat.offset(i, i), 8.0);
        if (i > 0) mat.add(pat.offset(i, i - 1), -2.0);
        if (i < n - 1) mat.add(pat.offset(i, i + 1), -2.0);
    }
    ASSERT_FALSE(amd.refactorize(mat));

    std::vector<double> x_true(n, 1.0);
    std::vector<double> rhs = make_rhs(pat, mat, x_true);
    amd.solve(rhs);
    for (int i = 0; i < n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-10);
}

// Refactor fast path: after numeric(), change values, refactorize(), and assert
// the solve matches a fresh-from-numeric() solve of the SAME changed matrix.
// Also prove the fast (replay) path is actually taken (counter), not a fallback.
TEST(AmdLuSolver, RefactorFastPathMatchesFreshFactor) {
    int n = 50;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i - 1);
        if (i < n - 1) sb.add(i, i + 1);
        if (i + 2 < n) sb.add(i, i + 2);  // a little asymmetry/fill
    }
    SparsityPattern pat = sb.build();

    auto fill = [&](NumericMatrix& m, double s) {
        for (int i = 0; i < n; ++i) {
            m.add(pat.offset(i, i), 10.0 * s + 0.1 * i);
            if (i > 0) m.add(pat.offset(i, i - 1), -1.0 * s);
            if (i < n - 1) m.add(pat.offset(i, i + 1), -1.5 * s);
            if (i + 2 < n) m.add(pat.offset(i, i + 2), -0.3 * s);
        }
    };

    // Initial full factor on scale s0.
    NumericMatrix mat0(pat);
    fill(mat0, 1.0);
    AmdLuSolver amd;
    amd.symbolic(pat);
    ASSERT_FALSE(amd.numeric(pat, mat0));
    EXPECT_EQ(amd.refactor_fast_count(), 0);

    // Change values, then refactorize (should take fast path).
    NumericMatrix mat1(pat);
    fill(mat1, 1.7);
    ASSERT_FALSE(amd.refactorize(mat1));
    EXPECT_EQ(amd.refactor_fast_count(), 1) << "fast replay path not taken";
    EXPECT_EQ(amd.refactor_fallback_count(), 0) << "unexpected fallback";

    // Fresh-from-numeric reference solve of the SAME changed matrix.
    AmdLuSolver fresh;
    fresh.symbolic(pat);
    ASSERT_FALSE(fresh.numeric(pat, mat1));

    std::vector<double> x_true(n);
    for (int i = 0; i < n; ++i) x_true[i] = std::sin(0.2 * i) + 1.3;
    std::vector<double> rhs_ref = make_rhs(pat, mat1, x_true);
    std::vector<double> rhs_amd = rhs_ref;
    fresh.solve(rhs_ref);
    amd.solve(rhs_amd);
    for (int i = 0; i < n; ++i) {
        EXPECT_NEAR(rhs_amd[i], x_true[i], 1e-9) << "refactor vs x_true at " << i;
        EXPECT_NEAR(rhs_amd[i], rhs_ref[i], 1e-12)
            << "refactor vs fresh factor at " << i;  // bit-identical structure
    }

    // A second refactor with yet another value set still uses the fast path.
    NumericMatrix mat2(pat);
    fill(mat2, 0.6);
    ASSERT_FALSE(amd.refactorize(mat2));
    EXPECT_EQ(amd.refactor_fast_count(), 2);
    EXPECT_EQ(amd.refactor_fallback_count(), 0);
    std::vector<double> rhs2 = make_rhs(pat, mat2, x_true);
    amd.solve(rhs2);
    for (int i = 0; i < n; ++i)
        EXPECT_NEAR(rhs2[i], x_true[i], 1e-9) << "second refactor at " << i;
}

// Identical input reuses the factors from the last replay, giving solutions
// bit-identical to a solver that replays every time; changed values or gmin
// never reuse stale factors.
TEST(AmdLuSolver, ReuseIdenticalMatchesReplay) {
    const int n = 40;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i - 1);
        if (i < n - 1) sb.add(i, i + 1);
        if (i + 3 < n) sb.add(i, i + 3);
    }
    SparsityPattern pat = sb.build();
    auto fill = [&](NumericMatrix& m, double s) {
        for (int i = 0; i < n; ++i) {
            m.add(pat.offset(i, i), 8.0 * s + 0.05 * i);
            if (i > 0) m.add(pat.offset(i, i - 1), -1.1 * s);
            if (i < n - 1) m.add(pat.offset(i, i + 1), -0.9 * s);
            if (i + 3 < n) m.add(pat.offset(i, i + 3), -0.4 * s);
        }
    };
    std::vector<double> b(n);
    for (int i = 0; i < n; ++i) b[i] = std::cos(0.3 * i);

    AmdLuSolver reuse, replay;
    reuse.set_reuse_identical(true);
    NumericMatrix mat(pat);
    fill(mat, 1.0);
    for (AmdLuSolver* s : {&reuse, &replay}) {
        s->symbolic(pat);
        ASSERT_FALSE(s->numeric(pat, mat));
    }
    auto expect_same = [&](double gmin) {
        ASSERT_FALSE(reuse.refactorize(mat, gmin));
        ASSERT_FALSE(replay.refactorize(mat, gmin));
        std::vector<double> x_reuse = b, x_replay = b;
        reuse.solve(x_reuse);
        replay.solve(x_replay);
        for (int i = 0; i < n; ++i) EXPECT_EQ(x_reuse[i], x_replay[i]) << "row " << i;
    };

    expect_same(1e-12);  // first replay records the input
    expect_same(1e-12);  // identical input: reused
    EXPECT_EQ(reuse.refactor_reuse_count(), 1);
    expect_same(1e-12);
    EXPECT_EQ(reuse.refactor_reuse_count(), 2);

    expect_same(1e-3);  // a different diagonal gmin is a different matrix
    EXPECT_EQ(reuse.refactor_reuse_count(), 2);

    NumericMatrix changed(pat);
    fill(changed, 1.5);
    mat = changed;
    expect_same(1e-3);  // changed values are refactored
    EXPECT_EQ(reuse.refactor_reuse_count(), 2);
    expect_same(1e-3);
    EXPECT_EQ(reuse.refactor_reuse_count(), 3);

    // numeric() starts over: the next identical refactorize replays.
    ASSERT_FALSE(reuse.numeric(pat, mat, 1e-3));
    ASSERT_FALSE(replay.numeric(pat, mat, 1e-3));
    expect_same(1e-3);
    EXPECT_EQ(reuse.refactor_reuse_count(), 3);
    EXPECT_EQ(replay.refactor_reuse_count(), 0);
}

// Refactor fallback: drive a previously-good diagonal pivot near zero so the
// reused pivot fails the growth check. Assert it falls back to a full factor
// AND still solves correctly (the fallback re-pivots).
TEST(AmdLuSolver, RefactorFallbackOnUnstablePivot) {
    // 3x3 dense. First factor with a strong diagonal so pivots = diagonal.
    int n = 3;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) sb.add(i, j);
    SparsityPattern pat = sb.build();

    NumericMatrix mat0(pat);
    // Diagonally dominant: pivots are the diagonal entries.
    double a0[3][3] = {{10, 1, 2}, {1, 12, 3}, {2, 1, 15}};
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) mat0.add(pat.offset(i, j), a0[i][j]);

    AmdLuSolver amd;
    amd.symbolic(pat);
    ASSERT_FALSE(amd.numeric(pat, mat0));

    // New values: collapse the (0,0) diagonal to ~0 while making the matrix
    // still nonsingular overall. Reusing the old pivot (row 0 at step for col 0)
    // would yield a tiny U(0,0) -> growth check trips -> fallback re-pivots.
    NumericMatrix mat1(pat);
    double a1[3][3] = {{1e-12, 1, 2}, {1, 12, 3}, {2, 1, 15}};
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) mat1.add(pat.offset(i, j), a1[i][j]);

    ASSERT_FALSE(amd.refactorize(mat1));
    EXPECT_GE(amd.refactor_fallback_count(), 1) << "expected pivot fallback";

    // Still solves correctly (compare against NeoSolver on the same matrix).
    std::vector<double> x_true = {2.0, -1.0, 0.5};
    std::vector<double> rhs = make_rhs(pat, mat1, x_true);

    NeoSolver neo;
    neo.symbolic(pat);
    ASSERT_FALSE(neo.numeric(pat, mat1));
    std::vector<double> rhs_neo = rhs;
    neo.solve(rhs_neo);

    std::vector<double> rhs_amd = rhs;
    amd.solve(rhs_amd);
    for (int i = 0; i < n; ++i) {
        EXPECT_NEAR(rhs_amd[i], x_true[i], 1e-7) << "fallback solve at " << i;
        EXPECT_NEAR(rhs_amd[i], rhs_neo[i], 1e-7) << "fallback vs neo at " << i;
    }
}

// A large entry above the diagonal is not a pivot candidate: replay keeps a
// diagonal pivot that still passes the threshold test against its column's
// candidates instead of re-pivoting.
TEST(AmdLuSolver, RefactorKeepsPivotDespiteLargeUpperEntry) {
    SparsityBuilder sb(2);
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) sb.add(i, j);
    SparsityPattern pat = sb.build();
    auto fill = [&](NumericMatrix& m, double s) {
        m.add(pat.offset(0, 0), 1.0 * s);
        m.add(pat.offset(0, 1), 1e4 * s);
        m.add(pat.offset(1, 0), 0.0);
        m.add(pat.offset(1, 1), 1.0 * s);
    };
    NumericMatrix mat0(pat), mat1(pat);
    fill(mat0, 1.0);
    fill(mat1, 2.0);

    AmdLuSolver amd;
    amd.symbolic(pat);
    ASSERT_FALSE(amd.numeric(pat, mat0));
    ASSERT_FALSE(amd.refactorize(mat1));
    EXPECT_EQ(amd.refactor_fast_count(), 1);
    EXPECT_EQ(amd.refactor_fallback_count(), 0);

    std::vector<double> x_true = {0.5, -2.0};
    std::vector<double> rhs = make_rhs(pat, mat1, x_true);
    amd.solve(rhs);
    for (int i = 0; i < 2; ++i) EXPECT_NEAR(rhs[i], x_true[i], 1e-9);
}

// gmin must be applied identically on the refactor fast path.
TEST(AmdLuSolver, RefactorAppliesGmin) {
    int n = 30;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i - 1);
        if (i < n - 1) sb.add(i, i + 1);
    }
    SparsityPattern pat = sb.build();
    auto fill = [&](NumericMatrix& m, double s) {
        for (int i = 0; i < n; ++i) {
            m.add(pat.offset(i, i), 3.0 * s);
            if (i > 0) m.add(pat.offset(i, i - 1), -1.0 * s);
            if (i < n - 1) m.add(pat.offset(i, i + 1), -1.0 * s);
        }
    };
    double gmin = 1e-2;

    NumericMatrix mat0(pat); fill(mat0, 1.0);
    AmdLuSolver amd; amd.symbolic(pat);
    ASSERT_FALSE(amd.numeric(pat, mat0, gmin));

    NumericMatrix mat1(pat); fill(mat1, 1.4);
    ASSERT_FALSE(amd.refactorize(mat1, gmin));
    EXPECT_EQ(amd.refactor_fast_count(), 1);

    // Fresh factor of the same matrix+gmin as reference.
    AmdLuSolver fresh; fresh.symbolic(pat);
    ASSERT_FALSE(fresh.numeric(pat, mat1, gmin));

    std::vector<double> rhs(n);
    for (int i = 0; i < n; ++i) rhs[i] = (i % 4) + 1.0;
    std::vector<double> rhs_amd = rhs, rhs_fresh = rhs;
    amd.solve(rhs_amd);
    fresh.solve(rhs_fresh);
    for (int i = 0; i < n; ++i)
        EXPECT_NEAR(rhs_amd[i], rhs_fresh[i], 1e-12) << "gmin refactor at " << i;
}

TEST(AmdLuSolver, StructurallySingular) {
    // Empty column 1 -> structurally singular.
    SparsityBuilder sb(2);
    sb.add(0, 0); sb.add(1, 0);
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 1.0);
    mat.add(pat.offset(1, 0), 1.0);
    AmdLuSolver amd;
    amd.symbolic(pat);
    EXPECT_TRUE(amd.numeric(pat, mat));  // singular
}

TEST(AmdLuSolver, Complex1x1) {
    SparsityBuilder sb(1);
    sb.add(0, 0);
    SparsityPattern pat = sb.build();
    AmdLuSolver amd;
    amd.symbolic(pat);
    std::vector<double> ax = {3.0, 4.0};  // (3+4i)
    amd.numeric_complex(pat, ax);
    std::vector<double> rhs = {11.0, 2.0};
    amd.solve_complex(rhs);
    EXPECT_NEAR(rhs[0], 1.64, 1e-10);
    EXPECT_NEAR(rhs[1], -1.52, 1e-10);
}

namespace {

using cplx = std::complex<double>;

// Random nonsymmetric complex system G + j*omega*C on a sparse pattern. Every
// fourth diagonal is structurally present but zero, as for MNA branch rows,
// so the factorization has to pivot off the diagonal.
struct ComplexSystem {
    SparsityPattern pat;
    std::vector<double> g, c;  // per value slot

    static ComplexSystem build(int n, unsigned seed) {
        std::mt19937 rng(seed);
        std::uniform_real_distribution<double> ud(-1.0, 1.0);
        std::uniform_int_distribution<int> nd(0, n - 1);
        SparsityBuilder sb(n);
        for (int i = 0; i < n; ++i) {
            sb.add(i, i);
            sb.add(i, (i + 1) % n);
            sb.add((i + 1) % n, i);
        }
        for (int e = 0; e < 2 * n; ++e) sb.add(nd(rng), nd(rng));
        ComplexSystem sys{sb.build(), {}, {}};
        const int32_t nnz = sys.pat.nnz();
        sys.g.assign(nnz, 0.0);
        sys.c.assign(nnz, 0.0);
        for (auto& [r, col] : sys.pat.entries()) {
            const int32_t k = sys.pat.offset(r, col);
            if (r == col) {
                if (r % 4 == 3) continue;
                sys.g[k] = 4.0 + ud(rng);
                sys.c[k] = 1.0 + 0.5 * ud(rng);
            } else {
                sys.g[k] = ud(rng);
                sys.c[k] = 0.3 * ud(rng);
            }
        }
        return sys;
    }

    std::vector<double> ax(double omega) const {
        std::vector<double> out(2 * g.size());
        for (std::size_t k = 0; k < g.size(); ++k) {
            out[2 * k] = g[k];
            out[2 * k + 1] = omega * c[k];
        }
        return out;
    }

    // Interleaved A*x (or A^T*x) for the matrix at `omega`.
    std::vector<double> apply(double omega, const std::vector<cplx>& x,
                              bool transpose) const {
        std::vector<cplx> y(x.size());
        for (auto& [r, col] : pat.entries()) {
            const int32_t k = pat.offset(r, col);
            const cplx a(g[k], omega * c[k]);
            if (transpose) y[col] += a * x[r];
            else y[r] += a * x[col];
        }
        std::vector<double> out(2 * y.size());
        for (std::size_t i = 0; i < y.size(); ++i) {
            out[2 * i] = y[i].real();
            out[2 * i + 1] = y[i].imag();
        }
        return out;
    }
};

std::vector<cplx> complex_x_true(int n) {
    std::vector<cplx> x(n);
    for (int i = 0; i < n; ++i) x[i] = {std::sin(0.3 * i) + 1.0, std::cos(0.7 * i)};
    return x;
}

void expect_solution(const std::vector<double>& got, const std::vector<cplx>& want,
                     double tol, const char* what) {
    for (std::size_t i = 0; i < want.size(); ++i) {
        EXPECT_NEAR(got[2 * i], want[i].real(), tol) << what << " re at " << i;
        EXPECT_NEAR(got[2 * i + 1], want[i].imag(), tol) << what << " im at " << i;
    }
}

}  // namespace

// Complex factor + solve and transposed solve agree with NeoSolver and with
// the known solution.
TEST(AmdLuSolver, ComplexMatchesNeoSolver) {
    const int n = 60;
    ComplexSystem sys = ComplexSystem::build(n, 777);
    const double omega = 0.8;
    const std::vector<double> ax = sys.ax(omega);
    const std::vector<cplx> x_true = complex_x_true(n);

    AmdLuSolver amd;
    amd.symbolic(sys.pat);
    amd.numeric_complex(sys.pat, ax);
    NeoSolver neo;
    neo.symbolic(sys.pat);
    neo.numeric_complex(sys.pat, ax);

    for (bool transpose : {false, true}) {
        std::vector<double> rhs_amd = sys.apply(omega, x_true, transpose);
        std::vector<double> rhs_neo = rhs_amd;
        if (transpose) {
            amd.solve_complex_transposed(rhs_amd);
            neo.solve_complex_transposed(rhs_neo);
        } else {
            amd.solve_complex(rhs_amd);
            neo.solve_complex(rhs_neo);
        }
        expect_solution(rhs_amd, x_true, 1e-9, transpose ? "A^T vs x" : "A vs x");
        for (int i = 0; i < 2 * n; ++i)
            EXPECT_NEAR(rhs_amd[i], rhs_neo[i], 1e-9)
                << (transpose ? "A^T" : "A") << " vs NeoSolver at " << i;
    }
}

// A new frequency replays the stored pivot order and matches a fresh
// factorization; a value change that weakens a reused pivot falls back to a
// full factorization.
TEST(AmdLuSolver, ComplexRefactorReplayAndFallback) {
    const int n = 50;
    ComplexSystem sys = ComplexSystem::build(n, 4242);
    const std::vector<cplx> x_true = complex_x_true(n);

    AmdLuSolver amd;
    amd.symbolic(sys.pat);
    amd.numeric_complex(sys.pat, sys.ax(0.5));

    const double omega = 0.9;
    const std::vector<double> ax1 = sys.ax(omega);
    ASSERT_FALSE(amd.refactorize_complex(ax1));
    EXPECT_EQ(amd.refactor_fast_count(), 1);
    EXPECT_EQ(amd.refactor_fallback_count(), 0);

    AmdLuSolver fresh;
    fresh.symbolic(sys.pat);
    fresh.numeric_complex(sys.pat, ax1);
    for (bool transpose : {false, true}) {
        std::vector<double> rhs = sys.apply(omega, x_true, transpose);
        std::vector<double> rhs_fresh = rhs;
        if (transpose) {
            amd.solve_complex_transposed(rhs);
            fresh.solve_complex_transposed(rhs_fresh);
        } else {
            amd.solve_complex(rhs);
            fresh.solve_complex(rhs_fresh);
        }
        expect_solution(rhs, x_true, 1e-9, "replay");
        for (int i = 0; i < 2 * n; ++i)
            EXPECT_NEAR(rhs[i], rhs_fresh[i], 1e-12) << "replay vs fresh at " << i;
    }

    // Shrink every diagonal: replaying the stored pivots must reject a
    // collapsed one and re-pivot.
    ComplexSystem weak = sys;
    for (auto& [r, col] : weak.pat.entries()) {
        if (r != col) continue;
        const int32_t k = weak.pat.offset(r, col);
        weak.g[k] *= 1e-14;
        weak.c[k] *= 1e-14;
    }
    ASSERT_FALSE(amd.refactorize_complex(weak.ax(omega)));
    EXPECT_EQ(amd.refactor_fallback_count(), 1);
    std::vector<double> rhs = weak.apply(omega, x_true, false);
    amd.solve_complex(rhs);
    expect_solution(rhs, x_true, 1e-8, "fallback");
}

TEST(AmdLuSolver, ComplexSingularThrows) {
    SparsityBuilder sb(2);
    sb.add(0, 0); sb.add(1, 0);
    SparsityPattern pat = sb.build();
    AmdLuSolver amd;
    amd.symbolic(pat);
    std::vector<double> ax = {1.0, 1.0, 2.0, 0.5};
    EXPECT_TRUE(amd.factor_complex(ax));
    EXPECT_THROW(amd.numeric_complex(pat, ax), std::runtime_error);
}

// A pivot rejected part-way through a replay restarts the pivoting at that
// column. Random unsymmetric matrices with entries that swing over several
// decades reject pivots at many different columns; every solution must still
// satisfy its own system.
TEST(AmdLuSolver, ResumedPivotingSolvesEachSystem) {
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> value(-1.0, 1.0);
    std::uniform_real_distribution<double> decade(-5.0, 0.0);
    std::uniform_int_distribution<int> node(0, 39);
    const int n = 40;
    SparsityBuilder sb(n);
    for (int i = 0; i < n; ++i) {
        sb.add(i, i);
        sb.add(i, (i + 1) % n);
        for (int k = 0; k < 3; ++k) sb.add(i, node(rng));
    }
    SparsityPattern pat = sb.build();
    std::vector<double> x_true(n);
    for (double& x : x_true) x = 1.0 + value(rng);

    AmdLuSolver amd;
    amd.symbolic(pat);
    for (int round = 0; round < 60; ++round) {
        NumericMatrix mat(pat);
        for (auto& [r, c] : pat.entries())
            mat.add(pat.offset(r, c),
                    c == (r + 1) % n ? 2.0 + value(rng)
                                     : value(rng) * std::pow(10.0, decade(rng)));
        ASSERT_FALSE(round == 0 ? amd.numeric(pat, mat) : amd.refactorize(mat));
        const std::vector<double> rhs = make_rhs(pat, mat, x_true);
        std::vector<double> x = rhs;
        amd.solve(x);
        const std::vector<double> back = make_rhs(pat, mat, x);
        for (int i = 0; i < n; ++i) EXPECT_NEAR(back[i], rhs[i], 1e-7) << round;
    }
    EXPECT_GT(amd.refactor_fallback_count(), 0);
}

// Rows of a circuit matrix have different units. [1 1e17; 1 1] loses the
// second equation when the first row provides the pivot of column 0, which
// only a test that weights each row by its largest entry can see. The mirrored
// matrix covers either column order.
TEST(AmdLuSolver, PivotTestWeightsRows) {
    SparsityBuilder sb(2);
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) sb.add(i, j);
    SparsityPattern pat = sb.build();
    for (int big : {0, 1}) {
        NumericMatrix mat(pat);
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j)
                mat.add(pat.offset(i, j), i == big && j != big ? 1e17 : 1.0);
        AmdLuSolver amd;
        amd.symbolic(pat);
        ASSERT_FALSE(amd.numeric(pat, mat));
        std::vector<double> x = make_rhs(pat, mat, {1.0, 1.0});
        amd.solve(x);
        EXPECT_NEAR(x[0], 1.0, 1e-12) << big;
        EXPECT_NEAR(x[1], 1.0, 1e-12) << big;
    }
}

// Voltage-source branches have zero diagonals, so the pivots leave the
// diagonal and the column ordering is reviewed after a number of replays.
// Whichever ordering is kept, factor, replay and solve must agree.
TEST(AmdLuSolver, OrderingReviewKeepsSolution) {
    const int nodes = 60, sources = 40, n = nodes + sources;
    std::mt19937 rng(11);
    std::uniform_int_distribution<int> node(0, nodes - 1);
    SparsityBuilder sb(n);
    std::vector<std::array<int, 2>> resistors;
    for (int i = 0; i < nodes; ++i) {
        sb.add(i, i);
        for (int k = 0; k < 2; ++k) {
            const int j = node(rng);
            if (j == i) continue;
            resistors.push_back({i, j});
            sb.add(i, j); sb.add(j, i);
        }
    }
    for (int s = 0; s < sources; ++s) { sb.add(s, nodes + s); sb.add(nodes + s, s); }
    SparsityPattern pat = sb.build();
    AmdLuSolver amd;
    amd.symbolic(pat);
    std::vector<double> x_true(n);
    for (int i = 0; i < n; ++i) x_true[i] = 0.1 * (i % 13) - 0.5;
    for (int round = 0; round < 40; ++round) {
        NumericMatrix mat(pat);
        const double g = 1e-3 * (1 + round);
        for (int i = 0; i < nodes; ++i) mat.add(pat.offset(i, i), 1e-6);
        for (auto [i, j] : resistors) {
            mat.add(pat.offset(i, i), g); mat.add(pat.offset(j, j), g);
            mat.add(pat.offset(i, j), -g); mat.add(pat.offset(j, i), -g);
        }
        for (int s = 0; s < sources; ++s) {
            mat.add(pat.offset(s, nodes + s), 1.0);
            mat.add(pat.offset(nodes + s, s), 1.0);
        }
        ASSERT_FALSE(round == 0 ? amd.numeric(pat, mat) : amd.refactorize(mat));
        std::vector<double> x = make_rhs(pat, mat, x_true);
        amd.solve(x);
        for (int i = 0; i < n; ++i) EXPECT_NEAR(x[i], x_true[i], 1e-9) << round;
    }
    // The review replaces at most one replay.
    EXPECT_GE(amd.refactor_fast_count(), 38);
    EXPECT_EQ(amd.refactor_fallback_count(), 0);
}
