#include "devices/vccs_nonlinear.hpp"
#include <span>
#include "core/circuit.hpp"   // tls_integrator_ctx
#include "devices/vsource.hpp"
#include "devices/spice2poly.hpp"
#include "devices/xspice_input_limiter.hpp"
#include <cmath>
#include <algorithm>
#include <functional>
#include <cassert>

namespace neospice {

// ===========================================================================
// NonlinearVCCS — Polynomial form
// ===========================================================================

NonlinearVCCS::NonlinearVCCS(std::string name,
                              int32_t node_pos, int32_t node_neg,
                              std::vector<CtrlPair> ctrl_pairs,
                              std::vector<double> coefficients)
    : Device(std::move(name))
    , np_(node_pos)
    , nn_(node_neg)
    , ctrl_pairs_(std::move(ctrl_pairs))
    , coeffs_(std::move(coefficients))
{}

// ---------------------------------------------------------------------------
// Polynomial evaluation — identical logic to NonlinearVCVS::eval_poly
// (duplicated to avoid cross-class dependency on a non-virtual method)
// ---------------------------------------------------------------------------
double NonlinearVCCS::eval_poly(const std::vector<double>& ctrl_v,
                                 std::vector<double>& derivs) const {
    return eval_spice2poly(ctrl_v, coeffs_, derivs);
}

void NonlinearVCCS::stamp_pattern(SparsityBuilder& builder) const {
    for (const auto& cp : ctrl_pairs_) {
        stamp_if_not_ground(builder, np_, cp.pos);
        stamp_if_not_ground(builder, np_, cp.neg);
        stamp_if_not_ground(builder, nn_, cp.pos);
        stamp_if_not_ground(builder, nn_, cp.neg);
    }
}

void NonlinearVCCS::assign_offsets(const SparsityPattern& pattern) {
    off_np_cp_.resize(ctrl_pairs_.size());
    off_np_cn_.resize(ctrl_pairs_.size());
    off_nn_cp_.resize(ctrl_pairs_.size());
    off_nn_cn_.resize(ctrl_pairs_.size());
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        off_np_cp_[k] = offset_if_not_ground(pattern, np_, ctrl_pairs_[k].pos);
        off_np_cn_[k] = offset_if_not_ground(pattern, np_, ctrl_pairs_[k].neg);
        off_nn_cp_[k] = offset_if_not_ground(pattern, nn_, ctrl_pairs_[k].pos);
        off_nn_cn_[k] = offset_if_not_ground(pattern, nn_, ctrl_pairs_[k].neg);
    }
}

void NonlinearVCCS::evaluate(const std::vector<double>& voltages,
                              NumericMatrix& mat, std::span<double> rhs) {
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

    // MIFload stamps the output first, then adds each partial companion
    // separately.  Preserve that floating-point order instead of collapsing
    // the algebra into f - sum(df*x).
    add_rhs_if_valid(rhs, np_, -f_val);
    add_rhs_if_valid(rhs, nn_,  f_val);

    // SPICE convention: I = f(Vc) leaves N+ (np).
    // Jacobian: current leaving np = +df/dVk * V(cpk) - df/dVk * V(cnk)
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        add_if_valid(mat, off_np_cp_[k],  derivs[k]);
        add_if_valid(mat, off_np_cn_[k], -derivs[k]);
        add_if_valid(mat, off_nn_cp_[k], -derivs[k]);
        add_if_valid(mat, off_nn_cn_[k],  derivs[k]);
        const double temp = derivs[k] * ctrl_v[k];
        add_rhs_if_valid(rhs, np_,  temp);
        add_rhs_if_valid(rhs, nn_, -temp);
    }
}

void NonlinearVCCS::ac_stamp(const std::vector<double>& voltages,
                              NumericMatrix& G, NumericMatrix& /*C*/) {
    std::vector<double> ctrl_v(ctrl_pairs_.size());
    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        double vp = (ctrl_pairs_[k].pos >= 0) ? voltages[ctrl_pairs_[k].pos] : 0.0;
        double vn = (ctrl_pairs_[k].neg >= 0) ? voltages[ctrl_pairs_[k].neg] : 0.0;
        ctrl_v[k] = vp - vn;
    }

    std::vector<double> derivs;
    eval_poly(ctrl_v, derivs);

    for (size_t k = 0; k < ctrl_pairs_.size(); ++k) {
        add_if_valid(G, off_np_cp_[k],  derivs[k]);
        add_if_valid(G, off_np_cn_[k], -derivs[k]);
        add_if_valid(G, off_nn_cp_[k], -derivs[k]);
        add_if_valid(G, off_nn_cn_[k],  derivs[k]);
    }
}

} // namespace neospice
