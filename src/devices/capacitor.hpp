#pragma once
#include "devices/device.hpp"
#include "devices/capacitor_model.hpp"
#include <span>
#include <cmath>
#include <limits>

namespace neospice {

class Capacitor : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::cap;
    }
    Capacitor(std::string name, int32_t node_pos, int32_t node_neg, double capacitance);

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    void set_transient(double dt);           // enable transient companion model
    void clear_transient();                  // disable (back to DC open circuit)
    void set_integration_method(int method);  // 0=trap, 1=gear2
    void set_integrator_order(int order) { integrator_order_ = order; }
    void accept_step(double v_across);       // save state after converged step

    // Accept step using full solution vector (device computes v_across internally)
    void accept_step_from_solution(const std::vector<double>& sol);

    // Initialize DC steady-state: sets v_prev and i_prev=0 (no transient current)
    void init_dc_state(const std::vector<double>& sol);

    // Initialize with explicit history for Gear BDF-2 (marks gear_ready)
    void init_dc_state_gear(double v_prev, double i_prev, double v_prev2, double i_prev2);

    // LTE-based timestep control
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;

    /// Capacitance of all m devices together (capask.c CAP_CAP).
    double capacitance() const { return m_ * cap_eff_; }
    /// CAPcapac: the capacitance of one device, without the multiplier M.
    double capac() const { return cap_eff_; }
    double capacitance_nom() const { return cap_nom_; }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }
    std::optional<double> primary_value() const override { return m_ * cap_eff_; }
    bool restart() override { return true; }
    bool set_value(double value) override {
        cap_nom_ = value; cap_eff_ = value; cap_given_ = true; return true;
    }

    // Instance parameters (ngspice 47 capparam.c). Each setter marks the
    // parameter given, as CAPparam does.
    void set_tc1(double tc1) { tc1_ = tc1; tc1_given_ = true; }
    void set_tc2(double tc2) { tc2_ = tc2; tc2_given_ = true; }
    void set_scale(double s) { scale_ = s; }
    void set_multiplier(double m) { m_ = m; }
    void set_temp(double kelvin) { temp_ = kelvin; temp_given_ = true; }
    void set_dtemp(double dt) { dtemp_ = dt; }
    void set_width(double w) { width_ = w; width_given_ = true; }
    void set_length(double l) { length_ = l; length_given_ = true; }
    /// No capacitance on the card: CAPtemp takes it from the model CAP or
    /// the model geometry.
    void set_capacitance_not_given() { cap_given_ = false; }

    /// The model the instance belongs to (CAPmodPtr). Without a model card
    /// the instance uses the default model, CapacitorModel{}.
    void set_model(const CapacitorModel& model) { model_ = model; }
    /// A model with TEMPER expressions, updated before each analysis
    /// (inp_evaluate_temper). It replaces the model given to set_model().
    void set_temperature_model(const CapacitorModel* model) { temperature_model_ = model; }

    /// Initial condition (IC=) support
    void set_ic(double v) { ic_ = v; }
    bool has_ic() const { return !std::isnan(ic_); }
    double ic() const { return ic_; }
    void apply_ic_override();  // Override v_prev with IC value (call after init_dc_state)

    int32_t state_vars() const override { return 2; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;

    /// Apply temperature-dependent adjustment to effective capacitance.
    void process_temperature(double sim_temp, double sim_tnom) override;

private:
    int32_t np_, nn_;
    double cap_nom_;       // original (nominal) capacitance
    double cap_eff_;       // one device after temperature/scale adjustment (CAPcapac, no m)

    bool cap_given_ = true;  // CAPcapGiven
    double tc1_ = 0.0;
    double tc2_ = 0.0;
    bool tc1_given_ = false;
    bool tc2_given_ = false;
    CapacitorModel model_;
    const CapacitorModel* temperature_model_ = nullptr;
    double scale_ = 1.0;
    double m_ = 1.0;      // multiplier (m instances in parallel)
    double temp_ = 0.0;   // device temperature in K (when temp_given_)
    bool temp_given_ = false;
    double dtemp_ = 0.0;  // delta temperature in K
    double width_ = 0.0;
    bool width_given_ = false;
    double length_ = 0.0;
    bool length_given_ = false;
    double ic_ = std::numeric_limits<double>::quiet_NaN();  // IC= initial voltage (NaN = not specified)
    bool transient_ = false;
    double dt_ = 0.0;
    double v_prev_ = 0.0;
    double i_prev_ = 0.0;
    int integration_method_ = 0;  // 0=trapezoidal, 1=gear2
    int integrator_order_ = 1;   // 1=backward Euler, 2=trapezoidal/gear2
    bool gear_ready_ = false;
    double v_prev2_ = 0.0;        // two-step-back voltage for Gear
    double i_prev2_ = 0.0;        // two-step-back current for Gear

    // Charge history for LTE-based timestep control (compute_trunc)
    double q_prev_ = 0.0;         // Q(n-1) = C * v_prev
    double q_prev2_ = 0.0;        // Q(n-2)
    double q_prev3_ = 0.0;        // Q(n-3)
    double dt_prev_ = 0.0;        // timestep at previous accepted step

    // State-vector pointers (set by Circuit::finalize via set_state_ptrs)
    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    MatrixOffset off_pp_ = -1, off_pn_ = -1, off_np_ = -1, off_nn_ = -1;
};

} // namespace neospice
