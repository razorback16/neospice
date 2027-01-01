#pragma once
#include "devices/device.hpp"
#include <span>
#include "devices/vsource.hpp"

namespace neospice {

// ---------------------------------------------------------------------------
// CCCS — Current-Controlled Current Source (F element)
//
// Netlist syntax: Fout np nn Vsense gain
//
// The output current I_out = gain * I(Vsense), where I(Vsense) is the branch
// current of the controlling device.  As in ngspice 47 (CCCSsetup ->
// CKTfndBranch), the controller is any device that owns a branch equation:
// an independent V source, a linear E or H source, or a voltage-mode B source.
//
// No branch variable is needed — the current gain is stamped directly into
// 2 matrix positions (like VCCS, but against the sense branch column instead
// of control node voltage columns).
//
// MNA stamps (KCL contributions):
//   At np (current leaves): mat[np, sense_branch] += +gain
//   At nn (current enters): mat[nn, sense_branch] += -gain
//
// No RHS contribution.  extra_vars() returns 0 (no branch variable).
// ---------------------------------------------------------------------------

class CCCS : public Device {
public:
    bool restart() override { return true; }
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::cccs;
    }
    /// vsense must remain valid for the lifetime of this CCCS (owned by Circuit).
    CCCS(std::string name,
         int32_t node_pos, int32_t node_neg,
         double gain,
         const Device* vsense);

    /// Build a CCCS whose controlling device is bound later with
    /// bind_control().  The parser uses this for a controller that a later
    /// card defines.
    CCCS(std::string name,
         int32_t node_pos, int32_t node_neg,
         double gain);

    /// Bind the controlling branch device (must not be null).
    void bind_control(const Device* vsense);

    // Device interface — no extra variable needed
    std::string device_type() const override { return "F"; }
    int32_t extra_vars() const override { return 0; }
    void assign_early_branch_index(int32_t& next) override {
        // CCCSsetup resolves its controlling branch with CKTfndBranch.  That
        // call lazily allocates a not-yet-set-up voltage source, so the sense
        // equation can precede hidden device nodes and ordinary V-source
        // equations in ngspice's MNA numbering.
        if (vsense_ != nullptr && vsense_->branch_index() < 0)
            const_cast<Device*>(vsense_)->assign_branch_index(next);
    }

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    void set_multiplier(double m) { m_ = m; }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }

private:
    int32_t        np_;      // output positive node  (GROUND_INTERNAL = -1)
    int32_t        nn_;      // output negative node  (GROUND_INTERNAL = -1)
    double         gain_;    // current gain (dimensionless)
    double         m_ = 1.0; // multiplier (m instances in parallel)
    const Device*  vsense_ = nullptr;  // controlling branch device (non-owning)

    // Cached matrix offsets for the 2 stamp positions
    MatrixOffset off_np_sense_ = -1;  // (np, sense_branch)
    MatrixOffset off_nn_sense_ = -1;  // (nn, sense_branch)
};

} // namespace neospice
