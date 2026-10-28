#pragma once
#include <cstdint>
#include <vector>

namespace neospice {

// Approximate minimum degree ordering of A+A' (port of SuiteSparse AMD with
// default controls; the permutation matches amd_order).
// Input: n-by-n CSC matrix (col_ptr[n+1], row_idx[nnz]); row indices may be
// unsorted or duplicated. Throws std::invalid_argument for an invalid matrix.
// Returns: permutation vector perm[n] where perm[new_pos] = old_col.
std::vector<int32_t> amd_ordering(int32_t n, const int32_t* col_ptr,
                                  const int32_t* row_idx);

}  // namespace neospice
