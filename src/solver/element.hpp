/**********
C++ translation of Sparse 1.3 (spdefs.h), the sparse-matrix package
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
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace neospice::solver {

struct MatrixElement {
    double Real = 0.0;
    double Imag = 0.0;
    int32_t Row = 0;
    int32_t Col = 0;
    MatrixElement* NextInRow = nullptr;
    MatrixElement* NextInCol = nullptr;
};

inline double element_mag(const MatrixElement* e) {
    return std::abs(e->Real) + std::abs(e->Imag);
}

namespace complex_ops {

inline double mag(double r, double i) {
    return std::abs(r) + std::abs(i);
}

inline void mult_assign(double& to_r, double& to_i,
                         double fr, double fi) {
    double tmp = to_r;
    to_r = tmp * fr - to_i * fi;
    to_i = tmp * fi + to_i * fr;
}

inline void mult_subt_assign(double& to_r, double& to_i,
                              double a_r, double a_i,
                              double b_r, double b_i) {
    to_r -= a_r * b_r - a_i * b_i;
    to_i -= a_r * b_i + a_i * b_r;
}

inline void reciprocal(double& to_r, double& to_i,
                        double den_r, double den_i) {
    if ((den_r >= den_i && den_r > -den_i) ||
        (den_r < den_i && den_r <= -den_i)) {
        double r = den_i / den_r;
        to_r = 1.0 / (den_r + r * den_i);
        to_i = -r * to_r;
    } else {
        double r = den_r / den_i;
        to_i = -1.0 / (den_i + r * den_r);
        to_r = -r * to_i;
    }
}

inline void div_assign(double& num_r, double& num_i,
                        double den_r, double den_i) {
    if ((den_r >= den_i && den_r > -den_i) ||
        (den_r < den_i && den_r <= -den_i)) {
        double r = den_i / den_r;
        double s = den_r + r * den_i;
        double t = (num_r + r * num_i) / s;
        num_i = (num_i - r * num_r) / s;
        num_r = t;
    } else {
        double r = den_r / den_i;
        double s = den_i + r * den_r;
        double t = (r * num_r + num_i) / s;
        num_i = (r * num_i - num_r) / s;
        num_r = t;
    }
}

} // namespace complex_ops

class ElementArena {
public:
    ElementArena() = default;

    void init(int32_t initial_elements, int32_t initial_fillins) {
        alloc_element_block(initial_elements);
        alloc_fillin_block(initial_fillins);
    }

    MatrixElement* get_element() {
        if (elem_remaining_ == 0)
            alloc_element_block(config::ELEMENTS_PER_ALLOCATION);
        --elem_remaining_;
        return &element_blocks_[current_elem_block_][elem_next_++];
    }

    MatrixElement* get_fillin() {
        if (fill_remaining_ == 0)
            alloc_fillin_block(config::ELEMENTS_PER_ALLOCATION);
        --fill_remaining_;
        return &fillin_blocks_[current_fill_block_][fill_next_++];
    }

    void clear_fillin_values(bool clear_imag) {
        for (auto& block : fillin_blocks_) {
            for (auto& elem : block) {
                elem.Real = 0.0;
                if (clear_imag)
                    elem.Imag = 0.0;
            }
        }
    }

    // Every element slot, used or not, of both kinds.
    template <typename F>
    void for_each_element(F&& f) {
        for (auto* blocks : {&element_blocks_, &fillin_blocks_})
            for (auto& block : *blocks)
                for (auto& elem : block) f(elem);
    }

    // The [begin, end) address range of every fill-in block, sorted.
    std::vector<std::pair<const MatrixElement*, const MatrixElement*>> fillin_ranges() const {
        std::vector<std::pair<const MatrixElement*, const MatrixElement*>> ranges;
        for (const auto& block : fillin_blocks_)
            ranges.emplace_back(block.data(), block.data() + block.size());
        std::sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b) {
            return std::less<const MatrixElement*>{}(a.first, b.first);
        });
        return ranges;
    }

    // The address in this arena of `p`, an address inside an element of
    // `src`, when this arena is a copy of `src`; nullptr when `p` is not in
    // `src`.
    void* rebase(const ElementArena& src, const void* p) const {
        if (void* q = rebase_in(element_blocks_, src.element_blocks_, p)) return q;
        return rebase_in(fillin_blocks_, src.fillin_blocks_, p);
    }

private:
    static void* rebase_in(const std::vector<std::vector<MatrixElement>>& dst,
                           const std::vector<std::vector<MatrixElement>>& src,
                           const void* p) {
        const auto* addr = static_cast<const char*>(p);
        for (std::size_t b = 0; b < src.size() && b < dst.size(); ++b) {
            if (src[b].empty()) continue;
            const auto* base = reinterpret_cast<const char*>(src[b].data());
            const auto* end = base + src[b].size() * sizeof(MatrixElement);
            if (addr >= base && addr < end)
                return const_cast<char*>(reinterpret_cast<const char*>(dst[b].data()) +
                                         (addr - base));
        }
        return nullptr;
    }

    void alloc_element_block(int32_t count) {
        element_blocks_.emplace_back(count);
        current_elem_block_ = static_cast<int32_t>(element_blocks_.size()) - 1;
        elem_remaining_ = count;
        elem_next_ = 0;
    }

    void alloc_fillin_block(int32_t count) {
        fillin_blocks_.emplace_back(count);
        current_fill_block_ = static_cast<int32_t>(fillin_blocks_.size()) - 1;
        fill_remaining_ = count;
        fill_next_ = 0;
    }

    std::vector<std::vector<MatrixElement>> element_blocks_;
    int32_t current_elem_block_ = -1;
    int32_t elem_remaining_ = 0;
    int32_t elem_next_ = 0;

    std::vector<std::vector<MatrixElement>> fillin_blocks_;
    int32_t current_fill_block_ = -1;
    int32_t fill_remaining_ = 0;
    int32_t fill_next_ = 0;
};

} // namespace neospice::solver
