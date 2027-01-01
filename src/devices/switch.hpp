#pragma once
#include "devices/device.hpp"
#include <span>
#include "devices/vsource.hpp"
#include <string>

namespace neospice {

// ---------------------------------------------------------------------------
// SwitchModel — SPICE-style model parameters for SW and CSW switches
// ---------------------------------------------------------------------------

struct SwitchModel {
    std::string name;
    bool is_voltage_controlled = true;  // true = SW (V-controlled), false = CSW (I-controlled)
    double Vt  = 0.0;    // threshold voltage (SW) / threshold current (CSW)
    double Vh  = 0.0;    // hysteresis voltage (SW) / hysteresis current (CSW)
    double Ron  = 1.0;   // on-state resistance (Ohm)
    // Off-state resistance. A VSWITCH or ISWITCH card with VON/VOFF (ION/IOFF)
    // and no ROFF gets r_off=1e6 from inpcompat.c; one with VT/VH gets
    // roff=1e12. A native SW or CSW without ROFF has the off conductance
    // CKTgmin instead (swsetup.c, cswsetup.c).
    double Roff = 1e12;
    bool roff_given = false;
    bool smooth = false;  // PSpice-style smooth transition (Von/Voff specified)
    double Von  = 0.0;   // control value for full ON (PSpice)
    double Voff = 0.0;   // control value for full OFF (PSpice)
    // ngspice lowers PSpice VSWITCH to an XSPICE pswitch whose control port
    // has a finite 1 TOhm input resistance. Native SW remains ideal.
    double control_input_resistance = 0.0;
};

// ---------------------------------------------------------------------------
// 4-state hysteresis model. The values are the doubles that ngspice 47
// swload.c and cswload.c store in CKTstate0[SWswitchstate].
// ---------------------------------------------------------------------------

enum class SwitchState : int {
    REALLY_OFF = 0,
    REALLY_ON  = 1,
    HYST_OFF   = 2,
    HYST_ON    = 3,
};

/// Returns true when the switch state means the switch is conducting.
inline bool switch_is_on(SwitchState s) {
    return s == SwitchState::REALLY_ON || s == SwitchState::HYST_ON;
}

// ---------------------------------------------------------------------------
// VSwitch — Voltage-controlled switch (S element)
//
// Netlist syntax: S<name> n+ n- nc+ nc- modelname [ON|OFF]
//
// Stamps a variable conductance G between n+ and n-.
// G is determined by the 4-state hysteresis model applied to
//   Vc = V(nc+) - V(nc-)
// with threshold Vt and hysteresis Vh from the model card.
// ---------------------------------------------------------------------------

class VSwitch : public Device {
public:
    bool is_nonlinear() const override { return true; }
    // A PSpice VSWITCH card becomes the XSPICE pswitch code model in 47.
    bool restart() override {
        state_changed_ = inputs_limited_ = false;
        last_g_ = last_ac_control_gain_ = 0.0;
        for (double* s : {own_state0_, own_state1_}) s[0] = s[1] = 0.0;
        last_inputs_.clear();
        return true;
    }
    NgspiceDeviceType ngspice_device_type() const override {
        return model_.smooth ? NgspiceDeviceType::xspice_pswitch
                             : NgspiceDeviceType::sw;
    }
    bool is_xspice_a_device() const override { return model_.smooth; }
    // Native SW: SWswitchstate and SWctrlvalue (SWnumStates = 2, swsetup.c).
    // The PSpice pswitch translation uses the two slots for its XSPICE
    // analog-input history instead.
    int32_t state_vars() const override { return 2; }
    void set_state_ptrs(double* s0, double* s1, double*, double*,
                        int32_t base) override {
        state0_ = s0 + base;
        state1_ = s1 + base;
    }
    VSwitch(std::string name,
            int32_t node_pos, int32_t node_neg,
            int32_t node_ctrl_pos, int32_t node_ctrl_neg,
            const SwitchModel& model,
            bool initial_on = false);

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;
    /// cswnoise.c: THERMNOISE of the AC conductance at the circuit
    /// temperature. The aswitch translation (an XSPICE code model) has no
    /// noise.
    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::span<const char* const> noise_generator_names() const override {
        static constexpr const char* kNames[] = {""};
        return kNames;
    }
    bool device_converged() const override {
        return model_.smooth ? !inputs_limited_ : !state_changed_;
    }
    // CKTnoncon increments of the last load, for the event trace: swload.c /
    // cswload.c add one when the state changes (see state_changed_). The
    // smooth XSPICE translation (MIFload counts each clipped input) is not
    // counted.
    int last_load_noncon() const override {
        return !model_.smooth && state_changed_ ? 1 : 0;
    }
    bool matrix_structure_changed() const override { return state_changed_; }
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;

    std::vector<int32_t> external_nodes() const override { return {np_, nn_, ncp_, ncn_}; }

    const SwitchModel& model() const { return model_; }

    /// A model with TEMPER expressions, updated before each analysis
    /// (inp_evaluate_temper). The switch copies it at every temperature.
    void set_temperature_model(const SwitchModel* model) { temperature_model_ = model; }
    void process_temperature(double, double) override {
        if (temperature_model_) model_ = *temperature_model_;
    }
    /// CKTgmin at setup: the off conductance of a native switch without
    /// ROFF (SW_OFF_CONDUCTANCE, CSW_OFF_CONDUCTANCE).
    void set_default_off_conductance(double g) { default_off_conductance_ = g; }

private:
    int32_t np_, nn_;       // output nodes
    int32_t ncp_, ncn_;     // control voltage nodes
    SwitchModel model_;
    const SwitchModel* temperature_model_ = nullptr;
    double default_off_conductance_ = 1e-12;
    bool initial_on_;

    // SWoffConduct / CSWoffConduct of the native model; the pswitch
    // translation always has an ROFF.
    double off_conductance() const {
        return (model_.roff_given || model_.smooth) ? 1.0 / model_.Roff
                                                    : default_off_conductance_;
    }

    bool state_changed_ = false;
    double last_g_ = 0.0;   // pswitch conductance from the last evaluate()
    double last_ac_control_gain_ = 0.0;  // d(I)/d(v_ctrl) of the pswitch, analytic
    // Unbound fallback (a device evaluated outside a Circuit).
    double own_state0_[2] = {};
    double own_state1_[2] = {};
    double* state0_ = own_state0_;
    double* state1_ = own_state1_;
    std::vector<double> last_inputs_;
    bool inputs_limited_ = false;

    MatrixOffset off_pp_ = -1;
    MatrixOffset off_pn_ = -1;
    MatrixOffset off_np_ = -1;
    MatrixOffset off_nn_ = -1;
    MatrixOffset off_cp_cp_ = -1;
    MatrixOffset off_cp_cn_ = -1;
    MatrixOffset off_cn_cp_ = -1;
    MatrixOffset off_cn_cn_ = -1;
    MatrixOffset off_np_cp_ = -1;
    MatrixOffset off_np_cn_ = -1;
    MatrixOffset off_nn_cp_ = -1;
    MatrixOffset off_nn_cn_ = -1;
};

// ---------------------------------------------------------------------------
// CSwitch — Current-controlled switch (W element)
//
// Netlist syntax: W<name> n+ n- Vsense modelname [ON|OFF]
//
// Same as VSwitch but the control variable is the branch current of the
// sense voltage source (same mechanism as CCCS/CCVS). A PSpice ISWITCH card
// with ION/IOFF is the XSPICE aswitch instance "a<W> %vnam(Vsense) %gd(n+ n-)"
// that inpcompat.c writes, evaluated as cm_aswitch with log=TRUE limit=TRUE.
// ---------------------------------------------------------------------------

class CSwitch : public Device {
public:
    // A PSpice ISWITCH card becomes the XSPICE aswitch code model in 47.
    bool restart() override {
        state_changed_ = inputs_limited_ = false;
        last_g_ = last_ac_control_gain_ = 0.0;
        for (double* s : {own_state0_, own_state1_}) s[0] = s[1] = 0.0;
        last_inputs_.clear();
        return true;
    }
    NgspiceDeviceType ngspice_device_type() const override {
        return model_.smooth ? NgspiceDeviceType::xspice_aswitch
                             : NgspiceDeviceType::csw;
    }
    bool is_nonlinear() const override { return true; }
    bool is_xspice_a_device() const override { return model_.smooth; }
    /// vsense must remain valid for the lifetime of this CSwitch (owned by Circuit).
    CSwitch(std::string name,
            int32_t node_pos, int32_t node_neg,
            const VSource* sense,
            const SwitchModel& model,
            bool initial_on = false);

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;
    /// cswnoise.c: THERMNOISE of the AC conductance at the circuit
    /// temperature. The aswitch translation (an XSPICE code model) has no
    /// noise.
    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::span<const char* const> noise_generator_names() const override {
        static constexpr const char* kNames[] = {""};
        return kNames;
    }
    bool device_converged() const override {
        return model_.smooth ? !inputs_limited_ : !state_changed_;
    }
    // CKTnoncon increments of the last load, for the event trace: swload.c /
    // cswload.c add one when the state changes (see state_changed_). The
    // smooth XSPICE translation (MIFload counts each clipped input) is not
    // counted.
    int last_load_noncon() const override {
        return !model_.smooth && state_changed_ ? 1 : 0;
    }
    bool matrix_structure_changed() const override { return state_changed_; }
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    // Native CSW: CSWswitchstate and CSWctrlvalue (CSWnumStates = 2,
    // cswsetup.c). The aswitch translation uses the two slots for the
    // old_input of its two analog inputs (MIFsetup), cntl_in then out.
    int32_t state_vars() const override { return 2; }
    void set_state_ptrs(double* s0, double* s1, double*, double*,
                        int32_t base) override {
        state0_ = s0 + base;
        state1_ = s1 + base;
    }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }

    const SwitchModel& model() const { return model_; }

    /// A model with TEMPER expressions, updated before each analysis
    /// (inp_evaluate_temper). The switch copies it at every temperature.
    void set_temperature_model(const SwitchModel* model) { temperature_model_ = model; }
    void process_temperature(double, double) override {
        if (temperature_model_) model_ = *temperature_model_;
    }
    /// CKTgmin at setup: the off conductance of a native switch without
    /// ROFF (SW_OFF_CONDUCTANCE, CSW_OFF_CONDUCTANCE).
    void set_default_off_conductance(double g) { default_off_conductance_ = g; }

private:
    int32_t np_, nn_;       // output nodes
    const VSource* sense_;  // sensing VSource (non-owning)
    SwitchModel model_;
    const SwitchModel* temperature_model_ = nullptr;
    double default_off_conductance_ = 1e-12;
    bool initial_on_;

    // CSWoffConduct of the native model; the aswitch translation always has
    // an ROFF.
    double off_conductance() const {
        return (model_.roff_given || model_.smooth) ? 1.0 / model_.Roff
                                                    : default_off_conductance_;
    }

    bool state_changed_ = false;
    double last_g_ = 0.0;   // smooth-model conductance from the last evaluate()
    // Small-signal control gain d(I)/d(i_ctrl) at the last loaded inputs of
    // the aswitch translation: zero where the resistance is clamped.
    double last_ac_control_gain_ = 0.0;
    // Unbound fallback (a device evaluated outside a Circuit).
    double own_state0_[2] = {};
    double own_state1_[2] = {};
    double* state0_ = own_state0_;
    double* state1_ = own_state1_;
    std::vector<double> last_inputs_;
    bool inputs_limited_ = false;

    MatrixOffset off_pp_ = -1;
    MatrixOffset off_pn_ = -1;
    MatrixOffset off_np_ = -1;
    MatrixOffset off_nn_ = -1;
    MatrixOffset off_p_br_ = -1;  // (n+, control branch), aswitch only
    MatrixOffset off_n_br_ = -1;  // (n-, control branch), aswitch only
};

} // namespace neospice
