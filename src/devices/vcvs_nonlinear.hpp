#pragma once
#include "devices/device.hpp"
#include <span>
#include "devices/asrc/expression_ast.hpp"
#include <utility>
#include <vector>

namespace neospice {

class VSource;  // forward declaration for I() refs

// ---------------------------------------------------------------------------
// NonlinearVCVS — Polynomial VCVS (E element, POLY form)
//
// Netlist syntax: E1 out 0 POLY(N) cp1 cn1 [cp2 cn2 ...] c0 c1 c2 ...
//
// The output voltage V(np) - V(nn) = f(V1, V2, ...) where:
//   f is a polynomial in the control voltages Vk = V(cpk) - V(cnk).
//
// POLY(1): f = c0 + c1*V1 + c2*V1^2 + c3*V1^3 + ...
// POLY(2): f = c0 + c1*V1 + c2*V2 + c3*V1^2 + c4*V1*V2 + c5*V2^2 + ...
//   (standard SPICE multi-variate polynomial expansion)
//
// Newton linearization: branch equation V(np) - V(nn) - f(Vc) = 0
//   mat[branch, np]       += 1
//   mat[branch, nn]       -= 1
//   mat[branch, ctrl_pos] -= df/dVk  (per control pair k)
//   mat[branch, ctrl_neg] += df/dVk
//   rhs[branch]           += -(V(np) - V(nn) - f(Vc))  (residual)
// ---------------------------------------------------------------------------

struct CtrlPair {
    int32_t pos;  // GROUND_INTERNAL = -1
    int32_t neg;  // GROUND_INTERNAL = -1
};

class NonlinearVCVS : public Device {
public:
    bool is_nonlinear() const override { return true; }
    NonlinearVCVS(std::string name,
                  int32_t node_pos, int32_t node_neg,
                  std::vector<CtrlPair> ctrl_pairs,
                  std::vector<double> coefficients);

    std::string device_type() const override { return "E"; }
    // ngspice's front end lowers POLY controlled sources to its XSPICE
    // spice2poly code model, which is set up and loaded after native sources.
    int ngspice_load_rank_override() const override { return 118; }
    bool is_xspice_a_device() const override { return true; }

    void set_branch_index(int32_t idx);
    int32_t branch_index() const override { return branch_idx_; }

    int32_t extra_vars() const override { return 1; }
    int32_t state_vars() const override {
        return static_cast<int32_t>(ctrl_pairs_.size());
    }
    void set_state_ptrs(double* s0, double* s1, double*, double*,
                        int32_t base) override {
        input_state0_ = s0 + base;
        input_state1_ = s1 + base;
    }
    bool device_converged() const override { return !inputs_limited_; }
    void assign_branch_index(int32_t& next) override {
        if (branch_index() < 0) {
            set_branch_index(next); next += extra_vars();
        }
    }
    std::vector<std::string> output_currents() const override;

    std::vector<int32_t> external_nodes() const override {
        std::vector<int32_t> nodes = {np_, nn_};
        for (auto& cp : ctrl_pairs_) { nodes.push_back(cp.pos); nodes.push_back(cp.neg); }
        return nodes;
    }

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

private:
    // Evaluate polynomial value and partial derivatives at given control voltages.
    // derivs[k] = df/dVk  (Vk = V(ctrl_pairs_[k].pos) - V(ctrl_pairs_[k].neg))
    double eval_poly(const std::vector<double>& ctrl_v,
                     std::vector<double>& derivs) const;

    int32_t np_;
    int32_t nn_;
    std::vector<CtrlPair> ctrl_pairs_;
    std::vector<double>   coeffs_;
    int32_t branch_idx_ = -1;
    double* input_state0_ = nullptr;
    double* input_state1_ = nullptr;
    std::vector<double> last_inputs_;
    bool inputs_limited_ = false;

    // Cached matrix offsets
    MatrixOffset off_np_branch_ = -1;   // (np, branch)
    MatrixOffset off_nn_branch_ = -1;   // (nn, branch)
    MatrixOffset off_branch_np_ = -1;   // (branch, np)
    MatrixOffset off_branch_nn_ = -1;   // (branch, nn)

    // Per control pair: (branch, ctrl_pos), (branch, ctrl_neg)
    std::vector<MatrixOffset> off_branch_cp_;
    std::vector<MatrixOffset> off_branch_cn_;
};

} // namespace neospice
