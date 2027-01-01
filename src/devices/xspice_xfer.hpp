#pragma once
#include "devices/device.hpp"
#include <complex>
#include <span>
#include <string>
#include <vector>

namespace neospice {

// ---------------------------------------------------------------------------
// XspiceXfer - the XSPICE analog `xfer` code model as ngspice 47 loads it.
//
// ngspice 47 inp_compat (frontend/inpcom.c, replace_freq) rewrites an E or G
// card with a FREQ table
//
//   E1 n1 n2 FREQ {expr} = MAG|DB|RAD|DEG|R_I values ...
//
// into a B source for the input (unless expr is a node or v(node[,node])),
// an XSPICE A instance and its model:
//
//   B1_gen gen_node_1 0 v = expr
//   A_gen_1 gen_node_1 %vd(n1 n2) gen_model_1       ("%id" for a G card)
//   .model gen_model_1 xfer [r_i=true | rad=true | db=false] table = [values]
//
// This device is that A instance: one voltage input port and one voltage (E)
// or current (G) output port. It reproduces both layers 47 runs on every load:
//   * MIFload (xspice/mif/mifload.c): the input is 0 on MODEINITJCT, the
//     saved state-1 input on MODEINITTRAN/MODEINITPRED, and otherwise the
//     previous solution clipped by the enh conv_limit rule. The model sets no
//     partial, so the output stamps only its value (rhs), one iteration behind
//     the input; in AC the complex gain is stamped on the control entries.
//   * cm_xfer (xspice/icm/analog/xfer/cfunc.mod): the table check and
//     conversion in INIT, DC and transient output table[0].real * input, AC
//     gain linearly interpolated in radian frequency.
// ---------------------------------------------------------------------------
class XspiceXfer : public Device {
public:
    bool restart() override {
        last_inputs_.clear();
        not_converged_ = false;
        return true;
    }
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::xspice_xfer;
    }
    // `table` holds the model's `table` parameter (frequency, a, b per row);
    // ri, db and rad are the r_i, db and rad parameters.
    XspiceXfer(std::string name,
               int32_t in_pos, int32_t in_neg,
               int32_t out_pos, int32_t out_neg, bool voltage_output,
               std::vector<double> table, bool ri, bool db, bool rad);

    bool is_nonlinear() const override { return true; }
    std::string device_type() const override { return "A"; }
    bool is_xspice_a_device() const override { return true; }

    int32_t extra_vars() const override { return voltage_output_ ? 1 : 0; }
    void assign_branch_index(int32_t& next) override {
        if (voltage_output_ && branch_idx_ < 0) { branch_idx_ = next; next += 1; }
    }
    int32_t branch_index() const override { return branch_idx_; }
    std::vector<std::string> output_currents() const override {
        if (!voltage_output_) return {};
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
    bool ac_stamp_freq(double omega, std::vector<double>& ax, int32_t nnz,
                       std::vector<std::complex<double>>& ac_rhs) override;

    // False when cm_xfer INIT rejected the table ("badly formed table").
    bool table_valid() const { return table_ok_; }
    // The AC gain of cm_xfer at radian frequency `rv`.
    std::complex<double> ac_gain(double rv) const;

private:
    int32_t in_pos_;
    int32_t in_neg_;
    int32_t out_pos_;
    int32_t out_neg_;
    bool voltage_output_;

    bool table_ok_ = false;
    std::vector<double> f_;                    // radians/sec
    std::vector<std::complex<double>> s_;      // the S-parameter table

    int32_t branch_idx_ = -1;
    double* input_state0_ = nullptr;
    double* input_state1_ = nullptr;
    std::vector<double> last_inputs_;

    bool not_converged_ = false;

    // Voltage output: branch row/column plus the control entries on the
    // branch row. Current output: the four node x control entries.
    MatrixOffset off_pos_branch_ = -1;
    MatrixOffset off_neg_branch_ = -1;
    MatrixOffset off_branch_pos_ = -1;
    MatrixOffset off_branch_neg_ = -1;
    MatrixOffset off_out_pos_in_pos_ = -1;
    MatrixOffset off_out_pos_in_neg_ = -1;
    MatrixOffset off_out_neg_in_pos_ = -1;
    MatrixOffset off_out_neg_in_neg_ = -1;
    MatrixOffset off_branch_poscntl_ = -1;
    MatrixOffset off_branch_negcntl_ = -1;
};

} // namespace neospice
