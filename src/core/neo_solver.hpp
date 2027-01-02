#pragma once
#include "core/matrix.hpp"
#include "core/solver_iface.hpp"
#include <memory>
#include <vector>

namespace neospice {

namespace solver { class SparseMatrix; }

class NeoSolver : public ISolver {
public:
    NeoSolver();
    ~NeoSolver() override;

    NeoSolver(const NeoSolver&) = delete;
    NeoSolver& operator=(const NeoSolver&) = delete;
    NeoSolver(NeoSolver&&) noexcept;
    NeoSolver& operator=(NeoSolver&&) noexcept;

    void symbolic(const SparsityPattern& pattern) override;
    bool numeric(const SparsityPattern& pattern, const NumericMatrix& mat,
                 double diag_gmin = 0.0) override;
    bool refactorize(const NumericMatrix& mat, double diag_gmin = 0.0) override;
    void solve(std::vector<double>& rhs) override;
    void solve_transposed(std::vector<double>& rhs);
    void numeric_complex(const SparsityPattern& pattern,
                         const std::vector<double>& ax) override;
    bool refactorize_complex(const std::vector<double>& ax) override;
    // A repeated complex factorization keeps the pivots unless one is zero.
    bool refactorize_complex_with_pivots(const std::vector<double>& ax) override {
        return !refactorize_complex(ax);
    }
    std::unique_ptr<ISolver> copy_factors() const override { return clone(); }
    void solve_complex(std::vector<double>& rhs) override;
    // Solves A^T x = b (plain transpose, not conjugate) with the current
    // complex factorization, like ngspice's spSolveTransposed. Same
    // interleaved (re, im) layout as solve_complex.
    void solve_complex_transposed(std::vector<double>& rhs) override;
    const char* name() const override { return "markowitz"; }
    std::pair<int32_t, int32_t> where_singular() const override;

    // Pivot order of the current ordering as internal-to-external row and
    // column maps. Returns false before the matrix has been ordered.
    bool pivot_order(std::vector<int32_t>& rows, std::vector<int32_t>& cols) const;
    // Before the first factorization, take over the matrix `source` ended
    // with: its pivot order and fill-ins. The next numeric() then reorders
    // from there, as ngspice does when a later analysis finds the matrix of
    // an earlier one. Returns false, changing nothing, if `source` has no
    // order or another pattern.
    bool continue_from(const NeoSolver& source);

    // Exact copy of the solver: its matrix (values, fill-ins, pivot order)
    // and every flag, so the copy continues exactly as this solver would.
    // Restore it by move assignment. Reads this solver only.
    std::unique_ptr<NeoSolver> clone() const;

    // [3D] Row/column equilibration toggle. Default OFF: when off, behavior is
    // bit-for-bit identical to the pre-equilibration solver (the certified
    // baseline). Only ever enabled as a late convergence fallback in dc.cpp.
    void set_equilibrate(bool on) override {
        equilibrate_ = on;
        factors_reusable_ = false;
    }

    // Reuse factors when refactorize() receives bit-identical input. Worth
    // enabling only for linear circuits, where repeated matrices are common;
    // elsewhere the retained copy of the input costs more than it saves.
    void set_reuse_identical(bool on) {
        reuse_identical_ = on;
        factors_reusable_ = false;
    }

private:
    int32_t n_ = 0;
    int32_t nnz_ = 0;
    bool symbolized_ = false;
    bool factored_ = false;
    bool factored_complex_ = false;
    bool preordered_ = false;

    std::unique_ptr<solver::SparseMatrix> matrix_;
    std::vector<double*> element_ptrs_;

    std::vector<double> rhs_1_;
    std::vector<double> sol_1_;
    std::vector<double> irhs_1_;
    std::vector<double> isol_1_;

    // [3D] Equilibration state. row_idx_/col_idx_ record the (0-based) row and
    // column of each nonzero in element_ptrs_ order, captured in symbolic().
    // dr_/dc_ are the radix-2 row/column scale factors used to recover the
    // unscaled RHS/solution in solve(); they are all 1.0 when equilibration is
    // off, making the recovery a no-op.
    bool equilibrate_ = false;

    // Input of the last in-place real refactorization. A refactorize() call
    // with bit-identical values and diag_gmin reuses the existing factors:
    // the same in-place factorization of the same input would reproduce them
    // exactly. Linear circuits at a fixed step size hit this every iteration.
    std::vector<double> factored_values_;
    double factored_gmin_ = 0.0;
    bool factors_reusable_ = false;
    bool reuse_identical_ = false;

    std::vector<int32_t> row_idx_;
    std::vector<int32_t> col_idx_;
    std::vector<double> dr_;
    std::vector<double> dc_;

    void load_real(const double* values);
    void load_complex(const double* ax);
    // [3D] Load scaled real values (D_r A D_c) into the matrix and add the
    // scaled diag_gmin to each diagonal. Computes dr_/dc_ from `values`.
    void load_real_equilibrated(const double* values, double diag_gmin);
};

}  // namespace neospice
