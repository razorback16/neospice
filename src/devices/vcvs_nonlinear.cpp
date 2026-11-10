#include "devices/vcvs_nonlinear.hpp"
#include <span>
#include "core/circuit.hpp"   // tls_integrator_ctx
#include "devices/vsource.hpp"
#include "devices/spice2poly.hpp"
#include "devices/xspice_input_limiter.hpp"
#include <stdexcept>
#include <cmath>
#include <algorithm>
#include <functional>
#include <cassert>

namespace neospice {

// ===========================================================================
// NonlinearVCVS — Polynomial form
// ===========================================================================

NonlinearVCVS::NonlinearVCVS(std::string name,
                              int32_t node_pos, int32_t node_neg,
                              std::vector<CtrlPair> ctrl_pairs,
                              std::vector<double> coefficients)
    : Device(std::move(name))
    , np_(node_pos)
    , nn_(node_neg)
    , ctrl_pairs_(std::move(ctrl_pairs))
    , coeffs_(std::move(coefficients))
{}

void NonlinearVCVS::set_branch_index(int32_t idx) {
    branch_idx_ = idx;
}

std::vector<std::string> NonlinearVCVS::output_currents() const {
    return { "I(" + name_ + ")" };
}

// ---------------------------------------------------------------------------
// Polynomial evaluation — SPICE multi-variate POLY ordering
//
// For POLY(1):
//   terms: c0, c1*V1, c2*V1^2, c3*V1^3, ...
//
// For POLY(2):
//   terms (Pascal's triangle order): c0, c1*V1, c2*V2,
//         c3*V1^2, c4*V1*V2, c5*V2^2, ...
//
// The iteration below uses exponent vectors in lexicographic reverse order
// (highest power of V1 first within each total-degree group).
// ---------------------------------------------------------------------------
double NonlinearVCVS::eval_poly(const std::vector<double>& ctrl_v,
                                 std::vector<double>& derivs) const {
    return eval_spice2poly(ctrl_v, coeffs_, derivs);
}

void NonlinearVCVS::stamp_pattern(SparsityBuilder& builder) const {
    if (branch_idx_ < 0)
        throw std::logic_error("NonlinearVCVS::stamp_pattern called before set_branch_index");

    // KCL rows: output nodes couple to branch current
    stamp_if_not_ground(builder, np_, branch_idx_);
    stamp_if_not_ground(builder, nn_, branch_idx_);

    // Branch equation row: branch couples to output nodes and all control nodes
    stamp_if_not_ground(builder, branch_idx_, np_);
    stamp_if_not_ground(builder, branch_idx_, nn_);
    for (const auto& cp : ctrl_pairs_) {
        stamp_if_not_ground(builder, branch_idx_, cp.pos);
        stamp_if_not_ground(builder, branch_idx_, cp.neg);
    }
}

void NonlinearVCVS::assign_offsets(const SparsityPattern& pattern) {
    off_np_branch_ = offset_if_not_ground(pattern, np_,         branch_idx_);
    off_nn_branch_ = offset_if_not_ground(pattern, nn_,         branch_idx_);
    off_branch_np_ = offset_if_not_ground(pattern, branch_idx_, np_);
    off_branch_nn_ = offset_if_not_ground(pattern, branch_idx_, nn_);

    off_branch_cp_.resize(ctrl_pairs_.size());
    off_branch_cn_.resize(ctrl_pairs_.size());
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        off_branch_cp_[k] = offset_if_not_ground(pattern, branch_idx_, ctrl_pairs_[k].pos);
        off_branch_cn_[k] = offset_if_not_ground(pattern, branch_idx_, ctrl_pairs_[k].neg);
    }
}

void NonlinearVCVS::evaluate(const std::vector<double>& voltages,
                              NumericMatrix& mat, std::span<double> rhs) {
    // Compute control voltages Vk = V(cpk) - V(cnk)
    std::vector<double> ctrl_v(ctrl_pairs_.size());
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        double vp = (ctrl_pairs_[k].pos >= 0) ? voltages[ctrl_pairs_[k].pos] : 0.0;
        double vn = (ctrl_pairs_[k].neg >= 0) ? voltages[ctrl_pairs_[k].neg] : 0.0;
        ctrl_v[k] = vp - vn;
    }
    inputs_limited_ = xspice_limit_analog_inputs(
        ctrl_v, last_inputs_, input_state0_, input_state1_);

    std::vector<double> derivs;
    double f_val = eval_poly(ctrl_v, derivs);

    // Scale by dep_src_fact for gain stepping convergence aid
    double dsf = 1.0;
    if (tls_integrator_ctx && tls_integrator_ctx->options)
        dsf = tls_integrator_ctx->options->dep_src_fact;
    f_val *= dsf;
    for (auto& d : derivs) d *= dsf;

    // KCL at output nodes: +I_branch into np, -I_branch out of nn
    add_if_valid(mat, off_np_branch_,  1.0);
    add_if_valid(mat, off_nn_branch_, -1.0);

    // Branch equation (Jacobian part):
    //   V(np) - V(nn) - f(Vc) = 0
    //   Newton linearization: mat[branch, np] += 1, mat[branch, nn] -= 1,
    //                         mat[branch, cpk] -= df/dVk, mat[branch, cnk] += df/dVk
    //
    //   The linearized branch equation is:
    //   V(np) - V(nn) - sum_k(df/dVk * V(cpk)) + sum_k(df/dVk * V(cnk)) = rhs[branch]
    //   where rhs[branch] = f(Vc_k) - sum_k(df/dVk * Vk_k)   (Newton companion)
    add_if_valid(mat, off_branch_np_,  1.0);
    add_if_valid(mat, off_branch_nn_, -1.0);
    add_rhs_if_valid(rhs, branch_idx_, f_val);
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        add_if_valid(mat, off_branch_cp_[k], -derivs[k]);
        add_if_valid(mat, off_branch_cn_[k],  derivs[k]);
        add_rhs_if_valid(rhs, branch_idx_, -derivs[k] * ctrl_v[k]);
    }
}

void NonlinearVCVS::ac_stamp(const std::vector<double>& voltages,
                              NumericMatrix& G, NumericMatrix& /*C*/) {
    // For AC analysis, linearize about the DC operating point.
    std::vector<double> ctrl_v(ctrl_pairs_.size());
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        double vp = (ctrl_pairs_[k].pos >= 0) ? voltages[ctrl_pairs_[k].pos] : 0.0;
        double vn = (ctrl_pairs_[k].neg >= 0) ? voltages[ctrl_pairs_[k].neg] : 0.0;
        ctrl_v[k] = vp - vn;
    }

    std::vector<double> derivs;
    eval_poly(ctrl_v, derivs);

    // AC small-signal stamp (same as linear VCVS with linearized gain)
    add_if_valid(G, off_np_branch_,  1.0);
    add_if_valid(G, off_nn_branch_, -1.0);
    add_if_valid(G, off_branch_np_,  1.0);
    add_if_valid(G, off_branch_nn_, -1.0);
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        add_if_valid(G, off_branch_cp_[k], -derivs[k]);
        add_if_valid(G, off_branch_cn_[k],  derivs[k]);
    }
}

} // namespace neospice
