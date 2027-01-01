#pragma once
#include "devices/device.hpp"
#include "devices/spice2poly.hpp"
#include <span>
#include "devices/vcvs_nonlinear.hpp"  // for CtrlPair
#include "devices/asrc/expression_ast.hpp"

namespace neospice {

class VSource;  // forward declaration for I() refs

// ---------------------------------------------------------------------------
// NonlinearVCCS — Polynomial VCCS (G element, POLY form)
//
// Netlist syntax: G1 out 0 POLY(N) cp1 cn1 [cp2 cn2 ...] c0 c1 c2 ...
//
// The output current I = f(V1, V2, ...) flows from np to external circuit.
// No branch variable needed — Newton companion is stamped directly.
//
// Newton linearization:
//   I = f(Vc) ≈ f(Vc0) + sum_k(df/dVk * (Vk - Vk0))
//
//   KCL at np (current leaves): contribution is -I
//   KCL at nn (current enters): contribution is +I
//
//   Jacobian stamps (per control pair k):
//     mat[np, cpk] += -df/dVk
//     mat[np, cnk] +=  df/dVk
//     mat[nn, cpk] +=  df/dVk
//     mat[nn, cnk] += -df/dVk
//
//   RHS:
//     rhs[np] += -(I - sum_k(df/dVk * Vk))  = -f(Vc) + sum_k(df/dVk * Vk)
//     rhs[nn] +=  (I - sum_k(df/dVk * Vk))  =  f(Vc) - sum_k(df/dVk * Vk)
// ---------------------------------------------------------------------------

class NonlinearVCCS : public Device {
public:
    bool restart() override {
        last_inputs_.clear();
        inputs_limited_ = false;
        return true;
    }
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::xspice_spice2poly;
    }
    bool is_nonlinear() const override { return true; }
    NonlinearVCCS(std::string name,
                  int32_t node_pos, int32_t node_neg,
                  std::vector<CtrlPair> ctrl_pairs,
                  std::vector<double> coefficients);

    std::string device_type() const override { return "G"; }
    bool is_xspice_a_device() const override { return true; }
    int32_t extra_vars() const override { return 0; }
    int32_t state_vars() const override {
        return static_cast<int32_t>(ctrl_pairs_.size());
    }
    void set_state_ptrs(double* s0, double* s1, double*, double*,
                        int32_t base) override {
        input_state0_ = s0 + base;
        input_state1_ = s1 + base;
    }
    bool device_converged() const override { return !inputs_limited_; }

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
    int32_t np_;
    int32_t nn_;
    std::vector<CtrlPair> ctrl_pairs_;
    Spice2Poly poly_;
    std::vector<double> inputs_;    // evaluate() work arrays
    std::vector<double> partials_;
    double* input_state0_ = nullptr;
    double* input_state1_ = nullptr;
    std::vector<double> last_inputs_;
    bool inputs_limited_ = false;

    // Per control pair: (np, cpk), (np, cnk), (nn, cpk), (nn, cnk)
    std::vector<MatrixOffset> off_np_cp_;
    std::vector<MatrixOffset> off_np_cn_;
    std::vector<MatrixOffset> off_nn_cp_;
    std::vector<MatrixOffset> off_nn_cn_;
};

} // namespace neospice
