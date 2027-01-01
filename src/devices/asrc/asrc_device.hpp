#pragma once
// ---------------------------------------------------------------------------
// asrc_device.hpp — ASRC (B element) behavioral source device
//
// Syntax:
//   Bname node+ node- V={expression}   -- behavioral voltage source
//   Bname node+ node- I={expression}   -- behavioral current source
//
// Expressions may reference V(node), V(n1,n2), I(Vname), TIME, and math
// functions (sin, cos, exp, log, sqrt, abs, min, max, pow, etc.).
//
// Voltage mode adds an MNA branch variable (like VSource).
// Current mode stamps directly into KCL rows (like ISource).
//
// Jacobian entries are computed via forward-mode automatic differentiation
// of the compiled expression AST (no numerical perturbation needed).
// ---------------------------------------------------------------------------

#include "devices/device.hpp"
#include <span>
#include "devices/asrc/expression_ast.hpp"
#include <string>
#include <vector>

namespace neospice {

class VSource;  // forward decl

// ---------------------------------------------------------------------------
// ASRC — Arbitrary Source (B element)
// ---------------------------------------------------------------------------

class ASRCDevice : public Device {
public:
    bool restart() override {
        expr_.restart();
        prev_value_ = current_time_ = 0.0;
        has_prev_value_ = ac_values_valid_ = false;
        return true;
    }
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::asrc;
    }
    bool is_nonlinear() const override { return true; }
    enum class Mode { VOLTAGE, CURRENT };
    /// True when the expression names the HERTZ variable.
    bool uses_hertz() const { return hertz_var_idx_ >= 0; }

    /// Construct from parsed data.
    ///   name:        instance name (e.g. "B1")
    ///   node_pos/neg: output terminal indices
    ///   mode:        VOLTAGE or CURRENT
    ///   expression:  the compiled expression AST
    ///   resolved_node_indices: per-variable node index (for V() refs)
    ///   resolved_node_indices2: second node (for V(n1,n2) diff refs)
    ///   vsource_ptrs: per-variable branch-current provider for I() refs
    ///                  (any Device with a branch variable: V/E/H/L or a
    ///                  voltage-mode behavioral source), nullptr otherwise
    ASRCDevice(std::string name, int32_t node_pos, int32_t node_neg,
               Mode mode, asrc::CompiledExpression expression,
               std::vector<int32_t> resolved_node_indices,
               std::vector<int32_t> resolved_node_indices2,
               std::vector<const Device*> vsource_ptrs);

    // Compatibility lowering turns hierarchical E/G VALUE sources into B
    // sources (for example x1.be1).  An ASRC is always in ngspice's B-device
    // setup/load group, whatever its name.
    std::string device_type() const override { return "B"; }

    // -- Device interface --

    int32_t extra_vars() const override {
        return (mode_ == Mode::VOLTAGE) ? 1 : 0;
    }
    void assign_early_branch_index(int32_t& next) override;
    void assign_branch_index(int32_t& next) override;
    std::vector<std::string> output_currents() const override;

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    bool device_converged(const std::vector<double>& solution) const override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    std::vector<int32_t> external_nodes() const override {
        std::vector<int32_t> nodes = {np_, nn_};
        for (auto n : var_indices_) nodes.push_back(n);
        for (auto n : var_indices2_) if (n >= 0) nodes.push_back(n);
        return nodes;
    }

    /// Set the simulation time for the next evaluate call.
    void set_time(double t) { current_time_ = t; }

    /// Temperature coefficient setters (instance-level parameters)
    void set_tc1(double v) { tc1_ = v; }
    void set_tc2(double v) { tc2_ = v; }
    void set_temp(double v) { temp_ = v; temp_given_ = true; }
    void set_dtemp(double v) { dtemp_ = v; }
    /// Instance multiplier and reciprocal flags (ngspice 47 asrc.c M,
    /// RECIPROCTC, RECIPROCM).
    void set_m(double v) { m_ = v; }
    void set_reciproctc(int v) { reciproctc_ = v; }
    void set_reciprocm(int v) { reciprocm_ = v; }

    /// Compute the output factor of asrcload.c from TC1/TC2, the instance
    /// temperature, RECIPROCTC, M and RECIPROCM.
    /// Called once during circuit finalize (or whenever temperature changes).
    void process_temperature(double sim_temp, double sim_tnom) override;

    int32_t branch_index() const override { return branch_idx_; }
    Mode mode() const { return mode_; }
    const asrc::CompiledExpression& expression() const { return expr_; }

    /// Patch the branch-current provider for variable i after construction.
    /// Used to wire a self-referencing I(self) reference to this device's own
    /// branch (a voltage-mode ASRC owns a branch but cannot be looked up via
    /// ckt.devices() before it is added).
    void set_vsource_ptr(int i, const Device* dev) {
        if (i >= 0 && i < static_cast<int>(vsource_ptrs_.size()))
            vsource_ptrs_[i] = dev;
    }

private:
    /// Get the circuit solution vector index for variable i.
    /// For I() refs, reads the VSource's branch_index (valid after finalize step 1).
    int32_t var_circuit_index(int i) const;

    /// output_scale_ times CKTsrcFact under MODETRANOP (asrcload.c).
    double load_factor() const;

    /// Collect current variable values from the circuit solution vector.
    void fill_var_values(const std::vector<double>& voltages) const;

    int32_t np_;           // positive node (GROUND_INTERNAL = -1)
    int32_t nn_;           // negative node (GROUND_INTERNAL = -1)
    Mode    mode_;
    int32_t branch_idx_ = -1;  // MNA branch index (voltage mode only)

    asrc::CompiledExpression expr_;

    // Resolved variable indices for V() refs (node index, -1 = ground)
    std::vector<int32_t> var_indices_;    // primary node index
    std::vector<int32_t> var_indices2_;   // second node (DIFF_VOLTAGE only)

    // For I() refs: pointer to a branch-current-carrying device (VSource,
    // VCVS/E, CCVS/H, inductor, or a voltage-mode behavioral source); its
    // branch_index() is read lazily after branch indices are assigned.
    std::vector<const Device*> vsource_ptrs_;

    // Working buffers (reused between evaluations)
    mutable std::vector<double> var_values_;
    mutable std::vector<double> derivs_;
    mutable double prev_value_ = 0.0;
    mutable bool has_prev_value_ = false;

    // Simulation time
    double current_time_ = 0.0;

    // Temperature coefficients
    double tc1_ = 0.0;          // first temp coefficient (1/K)
    double tc2_ = 0.0;          // second temp coefficient (1/K²)
    double temp_ = 0.0;         // absolute device temp (K), when temp_given_
    bool temp_given_ = false;   // instance TEMP given (ASRCtempGiven)
    double dtemp_ = 0.0;        // delta temp offset (K)
    double m_ = 1.0;            // output multiplier (ASRCm)
    int reciproctc_ = 0;        // 1: divide by the temperature factor
    int reciprocm_ = 0;         // 1: divide by m
    double output_scale_ = 1.0; // temperature and multiplier factor

    // Time variable index (-1 if expression doesn't use TIME)
    int time_var_idx_ = -1;

    // Temperature variable index (-1 if expression doesn't use TEMPER)
    int temper_var_idx_ = -1;

    // Frequency variable index (-1 if expression doesn't use HERTZ)
    int hertz_var_idx_ = -1;

    // -- Matrix offsets --

    // Voltage mode: MNA branch stamps
    MatrixOffset off_np_branch_ = -1;
    MatrixOffset off_nn_branch_ = -1;
    MatrixOffset off_branch_np_ = -1;
    MatrixOffset off_branch_nn_ = -1;

    // Per-variable Jacobian entries
    struct VarStamp {
        MatrixOffset off_a = -1;   // (branch, node) or (np, node)
        MatrixOffset off_b = -1;   // (nn, node) — current mode only
        MatrixOffset off_a2 = -1;  // for DIFF_VOLTAGE second node
        MatrixOffset off_b2 = -1;  // for DIFF_VOLTAGE second node (nn)
    };
    std::vector<VarStamp> var_stamps_;

    // AC precomputed derivatives (stored during DC evaluate)
    mutable std::vector<double> ac_derivs_;
    mutable bool ac_values_valid_ = false;
};

} // namespace neospice
