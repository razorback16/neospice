#pragma once
#include "core/matrix.hpp"
#include "core/types.hpp"
#include <cstdint>
#include <vector>

namespace neospice {

class Circuit;
class ISolver;

struct NewtonWorkspace {
    explicit NewtonWorkspace(const SparsityPattern& pattern);

    void ensure_size(int32_t n);

    NumericMatrix mat;
    std::vector<double> rhs;
    std::vector<double> old_solution;
    std::vector<double> old_state0;
    std::vector<double> one_based_solution;
    std::vector<double> one_based_rhs;
    int32_t matrix_size = 0;
    int32_t matrix_nnz = 0;
    // Fill NewtonResult::residual and worst_node_idx. Transient time steps
    // never read them and turn this off to skip a pass per iteration.
    bool track_residual = true;
};

struct NewtonResult {
    bool converged = false;
    int iterations = 0;
    double residual = 0.0;          // max |rhs[i]| at final iteration
    int32_t worst_node_idx = -1;    // node with largest residual
};

/// ngspice 47 CKTic (cktic.c) start vector: each node with a .nodeset takes
/// that value, then each node with a .ic takes the .ic value, so .ic wins
/// on a node that has both.  Other entries are left unchanged.  CKTdoJob
/// calls CKTic only for analyses whose do_ic is set; .tf has do_ic 0.
void seed_nodeset_ic(const Circuit& ckt, std::vector<double>& solution);

NewtonResult newton_solve(Circuit& ckt, ISolver& solver,
                          std::vector<double>& solution,
                          const SimOptions& opts,
                          bool preserve_previous_on_convergence = true);

NewtonResult newton_solve(Circuit& ckt, ISolver& solver,
                          std::vector<double>& solution,
                          const SimOptions& opts,
                          NewtonWorkspace& workspace,
                          bool preserve_previous_on_convergence = true);

} // namespace neospice
