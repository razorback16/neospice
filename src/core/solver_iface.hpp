#pragma once
#include "core/matrix.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace neospice {

// Abstract linear-solver interface shared by the production Markowitz solver
// (NeoSolver) and the minimum-degree-ordered Gilbert-Peierls LU solver
// (AmdLuSolver). The method set and return conventions match NeoSolver exactly
// so the Newton / convergence / transient code can be solver-agnostic.
//
// Return conventions (mirroring NeoSolver):
//   - numeric()/refactorize()/refactorize_complex() return true on singular.
//   - numeric() must be called after symbolic(); refactorize() after numeric().
class ISolver {
public:
    virtual ~ISolver() = default;

    virtual void symbolic(const SparsityPattern& pattern) = 0;
    virtual bool numeric(const SparsityPattern& pattern, const NumericMatrix& mat,
                         double diag_gmin = 0.0) = 0;
    virtual bool refactorize(const NumericMatrix& mat, double diag_gmin = 0.0) = 0;
    virtual void solve(std::vector<double>& rhs) = 0;
    virtual void numeric_complex(const SparsityPattern& pattern,
                                 const std::vector<double>& ax) = 0;
    virtual bool refactorize_complex(const std::vector<double>& ax) = 0;
    virtual void solve_complex(std::vector<double>& rhs) = 0;
    // Solves A^T x = b (plain transpose, not conjugate) with the current
    // complex factorization. Same interleaved (re, im) layout as solve_complex.
    virtual void solve_complex_transposed(std::vector<double>& rhs) = 0;

    // For a sweep with several threads (FrequencySweep), after numeric_complex().
    // refactorize_complex_with_pivots() is refactorize_complex() while the pivots
    // stay, and then returns true. Otherwise it returns false: the factors are
    // not valid, and refactorize_complex() of the same values pivots as if this
    // call had not been made. copy_factors() gives a solver that answers both in
    // the same way, or nothing when there is none.
    virtual bool refactorize_complex_with_pivots(const std::vector<double>& /*ax*/) {
        return false;
    }
    virtual std::unique_ptr<ISolver> copy_factors() const { return nullptr; }

    // [3D] Toggle row/column equilibration (matrix scaling / equilibration).
    // Default no-op so callers holding an ISolver* can toggle it generically;
    // only NeoSolver implements it. OFF by default — see NeoSolver.
    virtual void set_equilibrate(bool /*on*/) {}

    // Threads of a refactorization. The factors have the same bits for any
    // number. Only AmdLuSolver uses more than one.
    virtual void set_threads(int /*threads*/) {}

    // Stable identifier of the concrete solver actually doing the work, for
    // diagnostics and selection-policy tests. Wrappers (e.g. the auto-fallback
    // solver) report the engine currently in use.
    //   "markowitz" — NeoSolver
    //   "amdlu"     — AmdLuSolver
    virtual const char* name() const = 0;

    // spWhereSingular (sputils.c): the external row and column (1-based
    // equation numbers) where the last factorization found the matrix
    // singular, or {0, 0} when unknown. Only the Sparse port knows them.
    virtual std::pair<int32_t, int32_t> where_singular() const { return {0, 0}; }
};

// Factory for the real operating-point and DC-sweep solver path.
//
// Selection policy:
//   NEOSPICE_SOLVER controls the engine:
//     - "auto" (default): AmdLuSolver for linear circuits at/above the
//       auto-enable threshold; NeoSolver for all other circuits. Auto-selected
//       AMD-LU is wrapped so a hard factor failure (structural/numeric
//       singularity at the first factorization) falls back to Markowitz for that
//       solve instead of failing outright.
//     - "amdlu" / "klu": force AmdLuSolver (no size/linearity gate or fallback
//       wrapper). The legacy "klu" name does not select external SuiteSparse KLU.
//     - "markowitz" / "sparse": force Markowitz always.
//   NEOSPICE_FORCE_AMDLU=<non-empty,non-"0"> is an alias for forced "amdlu".
//
// `num_vars` is the matrix dimension (Circuit::num_vars() / pattern.size()),
// `is_linear` is Circuit::is_linear() (true iff no nonlinear device). Both are
// used only by the "auto" policy, which engages AMD-LU iff the circuit is BOTH
// large (>= threshold) AND linear. Nonlinear operating points stay on
// Markowitz because a different elimination order can move Newton into a
// different solution basin. This does not guarantee identical results under
// different elimination orders; comparisons remain necessary. The zero-arg
// overload selects with size 0 (always Markowitz under auto) and is kept for
// callers without a size.
std::unique_ptr<ISolver> make_solver(int num_vars, bool is_linear = true);
std::unique_ptr<ISolver> make_solver();

// Factory for transient time-stepping, after the operating point. Auto
// engages AMD-LU for every circuit at/above the threshold, linear or not:
// each step starts from the previous accepted solution, so the operating
// point has already fixed the basin. Env overrides as for make_solver().
std::unique_ptr<ISolver> make_transient_solver(int num_vars, bool is_linear);

// Factory for the complex AC and noise solves. Auto engages AMD-LU for every
// circuit at/above the threshold: the small-signal system is linear. Env
// overrides as for make_solver(). tf, pz and sensitivity construct NeoSolver
// directly.
std::unique_ptr<ISolver> make_ac_solver(int num_vars);

// The solver-selection environment (NEOSPICE_SOLVER and NEOSPICE_FORCE_AMDLU)
// as one string. Cached solvers are rebuilt when it changes.
std::string solver_env_policy();

// Auto-enable threshold (unknowns). Only circuits at/above this size use
// AmdLuSolver under auto.
int amdlu_auto_threshold();

}  // namespace neospice
