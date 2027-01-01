#pragma once
#include "devices/device.hpp"
#include <span>
#include <string>
#include <vector>

namespace neospice {

// One (x, y) breakpoint of an E/G TABLE card.
struct TablePoint {
    double x;
    double y;
};

// ---------------------------------------------------------------------------
// XspicePwl — the XSPICE analog `pwl` code model as ngspice 47 loads it.
//
// ngspice 47 inp_compat (frontend/inpcom.c) rewrites a PSpice E/G TABLE card
//
//   Exxx n1 n2 TABLE {expr} = (x0,y0) (x1,y1) ...
//
// into a linear unity-gain source, a B source and an XSPICE A instance:
//
//   Exxx n1 n2 Exxx_int1 0 1
//   bExxx Exxx_int2 0 v = expr
//   aExxx %v(Exxx_int2) %v(Exxx_int1) xfer_Exxx
//   .model xfer_Exxx pwl(x_array=[x0 x1 ..] y_array=[y0 y1 ..]
//                        input_domain=0.1 fraction=TRUE limit=TRUE)
//
// This device is that A instance: one voltage input port (in+, in-) and one
// voltage output port (out+, out-) realised, like every XSPICE voltage
// output, as a branch equation (MIFsetup "branch_1_0").
//
// It reproduces both layers ngspice 47 runs on every load:
//   * MIFload (xspice/mif/mifload.c): the input is 0 on MODEINITJCT, the
//     saved state-1 input on MODEINITTRAN/MODEINITPRED, and otherwise the
//     previous solution, clipped by the enh conv_limit rule; the output is
//     stamped as  V(out) - partial*V(in) = out - partial*input.
//   * cm_pwl (xspice/icm/analog/pwl/cfunc.mod): the padded breakpoint arrays,
//     the per-segment input limiting through the static last_x_value (which
//     calls cm_analog_not_converged), and the parabolic corner smoothing of
//     cm_smooth_corner (xspice/cm/cmutil.c).
// ---------------------------------------------------------------------------
class XspicePwl : public Device {
public:
    bool restart() override {
        last_inputs_.clear();
        initialized_ = false;
        last_x_value_ = input_ = 0.0;
        not_converged_ = false;
        return true;
    }
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::xspice_pwl;
    }
    XspicePwl(std::string name,
              int32_t in_pos, int32_t in_neg,
              int32_t out_pos, int32_t out_neg,
              std::vector<double> x_array, std::vector<double> y_array,
              double input_domain, bool fraction, bool limit);

    bool is_nonlinear() const override { return true; }
    std::string device_type() const override { return "A"; }
    bool is_xspice_a_device() const override { return true; }

    int32_t extra_vars() const override { return 1; }
    void assign_branch_index(int32_t& next) override {
        if (branch_idx_ < 0) { branch_idx_ = next; next += extra_vars(); }
    }
    int32_t branch_index() const override { return branch_idx_; }
    std::vector<std::string> output_currents() const override {
        return { "I(" + name_ + ")" };
    }

    // MIFsetup gives each analog input port one state slot (old_input).
    int32_t state_vars() const override { return 1; }
    void set_state_ptrs(double* s0, double* s1, double*, double*,
                        int32_t base) override {
        input_state0_ = s0 + base;
        input_state1_ = s1 + base;
    }
    bool has_trunc() const override { return false; }
    // MIFload counts a clipped input, and cm_pwl a limited one, in CKTnoncon.
    bool device_converged() const override { return !not_converged_; }

    std::vector<int32_t> external_nodes() const override {
        return {in_pos_, in_neg_, out_pos_, out_neg_};
    }

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    // cm_pwl for one input value. Updates last_x_value and the not-converged
    // flag as the code model does, writes the (possibly limited) input back
    // through x_input, and returns the output with its partial in dout_din.
    double cm_pwl(double& x_input, double& dout_din);

private:
    int32_t in_pos_;
    int32_t in_neg_;
    int32_t out_pos_;
    int32_t out_neg_;

    // Padded arrays of cm_pwl's INIT pass: x[0] and x[size-1] extend the
    // breakpoints linearly; y follows the limit parameter.
    std::vector<double> x_;
    std::vector<double> y_;
    double input_domain_;
    bool fraction_;

    int32_t branch_idx_ = -1;
    double* input_state0_ = nullptr;
    double* input_state1_ = nullptr;
    std::vector<double> last_inputs_;
    bool initialized_ = false;      // MIFinstance initialized
    double last_x_value_ = 0.0;     // STATIC_VAR(last_x_value)
    double input_ = 0.0;            // port input.rvalue after the model call
    bool not_converged_ = false;

    MatrixOffset off_pos_branch_ = -1;
    MatrixOffset off_neg_branch_ = -1;
    MatrixOffset off_branch_pos_ = -1;
    MatrixOffset off_branch_neg_ = -1;
    MatrixOffset off_branch_poscntl_ = -1;
    MatrixOffset off_branch_negcntl_ = -1;
};

} // namespace neospice
