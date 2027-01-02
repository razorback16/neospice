/**********
C++ translation of Sparse 1.3 (spdefs.h and spmatrix.h), the sparse-matrix package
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

#pragma once
#include "solver/config.hpp"
#include "solver/error.hpp"
#include "solver/element.hpp"
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace neospice::solver {

class SparseMatrix {
public:
    explicit SparseMatrix(int32_t size, bool complex = true);
    ~SparseMatrix() = default;

    SparseMatrix& operator=(const SparseMatrix&) = delete;
    SparseMatrix(SparseMatrix&&) = default;
    SparseMatrix& operator=(SparseMatrix&&) = default;

    // Exact copy of the whole matrix: element values, the linked structure
    // with its fill-ins, the pivot order and every flag, so the copy factors
    // and reorders exactly as this matrix would. Reads this matrix only.
    std::unique_ptr<SparseMatrix> clone() const;
    // The address in this matrix of `p`, an element pointer (or a pointer to
    // its Real or Imag field) that `src` handed out; `this` is a clone of
    // `src`. Returns nullptr for nullptr.
    double* rebase(const SparseMatrix& src, const double* p) const;

    // --- Build phase ---
    double* get_element(int32_t row, int32_t col);
    // Same lists and numbering as get_element() for each of `order` and then
    // each of `wanted` on an empty matrix, without its search along a column
    // for every element. Returns the values of `wanted`.
    std::vector<double*> build(
        const std::vector<std::pair<int32_t, int32_t>>& order,
        const std::vector<std::pair<int32_t, int32_t>>& wanted);
    double* find_element(int32_t row, int32_t col);
    void clear();
    void clear_for_load();

    // --- Factorization ---
    [[nodiscard]] SparseError order_and_factor(double* rhs,
                                                double rel_threshold,
                                                double abs_threshold,
                                                bool diag_pivoting);
    [[nodiscard]] SparseError factor();
    void partition(int mode);
    void mna_preorder();

    // Pivot order as internal-to-external row/column maps (1-indexed).
    bool ordered() const { return !needs_ordering_; }
    const std::vector<int32_t>& int_to_ext_rows() const { return int_to_ext_row_; }
    const std::vector<int32_t>& int_to_ext_cols() const { return int_to_ext_col_; }
    void add_diag_gmin(double gmin);
    // The size from which a real matrix is ordered on compact arrays, and its
    // reused pivots are tested on the packed ones.
    void set_compact_ordering_from(int32_t size) { compact_from_ = size; }

    // --- Solve ---
    void solve(double* rhs, double* solution,
               double* irhs = nullptr, double* isolution = nullptr);
    void solve_transposed(double* rhs, double* solution,
                          double* irhs = nullptr, double* isolution = nullptr);

    // --- Mode ---
    void set_real() { complex_ = false; }
    void set_complex() { complex_ = true; }
    bool is_complex() const { return complex_; }
    // True when factor() will refactor in place with the existing pivot order
    // (no reordering or packing), so equal inputs give equal factors.
    bool factors_in_place() const { return !needs_ordering_ && packed_.valid && !complex_; }

    // --- Queries ---
    int32_t size() const { return size_; }
    int32_t ext_size() const { return ext_size_; }
    SparseError error() const { return error_; }
    int32_t element_count() const { return elements_; }
    int32_t fillin_count() const { return fillins_; }
    int32_t original_count() const { return originals_; }
    std::pair<int32_t, int32_t> where_singular() const;
    MatrixElement& trash_can() { return trash_can_; }

    // --- Debug ---
    void print(bool reordered, bool data, bool header) const;

private:
    // --- Dimensions ---
    int32_t size_ = 0;
    int32_t allocated_size_ = 0;
    int32_t ext_size_ = 0;
    int32_t allocated_ext_size_ = 0;
    int32_t current_size_ = 0;

    // --- Flags ---
    bool complex_ = true;
    bool prev_complex_ = true;
    bool factored_ = false;
    bool needs_ordering_ = true;
    bool reordered_ = false;
    bool partitioned_ = false;
    bool rows_linked_ = false;
    bool internal_vectors_allocated_ = false;
    bool interchanges_odd_ = false;

    // --- Error ---
    SparseError error_ = SparseError::OK;
    int32_t singular_row_ = 0;
    int32_t singular_col_ = 0;

    // --- Orthogonal linked list structure (1-indexed, [0] unused) ---
    std::vector<MatrixElement*> first_in_col_;
    std::vector<MatrixElement*> first_in_row_;
    std::vector<MatrixElement*> diag_;

    // --- Start of the active part, only valid inside order_and_factor() ---
    // The last known element of each row (column) left of (above) the current
    // step, nullptr for none. Elements before the step never move again, so a
    // search for an active element starts here instead of at the list head.
    // This changes which elements are visited, not which one is found.
    int32_t active_step_ = 1;
    std::vector<MatrixElement*> row_before_active_;
    std::vector<MatrixElement*> col_before_active_;

    // --- Translation maps (1-indexed) ---
    std::vector<int32_t> int_to_ext_col_;
    std::vector<int32_t> int_to_ext_row_;
    std::vector<int32_t> ext_to_int_col_;
    std::vector<int32_t> ext_to_int_row_;

    // --- Markowitz data ---
    std::vector<int32_t> markowitz_row_;
    std::vector<int32_t> markowitz_col_;
    std::vector<long> markowitz_prod_;
    int32_t singletons_ = 0;
    int32_t max_row_count_lower_tri_ = 0;

    // --- Partition data ---
    std::vector<int32_t> do_cmplx_direct_;

    // --- Packed factors ---
    // The structure of the ordered matrix in contiguous arrays (1-indexed
    // steps), from which factor() repeats the real factorization. The
    // operations and their order are those of the linked lists, so the
    // factors have the same bits. The lists keep the loaded values.
    struct Packed {
        bool valid = false;
        bool holds_factors = false;   // solve from here, not from the lists
        int32_t steps = 0;            // steps before the first missing diagonal
        std::vector<int32_t> src_ptr, src_row;      // loaded elements by column
        std::vector<MatrixElement*> src;
        std::vector<int32_t> ucol_ptr, ucol_row;    // rows of U by column
        std::vector<int32_t> l_ptr, l_row;          // L by column
        std::vector<int32_t> u_ptr, u_col, u_next;  // U by row
        std::vector<double> diag, l, u, work;
    } packed_;
    // Some fill-in may hold a value of an earlier factorization or gmin.
    bool fillins_dirty_ = false;
    int32_t compact_from_ = 100;

    // --- Thresholds ---
    double rel_threshold_ = config::DEFAULT_THRESHOLD;
    double abs_threshold_ = 0.0;

    // --- Element counts ---
    int32_t elements_ = 0;
    int32_t originals_ = 0;
    int32_t fillins_ = 0;

    // --- Workspace ---
    std::vector<double> intermediate_;
    std::vector<double*> intermediate_ptrs_;

    // --- Pivot info ---
    int32_t pivots_original_row_ = 0;
    int32_t pivots_original_col_ = 0;
    char pivot_selection_method_ = ' ';

    // --- Trash can (ground node sink) ---
    MatrixElement trash_can_{};

    // --- Memory arena ---
    ElementArena arena_;

    // Member-wise copy for clone(); its element pointers still point into
    // the source until clone() rebases them.
    SparseMatrix(const SparseMatrix&) = default;
    void* rebase_address(const SparseMatrix& src, const void* p) const;

    // --- Build internals ---
    MatrixElement* find_element_in_col(MatrixElement** last_addr,
                                        int32_t row, int32_t col, bool create);
    MatrixElement* create_element(int32_t row, int32_t col,
                                   MatrixElement** last_addr, bool fillin);
    void link_rows();
    void create_internal_vectors();
    void enlarge_matrix(int32_t new_size);
    void expand_translation_arrays(int32_t new_size);
    void translate(int32_t& row, int32_t& col);

    // --- Factor internals ---
    void pack();
    // With `check_pivots`, stops with reused_pivot_rejected_ set at the first
    // pivot that order_and_factor() would not reuse.
    SparseError factor_packed(bool check_pivots = false);
    bool reused_pivot_rejected_ = false;
    SparseError factor_complex();
    void reset_active_part();
    MatrixElement** active_in_row(int32_t row);
    MatrixElement** active_in_col(int32_t col);
    void count_markowitz(double* rhs, int32_t step);
    void markowitz_products(int32_t step);
    MatrixElement* search_for_pivot(int32_t step, bool diag_pivoting);
    MatrixElement* search_for_singleton(int32_t step);
    MatrixElement* quickly_search_diagonal(int32_t step);
    MatrixElement* search_diagonal(int32_t step);
    MatrixElement* search_entire_matrix(int32_t step);
    double find_largest_in_col(MatrixElement* elem);
    double find_biggest_in_col_exclude(MatrixElement* elem, int32_t step);
    void exchange_rows_and_cols(MatrixElement* pivot, int32_t step);
    void row_exchange(int32_t row1, int32_t row2);
    void col_exchange(int32_t col1, int32_t col2);
    void exchange_col_elements(int32_t row1, MatrixElement* elem1,
                               int32_t row2, MatrixElement* elem2, int32_t col);
    void exchange_row_elements(int32_t col1, MatrixElement* elem1,
                               int32_t col2, MatrixElement* elem2, int32_t row);
    void real_row_col_elimination(MatrixElement* pivot);
    void complex_row_col_elimination(MatrixElement* pivot);
    void update_markowitz_numbers(MatrixElement* pivot);
    static long markowitz_product(int32_t row_count, int32_t col_count);
    // The pivots and factors of order_and_factor() from `step` on, for a real
    // matrix, without moving list elements at each pivot (order.cpp).
    friend class CompactOrdering;
    SparseError order_compact(int32_t step, bool diag_pivoting);
    MatrixElement* create_fillin(int32_t row, int32_t col);
    SparseError matrix_is_singular(int32_t step);
    SparseError zero_pivot(int32_t step);

    // --- Solve internals ---
    void solve_complex(double* rhs, double* solution,
                       double* irhs, double* isolution);
    void solve_complex_transposed(double* rhs, double* solution,
                                   double* irhs, double* isolution);

    // --- Utils internals ---
    int32_t count_twins(int32_t col, MatrixElement** twin1, MatrixElement** twin2);
    void swap_cols(MatrixElement* elem1, MatrixElement* elem2);
};

} // namespace neospice::solver
