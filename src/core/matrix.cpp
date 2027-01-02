#include "core/matrix.hpp"
#include <algorithm>
#include <cassert>
#include <stdexcept>
#include <string>

namespace neospice {

// ---------------------------------------------------------------------------
// SparsityPattern
// ---------------------------------------------------------------------------

SparsityPattern::SparsityPattern(int32_t n,
                                 std::vector<std::pair<int32_t, int32_t>> entries)
    : n_(n), entries_(std::move(entries)), build_order_(entries_) {
    index_columns();
}

SparsityPattern::SparsityPattern(
    int32_t n, std::vector<std::pair<int32_t, int32_t>> entries,
    std::vector<std::pair<int32_t, int32_t>> build_order)
    : n_(n), entries_(std::move(entries)),
      build_order_(std::move(build_order)) {
    index_columns();
}

void SparsityPattern::index_columns() {
    std::vector<int32_t> start(static_cast<std::size_t>(std::max(n_, 0)) + 1, 0);
    for (const auto& [r, c] : entries_) {
        if (c < 0 || c >= n_) return;
        ++start[c + 1];
    }
    for (int32_t j = 0; j < n_; ++j) start[j + 1] += start[j];
    col_start_ = std::move(start);
}

MatrixOffset SparsityPattern::find_offset(int32_t row, int32_t col) const {
    // entries_ is sorted by (col, row).
    auto first = entries_.begin();
    auto last = entries_.end();
    if (!col_start_.empty()) {
        if (col < 0 || col >= n_) return -1;
        last = first + col_start_[col + 1];
        first += col_start_[col];
    }
    auto it = std::lower_bound(
        first, last,
        std::make_pair(row, col),
        [](const std::pair<int32_t, int32_t>& a,
           const std::pair<int32_t, int32_t>& b) {
            if (a.second != b.second) return a.second < b.second;
            return a.first < b.first;
        });

    if (it == last || it->first != row || it->second != col)
        return -1;
    return static_cast<MatrixOffset>(it - entries_.begin());
}

MatrixOffset SparsityPattern::offset(int32_t row, int32_t col) const {
    MatrixOffset off = find_offset(row, col);
    if (off < 0) {
        throw std::out_of_range(
            "SparsityPattern::offset: position (" + std::to_string(row) +
            ", " + std::to_string(col) + ") not in pattern");
    }
    return off;
}

CSCData SparsityPattern::to_csc() const {
    CSCData csc;
    csc.col_ptr.assign(n_ + 1, 0);
    csc.row_idx.reserve(entries_.size());

    // Count entries per column
    for (const auto& [r, c] : entries_) {
        csc.col_ptr[c + 1]++;
    }
    // Prefix sum
    for (int32_t j = 0; j < n_; ++j) {
        csc.col_ptr[j + 1] += csc.col_ptr[j];
    }
    // Fill row indices (entries already in CSC order so we just append)
    for (const auto& [r, c] : entries_) {
        csc.row_idx.push_back(r);
    }
    return csc;
}

// ---------------------------------------------------------------------------
// SparsityBuilder
// ---------------------------------------------------------------------------

SparsityBuilder::SparsityBuilder(int32_t n) : n_(n) {}

void SparsityBuilder::add(int32_t row, int32_t col) {
    entries_.emplace_back(row, col);
}

std::vector<bool> SparsityBuilder::diagonal_mask() const {
    std::vector<bool> mask(n_, false);
    for (const auto& [r, c] : entries_)
        if (r == c && r >= 0 && r < n_) mask[r] = true;
    return mask;
}

std::vector<bool> SparsityBuilder::entry_mask() const {
    std::vector<bool> mask(n_, false);
    for (const auto& [r, c] : entries_) {
        if (r >= 0 && r < n_) mask[r] = true;
        if (c >= 0 && c < n_) mask[c] = true;
    }
    return mask;
}

SparsityPattern SparsityBuilder::build() const {
    // Sort by (col, row) for CSC layout
    const auto before = [](const std::pair<int32_t, int32_t>& a,
                           const std::pair<int32_t, int32_t>& b) {
        if (a.second != b.second) return a.second < b.second;
        return a.first < b.first;
    };
    std::vector<std::pair<int32_t, int32_t>> sorted;
    if (std::all_of(entries_.begin(), entries_.end(),
                    [&](const auto& e) { return e.second >= 0 && e.second < n_; })) {
        // Put the entries in their columns, then sort the few of each column.
        std::vector<std::size_t> next(static_cast<std::size_t>(n_) + 1, 0);
        for (const auto& e : entries_) ++next[e.second + 1];
        for (int32_t j = 0; j < n_; ++j) next[j + 1] += next[j];
        sorted.resize(entries_.size());
        for (const auto& e : entries_) sorted[next[e.second]++] = e;
        std::size_t begin = 0;
        for (int32_t j = 0; j < n_; ++j) {  // next[j] is now the end of column j
            std::sort(sorted.begin() + static_cast<std::ptrdiff_t>(begin),
                      sorted.begin() + static_cast<std::ptrdiff_t>(next[j]), before);
            begin = next[j];
        }
    } else {
        sorted = entries_;
        std::sort(sorted.begin(), sorted.end(), before);
    }
    // Deduplicate
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    return SparsityPattern(n_, std::move(sorted), entries_);
}

// ---------------------------------------------------------------------------
// NumericMatrix
// ---------------------------------------------------------------------------

NumericMatrix::NumericMatrix(const SparsityPattern& pattern)
    : values_(pattern.nnz(), 0.0) {}

void NumericMatrix::clear() {
    std::fill(values_.begin(), values_.end(), 0.0);
}

}  // namespace neospice
