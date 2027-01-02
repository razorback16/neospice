#include <gtest/gtest.h>
#include "core/neo_solver.hpp"
#include "core/matrix.hpp"
#include <cstdint>
#include <cstring>
#include <vector>

using namespace neospice;

static SparsityPattern make_dense_pattern(int32_t n) {
    SparsityBuilder sb(n);
    for (int32_t j = 0; j < n; ++j)
        for (int32_t i = 0; i < n; ++i)
            sb.add(i, j);
    return sb.build();
}

TEST(NeoSolver, Solve1x1) {
    SparsityPattern pat = make_dense_pattern(1);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 3.0);

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    std::vector<double> rhs = {9.0};
    solver.solve(rhs);
    EXPECT_NEAR(rhs[0], 3.0, 1e-12);
}

TEST(NeoSolver, Solve2x2) {
    // [2 1; 1 3]x = [5; 7] -> x = [1.6; 1.8]
    SparsityPattern pat = make_dense_pattern(2);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 2.0);
    mat.add(pat.offset(1, 0), 1.0);
    mat.add(pat.offset(0, 1), 1.0);
    mat.add(pat.offset(1, 1), 3.0);

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    std::vector<double> rhs = {5.0, 7.0};
    solver.solve(rhs);
    EXPECT_NEAR(rhs[0], 1.6, 1e-10);
    EXPECT_NEAR(rhs[1], 1.8, 1e-10);
}

TEST(NeoSolver, Solve5x5) {
    // Diagonally dominant 5x5
    int32_t n = 5;
    SparsityPattern pat = make_dense_pattern(n);
    NumericMatrix mat(pat);
    // Diagonal = 10, off-diag = 1
    for (int32_t i = 0; i < n; ++i)
        for (int32_t j = 0; j < n; ++j)
            mat.add(pat.offset(i, j), (i == j) ? 10.0 : 1.0);

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    // rhs = A * [1,2,3,4,5]
    std::vector<double> x_true = {1, 2, 3, 4, 5};
    std::vector<double> rhs(n, 0.0);
    for (int32_t i = 0; i < n; ++i)
        for (int32_t j = 0; j < n; ++j)
            rhs[i] += ((i == j) ? 10.0 : 1.0) * x_true[j];

    solver.solve(rhs);
    for (int32_t i = 0; i < n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-10);
}

TEST(NeoSolver, Refactorize) {
    SparsityPattern pat = make_dense_pattern(2);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 2.0);
    mat.add(pat.offset(1, 0), 1.0);
    mat.add(pat.offset(0, 1), 1.0);
    mat.add(pat.offset(1, 1), 3.0);

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    // New values: [4 2; 1 5]x = [14; 17] -> x = [2; 3]
    mat.clear();
    mat.add(pat.offset(0, 0), 4.0);
    mat.add(pat.offset(1, 0), 1.0);
    mat.add(pat.offset(0, 1), 2.0);
    mat.add(pat.offset(1, 1), 5.0);

    solver.refactorize(mat);

    std::vector<double> rhs = {14.0, 17.0};
    solver.solve(rhs);
    EXPECT_NEAR(rhs[0], 2.0, 1e-10);
    EXPECT_NEAR(rhs[1], 3.0, 1e-10);
}

// Fill a 5x5 matrix whose values depend on `scale`.
static void fill_scaled(const SparsityPattern& pat, NumericMatrix& mat, double scale) {
    mat.clear();
    for (int32_t i = 0; i < 5; ++i)
        for (int32_t j = 0; j < 5; ++j)
            mat.add(pat.offset(i, j), (i == j) ? 10.0 * scale : 1.0 + 0.1 * i - 0.2 * j);
}

TEST(NeoSolver, ReuseIdenticalMatchesFreshFactorization) {
    // Reused factors must give bit-identical solutions, and a changed matrix
    // must never reuse stale factors.
    SparsityPattern pat = make_dense_pattern(5);
    NumericMatrix mat(pat);
    NeoSolver reuse, fresh;
    reuse.set_reuse_identical(true);
    for (NeoSolver* s : {&reuse, &fresh}) {
        s->symbolic(pat);
        fill_scaled(pat, mat, 1.0);
        s->numeric(pat, mat);
    }
    const std::vector<double> b = {1.0, -2.0, 3.0, 0.5, 4.0};
    for (double scale : {2.0, 2.0, 2.0, 3.0, 3.0, 2.0}) {
        fill_scaled(pat, mat, scale);
        ASSERT_FALSE(reuse.refactorize(mat, 1e-12));
        ASSERT_FALSE(fresh.refactorize(mat, 1e-12));
        std::vector<double> x_reuse = b, x_fresh = b;
        reuse.solve(x_reuse);
        fresh.solve(x_fresh);
        for (int32_t i = 0; i < 5; ++i)
            EXPECT_EQ(x_reuse[i], x_fresh[i]) << "scale " << scale << " row " << i;
    }
    // A different diagonal gmin is a different matrix.
    fill_scaled(pat, mat, 2.0);
    ASSERT_FALSE(reuse.refactorize(mat, 1e-3));
    ASSERT_FALSE(fresh.refactorize(mat, 1e-3));
    std::vector<double> x_reuse = b, x_fresh = b;
    reuse.solve(x_reuse);
    fresh.solve(x_fresh);
    for (int32_t i = 0; i < 5; ++i)
        EXPECT_EQ(x_reuse[i], x_fresh[i]);
}

TEST(NeoSolver, SolveBeforeSymbolicThrows) {
    NeoSolver solver;
    std::vector<double> rhs = {1.0};
    EXPECT_THROW(solver.solve(rhs), std::logic_error);
}

TEST(NeoSolver, NumericBeforeSymbolicThrows) {
    NeoSolver solver;
    SparsityPattern pat = make_dense_pattern(2);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 1.0);
    mat.add(pat.offset(1, 1), 1.0);
    EXPECT_THROW(solver.numeric(pat, mat), std::logic_error);
}

TEST(NeoSolver, RefactorizeBeforeNumericThrows) {
    NeoSolver solver;
    SparsityPattern pat = make_dense_pattern(2);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 1.0);
    mat.add(pat.offset(1, 1), 1.0);
    solver.symbolic(pat);
    EXPECT_THROW(solver.refactorize(mat), std::logic_error);
}

TEST(NeoSolver, SolveSizeMismatchThrows) {
    SparsityPattern pat = make_dense_pattern(2);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 1.0);
    mat.add(pat.offset(1, 1), 1.0);

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    std::vector<double> rhs = {1.0};  // wrong size
    EXPECT_THROW(solver.solve(rhs), std::invalid_argument);
}

TEST(NeoSolver, ComplexBeforeSymbolicThrows) {
    NeoSolver solver;
    SparsityPattern pat = make_dense_pattern(2);
    std::vector<double> ax = {1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    std::vector<double> rhs = {1.0, 0.0, 0.0, 0.0};

    EXPECT_THROW(solver.numeric_complex(pat, ax), std::logic_error);
    EXPECT_THROW(solver.refactorize_complex(ax), std::logic_error);
    EXPECT_THROW(solver.solve_complex(rhs), std::logic_error);
}

TEST(NeoSolver, ComplexSolve1x1) {
    // (3+4i)x = (11+2i) -> x = (11+2i)(3-4i)/25 = (41-38i)/25 = (1.64, -1.52)
    SparsityPattern pat = make_dense_pattern(1);
    NeoSolver solver;
    solver.symbolic(pat);

    // ax: interleaved [real, imag] for each CSC entry
    std::vector<double> ax = {3.0, 4.0};  // (3+4i)
    solver.numeric_complex(pat, ax);

    std::vector<double> rhs = {11.0, 2.0};  // (11+2i)
    solver.solve_complex(rhs);
    EXPECT_NEAR(rhs[0], 1.64, 1e-10);
    EXPECT_NEAR(rhs[1], -1.52, 1e-10);
}

TEST(NeoSolver, FailedComplexFactorizationInvalidatesPreviousFactors) {
    auto pat = make_dense_pattern(1);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 3.0);
    NeoSolver solver;
    solver.symbolic(pat);
    ASSERT_FALSE(solver.numeric(pat, mat));

    EXPECT_THROW(solver.numeric_complex(pat, {0.0, 0.0}), std::runtime_error);
    std::vector<double> rhs = {9.0};
    std::vector<double> complex_rhs = {9.0, 0.0};
    EXPECT_THROW(solver.solve(rhs), std::logic_error);
    EXPECT_THROW(solver.solve_transposed(rhs), std::logic_error);
    EXPECT_THROW(solver.solve_complex(complex_rhs), std::logic_error);

    solver.numeric_complex(pat, {3.0, 0.0});
    solver.solve_complex(complex_rhs);
    EXPECT_NEAR(complex_rhs[0], 3.0, 1e-12);
    EXPECT_NEAR(complex_rhs[1], 0.0, 1e-12);
    EXPECT_THROW(solver.numeric_complex(pat, {0.0, 0.0}), std::runtime_error);
    EXPECT_THROW(solver.solve_complex(complex_rhs), std::logic_error);
}

TEST(NeoSolver, ComplexSolve2x2) {
    // [(2+1i) (1+0i)] [x0]   [(5+3i)]
    // [(0+0i) (3+2i)] [x1] = [(6+4i)]
    // x1 = (6+4i)/(3+2i) = (26/13, 0/13) = (2, 0)
    // x0 = ((5+3i) - (1+0i)*(2+0i)) / (2+1i) = (3+3i)/(2+1i) = (9/5, 3/5) = (1.8, 0.6)
    SparsityPattern pat = make_dense_pattern(2);
    NeoSolver solver;
    solver.symbolic(pat);

    // CSC order: col 0: (0,0)=(2+1i), (1,0)=(0+0i); col 1: (0,1)=(1+0i), (1,1)=(3+2i)
    std::vector<double> ax = {
        2.0, 1.0,   // (0,0): 2+1i
        0.0, 0.0,   // (1,0): 0+0i
        1.0, 0.0,   // (0,1): 1+0i
        3.0, 2.0    // (1,1): 3+2i
    };
    solver.numeric_complex(pat, ax);

    std::vector<double> rhs = {5.0, 3.0, 6.0, 4.0};  // [(5+3i), (6+4i)]
    solver.solve_complex(rhs);
    EXPECT_NEAR(rhs[0], 1.8, 1e-10);
    EXPECT_NEAR(rhs[1], 0.6, 1e-10);
    EXPECT_NEAR(rhs[2], 2.0, 1e-10);
    EXPECT_NEAR(rhs[3], 0.0, 1e-10);
}

TEST(NeoSolver, ComplexRefactorize) {
    SparsityPattern pat = make_dense_pattern(2);
    NeoSolver solver;
    solver.symbolic(pat);

    // First factorization
    std::vector<double> ax1 = {2.0, 1.0, 0.0, 0.0, 1.0, 0.0, 3.0, 2.0};
    solver.numeric_complex(pat, ax1);
    std::vector<double> rhs1 = {5.0, 3.0, 6.0, 4.0};
    solver.solve_complex(rhs1);

    // Refactorize with new values: [(4+0i) (1+1i); (2+0i) (3+0i)]
    std::vector<double> ax2 = {4.0, 0.0, 2.0, 0.0, 1.0, 1.0, 3.0, 0.0};
    solver.refactorize_complex(ax2);

    // Solve and verify via A*x = b
    // A = [(4+0i)(1+1i); (2+0i)(3+0i)]
    // rhs = [(10+2i); (8+0i)]
    std::vector<double> rhs2 = {10.0, 2.0, 8.0, 0.0};
    solver.solve_complex(rhs2);

    // Verify by computing A*x and checking it equals b
    // x0 = rhs2[0] + i*rhs2[1], x1 = rhs2[2] + i*rhs2[3]
    double x0r = rhs2[0], x0i = rhs2[1], x1r = rhs2[2], x1i = rhs2[3];
    // row 0: (4+0i)*x0 + (1+1i)*x1
    double b0r = 4.0*x0r + (x1r - x1i);
    double b0i = 4.0*x0i + (x1i + x1r);
    // row 1: (2+0i)*x0 + (3+0i)*x1
    double b1r = 2.0*x0r + 3.0*x1r;
    double b1i = 2.0*x0i + 3.0*x1i;
    EXPECT_NEAR(b0r, 10.0, 1e-10);
    EXPECT_NEAR(b0i, 2.0, 1e-10);
    EXPECT_NEAR(b1r, 8.0, 1e-10);
    EXPECT_NEAR(b1i, 0.0, 1e-10);
}

TEST(NeoSolver, Solve24x24) {
    // Boundary of dense tier: tridiagonal 24x24
    int32_t n = 24;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i - 1);
        if (i < n - 1) sb.add(i, i + 1);
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    for (int32_t i = 0; i < n; ++i) {
        mat.add(pat.offset(i, i), 4.0);
        if (i > 0) mat.add(pat.offset(i, i - 1), -1.0);
        if (i < n - 1) mat.add(pat.offset(i, i + 1), -1.0);
    }

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    // Compute rhs = A * x_true, then verify solve recovers x_true
    std::vector<double> x_true(n);
    for (int32_t i = 0; i < n; ++i)
        x_true[i] = static_cast<double>(i + 1);

    std::vector<double> rhs(n, 0.0);
    for (auto& [r, c] : pat.entries())
        rhs[r] += mat.value(pat.offset(r, c)) * x_true[c];

    solver.solve(rhs);
    for (int32_t i = 0; i < n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-10);
}

TEST(NeoSolver, SparseTier25x25) {
    // 25x25 tridiagonal -- crosses dense/sparse boundary
    int32_t n = 25;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i-1);
        if (i < n-1) sb.add(i, i+1);
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    for (int32_t i = 0; i < n; ++i) {
        mat.add(pat.offset(i, i), 4.0);
        if (i > 0) mat.add(pat.offset(i, i-1), -1.0);
        if (i < n-1) mat.add(pat.offset(i, i+1), -1.0);
    }

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    // Compute rhs = A * x_true, then verify solve recovers x_true
    std::vector<double> x_true(n);
    for (int32_t i = 0; i < n; ++i)
        x_true[i] = static_cast<double>(i + 1);

    std::vector<double> rhs(n, 0.0);
    for (auto& [r, c] : pat.entries())
        rhs[r] += mat.value(pat.offset(r, c)) * x_true[c];

    solver.solve(rhs);
    for (int32_t i = 0; i < n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-10);
}

TEST(NeoSolver, SparseTier100x100) {
    // 100x100 banded sparse (diagonal + 3 sub/super-diagonals)
    int32_t n = 100;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);  // diagonal
    }
    // Add off-diagonal entries
    for (int32_t j = 0; j < n; ++j) {
        for (int32_t k = 1; k <= 3 && j+k < n; ++k) {
            sb.add(j+k, j);
            sb.add(j, j+k);
        }
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);

    // Diagonally dominant: diag = 20, off-diag = 1
    for (auto& [r, c] : pat.entries()) {
        mat.add(pat.offset(r, c), (r == c) ? 20.0 : 1.0);
    }

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    // Compute rhs = A * x_true, then verify solve recovers x_true
    std::vector<double> x_true(n);
    for (int32_t i = 0; i < n; ++i)
        x_true[i] = static_cast<double>(i % 7 + 1);

    std::vector<double> rhs(n, 0.0);
    for (auto& [r, c] : pat.entries())
        rhs[r] += mat.value(pat.offset(r, c)) * x_true[c];

    solver.solve(rhs);
    for (int32_t i = 0; i < n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-9);
}

TEST(NeoSolver, SparseTierRefactorize) {
    int32_t n = 50;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i-1);
        if (i < n-1) sb.add(i, i+1);
    }
    SparsityPattern pat = sb.build();
    NumericMatrix mat(pat);
    for (int32_t i = 0; i < n; ++i) {
        mat.add(pat.offset(i, i), 4.0);
        if (i > 0) mat.add(pat.offset(i, i-1), -1.0);
        if (i < n-1) mat.add(pat.offset(i, i+1), -1.0);
    }

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    // Refactorize with different values
    mat.clear();
    for (int32_t i = 0; i < n; ++i) {
        mat.add(pat.offset(i, i), 8.0);
        if (i > 0) mat.add(pat.offset(i, i-1), -2.0);
        if (i < n-1) mat.add(pat.offset(i, i+1), -2.0);
    }

    solver.refactorize(mat);

    // Compute rhs = A * x_true with refactored values, verify solve recovers x_true
    std::vector<double> x_true(n, 1.0);
    std::vector<double> rhs(n, 0.0);
    for (auto& [r, c] : pat.entries())
        rhs[r] += mat.value(pat.offset(r, c)) * x_true[c];

    solver.solve(rhs);
    for (int32_t i = 0; i < n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-10);
}

// ---------------------------------------------------------------------------
// 3D — Matrix scaling / equilibration
// ---------------------------------------------------------------------------

// Neutrality: with equilibration ON, a well-conditioned system must produce a
// result bit-identical (within 1e-15) to equilibration OFF. This guards the
// certified baseline — power-of-2 scaling only shifts exponents, so the
// unscaled solution is provably identical for well-conditioned systems.
TEST(NeoSolver, EquilibrateNeutralOnWellConditioned) {
    int32_t n = 5;
    SparsityPattern pat = make_dense_pattern(n);
    NumericMatrix mat(pat);
    for (int32_t i = 0; i < n; ++i)
        for (int32_t j = 0; j < n; ++j)
            mat.add(pat.offset(i, j), (i == j) ? 10.0 : 1.0);

    std::vector<double> x_true = {1, 2, 3, 4, 5};
    std::vector<double> rhs0(n, 0.0);
    for (int32_t i = 0; i < n; ++i)
        for (int32_t j = 0; j < n; ++j)
            rhs0[i] += ((i == j) ? 10.0 : 1.0) * x_true[j];

    // Reference: equilibration OFF (default).
    std::vector<double> rhs_off = rhs0;
    {
        NeoSolver solver;
        solver.symbolic(pat);
        solver.numeric(pat, mat);
        solver.solve(rhs_off);
    }

    // Equilibration ON.
    std::vector<double> rhs_on = rhs0;
    {
        NeoSolver solver;
        solver.set_equilibrate(true);
        solver.symbolic(pat);
        solver.numeric(pat, mat);
        solver.solve(rhs_on);
    }

    for (int32_t i = 0; i < n; ++i) {
        EXPECT_NEAR(rhs_on[i], rhs_off[i], 1e-15)
            << "equilibration perturbed the well-conditioned solution at " << i;
        EXPECT_NEAR(rhs_off[i], x_true[i], 1e-12);
    }
}

// Conditioning: an ill-conditioned system whose entries span ~1e8 (a 1 mOhm
// sense resistor next to a 100 MOhm feedback net). Equilibration must recover
// the analytic solution to tight tolerance.
TEST(NeoSolver, EquilibrateIllConditioned) {
    // 2x2: [ 1e8   1e8 ] [x0]   [ 2e8 ]            -> x = [1, 1]
    //      [ 1e-3 -1e-3] [x1] = [ 0   ]
    SparsityPattern pat = make_dense_pattern(2);
    NumericMatrix mat(pat);
    mat.add(pat.offset(0, 0), 1e8);
    mat.add(pat.offset(0, 1), 1e8);
    mat.add(pat.offset(1, 0), 1e-3);
    mat.add(pat.offset(1, 1), -1e-3);

    NeoSolver solver;
    solver.set_equilibrate(true);
    solver.symbolic(pat);
    solver.numeric(pat, mat);

    std::vector<double> rhs = {2e8, 0.0};
    solver.solve(rhs);
    EXPECT_NEAR(rhs[0], 1.0, 1e-9);
    EXPECT_NEAR(rhs[1], 1.0, 1e-9);
}

// Equilibration must also work through the refactorize() path (Newton re-solve
// reuses symbolic ordering), and must compose with diag_gmin regularization.
TEST(NeoSolver, EquilibrateRefactorizeAndGmin) {
    int32_t n = 4;
    SparsityPattern pat = make_dense_pattern(n);
    NumericMatrix mat(pat);
    // Wide dynamic range across rows.
    double scale[4] = {1e6, 1.0, 1e-4, 1e2};
    for (int32_t i = 0; i < n; ++i)
        for (int32_t j = 0; j < n; ++j)
            mat.add(pat.offset(i, j), scale[i] * ((i == j) ? 5.0 : 1.0));

    std::vector<double> x_true = {1, -2, 3, -4};
    auto build_rhs = [&]() {
        std::vector<double> r(n, 0.0);
        for (int32_t i = 0; i < n; ++i)
            for (int32_t j = 0; j < n; ++j)
                r[i] += scale[i] * ((i == j) ? 5.0 : 1.0) * x_true[j];
        return r;
    };

    NeoSolver solver;
    solver.set_equilibrate(true);
    solver.symbolic(pat);
    solver.numeric(pat, mat);  // first factor
    solver.refactorize(mat);   // exercise the refactorize path
    std::vector<double> rhs = build_rhs();
    solver.solve(rhs);
    for (int32_t i = 0; i < n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-9);
}

TEST(NeoSolver, SparseTierComplex50x50) {
    int32_t n = 50;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);
        if (i > 0) sb.add(i, i-1);
        if (i < n-1) sb.add(i, i+1);
    }
    SparsityPattern pat = sb.build();
    int32_t nnz = pat.nnz();

    // Build complex ax: diag = (10+1i), off-diag = (-1+0.5i)
    std::vector<double> ax(2 * nnz, 0.0);
    int32_t idx = 0;
    for (auto& [r, c] : pat.entries()) {
        if (r == c) { ax[2*idx] = 10.0; ax[2*idx+1] = 1.0; }
        else { ax[2*idx] = -1.0; ax[2*idx+1] = 0.5; }
        ++idx;
    }

    NeoSolver solver;
    solver.symbolic(pat);
    solver.numeric_complex(pat, ax);

    // Build known rhs from x_true, verify solve recovers x_true
    std::vector<double> x_true(2*n);
    for (int32_t i = 0; i < n; ++i) {
        x_true[2*i] = static_cast<double>(i+1);
        x_true[2*i+1] = 0.5;
    }

    // Compute rhs = A * x_true (complex matrix-vector multiply)
    std::vector<double> rhs(2*n, 0.0);
    idx = 0;
    for (auto& [r, c] : pat.entries()) {
        double ar = ax[2*idx], ai = ax[2*idx+1];
        double xr = x_true[2*c], xi = x_true[2*c+1];
        rhs[2*r]   += ar*xr - ai*xi;
        rhs[2*r+1] += ar*xi + ai*xr;
        ++idx;
    }

    solver.solve_complex(rhs);
    for (int32_t i = 0; i < 2*n; ++i)
        EXPECT_NEAR(rhs[i], x_true[i], 1e-9);
}

// ---------------------------------------------------------------------------
// clone(): an exact copy of the solver state
// ---------------------------------------------------------------------------

namespace {

// A 30x30 MNA-like pattern: a diagonal, a ring, a few long-range couplings
// and two zero-diagonal "branch" rows, so pivoting can create fill-ins.
SparsityPattern clone_test_pattern() {
    const int32_t n = 30;
    SparsityBuilder sb(n);
    for (int32_t i = 0; i < n; ++i) {
        sb.add(i, i);
        sb.add(i, (i + 1) % n);
        sb.add((i + 1) % n, i);
    }
    for (int32_t i = 0; i < n; i += 7) {
        sb.add(i, (i + 13) % n);
        sb.add((i + 13) % n, i);
    }
    return sb.build();
}

// Deterministic values; `scale` sets the size of a third of the diagonals,
// so a small scale makes those pivots fail the threshold test and reorder.
void fill_clone_test_values(const SparsityPattern& pat, NumericMatrix& mat,
                            uint32_t seed, double scale) {
    mat.clear();
    uint32_t s = seed;
    for (const auto& [r, c] : pat.entries()) {
        s = s * 1664525u + 1013904223u;
        const double v = static_cast<double>(s >> 8) / static_cast<double>(1u << 24) - 0.5;
        // The seed picks which third of the diagonals gets `scale`.
        const double diag = (static_cast<uint32_t>(r) + seed) % 3 == 0 ? scale : 3.0;
        double value = (r == c) ? diag * (1.0 + v) : v;
        if (r == c && (r == 5 || r == 17)) value = 0.0;
        mat.add(pat.offset(r, c), value);
    }
}

// Small diagonals reorder the matrix; large ones keep the order it has, so
// the result of a run of large ones depends on the solver's history.
constexpr double kReorderingScales[] = {1e-9, 3.0, 1e-6, 8.0};
constexpr double kKeepingScales[] = {3.0, 8.0, 2.0, 5.0};

std::vector<double> solve_sequence(NeoSolver& solver, const SparsityPattern& pat,
                                   uint32_t seed, const double (&scales)[4]) {
    NumericMatrix mat(pat);
    std::vector<double> out;
    for (int k = 0; k < 4; ++k) {
        fill_clone_test_values(pat, mat, seed + k, scales[k]);
        if (k % 2 == 0) solver.numeric(pat, mat, 1e-12);
        else solver.refactorize(mat, 1e-12);
        std::vector<double> rhs(pat.size());
        for (int32_t i = 0; i < pat.size(); ++i) rhs[i] = 1.0 + 0.1 * i;
        solver.solve(rhs);
        out.insert(out.end(), rhs.begin(), rhs.end());
    }
    std::vector<int32_t> rows, cols;
    if (solver.pivot_order(rows, cols)) {
        out.insert(out.end(), rows.begin(), rows.end());
        out.insert(out.end(), cols.begin(), cols.end());
    }
    return out;
}

void expect_bitwise_equal(const std::vector<double>& a, const std::vector<double>& b) {
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        EXPECT_EQ(std::memcmp(&a[i], &b[i], sizeof(double)), 0)
            << "entry " << i << ": " << a[i] << " vs " << b[i];
}

}  // namespace

// A transient continues with the matrix of its operating point, and an
// analysis with that of the one before it in the job: the new solver must
// reorder and fill in exactly as the old one would have.
TEST(NeoSolver, ContinueFromTakesOverOrderAndFillIns) {
    const SparsityPattern pat = clone_test_pattern();
    NeoSolver original;
    original.symbolic(pat);
    (void)solve_sequence(original, pat, 11, kReorderingScales);
    NeoSolver continued;
    continued.symbolic(pat);
    ASSERT_TRUE(continued.continue_from(original));
    expect_bitwise_equal(solve_sequence(continued, pat, 23, kReorderingScales),
                         solve_sequence(original, pat, 23, kReorderingScales));

    NeoSolver unordered, used;
    unordered.symbolic(pat);
    used.symbolic(pat);
    EXPECT_FALSE(used.continue_from(unordered)) << "no order to take over";
    (void)solve_sequence(used, pat, 11, kKeepingScales);
    EXPECT_FALSE(used.continue_from(original)) << "already factored";
}

// ckt_op restores the solver it cloned before OPtran when OPtran fails, so
// the neospice-only aids continue from the matrix the reference stages left.
// The restored solver must reorder, fill in and factor exactly as a solver
// that never ran the discarded work, and cloning must not change the source.
TEST(NeoSolver, CloneRestoresTheExactSolverState) {
    const SparsityPattern pat = clone_test_pattern();
    NeoSolver history_only;
    NeoSolver restored;
    NeoSolver cloned_from;
    NeoSolver not_restored;
    for (NeoSolver* s : {&history_only, &restored, &cloned_from, &not_restored}) {
        s->symbolic(pat);
        (void)solve_sequence(*s, pat, 11, kReorderingScales);
    }

    auto snapshot = restored.clone();
    auto unused = cloned_from.clone();
    // Discarded work with other values, including near-zero diagonals that
    // reorder the matrix and add fill-ins.
    (void)solve_sequence(restored, pat, 97, kReorderingScales);
    restored = std::move(*snapshot);
    (void)solve_sequence(not_restored, pat, 97, kReorderingScales);

    const auto expected = solve_sequence(history_only, pat, 41, kKeepingScales);
    expect_bitwise_equal(solve_sequence(restored, pat, 41, kKeepingScales), expected);
    expect_bitwise_equal(solve_sequence(cloned_from, pat, 41, kKeepingScales), expected);
    expect_bitwise_equal(solve_sequence(*unused, pat, 41, kKeepingScales), expected);
    // The discarded work does change what follows without the restore.
    EXPECT_NE(solve_sequence(not_restored, pat, 41, kKeepingScales), expected);
}

// A grid of conductances with constraint rows that have no diagonal entry, so
// that elimination fills some diagonals in.
TEST(NeoSolver, RefactorizationHasTheBitsOfAFullPassForEveryGmin) {
    constexpr int32_t side = 9, nodes = side * side, n = nodes + 6;
    SparsityBuilder builder(n);
    std::vector<std::pair<int32_t, int32_t>> edges;
    for (int32_t x = 0; x < side; ++x)
        for (int32_t y = 0; y < side; ++y) {
            const int32_t i = x * side + y;
            builder.add(i, i);
            if (x + 1 < side) edges.emplace_back(i, i + side);
            if (y + 1 < side) edges.emplace_back(i, i + 1);
        }
    for (const auto& [a, b] : edges) {
        builder.add(a, b);
        builder.add(b, a);
    }
    for (int32_t k = 0; k < 6; ++k) {
        builder.add(nodes + k, 11 * k + 3);
        builder.add(11 * k + 3, nodes + k);
    }
    const SparsityPattern pattern = builder.build();

    auto values = [&](int round) {
        NumericMatrix mat(pattern);
        for (int32_t i = 0; i < nodes; ++i)
            mat.add(pattern.offset(i, i), 1.0 + 0.01 * ((i * 7 + round) % 13));
        for (const auto& [a, b] : edges) {
            const double g = 1.0 / (3.0 + (a + b + round) % 5);
            mat.add(pattern.offset(a, a), g);
            mat.add(pattern.offset(b, b), g);
            mat.add(pattern.offset(a, b), -g);
            mat.add(pattern.offset(b, a), -g);
        }
        for (int32_t k = 0; k < 6; ++k) {
            mat.add(pattern.offset(nodes + k, 11 * k + 3), 0.7);
            mat.add(pattern.offset(11 * k + 3, nodes + k), 0.7);
        }
        return mat;
    };

    // numeric() with a known order eliminates on the linked lists;
    // refactorize() works on the packed copy.
    NeoSolver lists, packed;
    for (NeoSolver* solver : {&lists, &packed}) {
        solver->symbolic(pattern);
        ASSERT_FALSE(solver->numeric(pattern, values(0)));
    }
    int round = 0;
    for (double gmin : {0.0, 1e-2, 1e-2, 1e-3, 1e-6, 0.0, 0.0}) {
        SCOPED_TRACE(round);
        const NumericMatrix mat = values(++round);
        ASSERT_FALSE(lists.numeric(pattern, mat, gmin));
        ASSERT_FALSE(packed.refactorize(mat, gmin));
        auto copy = packed.clone();
        for (bool transposed : {false, true}) {
            std::vector<double> a(n), b, c;
            for (int32_t i = 0; i < n; ++i) a[i] = 0.1 * (i % 7) - 0.2;
            b = c = a;
            auto solve = [&](NeoSolver& solver, std::vector<double>& x) {
                transposed ? solver.solve_transposed(x) : solver.solve(x);
            };
            solve(lists, a);
            solve(packed, b);
            solve(*copy, c);
            EXPECT_EQ(std::memcmp(a.data(), b.data(), n * sizeof(double)), 0);
            EXPECT_EQ(std::memcmp(a.data(), c.data(), n * sizeof(double)), 0);
        }
    }
}
