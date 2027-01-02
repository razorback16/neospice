#pragma once
#include "core/stamp_log.hpp"
#include "core/types.hpp"
#include <cassert>
#include <vector>
#include <utility>
#include <stdexcept>

namespace neospice {

/// Compressed Sparse Column data (structure only, no values)
struct CSCData {
    std::vector<int32_t> col_ptr;  // n+1 entries
    std::vector<int32_t> row_idx;  // nnz entries
};

/// Immutable sparsity structure of a square matrix.
class SparsityPattern {
public:
    /// Construct from a sorted, deduplicated list of (row, col) pairs.
    /// entries must be sorted by (col, row) (CSC order).
    SparsityPattern(int32_t n, std::vector<std::pair<int32_t, int32_t>> entries);
    SparsityPattern(int32_t n,
                    std::vector<std::pair<int32_t, int32_t>> entries,
                    std::vector<std::pair<int32_t, int32_t>> build_order);

    /// Matrix dimension
    int32_t size() const { return n_; }

    /// Number of unique non-zeros
    int32_t nnz() const { return static_cast<int32_t>(entries_.size()); }

    /// Return the index into the values array for (row, col).
    /// Throws std::out_of_range if the position was not registered.
    MatrixOffset offset(int32_t row, int32_t col) const;

    /// Return the index into the values array, or -1 if absent.
    MatrixOffset find_offset(int32_t row, int32_t col) const;

    /// Convert to CSC format (col_ptr, row_idx).
    CSCData to_csc() const;

    /// Sorted (row, col) pairs in CSC (col-major) order.
    const std::vector<std::pair<int32_t, int32_t>>& entries() const { return entries_; }

    /// Original device-stamp traversal order. Sparse 1.3 assigns its internal
    /// translation indices on first element access, so this order affects MNA
    /// preordering and the reusable numeric pivot path.
    const std::vector<std::pair<int32_t, int32_t>>& build_order() const {
        return build_order_;
    }

private:
    int32_t n_;
    std::vector<std::pair<int32_t, int32_t>> entries_;  // sorted by (col, row)
    std::vector<std::pair<int32_t, int32_t>> build_order_;
    // Where the entries of each column start, n_ + 1 values. Empty when an
    // entry lies outside the n_ columns.
    std::vector<int32_t> col_start_;

    void index_columns();
};

/// Accumulates sparsity entries before building an immutable SparsityPattern.
class SparsityBuilder {
public:
    explicit SparsityBuilder(int32_t n);

    /// Register a non-zero position. Duplicates are allowed and will be deduped.
    void add(int32_t row, int32_t col);

    /// Deduplicate, sort by (col, row), and return a SparsityPattern.
    SparsityPattern build() const;

    /// Per variable: whether a diagonal entry (i,i) has been registered.
    std::vector<bool> diagonal_mask() const;

    /// Per variable: whether it appears in ANY registered entry (as row or
    /// column), i.e. the device stamps couple it to the rest of the system.
    /// A node with no such entry is structurally isolated ("dead").
    std::vector<bool> entry_mask() const;

private:
    int32_t n_;
    std::vector<std::pair<int32_t, int32_t>> entries_;
};

/// Numeric values associated with a SparsityPattern.
class NumericMatrix {
public:
    explicit NumericMatrix(const SparsityPattern& pattern);

    /// A matrix without values, for record_into().
    NumericMatrix() = default;

    /// Record each add() of this matrix without values in `log`.
    void record_into(StampLog* log) { log_ = log; }

    /// Zero all values.
    void clear();

    /// Accumulate val at the given offset.
    void add(MatrixOffset offset, double val) {
        // Sentinel-only semantics — NOT error swallowing:
        //
        //   offset == -1  : canonical ground sentinel, NO-OP silently.
        //   offset <  -1  : debug-assert fires (garbage offset from a broken
        //                   stamp path).  Release builds still tolerate the
        //                   bogus value as a no-op to stay memory-safe, but
        //                   the assert catches the bug during development.
        //   offset >=  0  : normal stamp into the values_ array.
        //
        // Devices produce -1 whenever a stamp target maps to ground — the
        // translated UCB BSIM4v7 load and Device::add_if_valid() in
        // devices/device.hpp both rely on this so they don't have to guard
        // every mat.add() call.  If you find yourself wanting to "allow" any
        // other negative value, you have a sparsity-offset resolution bug —
        // do not remove the assert.
        assert(offset >= -1 &&
               "NumericMatrix::add: offset must be >= -1; -1 is the ground sentinel");
        if (offset < 0) return;  // sentinel: ground node — no-op
        double* const values = values_.data();
        if (values) [[likely]] values[offset] += val;
        else log_->add_matrix(offset, val);
    }

    /// Read value at the given offset.
    double value(MatrixOffset offset) const { return values_[offset]; }

    /// Raw pointer to values array (nnz doubles).
    double* data() { return values_.data(); }
    const double* data() const { return values_.data(); }

    /// Number of stored values (equals pattern.nnz()).
    int32_t nnz() const { return static_cast<int32_t>(values_.size()); }

private:
    std::vector<double> values_;
    StampLog* log_ = nullptr;
};

}  // namespace neospice
