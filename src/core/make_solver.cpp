#include "core/solver_iface.hpp"
#include "core/neo_solver.hpp"
#include "core/amd_lu_solver.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace neospice {

namespace {

// ---------------------------------------------------------------------------
// Minimum-degree LU auto-enable threshold (matrix dimension).
// Auto selects AmdLuSolver only for circuits with at least 256 unknowns: for
// linear operating points and DC sweeps, for all transient time-stepping, and
// for all AC and noise solves. This is an implementation policy, not a proof
// of equivalent floating-point results or a universal performance advantage.
// Different elimination orders can change rounding even when a linear system
// has a unique solution. Nonlinear operating points retain NeoSolver under
// auto. Current measurements and historical policy experiments are
// distinguished in docs/benchmark-methods.md.
constexpr int kAmdLuAutoThreshold = 256;

enum class SolverChoice { kAuto, kForceAmdLu, kForceMarkowitz };

SolverChoice read_choice() {
    if (const char* s = std::getenv("NEOSPICE_SOLVER")) {
        if (std::strcmp(s, "amdlu") == 0 || std::strcmp(s, "klu") == 0)
            return SolverChoice::kForceAmdLu;
        if (std::strcmp(s, "markowitz") == 0 || std::strcmp(s, "sparse") == 0)
            return SolverChoice::kForceMarkowitz;
        // "auto" or any unrecognized value falls through to the default policy.
    }
    // Legacy alias: NEOSPICE_FORCE_AMDLU=<non-empty, non-"0"> forces AMD-LU.
    if (const char* f = std::getenv("NEOSPICE_FORCE_AMDLU")) {
        if (f[0] != '\0' && std::strcmp(f, "0") != 0)
            return SolverChoice::kForceAmdLu;
    }
    return SolverChoice::kAuto;
}

// ---------------------------------------------------------------------------
// Auto-path wrapper: drive AMD-LU, but if it reports a hard factor failure
// (structural/numeric singularity) at the FIRST factorization, swap to
// Markowitz (NeoSolver) for the rest of this solver's life and re-run the
// factorization there. This handles the rare circuit that AMD-LU's static
// pivot order cannot factor but Markowitz can, without masking genuine
// singularities (if Markowitz also reports singular, the singular status
// propagates exactly as before).
//
// Scope: the swap can only happen on the first numeric() or
// numeric_complex() — once AMD-LU has produced a valid factorization, later
// refactorize() instabilities are handled internally by AmdLuSolver (full
// re-pivot fallback) and never count as a hard failure here. Basin/roundoff
// divergence is NOT a failure and is out of scope (it is not reported via the
// singular return).
class AutoFallbackSolver : public ISolver {
public:
    // Both engines reuse factors for identical input when `reuse_identical`
    // is set (linear circuits).
    explicit AutoFallbackSolver(bool reuse_identical)
        : amd_(std::make_unique<AmdLuSolver>()),
          reuse_identical_(reuse_identical) {
        amd_->set_reuse_identical(reuse_identical);
    }

    void symbolic(const SparsityPattern& pattern) override {
        // Keep the pattern so we can replay symbolic() on the Markowitz engine
        // if we have to fall back during the first numeric(). The pattern
        // outlives the solver on every real call site (it is owned by the
        // Circuit), so holding a pointer is safe for the solver's lifetime.
        pattern_ = &pattern;
        amd_->symbolic(pattern);
    }

    bool numeric(const SparsityPattern& pattern, const NumericMatrix& mat,
                 double diag_gmin = 0.0) override {
        if (fell_back_)
            return neo_->numeric(pattern, mat, diag_gmin);

        bool singular = amd_->numeric(pattern, mat, diag_gmin);
        if (singular && !committed_) {
            // AMD-LU could not factor the very first system. Try Markowitz.
            switch_to_markowitz();
            return neo_->numeric(pattern, mat, diag_gmin);
        }
        // AMD-LU produced a factorization (or is singular on a system Markowitz
        // could not factor either); commit to AMD-LU from here on. We only
        // treat the very first factorization specially.
        committed_ = true;
        return singular;
    }

    bool refactorize(const NumericMatrix& mat, double diag_gmin = 0.0) override {
        return active().refactorize(mat, diag_gmin);
    }

    void solve(std::vector<double>& rhs) override { active().solve(rhs); }

    void numeric_complex(const SparsityPattern& pattern,
                         const std::vector<double>& ax) override {
        if (fell_back_) {
            neo_->numeric_complex(pattern, ax);
            return;
        }
        if (amd_->factor_complex(ax)) {
            if (committed_)
                throw std::runtime_error(
                    "AmdLuSolver::numeric_complex: singular matrix");
            switch_to_markowitz();
            neo_->numeric_complex(pattern, ax);
            return;
        }
        committed_ = true;
    }
    bool refactorize_complex(const std::vector<double>& ax) override {
        return active().refactorize_complex(ax);
    }
    bool refactorize_complex_with_pivots(const std::vector<double>& ax) override {
        return active().refactorize_complex_with_pivots(ax);
    }
    std::unique_ptr<ISolver> copy_factors() const override { return active().copy_factors(); }
    void solve_complex(std::vector<double>& rhs) override {
        active().solve_complex(rhs);
    }
    void solve_complex_transposed(std::vector<double>& rhs) override {
        active().solve_complex_transposed(rhs);
    }

    void set_threads(int threads) override { amd_->set_threads(threads); }
    const char* name() const override { return active().name(); }
    std::pair<int32_t, int32_t> where_singular() const override {
        return active().where_singular();
    }

private:
    ISolver& active() { return fell_back_ ? static_cast<ISolver&>(*neo_)
                                          : static_cast<ISolver&>(*amd_); }
    const ISolver& active() const {
        return fell_back_ ? static_cast<const ISolver&>(*neo_)
                          : static_cast<const ISolver&>(*amd_);
    }

    void switch_to_markowitz() {
        neo_ = std::make_unique<NeoSolver>();
        neo_->set_reuse_identical(reuse_identical_);
        if (pattern_) neo_->symbolic(*pattern_);
        fell_back_ = true;
        committed_ = true;
        if (std::getenv("NEOSPICE_DEBUG_COMPARE"))
            std::cerr << "[solver-select] AMD-LU singular at first factor; "
                         "falling back to Markowitz\n";
    }

    std::unique_ptr<AmdLuSolver> amd_;
    std::unique_ptr<NeoSolver> neo_;
    const SparsityPattern* pattern_ = nullptr;
    bool reuse_identical_ = false;
    bool fell_back_ = false;
    bool committed_ = false;  // a factorization has been accepted on amd_
};

void maybe_print_nvars(int num_vars, const char* engine) {
    if (std::getenv("NEOSPICE_PRINT_NVARS"))
        std::cerr << "NVARS|" << num_vars << "|" << engine << "\n";
}

// Shared selection: under auto, `amd_eligible` decides between the wrapped
// AMD-LU engine and Markowitz. `reuse_identical` enables identical-input
// factor reuse in whichever engine is chosen.
std::unique_ptr<ISolver> select_solver(int num_vars, bool amd_eligible,
                                       bool reuse_identical) {
    switch (read_choice()) {
        case SolverChoice::kForceMarkowitz: {
            maybe_print_nvars(num_vars, "markowitz");
            auto neo = std::make_unique<NeoSolver>();
            neo->set_reuse_identical(reuse_identical);
            return neo;
        }
        case SolverChoice::kForceAmdLu: {
            // Forced amdlu/klu always uses AMD-LU regardless of size/linearity
            // (testing/benchmark override).
            maybe_print_nvars(num_vars, "amdlu");
            auto amd = std::make_unique<AmdLuSolver>();
            amd->set_reuse_identical(reuse_identical);
            return amd;
        }
        case SolverChoice::kAuto:
        default:
            if (num_vars >= kAmdLuAutoThreshold && amd_eligible) {
                maybe_print_nvars(num_vars, "amdlu-auto");
                return std::make_unique<AutoFallbackSolver>(reuse_identical);
            }
            maybe_print_nvars(num_vars, "markowitz");
            auto neo = std::make_unique<NeoSolver>();
            neo->set_reuse_identical(reuse_identical);
            return neo;
    }
}

}  // namespace

int amdlu_auto_threshold() { return kAmdLuAutoThreshold; }

std::string solver_env_policy() {
    const auto env = [](const char* name) {
        const char* value = std::getenv(name);
        return value ? std::string(value) : std::string{};
    };
    return env("NEOSPICE_SOLVER") + "/" + env("NEOSPICE_FORCE_AMDLU");
}

std::unique_ptr<ISolver> make_solver(int num_vars, bool is_linear) {
    // Auto engages AMD-LU only when the circuit is large AND linear.
    return select_solver(num_vars, is_linear, is_linear);
}

std::unique_ptr<ISolver> make_solver() { return make_solver(0, true); }

std::unique_ptr<ISolver> make_transient_solver(int num_vars, bool is_linear) {
    return select_solver(num_vars, true, is_linear);
}

std::unique_ptr<ISolver> make_ac_solver(int num_vars) {
    // Complex refactorization never reuses factors.
    return select_solver(num_vars, true, false);
}

}  // namespace neospice
