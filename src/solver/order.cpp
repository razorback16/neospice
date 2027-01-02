/**********
C++ translation of Sparse 1.3 (spfactor.c), the sparse-matrix package
by Kenneth S. Kundert (advising professor: Alberto Sangiovanni-Vincentelli),
UC Berkeley, as distributed in ngspice 47 src/maths/sparse/.

 *  Copyright (c) 1985,86,87,88,89,90
 *  by Kenneth S. Kundert and the University of California.
 *
 *  Permission to use, copy, modify, and distribute this software and
 *  its documentation for any purpose and without fee is hereby granted,
 *  provided that the copyright notices appear in all copies and
 *  supporting documentation and that the authors and the University of
 *  California are properly credited.  The authors and the University of
 *  California make no representations as to the suitability of this
 *  software for any purpose.  It is provided `as is', without express
 *  or implied warranty.

See NOTICE.
**********/

// The pivot search and elimination of order_and_factor() on compact arrays.
//
// Sparse 1.3 keeps every row and column as a list sorted by position and moves the
// elements of two rows and two columns at each pivot. Here an element keeps its row
// and column, and tables give their current positions, so an exchange swaps two table
// entries. The elements of the active part are in arrays by column, in any order, and
// the lists are linked again at the end. Counts, products, tie breaks and arithmetic
// are those of factor.cpp, so the pivots and factors have the same bits. Names and
// comments below refer to the functions there.

#include "solver/matrix.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace neospice::solver {

class CompactOrdering {
public:
    CompactOrdering(SparseMatrix& matrix, int32_t first_step)
        : m_(matrix), first_(first_step), n_(matrix.size_) {
        load();
    }

    SparseError run(bool diag_pivoting) {
        for (int32_t step = first_; step <= n_; ++step) {
            const Pivot pivot = search(step, diag_pivoting);
            if (!pivot.col) {
                finish();
                return m_.matrix_is_singular(step);
            }
            exchange(pivot, step);
            eliminate(pivot, step);
            if (is_fatal(m_.error_)) break;
            update_counts();
        }
        finish();
        return m_.error_;
    }

private:
    // An element of the active part.
    struct Entry {
        double value;
        int32_t row;
        int32_t id;  // in elements_, or after them in fillins_
    };
    struct Fillin {
        double value;
        int32_t row, col;
    };
    // An element of the pivot row or column.
    struct Line {
        int32_t position;
        int32_t index;  // its row or column
        double value;
    };
    // A row and a column, 0 for no pivot.
    struct Pivot {
        int32_t row = 0, col = 0;
    };

    // One growing array per row or column, all in one vector.
    template <typename T>
    struct Lists {
        std::vector<T> pool;
        std::vector<int32_t> begin, count, capacity;

        void init(int32_t n) {
            begin.assign(n + 1, 0);
            count.assign(n + 1, 0);
            capacity.assign(n + 1, 0);
        }
        void reserve(int32_t k, int32_t wanted) {
            begin[k] = static_cast<int32_t>(pool.size());
            capacity[k] = wanted;
            pool.resize(pool.size() + static_cast<std::size_t>(wanted));
        }
        T* data(int32_t k) { return pool.data() + begin[k]; }
        void push(int32_t k, const T& value) {
            if (count[k] == capacity[k]) {
                const int32_t from = begin[k];
                reserve(k, 2 * capacity[k] + 4);
                std::copy_n(pool.begin() + from, count[k], pool.begin() + begin[k]);
            }
            data(k)[count[k]++] = value;
        }
        void remove(int32_t k, T* item) { *item = data(k)[--count[k]]; }
    };

    void load() {
        columns_.init(n_);
        rows_.init(n_);
        for (auto* table : {&row_at_, &col_at_, &row_position_, &col_position_}) {
            table->resize(n_ + 1);
            for (int32_t i = 0; i <= n_; ++i) (*table)[i] = i;
        }
        lower_.assign(n_ + 1, 0.0);
        in_lower_.assign(n_ + 1, 0);
        updated_.assign(n_ + 1, 0);
        for (int32_t col = first_; col <= n_; ++col) {
            const auto before = elements_.size();
            for (auto* e = *m_.active_in_col(col); e; e = e->NextInCol) elements_.push_back(e);
            const auto size = static_cast<int32_t>(elements_.size() - before);
            columns_.reserve(col, size + size / 2 + 4);
            for (std::size_t k = before; k < elements_.size(); ++k) {
                columns_.push(col, {elements_[k]->Real, elements_[k]->Row, static_cast<int32_t>(k)});
                ++rows_.capacity[elements_[k]->Row];
            }
        }
        for (int32_t row = first_; row <= n_; ++row) {
            const int32_t size = rows_.capacity[row];
            rows_.reserve(row, size + size / 2 + 4);
        }
        for (int32_t col = first_; col <= n_; ++col)
            for (int32_t k = 0; k < columns_.count[col]; ++k)
                rows_.push(columns_.data(col)[k].row, col);
    }

    Entry* find(int32_t row, int32_t col) {
        Entry* entry = columns_.data(col);
        for (Entry* end = entry + columns_.count[col]; entry != end; ++entry)
            if (entry->row == row) return entry;
        return nullptr;
    }
    Entry* diagonal(int32_t i) { return find(row_at_[i], col_at_[i]); }

    // find_biggest_in_col_exclude. The first element of the list starts the maximum,
    // so a NaN there stays, and a NaN elsewhere does not count.
    double biggest_except(int32_t row, int32_t col) {
        double largest = 0.0;
        bool nan = false;
        const Entry* entry = columns_.data(col);
        for (const Entry* end = entry + columns_.count[col]; entry != end; ++entry) {
            const double size = std::abs(entry->value);
            nan |= size != size;
            if (size > largest && entry->row != row) largest = size;
        }
        if (nan) {
            const Entry* begin = columns_.data(col);
            const Entry* top = std::min_element(
                begin, begin + columns_.count[col], [&](const Entry& a, const Entry& b) {
                    return row_position_[a.row] < row_position_[b.row];
                });
            if (top->row != row && std::isnan(top->value))
                return std::numeric_limits<double>::quiet_NaN();
        }
        return largest;
    }

    // --- Pivot search ---

    Pivot search(int32_t step, bool diag_pivoting) {
        if (m_.singletons_) {
            if (const Pivot p = search_singleton(step); p.col) return chosen('s', p);
        }
        if (diag_pivoting) {
            if (const Pivot p = quickly_search_diagonal(step); p.col) return chosen('q', p);
            if (const Pivot p = search_diagonal(step); p.col) return chosen('d', p);
        }
        return chosen('e', search_entire_matrix(step));
    }
    Pivot chosen(char method, Pivot pivot) {
        m_.pivot_selection_method_ = method;
        return pivot;
    }

    Pivot search_singleton(int32_t step) {
        long* const product = m_.markowitz_prod_.data();
        product[n_ + 1] = product[step];
        product[step - 1] = 0;
        int32_t singletons = m_.singletons_--;
        int32_t scan = n_ + 1;
        while (singletons-- > 0) {
            while (product[scan] != 0) --scan;
            int32_t i = scan--;
            if (i < step) break;
            if (i > n_) i = step;
            const Entry* diag = diagonal(i);
            if (!diag) break;  // Sparse 1.3 gives up here as well
            const double size = std::abs(diag->value);
            if (size > m_.abs_threshold_ &&
                size > m_.rel_threshold_ * biggest_except(row_at_[i], col_at_[i]))
                return {row_at_[i], col_at_[i]};
        }
        m_.singletons_++;
        return {};
    }

    // The other element of the row (column) in a product of 1: the first one after
    // position i, or with `wrap` the first one unless that is the diagonal.
    template <typename Position>
    int32_t other_position(const Position& position, int32_t count, int32_t i, bool wrap) {
        int32_t next = 0, lowest_other = 0;
        for (int32_t k = 0; k < count; ++k) {
            const int32_t p = position(k);
            if (p > i && (!next || p < next)) next = p;
            if (p != i && (!lowest_other || p < lowest_other)) lowest_other = p;
        }
        return wrap ? lowest_other : next;
    }

    Pivot quickly_search_diagonal(int32_t step) {
        long* const product = m_.markowitz_prod_.data();
        long least = config::LARGEST_LONG_INTEGER;
        product[n_ + 1] = product[step];
        product[step - 1] = -1;
        Pivot best;
        double best_size = 0.0;
        for (int32_t scan = n_ + 2;;) {
            --scan;
            while (product[scan] >= least) --scan;
            int32_t i = scan;
            if (i < step) break;
            if (i > n_) i = step;
            const int32_t row = row_at_[i], col = col_at_[i];
            const Entry* diag = find(row, col);
            if (!diag) continue;
            const double size = std::abs(diag->value);
            if (size <= m_.abs_threshold_) continue;

            if (product[scan] == 1) {
                const auto col_position = [&](int32_t k) { return col_position_[rows_.data(row)[k]]; };
                const auto row_position = [&](int32_t k) {
                    return row_position_[columns_.data(col)[k].row];
                };
                int32_t in_row = other_position(col_position, rows_.count[row], i, false);
                int32_t in_col = other_position(row_position, columns_.count[col], i, false);
                if (!in_row && !in_col) {
                    in_row = other_position(col_position, rows_.count[row], i, true);
                    in_col = other_position(row_position, columns_.count[col], i, true);
                }
                if (in_row && in_row == in_col) {
                    const double off_diagonal =
                        std::max(std::abs(find(row, col_at_[in_row])->value),
                                 std::abs(find(row_at_[in_col], col)->value));
                    if (size >= off_diagonal) return {row, col};
                }
            }
            least = product[scan];
            best = {row, col};
            best_size = size;
        }
        if (best.col && best_size <= m_.rel_threshold_ * biggest_except(best.row, best.col))
            best = {};
        return best;
    }

    Pivot search_diagonal(int32_t step) {
        long* const product = m_.markowitz_prod_.data();
        product[n_ + 1] = product[step];
        Pivot best;
        long least = config::LARGEST_LONG_INTEGER;
        int32_t ties = 0;
        double accepted_ratio = 0.0;
        for (int32_t j = n_ + 1; j > step; --j) {
            if (product[j] > least) continue;
            const int32_t i = j > n_ ? step : j;
            const Entry* diag = diagonal(i);
            if (!diag) continue;
            const double size = std::abs(diag->value);
            if (size <= m_.abs_threshold_) continue;
            const double largest = biggest_except(row_at_[i], col_at_[i]);
            if (size <= m_.rel_threshold_ * largest) continue;

            const double ratio = largest / size;
            if (product[j] < least) {
                best = {row_at_[i], col_at_[i]};
                least = product[j];
                accepted_ratio = ratio;
                ties = 0;
            } else {
                ++ties;
                if (ratio < accepted_ratio) {
                    best = {row_at_[i], col_at_[i]};
                    accepted_ratio = ratio;
                }
                if (ties >= least * config::TIES_MULTIPLIER) return best;
            }
        }
        return best;
    }

    Pivot search_entire_matrix(int32_t step) {
        Pivot best, largest_element;
        double largest_size = 0.0;
        long least = config::LARGEST_LONG_INTEGER;
        int32_t ties = 0;
        double accepted_ratio = 0.0;
        for (int32_t i = step; i <= n_; ++i) {
            const int32_t col = col_at_[i];
            const Entry* entries = columns_.data(col);
            sorted_.assign(entries, entries + columns_.count[col]);
            std::sort(sorted_.begin(), sorted_.end(), [&](const Entry& a, const Entry& b) {
                return row_position_[a.row] < row_position_[b.row];
            });
            double largest = 0.0;
            for (const Entry& e : sorted_) largest = std::max(largest, std::abs(e.value));
            if (largest == 0.0) continue;

            for (const Entry& e : sorted_) {
                const double size = std::abs(e.value);
                if (size > largest_size) {
                    largest_size = size;
                    largest_element = {e.row, col};
                }
                const long product = static_cast<long>(m_.markowitz_row_[row_position_[e.row]]) *
                                     m_.markowitz_col_[i];
                if (product > least || !(size > m_.rel_threshold_ * largest) ||
                    !(size > m_.abs_threshold_))
                    continue;
                const double ratio = largest / size;
                if (product < least) {
                    best = {e.row, col};
                    least = product;
                    accepted_ratio = ratio;
                    ties = 0;
                } else {
                    ++ties;
                    if (ratio < accepted_ratio) {
                        best = {e.row, col};
                        accepted_ratio = ratio;
                    }
                    if (ties >= least * config::TIES_MULTIPLIER) return best;
                }
            }
        }
        if (best.col) return best;
        if (largest_size == 0.0) {
            m_.error_ = SparseError::Singular;
            return {};
        }
        m_.error_ = SparseError::SmallPivot;
        return largest_element;
    }

    // --- Exchange ---

    void swap_rows(int32_t a, int32_t b) {
        std::swap(row_at_[a], row_at_[b]);
        row_position_[row_at_[a]] = a;
        row_position_[row_at_[b]] = b;
        std::swap(m_.markowitz_row_[a], m_.markowitz_row_[b]);
        auto& external = m_.int_to_ext_row_;
        std::swap(external[a], external[b]);
        m_.ext_to_int_row_[external[a]] = a;
        m_.ext_to_int_row_[external[b]] = b;
    }
    void swap_cols(int32_t a, int32_t b) {
        std::swap(col_at_[a], col_at_[b]);
        col_position_[col_at_[a]] = a;
        col_position_[col_at_[b]] = b;
        std::swap(m_.markowitz_col_[a], m_.markowitz_col_[b]);
        auto& external = m_.int_to_ext_col_;
        std::swap(external[a], external[b]);
        m_.ext_to_int_col_[external[a]] = a;
        m_.ext_to_int_col_[external[b]] = b;
    }
    // Multiply the counts of position i again and count it as a singleton or not.
    void renew_product(int32_t i, long old) {
        m_.markowitz_prod_[i] =
            static_cast<long>(m_.markowitz_row_[i]) * m_.markowitz_col_[i];
        if ((m_.markowitz_prod_[i] == 0) != (old == 0)) m_.singletons_ += old == 0 ? -1 : 1;
    }

    // exchange_rows_and_cols
    void exchange(const Pivot& pivot, int32_t step) {
        const int32_t row = row_position_[pivot.row], col = col_position_[pivot.col];
        m_.pivots_original_row_ = row;
        m_.pivots_original_col_ = col;
        if (row == step && col == step) return;
        auto& product = m_.markowitz_prod_;
        if (row == col) {
            swap_rows(step, row);
            swap_cols(step, col);
            std::swap(product[step], product[row]);
            return;
        }
        const long old_step = product[step], old_row = product[row], old_col = product[col];
        if (row != step) {
            swap_rows(step, row);
            m_.interchanges_odd_ = !m_.interchanges_odd_;
            renew_product(row, old_row);
        }
        if (col != step) {
            swap_cols(step, col);
            m_.interchanges_odd_ = !m_.interchanges_odd_;
            renew_product(col, old_col);
        }
        renew_product(step, old_step);
    }

    // --- Elimination ---

    void store(int32_t id, double value) {
        const auto count = static_cast<int32_t>(elements_.size());
        if (id < count) elements_[id]->Real = value;
        else fillins_[id - count].value = value;
    }

    // real_row_col_elimination
    void eliminate(const Pivot& pivot, int32_t step) {
        below_.clear();
        right_.clear();
        double inverse = 0.0;
        for (int32_t k = 0; k < columns_.count[pivot.col]; ++k) {
            const Entry& e = columns_.data(pivot.col)[k];
            if (e.row != pivot.row) {
                below_.push_back({row_position_[e.row], e.row, e.value});
                continue;
            }
            if (std::abs(e.value) == 0.0) {
                m_.matrix_is_singular(step);
                return;
            }
            inverse = 1.0 / e.value;
        }
        for (int32_t k = 0; k < columns_.count[pivot.col]; ++k) {
            const Entry& e = columns_.data(pivot.col)[k];
            store(e.id, e.row == pivot.row ? inverse : e.value);
        }
        columns_.count[pivot.col] = 0;
        for (int32_t k = 0; k < rows_.count[pivot.row]; ++k) {
            const int32_t col = rows_.data(pivot.row)[k];
            if (col != pivot.col) right_.push_back({col_position_[col], col, 0.0});
        }
        rows_.count[pivot.row] = 0;
        // Fill-ins change the counts, in the order of the lists.
        const auto by_position = [](const Line& a, const Line& b) { return a.position < b.position; };
        std::sort(below_.begin(), below_.end(), by_position);
        std::sort(right_.begin(), right_.end(), by_position);

        for (const Line& l : below_) {
            lower_[l.index] = l.value;
            in_lower_[l.index] = step;
            int32_t* cols = rows_.data(l.index);
            rows_.remove(l.index, std::find(cols, cols + rows_.count[l.index], pivot.col));
        }
        for (const Line& u : right_) {
            Entry* in_pivot_row = find(pivot.row, u.index);
            const double factor = in_pivot_row->value * inverse;
            store(in_pivot_row->id, factor);
            columns_.remove(u.index, in_pivot_row);

            ++update_;
            std::size_t found = 0;
            Entry* e = columns_.data(u.index);
            for (Entry* end = e + columns_.count[u.index]; e != end; ++e) {
                if (in_lower_[e->row] != step) continue;
                e->value -= factor * lower_[e->row];
                updated_[e->row] = update_;
                ++found;
            }
            if (found == below_.size()) continue;
            for (const Line& l : below_)
                if (updated_[l.index] != update_) add_fillin(l, u, 0.0 - factor * l.value);
        }
    }

    // create_fillin
    void add_fillin(const Line& row, const Line& col, double value) {
        const auto id = static_cast<int32_t>(elements_.size() + fillins_.size());
        fillins_.push_back({value, row.index, col.index});
        columns_.push(col.index, {value, row.index, id});
        rows_.push(row.index, col.index);

        auto& row_count = m_.markowitz_row_;
        auto& col_count = m_.markowitz_col_;
        const int32_t r = row.position, c = col.position;
        m_.markowitz_prod_[r] = ++row_count[r] * static_cast<long>(col_count[r]);
        if (row_count[r] == 1 && col_count[r] != 0) m_.singletons_--;
        m_.markowitz_prod_[c] = ++col_count[c] * static_cast<long>(row_count[c]);
        if (row_count[c] != 0 && col_count[c] == 1) m_.singletons_--;
    }

    // update_markowitz_numbers
    void update_counts() {
        auto& row_count = m_.markowitz_row_;
        auto& col_count = m_.markowitz_col_;
        for (const Line& l : below_) {
            --row_count[l.position];
            m_.markowitz_prod_[l.position] =
                SparseMatrix::markowitz_product(row_count[l.position], col_count[l.position]);
            if (row_count[l.position] == 0) m_.singletons_++;
        }
        for (const Line& u : right_) {
            --col_count[u.position];
            m_.markowitz_prod_[u.position] =
                SparseMatrix::markowitz_product(row_count[u.position], col_count[u.position]);
            if (col_count[u.position] == 0 && row_count[u.position] != 0) m_.singletons_++;
        }
    }

    // --- Result ---

    // Give every element its final position and link the sorted lists.
    void finish() {
        for (int32_t col = first_; col <= n_; ++col)
            for (int32_t k = 0; k < columns_.count[col]; ++k)
                store(columns_.data(col)[k].id, columns_.data(col)[k].value);

        std::vector<MatrixElement*> all;
        all.reserve(static_cast<std::size_t>(m_.elements_) + fillins_.size());
        for (int32_t col = 1; col <= n_; ++col)
            for (auto* e = m_.first_in_col_[col]; e; e = e->NextInCol) {
                e->Row = row_position_[e->Row];
                e->Col = col_position_[col];
                all.push_back(e);
            }
        for (const Fillin& fillin : fillins_) {
            auto* e = m_.arena_.get_fillin();
            e->Real = fillin.value;
            e->Imag = 0.0;
            e->Row = row_position_[fillin.row];
            e->Col = col_position_[fillin.col];
            all.push_back(e);
        }
        m_.fillins_ += static_cast<int32_t>(fillins_.size());
        m_.elements_ += static_cast<int32_t>(fillins_.size());

        std::fill(m_.first_in_row_.begin(), m_.first_in_row_.end(), nullptr);
        std::fill(m_.first_in_col_.begin(), m_.first_in_col_.end(), nullptr);
        std::fill(m_.diag_.begin(), m_.diag_.end(), nullptr);
        // Linking by column and then by row, last one first, sorts both lists.
        for (auto* e : all) {
            e->NextInCol = m_.first_in_col_[e->Col];
            m_.first_in_col_[e->Col] = e;
        }
        for (int32_t col = n_; col >= 1; --col)
            for (auto* e = m_.first_in_col_[col]; e; e = e->NextInCol) {
                e->NextInRow = m_.first_in_row_[e->Row];
                m_.first_in_row_[e->Row] = e;
                if (e->Row == col) m_.diag_[col] = e;
            }
        std::fill(m_.first_in_col_.begin(), m_.first_in_col_.end(), nullptr);
        for (int32_t row = n_; row >= 1; --row)
            for (auto* e = m_.first_in_row_[row]; e; e = e->NextInRow) {
                e->NextInCol = m_.first_in_col_[e->Col];
                m_.first_in_col_[e->Col] = e;
            }
    }

    SparseMatrix& m_;
    const int32_t first_, n_;
    std::vector<MatrixElement*> elements_;
    std::vector<Fillin> fillins_;
    Lists<Entry> columns_;    // the active elements of each column
    Lists<int32_t> rows_;     // the columns of the active elements of each row
    std::vector<int32_t> row_at_, col_at_, row_position_, col_position_;
    std::vector<Line> below_, right_;  // the pivot column and row without the pivot
    std::vector<double> lower_;        // the values of below_ by row
    std::vector<int32_t> in_lower_;    // the last step with the row in below_
    std::vector<int64_t> updated_;     // the last update of the row
    int64_t update_ = 0;
    std::vector<Entry> sorted_;
};

SparseError SparseMatrix::order_compact(int32_t step, bool diag_pivoting) {
    return CompactOrdering(*this, step).run(diag_pivoting);
}

}  // namespace neospice::solver
