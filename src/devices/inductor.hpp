#pragma once
#include "devices/device.hpp"
#include "devices/inductor_model.hpp"
#include <span>
#include <cmath>
#include <limits>
#include <vector>

namespace neospice {

class Inductor : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::ind;
    }
    Inductor(std::string name, int32_t node_pos, int32_t node_neg, double inductance);

    void set_branch_index(int32_t idx);
    int32_t branch_index() const override { return branch_idx_; }

    int32_t extra_vars() const override { return 1; }
    void assign_branch_index(int32_t& next) override {
        if (branch_index() < 0) {
            set_branch_index(next); next += extra_vars();
        }
    }

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    void set_transient(double dt);
    void clear_transient();
    void set_integration_method(int method);  // 0=trap, 1=gear2
    void set_integrator_order(int order) { integrator_order_ = order; }
    void accept_step(double i_branch, double v_across);
    void accept_step_from_solution(const std::vector<double>& sol);
    void init_dc_state(const std::vector<double>& sol);
    void init_dc_state_gear(double i_prev, double v_prev,
                            double i_prev2, double v_prev2);

    double inductance() const { return inductance_eff_; }
    double inductance_nom() const { return inductance_nom_; }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }
    std::optional<double> primary_value() const override { return inductance_eff_; }
    bool restart() override { return true; }
    bool set_value(double value) override {
        inductance_nom_ = value; inductance_eff_ = value; induct_ = value;
        ind_given_ = true; return true;
    }
    /// INDinduct: the inductance after INDtemp (temperature factor and
    /// SCALE), before the parallel multiplier M divides it. MUTtemp builds
    /// the mutual inductance from this value.
    double induct() const { return induct_; }

    // Instance parameters (ngspice 47 indparam.c). Each setter marks the
    // parameter given, as INDparam does.
    void set_tc1(double tc1) { tc1_ = tc1; tc1_given_ = true; }
    void set_tc2(double tc2) { tc2_ = tc2; tc2_given_ = true; }
    void set_scale(double s) { scale_ = s; }
    void set_multiplier(double m) { m_ = m; }
    void set_temp(double kelvin) { temp_ = kelvin; temp_given_ = true; }
    void set_dtemp(double dt) { dtemp_ = dt; }
    void set_turns(double nt) { nt_ = nt; nt_given_ = true; }
    /// No inductance on the card: INDtemp takes it from the instance NT or
    /// the model.
    void set_inductance_not_given() { ind_given_ = false; }

    /// The model the instance belongs to (INDmodPtr). Without a model card
    /// the instance uses the default model, InductorModel{}.
    void set_model(const InductorModel& model) { model_ = model; }
    /// A model with TEMPER expressions, updated before each analysis
    /// (inp_evaluate_temper). It replaces the model given to set_model().
    void set_temperature_model(const InductorModel* model) { temperature_model_ = model; }

    /// Initial condition (IC=) support
    void set_ic(double i) { ic_ = i; }
    bool has_ic() const { return !std::isnan(ic_); }
    double ic() const { return ic_; }
    void apply_ic_override(std::vector<double>& sol);  // Override i_prev/solution with IC value
    /// INDinitCond: the IC= value, 0 when not given.
    double initial_current() const { return has_ic() ? ic_ : 0.0; }

    int32_t state_vars() const override { return 2; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double* state0() const { return state0_; }
    double multiplier() const { return m_; }

    /// A K device coupling this inductor to `partner` with mutual inductance
    /// `*factor` (MUTfactor). The load adds factor * i(partner) to this
    /// inductor's flux, as the mutual loop of indload.c does.
    void add_mutual(const double* factor, const Inductor* partner) {
        mutuals_.push_back({factor, partner});
    }
    bool is_coupled() const { return !mutuals_.empty(); }

    /// Apply temperature-dependent adjustment to effective inductance.
    void process_temperature(double sim_temp, double sim_tnom) override;

    std::vector<std::string> output_currents() const override;

    // LTE-based timestep control
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;

private:
    int32_t np_, nn_;
    int32_t branch_idx_ = -1;
    double inductance_nom_;    // original (nominal) inductance
    double inductance_eff_;    // effective value after temperature/scale adjustment
    double induct_;            // INDinduct (inductance_eff_ = induct_ / m_)

    bool ind_given_ = true;   // INDindGiven
    double tc1_ = 0.0;
    double tc2_ = 0.0;
    bool tc1_given_ = false;
    bool tc2_given_ = false;
    InductorModel model_;
    const InductorModel* temperature_model_ = nullptr;
    double scale_ = 1.0;
    double m_ = 1.0;          // multiplier (m instances in parallel)
    double temp_ = 0.0;       // device temperature in K (when temp_given_)
    bool temp_given_ = false;
    double dtemp_ = 0.0;      // delta temperature in K
    double nt_ = 0.0;         // number of turns (when nt_given_)
    bool nt_given_ = false;
    double ic_ = std::numeric_limits<double>::quiet_NaN();  // IC= initial current (NaN = not specified)
    bool transient_ = false;
    double dt_ = 0.0;
    double v_prev_ = 0.0;
    double i_prev_ = 0.0;
    int integration_method_ = 0;  // 0=trapezoidal, 1=gear2
    int integrator_order_ = 1;   // 1=backward Euler, 2=trapezoidal/gear2
    double v_prev2_ = 0.0;
    double i_prev2_ = 0.0;
    bool gear_ready_ = false;

    // Flux history for LTE-based timestep control (compute_trunc)
    double phi_prev_ = 0.0;       // flux(n-1) = L * i_prev
    double phi_prev2_ = 0.0;      // flux(n-2)
    double phi_prev3_ = 0.0;      // flux(n-3)
    double dt_prev_ = 0.0;        // timestep at previous accepted step

    // State-vector pointers (set by Circuit::finalize via set_state_ptrs)
    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    // Mutual couplings in the order the K devices were created.
    struct Mutual {
        const double* factor;     // MUTfactor of the K device
        const Inductor* partner;  // the other inductor of that K device
    };
    std::vector<Mutual> mutuals_;

    MatrixOffset off_p_br_  = -1;  // (np, branch)
    MatrixOffset off_n_br_  = -1;  // (nn, branch)
    MatrixOffset off_br_p_  = -1;  // (branch, np)
    MatrixOffset off_br_n_  = -1;  // (branch, nn)
    MatrixOffset off_br_br_ = -1;  // (branch, branch)
};

} // namespace neospice
