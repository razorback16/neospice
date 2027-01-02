#include "core/amd_lu_solver.hpp"
#include "core/amd.hpp"
#include "core/thread_team.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace neospice {

namespace {

// Pivot magnitude. Complex entries use |re| + |im|, the measure the Markowitz
// solver uses for complex pivots.
double magnitude(double v) { return std::fabs(v); }
double magnitude(const std::complex<double>& v) {
    return std::fabs(v.real()) + std::fabs(v.imag());
}

// Multiplier that divides an L column by its pivot. Real columns divide each
// entry; complex division is costly, so complex columns multiply by the
// pivot's reciprocal.
struct PivotDivider {
    explicit PivotDivider(double p) : pivot(p) {}
    double operator()(double v) const { return v / pivot; }
    double pivot;
};
struct ComplexPivotDivider {
    explicit ComplexPivotDivider(const std::complex<double>& p) : inv(1.0 / p) {}
    std::complex<double> operator()(const std::complex<double>& v) const {
        return v * inv;
    }
    std::complex<double> inv;
};
PivotDivider pivot_divider(double p) { return PivotDivider(p); }
ComplexPivotDivider pivot_divider(const std::complex<double>& p) {
    return ComplexPivotDivider(p);
}

// Interleaved (re, im) doubles viewed as complex values; std::complex<double>
// is layout-compatible with double[2].
const std::complex<double>* as_complex(const double* p) {
    return reinterpret_cast<const std::complex<double>*>(p);
}
std::complex<double>* as_complex(double* p) {
    return reinterpret_cast<std::complex<double>*>(p);
}

}  // namespace

AmdLuSolver::AmdLuSolver() = default;
AmdLuSolver::~AmdLuSolver() = default;

void AmdLuSolver::symbolic(const SparsityPattern& pattern) {
    n_ = pattern.size();
    CSCData csc = pattern.to_csc();
    nnz_ = static_cast<int32_t>(csc.row_idx.size());

    a_colptr_ = csc.col_ptr;
    a_rowidx_ = csc.row_idx;

    // --- Build structurally-symmetric pattern (A | A^T) for AMD ---
    // amd_ordering already symmetrizes internally, but it expects a valid CSC.
    // We can pass A directly (it symmetrizes by mirroring edges).
    q_ = amd_ordering(n_, a_colptr_.data(), a_rowidx_.data());
    if (static_cast<int32_t>(q_.size()) != n_) {
        // Fallback to natural ordering (e.g. n_==0).
        q_.resize(n_);
        for (int32_t i = 0; i < n_; ++i) q_[i] = i;
    }

    diag_row_.resize(n_);
    for (int32_t i = 0; i < n_; ++i) diag_row_[i] = i;
    replays_before_review_ = kReplaysBeforeReview;

    factors_reusable_ = false;
    symbolized_ = true;
    real_ = Factors<double>{};
    complex_ = Factors<std::complex<double>>{};
    real_.pinv.assign(n_, -1);
    complex_.pinv.assign(n_, -1);

    x_.assign(n_, 0.0);
    xz_.assign(n_, std::complex<double>{});
}

// Depth-first search over the graph of L (pattern of columns already computed),
// starting at node j. Marks reachable nodes and pushes them onto xi in
// topological order. Mirrors CSparse cs_dfs but uses an explicit visited array
// instead of sign-flipping the column pointers.
static int32_t lu_dfs(int32_t j, const int32_t* Lp, const int32_t* Li,
                      const int32_t* pinv, int32_t top, int32_t* xi,
                      int32_t* pstack, std::vector<char>& visited) {
    int32_t head = 0;
    xi[0] = j;
    while (head >= 0) {
        j = xi[head];
        int32_t jnew = pinv[j];  // column of L for original row j, or -1
        if (!visited[j]) {
            visited[j] = 1;
            pstack[head] = (jnew < 0) ? 0 : Lp[jnew];
        }
        int32_t done = 1;
        int32_t p2 = (jnew < 0) ? 0 : Lp[jnew + 1];
        for (int32_t p = pstack[head]; p < p2; ++p) {
            int32_t i = Li[p];          // neighbor (original row index)
            if (visited[i]) continue;
            pstack[head] = p;           // pause dfs of node j
            xi[++head] = i;             // start dfs at node i
            done = 0;
            break;
        }
        if (done) {
            --head;
            xi[--top] = j;
        }
    }
    return top;
}

template <typename T>
bool AmdLuSolver::factor_(Factors<T>& f, std::vector<T>& x, const T* values,
                          T diag_gmin) {
    const int32_t n = n_;

    // The structure is rebuilt below; a singular return leaves it partial, so
    // it must not be replayed.
    f.replay_ready = false;
    f.Lp.assign(n + 1, 0);
    f.Up.assign(n + 1, 0);
    f.Li.clear();
    f.Lx.clear();
    f.Ui.clear();
    f.Ux.clear();
    // Heuristic initial reservation.
    f.Li.reserve(static_cast<size_t>(nnz_) * 4 + n);
    f.Lx.reserve(static_cast<size_t>(nnz_) * 4 + n);
    f.Ui.reserve(static_cast<size_t>(nnz_) * 4 + n);
    f.Ux.reserve(static_cast<size_t>(nnz_) * 4 + n);

    f.pinv.assign(n, -1);
    set_row_weights_(f, values);
    return factor_columns_(f, x, values, diag_gmin, 0);
}

// Row weights for the pivot test: the reciprocal of the largest entry of each
// row, KLU's default row scaling. MNA rows mix conductances, unit branch
// couplings and controlled-source gains, so unweighted magnitudes of different
// rows are not comparable. Only the comparisons use the weights; the factors
// are those of the unscaled matrix.
template <typename T>
void AmdLuSolver::set_row_weights_(Factors<T>& f, const T* values) {
    f.row_weight.assign(n_, 0.0);
    for (int32_t p = 0; p < nnz_; ++p) {
        double& w = f.row_weight[a_rowidx_[p]];
        w = std::max(w, magnitude(values[p]));
    }
    for (double& w : f.row_weight) w = w > 0.0 ? 1.0 / w : 1.0;
}

// Continue after refactor_replay_ rejected the reused pivot of column `first`.
// The replay has already recomputed columns 0..first-1 with pivots that passed
// the threshold test, so only the later columns are pivoted again.
template <typename T>
bool AmdLuSolver::factor_from_(Factors<T>& f, std::vector<T>& x,
                               const T* values, T diag_gmin, int32_t first) {
    f.replay_ready = false;
    f.Li.resize(f.Lp[first]);
    f.Lx.resize(f.Lp[first]);
    f.Ui.resize(f.Up[first]);
    f.Ux.resize(f.Up[first]);

    // factor_columns_ works on original row indices.
    std::vector<int32_t> row_of_step(n_);
    for (int32_t i = 0; i < n_; ++i) row_of_step[f.pinv[i]] = i;
    for (int32_t& i : f.Li) i = row_of_step[i];
    for (int32_t k = first; k < n_; ++k) f.pinv[row_of_step[k]] = -1;
    set_row_weights_(f, values);

    return factor_columns_(f, x, values, diag_gmin, first);
}

// Factor columns first..n-1 given columns 0..first-1, then record the replay
// data. Returns true on singular.
template <typename T>
bool AmdLuSolver::factor_columns_(Factors<T>& f, std::vector<T>& x,
                                  const T* values, T diag_gmin, int32_t first) {
    const int32_t n = n_;
    x.assign(n, T{});
    std::vector<int32_t> xi(n);        // reach stack
    std::vector<int32_t> pstack(n);    // dfs work stack
    std::vector<char> visited(n, 0);

    for (int32_t k = first; k < n; ++k) {
        int32_t col = q_[k];

        // Mark the start of L(:,k) and U(:,k) BEFORE the triangular solve, so
        // that the DFS over already-computed columns sees correct column
        // boundaries (Lp[J+1] for the most-recent column J=k-1).
        f.Lp[k] = static_cast<int32_t>(f.Li.size());
        f.Up[k] = static_cast<int32_t>(f.Ui.size());

        // --- x = L \ A(:,col) (sparse triangular solve) ---
        // Compute reach of A(:,col) in the graph of L.
        int32_t top = n;
        for (int32_t p = a_colptr_[col]; p < a_colptr_[col + 1]; ++p) {
            int32_t i = a_rowidx_[p];
            if (!visited[i])
                top = lu_dfs(i, f.Lp.data(), f.Li.data(), f.pinv.data(), top,
                             xi.data(), pstack.data(), visited);
        }
        // Scatter A(:,col) into x over the reach set.
        for (int32_t p = top; p < n; ++p) x[xi[p]] = T{};
        for (int32_t p = a_colptr_[col]; p < a_colptr_[col + 1]; ++p)
            x[a_rowidx_[p]] = values[p];
        // Apply diag_gmin to the diagonal entry of this column, matching
        // NeoSolver::add_diag_gmin (which adds gmin to every diagonal element).
        if (diag_gmin != T{}) x[col] += diag_gmin;

        // Eliminate using already-computed pivot columns, in topological order.
        for (int32_t px = top; px < n; ++px) {
            int32_t j = xi[px];        // x(j) nonzero (original row index)
            int32_t J = f.pinv[j];     // L-column for this row, or -1
            if (J < 0) continue;       // row j not yet pivotal
            T xj = x[j];
            // L(:,J): first entry is the unit diagonal (skip it).
            for (int32_t p = f.Lp[J] + 1; p < f.Lp[J + 1]; ++p)
                x[f.Li[p]] -= f.Lx[p] * xj;
        }

        // --- Find pivot among non-pivotal rows (threshold partial pivoting) ---
        int32_t ipiv = -1;
        double amax = -1.0;
        for (int32_t p = top; p < n; ++p) {
            int32_t i = xi[p];
            if (f.pinv[i] < 0) {
                double t = magnitude(x[i]) * f.row_weight[i];
                if (t > amax) { amax = t; ipiv = i; }
            } else {
                // x(i) is the entry U(pinv[i], k).
                f.Ui.push_back(f.pinv[i]);
                f.Ux.push_back(x[i]);
            }
        }
        if (ipiv == -1 || amax <= 0.0) {
            // Structural / numeric singularity.
            return true;
        }
        // Prefer the diagonal the column ordering assumed when it is within tol
        // of the max.
        const int32_t diag = diag_row_[col];
        if (f.pinv[diag] < 0 &&
            magnitude(x[diag]) * f.row_weight[diag] >= amax * pivot_tol_)
            ipiv = diag;

        T pivot = x[ipiv];
        if (pivot == T{}) return true;

        // U(k,k) is the last entry of U(:,k).
        f.Ui.push_back(k);
        f.Ux.push_back(pivot);
        f.pinv[ipiv] = k;

        // L(k,k) = 1 is the first entry of L(:,k).
        f.Li.push_back(ipiv);
        f.Lx.push_back(T{1.0});
        const auto divide = pivot_divider(pivot);
        for (int32_t p = top; p < n; ++p) {
            int32_t i = xi[p];
            if (f.pinv[i] < 0) {       // x(i) belongs to L(:,k)
                f.Li.push_back(i);
                f.Lx.push_back(divide(x[i]));
            }
            x[i] = T{};                // restore x and marks for next k
            visited[i] = 0;
        }
    }
    f.Lp[n] = static_cast<int32_t>(f.Li.size());
    f.Up[n] = static_cast<int32_t>(f.Ui.size());

    // Re-map L's row indices from original-row space to pivot-step space, so L
    // and U share the same (pivot-step) index space for substitution.
    for (size_t p = 0; p < f.Li.size(); ++p) f.Li[p] = f.pinv[f.Li[p]];

    // --- Record refactor replay data (KLU-style fast path) ---
    // After a full factorization the pivot order (pinv) and the L/U structure
    // are fixed. Precompute, for each value slot p of A, the pivot-step row it
    // scatters into during the per-column solve. A refactor then re-scatters
    // and recomputes numeric values along this exact structure with no DFS and
    // no pivot search (klu_refactor style). Ux/Lx already hold the structure
    // we replay over (Ui for each column is in topological/reach order).
    f.scatter_row.assign(nnz_, -1);
    for (int32_t p = 0; p < nnz_; ++p) f.scatter_row[p] = f.pinv[a_rowidx_[p]];
    f.step_weight.resize(n);
    for (int32_t i = 0; i < n; ++i) f.step_weight[f.pinv[i]] = f.row_weight[i];
    f.schedule.reset();
    f.replay_ready = true;

    f.factored = true;
    return false;
}

// Column k of the replay. `wait(j)` returns when column j is ready. X is zero
// before and after. Returns false when the reused pivot is rejected.
template <typename T, typename Wait>
[[gnu::always_inline]] inline bool AmdLuSolver::replay_column_(Factors<T>& f, T* X, const T* values, T diag_gmin,
                                 int32_t k, Wait wait) {
    const int32_t col = q_[k];

    // Scatter A(:,col) into X in pivot-step space (no DFS — rows fixed).
    for (int32_t p = a_colptr_[col]; p < a_colptr_[col + 1]; ++p)
        X[f.scatter_row[p]] = values[p];
    // Apply diag_gmin to the diagonal entry of this column (pivot-step row
    // pinv[col]), matching the full factor's add to x[col].
    if (diag_gmin != T{}) X[f.pinv[col]] += diag_gmin;

    // Compute U(:,k) and update X using already-computed L columns, in the
    // stored topological (reach) order. Ui/Ux hold the U structure.
    const int32_t up_beg = f.Up[k], up_end = f.Up[k + 1];
    // The last U entry is the diagonal U(k,k); the rest are above-diagonal.
    for (int32_t up = up_beg; up < up_end - 1; ++up) {
        const int32_t j = f.Ui[up];  // pivot-step row of the U entry
        wait(j);
        const T ujk = X[j];
        X[j] = T{};
        f.Ux[up] = ujk;
        // L(:,j): skip the unit diagonal (first entry).
        for (int32_t p = f.Lp[j] + 1; p < f.Lp[j + 1]; ++p)
            X[f.Li[p]] -= f.Lx[p] * ujk;
    }

    // Diagonal pivot U(k,k) sits at pivot-step row k.
    const T ukk = X[k];
    X[k] = T{};
    const double pivot_size = magnitude(ukk) * f.step_weight[k];
    double candmax = pivot_size;
    for (int32_t p = f.Lp[k] + 1; p < f.Lp[k + 1]; ++p) {
        const double a = magnitude(X[f.Li[p]]) * f.step_weight[f.Li[p]];
        if (a > candmax) candmax = a;
    }

    // Pivot-growth check: reject a tiny/zero reused pivot.
    if (ukk == T{} || pivot_size < pivot_tol_ * candmax) {
        for (int32_t p = f.Lp[k] + 1; p < f.Lp[k + 1]; ++p) X[f.Li[p]] = T{};
        return false;
    }

    // Store the (last) diagonal U entry, then gather/divide L(:,k).
    f.Ux[up_end - 1] = ukk;
    const auto divide = pivot_divider(ukk);
    // L(:,k): first entry is the unit diagonal (Lx==1, leave it).
    for (int32_t p = f.Lp[k] + 1; p < f.Lp[k + 1]; ++p) {
        const int32_t i = f.Li[p];  // pivot-step row
        f.Lx[p] = divide(X[i]);
        X[i] = T{};
    }
    return true;
}

// KLU-style refactor: recompute L/U numeric values along the stored structure
// and pivot order from the last full factor_(). No DFS, no pivot search.
//
// Pivot-growth safety: when reusing the old pivot row, the new diagonal U(k,k)
// may have shrunk toward zero (the value change weakened a previously-good
// pivot). KLU's halt_if_singular only catches an exactly-zero pivot; here we
// additionally guard against tiny pivots that would amplify round-off through
// the substitution. The candidates for pivot k are U(k,k) and the entries of
// L(:,k) before division, weighted by row as in factor_(). If |ukk| is below
// pivot_tol_ times the largest candidate, the reused pivot fails the threshold
// test factor_() applies, so we BAIL and return k: columns 0..k-1 are valid and
// the caller pivots again from column k. Returns n on success. Entries above
// the diagonal are not candidates and do not enter the test.
template <typename T>
int32_t AmdLuSolver::refactor_replay_(Factors<T>& f, std::vector<T>& X,
                                      const T* values, T diag_gmin) {
    if (threads_ > 1) {
        if (!f.schedule) f.schedule = std::make_unique<ReplaySchedule>(f.Lp, f.Up, f.Ui);
        const int threads = f.schedule->useful_threads(threads_);
        if (threads > 1) return refactor_replay_parallel_(f, values, diag_gmin, threads);
    }
    X.assign(n_, T{});
    for (int32_t k = 0; k < n_; ++k)
        if (!replay_column_(f, X.data(), values, diag_gmin, k, [](int32_t) {}))
            return k;  // unstable — the caller pivots again from here.
    return n_;  // replay succeeded.
}

// The replay with several threads. Each column has the operations of the
// serial replay in the same order, so the factors have the same bits. The
// columns after a rejected pivot get values that nobody reads; those before it
// are complete, so the first rejected column is that of the serial replay.
template <typename T>
int32_t AmdLuSolver::refactor_replay_parallel_(Factors<T>& f, const T* values, T diag_gmin,
                                               int threads) {
    f.thread_x.resize(static_cast<std::size_t>(threads));
    for (auto& x : f.thread_x)
        if (static_cast<int32_t>(x.size()) != n_) x.assign(n_, T{});
    struct Pass {
        AmdLuSolver& solver;
        Factors<T>& f;
        const T* values;
        T diag_gmin;
        std::atomic<int> workers{0};
        std::atomic<int32_t> rejected;

        void run() {
            ReplaySchedule& schedule = *f.schedule;
            T* X = f.thread_x[static_cast<std::size_t>(workers.fetch_add(1))].data();
            const auto count = static_cast<int32_t>(schedule.tasks().size());
            for (int32_t t; (t = schedule.next_task()) < count;) {
                const auto task = schedule.tasks()[static_cast<std::size_t>(t)];
                for (int32_t c = task.begin; c < task.end; ++c) {
                    const int32_t k = schedule.columns()[static_cast<std::size_t>(c)];
                    if (k < rejected.load(std::memory_order_relaxed)) {
                        const bool accepted =
                            task.subtree
                                ? solver.replay_column_(f, X, values, diag_gmin, k, [](int32_t) {})
                                : solver.replay_column_(f, X, values, diag_gmin, k, [&](int32_t j) {
                                      for (int spins = 0; !schedule.finished(j);)
                                          ThreadTeam::pause(spins);
                                  });
                        if (!accepted) {
                            int32_t first = rejected.load(std::memory_order_relaxed);
                            while (k < first && !rejected.compare_exchange_weak(first, k)) {}
                        }
                    }
                    schedule.finish(k);
                }
            }
        }
    } pass{*this, f, values, diag_gmin, {}, n_};
    f.schedule->start();
    {
        ThreadTeam::Job job(ThreadTeam::of_this_thread(threads - 1), threads - 1,
                            [](void* p) { static_cast<Pass*>(p)->run(); }, &pass);
        pass.run();
    }
    return pass.rejected.load();
}

// Replay the structure + pivot order from the last factorization, pivoting
// again from the first column whose reused pivot became unstable. Runs a full
// factorization when no replay data exists. Returns true on singular.
template <typename T>
bool AmdLuSolver::refactor_(Factors<T>& f, std::vector<T>& x, const T* values,
                            T diag_gmin) {
    if (f.replay_ready) {
        const int32_t stopped_at = refactor_replay_(f, x, values, diag_gmin);
        if (stopped_at == n_) {
            ++refactor_fast_count_;
            f.factored = true;
            return false;
        }
        ++refactor_fallback_count_;
        if (!factor_from_(f, x, values, diag_gmin, stopped_at)) return false;
        // Singular with the retained pivots: pivot every column again.
    }
    return factor_(f, x, values, diag_gmin);
}

bool AmdLuSolver::numeric(const SparsityPattern& /*pattern*/,
                          const NumericMatrix& mat, double diag_gmin) {
    if (!symbolized_)
        throw std::logic_error("AmdLuSolver::numeric: symbolic() not called");
    factors_reusable_ = false;
    return factor_(real_, x_, mat.data(), diag_gmin);
}

// Multiply-subtract operations of one replay plus the stored entries.
int64_t AmdLuSolver::replay_work_() const {
    const auto& f = real_;
    int64_t work = static_cast<int64_t>(f.Li.size() + f.Ui.size());
    for (int32_t j : f.Ui) work += f.Lp[j + 1] - f.Lp[j] - 1;
    return work;
}

// AMD assumes diagonal pivots, but the branch rows of voltage-defined elements
// have zero diagonals, so the numeric factorization pivots elsewhere and fills
// in more than the ordering planned for. Once the factors have been replayed
// often enough to be worth it, order again with each known pivot row on its
// column's diagonal and keep that ordering if it saves at least a tenth of the
// replay work. Returns true if real_ now holds the factors of `values`; false
// leaves the solver as it was.
bool AmdLuSolver::review_ordering_(const double* values, double diag_gmin) {
    // Both factorizations share the ordering, so it is fixed once a complex one
    // exists.
    if (complex_.factored) return false;

    std::vector<int32_t> col_of_row(n_);
    bool off_diagonal = false;
    for (int32_t i = 0; i < n_; ++i) {
        col_of_row[i] = q_[real_.pinv[i]];
        off_diagonal |= col_of_row[i] != i;
    }
    if (!off_diagonal) return false;

    std::vector<int32_t> rows(a_rowidx_.size());
    for (int32_t c = 0; c < n_; ++c) {
        for (int32_t p = a_colptr_[c]; p < a_colptr_[c + 1]; ++p)
            rows[p] = col_of_row[a_rowidx_[p]];
        std::sort(rows.begin() + a_colptr_[c], rows.begin() + a_colptr_[c + 1]);
    }
    std::vector<int32_t> q = amd_ordering(n_, a_colptr_.data(), rows.data());
    if (static_cast<int32_t>(q.size()) != n_) return false;

    const int64_t work = replay_work_();
    std::vector<int32_t> diag_row(n_);
    for (int32_t i = 0; i < n_; ++i) diag_row[col_of_row[i]] = i;
    Factors<double> factors;
    factors.pinv.assign(n_, -1);
    std::swap(q_, q);
    std::swap(diag_row_, diag_row);
    std::swap(real_, factors);
    if (factor_(real_, x_, values, diag_gmin) ||
        10 * replay_work_() > 9 * work) {
        std::swap(q_, q);
        std::swap(diag_row_, diag_row);
        std::swap(real_, factors);
        return false;
    }
    return true;
}

bool AmdLuSolver::refactorize(const NumericMatrix& mat, double diag_gmin) {
    if (!symbolized_)
        throw std::logic_error("AmdLuSolver::refactorize: symbolic() not called");

    const std::size_t value_bytes = static_cast<std::size_t>(nnz_) * sizeof(double);
    if (factors_reusable_ &&
        std::memcmp(&diag_gmin, &factored_gmin_, sizeof(double)) == 0 &&
        std::memcmp(mat.data(), factored_values_.data(), value_bytes) == 0) {
        ++refactor_reuse_count_;
        return false;
    }
    factors_reusable_ = false;

    if (real_.replay_ready && replays_before_review_ > 0 &&
        --replays_before_review_ == 0 &&
        review_ordering_(mat.data(), diag_gmin))
        return false;

    const int32_t fast_before = refactor_fast_count_;
    const bool singular = refactor_(real_, x_, mat.data(), diag_gmin);
    if (reuse_identical_ && refactor_fast_count_ != fast_before) {
        factored_values_.assign(mat.data(), mat.data() + nnz_);
        factored_gmin_ = diag_gmin;
        factors_reusable_ = true;
    }
    return singular;
}

// The factorization solved P A Q = L U, where:
//   - Q is the AMD column permutation: column q_[k] of A is the k-th column.
//   - P is the row pivot permutation: pinv[orig_row] = pivot step.
// To solve A z = b:  (A Q)(Q^T z) = b -> P(A Q) y = P b -> L U y = P b,
// where y = Q^T z, i.e. y[k] is the value for original column q_[k].
template <typename T>
void AmdLuSolver::solve_(const Factors<T>& f, std::vector<T>& x, T* rhs) {
    const int32_t n = n_;
    x.assign(n, T{});

    // Row side: b is in original-row order; permute to pivot-step order via
    //   bp[pinv[i]] = b[i].
    for (int32_t i = 0; i < n; ++i)
        x[f.pinv[i]] = rhs[i];

    // Forward solve L y = bp (L unit lower, indices in pivot-step space).
    for (int32_t j = 0; j < n; ++j) {
        // L(j,j) == 1 (first entry); skip division.
        T xj = x[j];
        for (int32_t p = f.Lp[j] + 1; p < f.Lp[j + 1]; ++p)
            x[f.Li[p]] -= f.Lx[p] * xj;
    }

    // Backward solve U y = (forward result). U(j,j) is the last entry of col j.
    for (int32_t j = n - 1; j >= 0; --j) {
        T diag = f.Ux[f.Up[j + 1] - 1];
        x[j] /= diag;
        T xj = x[j];
        for (int32_t p = f.Up[j]; p < f.Up[j + 1] - 1; ++p)
            x[f.Ui[p]] -= f.Ux[p] * xj;
    }

    // x now holds y in pivot-step / column-elimination order: y[k] is the
    // solution for original column q_[k]. Scatter back to original order.
    for (int32_t k = 0; k < n; ++k)
        rhs[q_[k]] = x[k];
}

// Plain (not conjugate) transpose: from P A Q = L U, A^T = Q U^T L^T P, so
// A^T z = c becomes U^T L^T w = Q^T c with w = P z.
template <typename T>
void AmdLuSolver::solve_transposed_(const Factors<T>& f, std::vector<T>& x,
                                    T* rhs) {
    const int32_t n = n_;
    x.assign(n, T{});

    for (int32_t k = 0; k < n; ++k)
        x[k] = rhs[q_[k]];

    // Forward solve U^T s = Q^T c: row j of U^T is column j of U.
    for (int32_t j = 0; j < n; ++j) {
        T xj = x[j];
        for (int32_t p = f.Up[j]; p < f.Up[j + 1] - 1; ++p)
            xj -= f.Ux[p] * x[f.Ui[p]];
        x[j] = xj / f.Ux[f.Up[j + 1] - 1];
    }

    // Backward solve L^T w = s: row j of L^T is column j of L (unit diagonal).
    for (int32_t j = n - 1; j >= 0; --j) {
        T xj = x[j];
        for (int32_t p = f.Lp[j] + 1; p < f.Lp[j + 1]; ++p)
            xj -= f.Lx[p] * x[f.Li[p]];
        x[j] = xj;
    }

    // z = P^T w: z[i] = w[pinv[i]].
    for (int32_t i = 0; i < n; ++i)
        rhs[i] = x[f.pinv[i]];
}

void AmdLuSolver::solve(std::vector<double>& rhs) {
    if (!real_.factored)
        throw std::logic_error("AmdLuSolver::solve: numeric() not called");
    if (static_cast<int32_t>(rhs.size()) != n_)
        throw std::invalid_argument("AmdLuSolver::solve: rhs size mismatch");
    solve_(real_, x_, rhs.data());
}

bool AmdLuSolver::factor_complex(const std::vector<double>& ax) {
    if (!symbolized_)
        throw std::logic_error("AmdLuSolver::numeric_complex: symbolic() not called");
    if (static_cast<int32_t>(ax.size()) != 2 * nnz_)
        throw std::invalid_argument("AmdLuSolver::numeric_complex: ax size mismatch");
    // Loading new values invalidates the factorization, even on failure.
    complex_.factored = false;
    return factor_(complex_, xz_, as_complex(ax.data()), std::complex<double>{});
}

void AmdLuSolver::numeric_complex(const SparsityPattern& /*pattern*/,
                                  const std::vector<double>& ax) {
    if (factor_complex(ax))
        throw std::runtime_error("AmdLuSolver::numeric_complex: singular matrix");
}

bool AmdLuSolver::refactorize_complex(const std::vector<double>& ax) {
    if (!symbolized_)
        throw std::logic_error("AmdLuSolver::refactorize_complex: symbolic() not called");
    if (!complex_.replay_ready)
        throw std::logic_error("AmdLuSolver::refactorize_complex: numeric_complex() not called");
    if (static_cast<int32_t>(ax.size()) != 2 * nnz_)
        throw std::invalid_argument("AmdLuSolver::refactorize_complex: ax size mismatch");
    complex_.factored = false;
    return refactor_(complex_, xz_, as_complex(ax.data()), std::complex<double>{});
}

void AmdLuSolver::solve_complex(std::vector<double>& rhs) {
    if (!complex_.factored)
        throw std::logic_error("AmdLuSolver::solve_complex: numeric_complex() not called");
    if (static_cast<int32_t>(rhs.size()) != 2 * n_)
        throw std::invalid_argument("AmdLuSolver::solve_complex: rhs size must be 2*n");
    solve_(complex_, xz_, as_complex(rhs.data()));
}

void AmdLuSolver::solve_complex_transposed(std::vector<double>& rhs) {
    if (!complex_.factored)
        throw std::logic_error("AmdLuSolver::solve_complex_transposed: numeric_complex() not called");
    if (static_cast<int32_t>(rhs.size()) != 2 * n_)
        throw std::invalid_argument("AmdLuSolver::solve_complex_transposed: rhs size must be 2*n");
    solve_transposed_(complex_, xz_, as_complex(rhs.data()));
}

}  // namespace neospice
