#pragma once
#include "core/matrix.hpp"
#include "core/replay_schedule.hpp"
#include "core/solver_iface.hpp"
#include <complex>
#include <cstdint>
#include <memory>
#include <vector>

namespace neospice {

// AMD-ordered, left-looking (Gilbert-Peierls) sparse LU solver with threshold
// partial pivoting. Drop-in replacement for NeoSolver on the real
// (DC/transient) and complex (AC/noise) paths, selectable via
// NEOSPICE_SOLVER=amdlu / NEOSPICE_FORCE_AMDLU=1.
//
// Design notes:
//  - symbolic(): computes the AMD ordering (see amd.hpp) on the symmetric
//    pattern (A | A^T) and records the CSC layout of A used to scatter values.
//  - numeric()/refactorize(): factor with partial pivoting (KLU-style tol).
//  - solve(): permuted L\ then U\ substitution with row pivot perm + column
//    perm + RHS permutation, matching the LU produced by numeric().
//  - The complex variants run the same algorithm on std::complex<double>
//    values with the same column ordering. Real and complex factorizations
//    are kept separately; each has its own pivot order.
class AmdLuSolver : public ISolver {
public:
    AmdLuSolver();
    ~AmdLuSolver() override;

    AmdLuSolver(const AmdLuSolver&) = delete;
    AmdLuSolver& operator=(const AmdLuSolver&) = delete;

    void symbolic(const SparsityPattern& pattern) override;
    bool numeric(const SparsityPattern& pattern, const NumericMatrix& mat,
                 double diag_gmin = 0.0) override;
    bool refactorize(const NumericMatrix& mat, double diag_gmin = 0.0) override;
    void solve(std::vector<double>& rhs) override;
    // Throws std::runtime_error if the matrix is singular, like NeoSolver.
    void numeric_complex(const SparsityPattern& pattern,
                         const std::vector<double>& ax) override;
    bool refactorize_complex(const std::vector<double>& ax) override;
    bool refactorize_complex_with_pivots(const std::vector<double>& ax) override;
    std::unique_ptr<ISolver> copy_factors() const override;
    void solve_complex(std::vector<double>& rhs) override;
    void solve_complex_transposed(std::vector<double>& rhs) override;
    void set_threads(int threads) override { threads_ = threads; }
    const char* name() const override { return "amdlu"; }

    // numeric_complex() that returns true on a singular matrix instead of
    // throwing.
    bool factor_complex(const std::vector<double>& ax);

    // Reuse factors when refactorize() receives bit-identical input. Worth
    // enabling only for linear circuits, where repeated matrices are common;
    // elsewhere the retained copy of the input costs more than it saves.
    void set_reuse_identical(bool on) {
        reuse_identical_ = on;
        factors_reusable_ = false;
    }

private:
    // L (unit lower) and U (upper) in CSC, indexed by the elimination order
    // (i.e. "row k" here means the k-th pivot). U(k,k) is last in U col,
    // L(k,k)=1 is first in L col.
    template <typename T>
    struct Factors {
        std::vector<int32_t> Lp, Li;
        std::vector<T> Lx;
        std::vector<int32_t> Up, Ui;
        std::vector<T> Ux;
        // pinv[orig_row] = pivot step at which that row became pivotal, or -1.
        std::vector<int32_t> pinv;

        // ---- Refactor replay data (KLU-style fast path) ----
        // Recorded by factor_() so a refactor can recompute numeric values
        // along the SAME structure and pivot order with no DFS and no pivot
        // search. For each value slot p of A (matching the input value order),
        // the pivot-step row it scatters into during the per-column solve.
        // This is just pinv[a_rowidx_[p]] precomputed once.
        std::vector<int32_t> scatter_row;
        // Pivot-test weight of each row, by original row and by pivot step.
        // A replay keeps the weights of the last pivoting.
        std::vector<double> row_weight;
        std::vector<double> step_weight;
        bool replay_ready = false;  // true once factor_ recorded replay data
        bool factored = false;

        // Set by group_columns_ for the replay: the last column of each group,
        // and the place of each entry of L.
        std::vector<int32_t> group_end;
        std::vector<int32_t> slot_of;
        bool grouped = false;

        // Used when a refactorization has several threads.
        std::unique_ptr<ReplaySchedule> schedule;
        std::vector<std::vector<T>> thread_x;  // zero between two columns
    };

    int32_t n_ = 0;
    int32_t nnz_ = 0;
    int threads_ = 1;
    bool symbolized_ = false;

    // Pivot threshold (KLU default 0.001): accept the diagonal candidate if its
    // row-weighted magnitude is >= tol * the largest one in the column.
    double pivot_tol_ = 1e-3;

    // ---- Symbolic data ----
    // CSC structure of A (the original, un-permuted matrix), matching the order
    // of NumericMatrix values exactly so values[] scatters directly.
    std::vector<int32_t> a_colptr_;   // n+1
    std::vector<int32_t> a_rowidx_;   // nnz (row indices for each value slot)
    // AMD column ordering: q_[k] = original column eliminated at step k.
    std::vector<int32_t> q_;          // n  (perm: new -> old)
    // Row preferred as the pivot of each column: the diagonal, or the pivot
    // that was in use when review_ordering_() ordered again.
    std::vector<int32_t> diag_row_;
    // A solver used for a few solves, such as a linear operating point, would
    // not earn back the second ordering.
    static constexpr int32_t kReplaysBeforeReview = 32;
    int32_t replays_before_review_ = kReplaysBeforeReview;

    Factors<double> real_;
    Factors<std::complex<double>> complex_;

    // scratch for factor/solve
    std::vector<double> x_;
    std::vector<std::complex<double>> xz_;

    // Input of the last successful real replay. A refactorize() call with
    // bit-identical values and diag_gmin reuses the existing factors: replaying
    // the same input along the same structure would reproduce them exactly.
    // Full factorizations are not recorded, so reuse never substitutes their
    // factors for a replay's.
    std::vector<double> factored_values_;
    double factored_gmin_ = 0.0;
    bool factors_reusable_ = false;
    bool reuse_identical_ = false;

    // Diagnostics / test hooks: count which path refactorize() and
    // refactorize_complex() took.
    int32_t refactor_fast_count_ = 0;     // replay (no pivot) succeeded
    int32_t refactor_fallback_count_ = 0;  // pivoted again from the rejected column
    int32_t refactor_reuse_count_ = 0;     // identical input, factors reused

    template <typename T>
    bool factor_(Factors<T>& f, std::vector<T>& x, const T* values, T diag_gmin);
    int64_t replay_work_() const;
    bool review_ordering_(const double* values, double diag_gmin);
    template <typename T>
    void set_row_weights_(Factors<T>& f, const T* values);
    template <typename T>
    bool factor_from_(Factors<T>& f, std::vector<T>& x, const T* values,
                      T diag_gmin, int32_t first);
    template <typename T>
    bool factor_columns_(Factors<T>& f, std::vector<T>& x, const T* values,
                         T diag_gmin, int32_t first);
    template <typename T>
    int32_t refactor_replay_(Factors<T>& f, std::vector<T>& x, const T* values,
                             T diag_gmin);
    template <typename T>
    void group_columns_(Factors<T>& f);
    template <typename T>
    void ungroup_columns_(Factors<T>& f);
    template <typename T, typename Ready>
    bool replay_column_(Factors<T>& f, T* x, const T* values, T diag_gmin,
                        int32_t k, Ready ready);
    template <typename T>
    int32_t refactor_replay_parallel_(Factors<T>& f, const T* values, T diag_gmin,
                                      int threads);
    template <typename T>
    bool refactor_(Factors<T>& f, std::vector<T>& x, const T* values, T diag_gmin);
    template <typename T>
    void solve_(const Factors<T>& f, std::vector<T>& x, T* rhs);
    template <typename T>
    void solve_transposed_(const Factors<T>& f, std::vector<T>& x, T* rhs);

public:
    // Test/diagnostic accessors for the refactor fast-path counters.
    int32_t refactor_fast_count() const { return refactor_fast_count_; }
    int32_t refactor_fallback_count() const { return refactor_fallback_count_; }
    int32_t refactor_reuse_count() const { return refactor_reuse_count_; }
};

}  // namespace neospice
