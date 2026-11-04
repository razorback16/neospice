/**********
C++ translation of Sparse 1.3 (spmatrix.h), the sparse-matrix package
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

namespace neospice::solver {

enum class SparseError : int {
    OK         = 0,
    SmallPivot = 0,
    NoMemory   = 8,
    Panic      = 101,
    Fatal      = 101,
    ZeroDiag   = 102,
    Singular   = 102,
};

constexpr bool is_fatal(SparseError e) {
    return static_cast<int>(e) >= static_cast<int>(SparseError::Fatal);
}

} // namespace neospice::solver
