#include "core/amd_lu_solver.hpp"
#include "core/amd.hpp"
#include "core/thread_team.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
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

// x - l * u. The complex product is written out: the operator of std::complex also
// tests for NaN, which costs more than the product. Finite results are the same.
inline double minus_product(double x, double l, double u) { return x - l * u; }
inline std::complex<double> minus_product(const std::complex<double>& x,
                                          const std::complex<double>& l,
                                          const std::complex<double>& u) {
    return {x.real() - (l.real() * u.real() - l.imag() * u.imag()),
            x.imag() - (l.real() * u.imag() + l.imag() * u.real())};
}

// x -= column * u for one column, and for four, one after the other.
template <typename T>
inline void subtract_column(T* __restrict x, int32_t size, const T* column, T u) {
    for (int32_t i = 0; i < size; ++i) x[i] = minus_product(x[i], column[i], u);
}
template <typename T>
inline void subtract_columns(T* __restrict x, int32_t size, const T* a, const T* b, const T* c,
                             const T* d, const T* u) {
    const T ua = u[0], ub = u[1], uc = u[2], ud = u[3];
    for (int32_t i = 0; i < size; ++i) {
        T value = minus_product(x[i], a[i], ua);
        value = minus_product(value, b[i], ub);
        value = minus_product(value, c[i], uc);
        x[i] = minus_product(value, d[i], ud);
    }
}

// The same for complex values, as pairs of doubles: a product is (re, im) * u.re plus
// (im, re) * (-u.im, u.im), with the operations and results of minus_product.
typedef double Pair __attribute__((vector_size(16)));
struct PairFactor {
    explicit PairFactor(const std::complex<double>& u)
        : direct{u.real(), u.real()}, swapped{-u.imag(), u.imag()} {}
    Pair direct, swapped;
};
inline Pair minus_product(Pair x, const std::complex<double>* entry, const PairFactor& u) {
    Pair l;
    std::memcpy(&l, entry, sizeof l);
    const Pair exchanged = {l[1], l[0]};
    return x - (l * u.direct + exchanged * u.swapped);
}
inline void subtract_column(std::complex<double>* __restrict x, int32_t size,
                            const std::complex<double>* column, std::complex<double> factor) {
    const PairFactor u(factor);
    for (int32_t i = 0; i < size; ++i) {
        Pair value;
        std::memcpy(&value, x + i, sizeof value);
        value = minus_product(value, column + i, u);
        std::memcpy(static_cast<void*>(x + i), &value, sizeof value);
    }
}
inline void subtract_columns(std::complex<double>* __restrict x, int32_t size,
                             const std::complex<double>* a, const std::complex<double>* b,
                             const std::complex<double>* c, const std::complex<double>* d,
                             const std::complex<double>* u) {
    const PairFactor ua(u[0]), ub(u[1]), uc(u[2]), ud(u[3]);
    for (int32_t i = 0; i < size; ++i) {
        Pair value;
        std::memcpy(&value, x + i, sizeof value);
        value = minus_product(value, a + i, ua);
        value = minus_product(value, b + i, ub);
        value = minus_product(value, c + i, uc);
        value = minus_product(value, d + i, ud);
        std::memcpy(static_cast<void*>(x + i), &value, sizeof value);
    }
}

// Which columns a replay may use.
struct AllReady {
    void wait(int32_t) const {}
    bool now(int32_t) const { return true; }
};
struct WaitForColumns {
    const ReplaySchedule& schedule;
    void wait(int32_t j) const {
        for (int spins = 0; !schedule.finished(j);) ThreadTeam::pause(spins);
    }
    bool now(int32_t j) const { return schedule.finished(j); }
};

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
    f.grouped = false;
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
    ungroup_columns_(f);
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

// Neighbouring columns of L often have the same rows below them (supernodes). A
// replay updates a column with all of them at once. For that, each column of a
// group first lists the rest of the group, then the common rows in the same order
// as the others. slot_of[p] is the new place of entry p, for the code whose result
// depends on the order.
template <typename T>
void AmdLuSolver::group_columns_(Factors<T>& f) {
    const int32_t n = n_;
    f.group_end.resize(n);
    f.slot_of.resize(f.Li.size());
    std::iota(f.slot_of.begin(), f.slot_of.end(), 0);
    std::vector<int32_t> mark(n, -1);
    for (int32_t k = n - 1; k >= 0; --k) {
        f.group_end[k] = k;
        if (k + 1 == n || f.Lp[k + 1] - f.Lp[k] != f.Lp[k + 2] - f.Lp[k + 1] + 1) continue;
        // The entries of column k + 1 include its diagonal.
        for (int32_t p = f.Lp[k + 1]; p < f.Lp[k + 2]; ++p) mark[f.Li[p]] = k;
        bool same = true;
        for (int32_t p = f.Lp[k] + 1; p < f.Lp[k + 1] && same; ++p) same = mark[f.Li[p]] == k;
        if (same) f.group_end[k] = f.group_end[k + 1];
    }

    std::vector<int32_t> place(n), rows;
    std::vector<T> values;
    for (int32_t first = 0; first < n;) {
        const int32_t last = f.group_end[first];
        if (last > first) {
            rows.assign(f.Li.begin() + f.Lp[last] + 1, f.Li.begin() + f.Lp[last + 1]);
            std::sort(rows.begin(), rows.end());
            for (int32_t k = first; k <= last; ++k) {
                const int32_t begin = f.Lp[k] + 1, end = f.Lp[k + 1];
                int32_t slot = begin;
                for (int32_t i = k + 1; i <= last; ++i) place[i] = slot++;
                for (int32_t i : rows) place[i] = slot++;
                values.assign(f.Lx.begin() + begin, f.Lx.begin() + end);
                for (int32_t p = begin; p < end; ++p) f.slot_of[p] = place[f.Li[p]];
                for (int32_t p = begin; p < end; ++p) f.Lx[f.slot_of[p]] = values[p - begin];
                slot = begin;
                for (int32_t i = k + 1; i <= last; ++i) f.Li[slot++] = i;
                for (int32_t i : rows) f.Li[slot++] = i;
            }
        }
        first = last + 1;
    }
    f.grouped = true;
}

// Undo group_columns_, so that pivoting continues as if there was no replay.
template <typename T>
void AmdLuSolver::ungroup_columns_(Factors<T>& f) {
    if (!f.grouped) return;
    const std::vector<int32_t> rows = f.Li;
    const std::vector<T> values = f.Lx;
    for (std::size_t p = 0; p < rows.size(); ++p) {
        f.Li[p] = rows[f.slot_of[p]];
        f.Lx[p] = values[f.slot_of[p]];
    }
    f.grouped = false;
}

// Column k of the replay. `ready.wait(j)` returns when column j is ready, and
// `ready.now(j)` tells whether it is. X[0..n) is zero before and after; X[n..2n)
// is scratch. Returns false when the reused pivot is rejected.
template <typename T, typename Ready>
[[gnu::always_inline]] inline bool AmdLuSolver::replay_column_(Factors<T>& f, T* X, const T* values, T diag_gmin,
                                 int32_t k, Ready ready) {
    const int32_t col = q_[k];

    // Scatter A(:,col) into X in pivot-step space (no DFS — rows fixed).
    for (int32_t p = a_colptr_[col]; p < a_colptr_[col + 1]; ++p)
        X[f.scatter_row[p]] = values[p];
    // Apply diag_gmin to the diagonal entry of this column (pivot-step row
    // pinv[col]), matching the full factor's add to x[col].
    if (diag_gmin != T{}) X[f.pinv[col]] += diag_gmin;

    // Compute U(:,k) and update X using already-computed L columns, in the
    // stored topological (reach) order. Ui/Ux hold the U structure.
    // The last U entry is the diagonal U(k,k); the rest are above-diagonal.
    const int32_t up_end = f.Up[k + 1] - 1;
    const int32_t* const Lp = f.Lp.data();
    const int32_t* const Li = f.Li.data();
    const T* const Lx = f.Lx.data();
    for (int32_t up = f.Up[k]; up < up_end;) {
        const int32_t j = f.Ui[up];  // pivot-step row of the U entry
        ready.wait(j);
        // The columns of j's group that follow in U(:,k) and are ready.
        int32_t count = 1;
        const int32_t most = std::min(f.group_end[j] - j + 1, up_end - up);
        while (count < most && f.Ui[up + count] == j + count && ready.now(j + count)) ++count;

        const int32_t last = j + count - 1;
        const int32_t* const rows = Li + Lp[last] + 1;
        const int32_t size = Lp[last + 1] - Lp[last] - 1;
        if (count == 1) {
            const T ujk = X[j];
            X[j] = T{};
            f.Ux[up] = ujk;
            const T* const column = Lx + Lp[j] + 1;
            for (int32_t i = 0; i < size; ++i)
                X[rows[i]] = minus_product(X[rows[i]], column[i], ujk);
        } else {
            // The rows of the group itself, one column after the other.
            for (int32_t c = j; c <= last; ++c) {
                const T u = X[c];
                X[c] = T{};
                f.Ux[up + c - j] = u;
                const T* const column = Lx + Lp[c] + 1;
                for (int32_t i = c + 1; i <= last; ++i)
                    X[i] = minus_product(X[i], column[i - c - 1], u);
            }
            // The common rows, which are the last ones of each column.
            T* const dense = X + n_;
            for (int32_t i = 0; i < size; ++i) dense[i] = X[rows[i]];
            const auto common = [&](int32_t c) { return Lx + Lp[c + 1] - size; };
            const T* const u = f.Ux.data() + up;
            int32_t c = 0;
            for (; c + 4 <= count; c += 4)
                subtract_columns(dense, size, common(j + c), common(j + c + 1), common(j + c + 2),
                                 common(j + c + 3), u + c);
            for (; c < count; ++c) subtract_column(dense, size, common(j + c), u[c]);
            for (int32_t i = 0; i < size; ++i) X[rows[i]] = dense[i];
        }
        up += count;
    }

    // Diagonal pivot U(k,k) sits at pivot-step row k.
    const T ukk = X[k];
    X[k] = T{};
    const double pivot_size = magnitude(ukk) * f.step_weight[k];
    double candmax = pivot_size;
    for (int32_t p = Lp[k] + 1; p < Lp[k + 1]; ++p) {
        const double a = magnitude(X[Li[p]]) * f.step_weight[Li[p]];
        if (a > candmax) candmax = a;
    }

    // Pivot-growth check: reject a tiny/zero reused pivot.
    if (ukk == T{} || pivot_size < pivot_tol_ * candmax) {
        for (int32_t p = Lp[k] + 1; p < Lp[k + 1]; ++p) X[Li[p]] = T{};
        return false;
    }

    // Store the (last) diagonal U entry, then gather/divide L(:,k).
    f.Ux[up_end] = ukk;
    const auto divide = pivot_divider(ukk);
    // L(:,k): first entry is the unit diagonal (Lx==1, leave it).
    for (int32_t p = Lp[k] + 1; p < Lp[k + 1]; ++p) {
        const int32_t i = Li[p];  // pivot-step row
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
    if (!f.grouped) group_columns_(f);
    if (threads_ > 1) {
        if (!f.schedule) f.schedule = std::make_unique<ReplaySchedule>(f.Lp, f.Up, f.Ui);
        const int threads = f.schedule->useful_threads(threads_, ThreadTeam::is_warm());
        if (threads > 1) return refactor_replay_parallel_(f, values, diag_gmin, threads);
    }
    X.assign(2 * static_cast<std::size_t>(n_), T{});
    for (int32_t k = 0; k < n_; ++k)
        if (!replay_column_(f, X.data(), values, diag_gmin, k, AllReady{}))
            return k;  // unstable — the caller pivots again from here.
    if (threads_ > 1) ThreadTeam::had_work();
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
    const std::size_t size = 2 * static_cast<std::size_t>(n_);
    for (auto& x : f.thread_x)
        if (x.size() != size) x.assign(size, T{});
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
                                ? solver.replay_column_(f, X, values, diag_gmin, k, AllReady{})
                                : solver.replay_column_(f, X, values, diag_gmin, k,
                                                        WaitForColumns{schedule});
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
            x[f.Li[p]] = minus_product(x[f.Li[p]], f.Lx[p], xj);
    }

    // Backward solve U y = (forward result). U(j,j) is the last entry of col j.
    for (int32_t j = n - 1; j >= 0; --j) {
        T diag = f.Ux[f.Up[j + 1] - 1];
        x[j] /= diag;
        T xj = x[j];
        for (int32_t p = f.Up[j]; p < f.Up[j + 1] - 1; ++p)
            x[f.Ui[p]] = minus_product(x[f.Ui[p]], f.Ux[p], xj);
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
            xj = minus_product(xj, f.Ux[p], x[f.Ui[p]]);
        x[j] = xj / f.Ux[f.Up[j + 1] - 1];
    }

    // Backward solve L^T w = s: row j of L^T is column j of L (unit diagonal).
    for (int32_t j = n - 1; j >= 0; --j) {
        T xj = x[j];
        for (int32_t p = f.Lp[j] + 1; p < f.Lp[j + 1]; ++p) {
            const int32_t slot = f.grouped ? f.slot_of[p] : p;  // the order of the sum
            xj = minus_product(xj, f.Lx[slot], x[f.Li[slot]]);
        }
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

bool AmdLuSolver::refactorize_complex_with_pivots(const std::vector<double>& ax) {
    if (!complex_.replay_ready || static_cast<int32_t>(ax.size()) != 2 * nnz_) return false;
    return refactor_replay_(complex_, xz_, as_complex(ax.data()), std::complex<double>{}) == n_;
}

std::unique_ptr<ISolver> AmdLuSolver::copy_factors() const {
    auto copy = std::make_unique<AmdLuSolver>();
    copy->n_ = n_;
    copy->nnz_ = nnz_;
    copy->symbolized_ = symbolized_;
    copy->pivot_tol_ = pivot_tol_;
    copy->a_colptr_ = a_colptr_;
    copy->a_rowidx_ = a_rowidx_;
    copy->q_ = q_;
    copy->diag_row_ = diag_row_;
    const auto& from = complex_;
    auto& to = copy->complex_;
    to.Lp = from.Lp;
    to.Li = from.Li;
    to.Lx = from.Lx;
    to.Up = from.Up;
    to.Ui = from.Ui;
    to.Ux = from.Ux;
    to.pinv = from.pinv;
    to.scatter_row = from.scatter_row;
    to.row_weight = from.row_weight;
    to.step_weight = from.step_weight;
    to.replay_ready = from.replay_ready;
    to.factored = from.factored;
    to.group_end = from.group_end;
    to.slot_of = from.slot_of;
    to.grouped = from.grouped;
    return copy;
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
