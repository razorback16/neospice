/**********
C++ translation of Sparse 1.3 (spalloc.c), the sparse-matrix package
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

#include "solver/matrix.hpp"
#include <algorithm>
#include <cassert>
#include <stdexcept>

namespace neospice::solver {

SparseMatrix::SparseMatrix(int32_t size, bool complex)
    : complex_(complex), prev_complex_(complex) {

    if constexpr (config::EXPANDABLE) {
        if (size < 0)
            throw std::invalid_argument("SparseMatrix: negative size");
    } else {
        if (size <= 0)
            throw std::invalid_argument("SparseMatrix: non-positive size");
    }

    int32_t alloc_size = std::max(size, config::MINIMUM_ALLOCATED_SIZE);
    int32_t n1 = alloc_size + 1;

    size_ = size;
    allocated_size_ = alloc_size;
    ext_size_ = size;
    allocated_ext_size_ = alloc_size;

    diag_.assign(n1, nullptr);
    first_in_col_.assign(n1, nullptr);
    first_in_row_.assign(n1, nullptr);

    int_to_ext_col_.resize(n1);
    int_to_ext_row_.resize(n1);
    for (int32_t i = 1; i <= alloc_size; ++i) {
        int_to_ext_row_[i] = i;
        int_to_ext_col_[i] = i;
    }

    if constexpr (config::TRANSLATE) {
        ext_to_int_col_.assign(n1, -1);
        ext_to_int_row_.assign(n1, -1);
        ext_to_int_col_[0] = 0;
        ext_to_int_row_[0] = 0;
    }

    arena_.init(config::SPACE_FOR_ELEMENTS * alloc_size,
                config::SPACE_FOR_FILL_INS * alloc_size);
}

std::unique_ptr<SparseMatrix> SparseMatrix::clone() const {
    std::unique_ptr<SparseMatrix> copy(new SparseMatrix(*this));
    auto elem = [&](MatrixElement*& e) {
        e = static_cast<MatrixElement*>(copy->rebase_address(*this, e));
    };
    for (auto* list : {&copy->first_in_col_, &copy->first_in_row_, &copy->diag_})
        for (auto& e : *list) elem(e);
    copy->arena_.for_each_element([&](MatrixElement& e) {
        elem(e.NextInRow);
        elem(e.NextInCol);
    });
    // Scratch that factor() fills before it reads it.
    std::fill(copy->intermediate_ptrs_.begin(), copy->intermediate_ptrs_.end(), nullptr);
    for (auto& e : copy->packed_.src) elem(e);
    // Only valid inside order_and_factor(), which resets them.
    copy->row_before_active_.clear();
    copy->col_before_active_.clear();
    return copy;
}

double* SparseMatrix::rebase(const SparseMatrix& src, const double* p) const {
    return static_cast<double*>(rebase_address(src, p));
}

void* SparseMatrix::rebase_address(const SparseMatrix& src, const void* p) const {
    if (!p) return nullptr;
    const auto* addr = static_cast<const char*>(p);
    const auto* trash = reinterpret_cast<const char*>(&src.trash_can_);
    if (addr >= trash && addr < trash + sizeof(MatrixElement))
        return const_cast<char*>(reinterpret_cast<const char*>(&trash_can_) + (addr - trash));
    if (void* q = arena_.rebase(src.arena_, p)) return q;
    throw std::logic_error("SparseMatrix::clone: pointer outside the matrix");
}

std::pair<int32_t, int32_t> SparseMatrix::where_singular() const {
    if (error_ == SparseError::Singular || error_ == SparseError::ZeroDiag)
        return {singular_row_, singular_col_};
    return {0, 0};
}

} // namespace neospice::solver
