#pragma once
#include "devices/device.hpp"
#include "devices/spice2poly.hpp"
#include <span>
#include "devices/vsource.hpp"

namespace neospice {

// ---------------------------------------------------------------------------
// NonlinearCCCS — Polynomial CCCS (F element, POLY form)
//
// Netlist syntax: F1 np nn POLY(N) Vs1 [Vs2 ...] c0 c1 c2 ...
//
// The output current I = f(I1, I2, ...) flows from np to external circuit.
// No branch variable needed — Newton companion is stamped directly.
//
// Newton linearization:
//   I = f(Ic) ~= f(Ic0) + sum_k(df/dIk * (Ik - Ik0))
//
//   Jacobian stamps (per sensing VSource k):
//     mat[np, sense_branch_k] += df/dIk
//     mat[nn, sense_branch_k] -= df/dIk
//
//   RHS:
//     rhs[np] += -(f(Ic0) - sum_k(df/dIk * Ik0))
//     rhs[nn] +=  (f(Ic0) - sum_k(df/dIk * Ik0))
// ---------------------------------------------------------------------------

class NonlinearCCCS : public Device {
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
    NonlinearCCCS(std::string name,
                  int32_t node_pos, int32_t node_neg,
                  std::vector<const Device*> vsenses,
                  std::vector<double> coefficients);

    /// Replace the controlling branch devices (same count, none null).  The
    /// parser binds a controller that a later card defines this way.
    void bind_controls(std::vector<const Device*> vsenses);

    std::string device_type() const override { return "F"; }
    bool is_xspice_a_device() const override { return true; }
    int32_t extra_vars() const override { return 0; }
    int32_t state_vars() const override {
        return static_cast<int32_t>(vsenses_.size());
    }
    void set_state_ptrs(double* s0, double* s1, double*, double*,
                        int32_t base) override {
        input_state0_ = s0 + base;
        input_state1_ = s1 + base;
    }
    bool device_converged() const override { return !inputs_limited_; }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

private:
    int32_t np_;
    int32_t nn_;
    std::vector<const Device*> vsenses_;
    Spice2Poly poly_;
    std::vector<double> inputs_;    // evaluate() work arrays
    std::vector<double> partials_;
    double* input_state0_ = nullptr;
    double* input_state1_ = nullptr;
    std::vector<double> last_inputs_;
    bool inputs_limited_ = false;

    // Per sensing VSource: (np, sense_branch_k), (nn, sense_branch_k)
    std::vector<MatrixOffset> off_np_sense_;
    std::vector<MatrixOffset> off_nn_sense_;
};

} // namespace neospice
