/**********
C++ translation of Sparse 1.3 (spoutput.c), the sparse-matrix package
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
#include <iomanip>
#include <iostream>
#include <tuple>
#include <vector>

namespace neospice::solver {

void SparseMatrix::print(bool reordered, bool data, bool header) const {
    using Entry = std::tuple<int32_t, int32_t, double, double>;
    std::vector<Entry> entries;
    entries.reserve(static_cast<std::size_t>(elements_));

    for (int32_t col = 1; col <= size_; ++col) {
        for (auto* elem = first_in_col_[col]; elem != nullptr;
             elem = elem->NextInCol) {
            const int32_t row_out = reordered ? elem->Row
                                               : int_to_ext_row_[elem->Row];
            const int32_t col_out = reordered ? col
                                               : int_to_ext_col_[col];
            entries.emplace_back(row_out, col_out, elem->Real, elem->Imag);
        }
    }
    std::sort(entries.begin(), entries.end());

    if (header) {
        std::cerr << "matrix " << size_ << " "
                  << (complex_ ? "complex" : "real") << "\n";
    }
    std::cerr << std::setprecision(17);
    for (const auto& [row, col, real, imag] : entries) {
        std::cerr << row << " " << col;
        if (data) {
            std::cerr << " " << real;
            if (complex_) std::cerr << " " << imag;
        }
        std::cerr << "\n";
    }
}

} // namespace neospice::solver
