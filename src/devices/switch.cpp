#include "devices/switch.hpp"
#include <span>
#include "core/circuit.hpp"   // tls_integrator_ctx
#include "devices/xspice_input_limiter.hpp"
#include "core/ckt_mode.hpp"
#include <cmath>
#include <stdexcept>

namespace neospice {

// PSpice-style smooth switch conductance using cubic Hermite interpolation.
static double smooth_conductance_value(double ctrl, double Von, double Voff,
                                       double Ron, double Roff) {
    if (Von == Voff)
        return 1.0 / ((ctrl >= Von) ? Ron : Roff);

    // cm_pswitch computes a cubic in log(resistance), not log(conductance).
    // Keep its operation order verbatim because the two algebraically
    // equivalent forms round differently at the last bit.
    double r;
    if (Von > Voff) {
        if (ctrl > Von) return 1.0 / Ron;
        if (ctrl < Voff) return 1.0 / Roff;
    } else {
        if (ctrl < Von) return 1.0 / Ron;
        if (ctrl > Voff) return 1.0 / Roff;
    }
    const double cntl_diff = (Von > Voff) ? 1.0 : -1.0;
    const double inmean = (Von > Voff)
        ? (ctrl - Voff) / (Von - Voff) - 0.5
        : (Von - ctrl) / (Von - Voff) - 0.5;
    const double logmean = std::log(std::sqrt(Ron * Roff));
    const double logratio = std::log(Ron / Roff);
    const double c1 = 1.5 * logratio / cntl_diff;
    const double c3 = 2.0 * logratio /
        (cntl_diff * cntl_diff * cntl_diff);
    r = std::exp(logmean + c1 * inmean - c3 * inmean * inmean * inmean);
    if (r < Ron) r = Ron;
    return 1.0 / r;
}

static double smooth_conductance(double ctrl, double Von, double Voff,
                                 double Ron, double Roff, double& dg_dctrl) {
    const double g = smooth_conductance_value(ctrl, Von, Voff, Ron, Roff);
    // cm_pswitch calls cm_analog_auto_partial(), whose voltage-port rule is a
    // forward divided difference with a fixed 1e-6 V perturbation.  This is
    // observably different from the analytic derivative at the transition
    // boundaries and in severely ill-conditioned vendor macromodels.
    constexpr double epsilon = 1e-6;
    const double perturbed =
        smooth_conductance_value(ctrl + epsilon, Von, Voff, Ron, Roff);
    dg_dctrl = (perturbed - g) / epsilon;
    return g;
}

// ---------------------------------------------------------------------------
// Switch state decisions, translated separately from ngspice 47 swload.c and
// cswload.c. The two routines differ and must not be merged:
//   - In MODEINITFLOAT with positive hysteresis and the control inside the
//     band, SW keeps state0 (old_current_state) and CSW keeps state1
//     (previous_state).
//   - In MODEINITTRAN|MODEINITPRED with non-positive hysteresis and the
//     control inside the band, SW maps REALLY_ON to REALLY_OFF and
//     REALLY_OFF to REALLY_ON, and CSW maps them to HYST_OFF and HYST_ON.
// Zero hysteresis takes the non-positive ("negative hysteresis") branch in
// both, as in 47. When no branch assigns a state (no matching mode bit, or
// the internalerror() path for a previous state outside 0..3), 47 keeps
// whatever its loop variable last held; here the state is -1 (off).
// Neither case occurs in an analysis: state1 always holds 0..3.
// States are the doubles that 47 stores in CKTstate0[...switchstate].
// ---------------------------------------------------------------------------

namespace {

constexpr double REALLY_OFF = 0, REALLY_ON = 1;
constexpr double HYST_OFF = 2, HYST_ON = 3;

// State offsets: SWswitchstate/SWctrlvalue and CSWswitchstate/CSWctrlvalue.
constexpr int kSwitchState = 0;
constexpr int kCtrlValue = 1;

// swload.c SWload, "decide the state of the switch".
double sw_decide_state(double v_ctrl, double vt, double vh,
                       double old_current_state, double previous_state,
                       int mode, bool zero_state_given) {
    double current_state = -1;
    if (mode & (MODEINITFIX_BIT | MODEINITJCT_BIT)) {
        if (zero_state_given) {
            /* switch specified "on" */
            if (vh >= 0 && v_ctrl > vt + vh)
                current_state = REALLY_ON;
            else if (vh < 0 && v_ctrl > vt - vh)
                current_state = REALLY_ON;
            else
                current_state = HYST_ON;
        } else {
            if (vh >= 0 && v_ctrl < vt - vh)
                current_state = REALLY_OFF;
            else if (vh < 0 && v_ctrl < vt + vh)
                current_state = REALLY_OFF;
            else
                current_state = HYST_OFF;
        }
    } else if (mode & MODEINITSMSIG_BIT) {
        current_state = previous_state;
    } else if (mode & MODEINITFLOAT_BIT) {
        /* use state0 since INITTRAN or INITPRED already called */
        if (vh > 0) {
            if (v_ctrl > (vt + vh))
                current_state = REALLY_ON;
            else if (v_ctrl < (vt - vh))
                current_state = REALLY_OFF;
            else
                current_state = old_current_state;
        } else {        // negative hysteresis case.
            if (v_ctrl > (vt - vh))
                current_state = REALLY_ON;
            else if (v_ctrl < (vt + vh))
                current_state = REALLY_OFF;
            else {
                if (previous_state == HYST_OFF || previous_state == HYST_ON)
                    current_state = previous_state;
                else if (previous_state == REALLY_ON)
                    current_state = HYST_OFF;
                else if (previous_state == REALLY_OFF)
                    current_state = HYST_ON;
                else
                    current_state = -1;  // 47: internalerror()
            }
        }
    } else if (mode & (MODEINITTRAN_BIT | MODEINITPRED_BIT)) {
        if (vh > 0) {
            if (v_ctrl > (vt + vh))
                current_state = REALLY_ON;
            else if (v_ctrl < (vt - vh))
                current_state = REALLY_OFF;
            else
                current_state = previous_state;
        } else {        // negative hysteresis case.
            if (v_ctrl > (vt - vh))
                current_state = REALLY_ON;
            else if (v_ctrl < (vt + vh))
                current_state = REALLY_OFF;
            else {
                current_state = 0.0;
                if (previous_state == HYST_ON || previous_state == HYST_OFF)
                    current_state = previous_state;
                else if (previous_state == REALLY_ON)
                    current_state = REALLY_OFF;
                else if (previous_state == REALLY_OFF)
                    current_state = REALLY_ON;
            }
        }
    }
    return current_state;
}

// cswload.c CSWload, "decide the state of the switch".
double csw_decide_state(double i_ctrl, double it, double ih,
                        double previous_state,
                        int mode, bool zero_state_given) {
    double current_state = -1;
    if (mode & (MODEINITFIX_BIT | MODEINITJCT_BIT)) {
        if (zero_state_given) {
            /* switch specified "on" */
            if (ih >= 0 && i_ctrl > it + ih)
                current_state = REALLY_ON;
            else if (ih < 0 && i_ctrl > it - ih)
                current_state = REALLY_ON;
            else
                current_state = HYST_ON;
        } else {
            if (ih >= 0 && i_ctrl < it - ih)
                current_state = REALLY_OFF;
            else if (ih < 0 && i_ctrl < it + ih)
                current_state = REALLY_OFF;
            else
                current_state = HYST_OFF;
        }
    } else if (mode & MODEINITSMSIG_BIT) {
        current_state = previous_state;
    } else if (mode & MODEINITFLOAT_BIT) {
        /* use state0 since INITTRAN or INITPRED already called */
        if (ih > 0) {
            if (i_ctrl > (it + ih))
                current_state = REALLY_ON;
            else if (i_ctrl < (it - ih))
                current_state = REALLY_OFF;
            else
                current_state = previous_state;
        } else {
            if (i_ctrl > (it - ih))
                current_state = REALLY_ON;
            else if (i_ctrl < (it + ih))
                current_state = REALLY_OFF;
            else {
                if (previous_state == HYST_OFF || previous_state == HYST_ON)
                    current_state = previous_state;
                else if (previous_state == REALLY_ON)
                    current_state = HYST_OFF;
                else if (previous_state == REALLY_OFF)
                    current_state = HYST_ON;
                else
                    current_state = -1;  // 47: internalerror()
            }
        }
    } else if (mode & (MODEINITTRAN_BIT | MODEINITPRED_BIT)) {
        if (ih > 0) {
            if (i_ctrl > (it + ih))
                current_state = REALLY_ON;
            else if (i_ctrl < (it - ih))
                current_state = REALLY_OFF;
            else
                current_state = previous_state;
        } else {
            if (i_ctrl > (it - ih))
                current_state = REALLY_ON;
            else if (i_ctrl < (it + ih))
                current_state = REALLY_OFF;
            else {
                if (previous_state == HYST_OFF || previous_state == HYST_ON)
                    current_state = previous_state;
                else if (previous_state == REALLY_ON)
                    current_state = HYST_OFF;
                else if (previous_state == REALLY_OFF)
                    current_state = HYST_ON;
                else
                    current_state = -1;  // 47: internalerror()
            }
        }
    }
    return current_state;
}

} // namespace

// ===========================================================================
// VSwitch — Voltage-controlled switch
// ===========================================================================

VSwitch::VSwitch(std::string name,
                 int32_t node_pos, int32_t node_neg,
                 int32_t node_ctrl_pos, int32_t node_ctrl_neg,
                 const SwitchModel& model,
                 bool initial_on)
    : Device(std::move(name))
    , np_(node_pos), nn_(node_neg)
    , ncp_(node_ctrl_pos), ncn_(node_ctrl_neg)
    , model_(model)
    , initial_on_(initial_on)
{
    last_g_ = initial_on ? (1.0 / model_.Ron) : off_conductance();
}

void VSwitch::stamp_pattern(SparsityBuilder& builder) const {
    stamp_if_not_ground(builder, np_, np_);
    stamp_if_not_ground(builder, np_, nn_);
    stamp_if_not_ground(builder, nn_, np_);
    stamp_if_not_ground(builder, nn_, nn_);
    if (model_.control_input_resistance > 0.0) {
        stamp_if_not_ground(builder, ncp_, ncp_);
        stamp_if_not_ground(builder, ncp_, ncn_);
        stamp_if_not_ground(builder, ncn_, ncp_);
        stamp_if_not_ground(builder, ncn_, ncn_);
        stamp_if_not_ground(builder, np_, ncp_);
        stamp_if_not_ground(builder, np_, ncn_);
        stamp_if_not_ground(builder, nn_, ncp_);
        stamp_if_not_ground(builder, nn_, ncn_);
        // XSPICE allocates the complete input/output Jacobian block for the
        // pswitch code model.  Its input current is independent of output
        // voltage, so these entries remain numeric zero, but they are still
        // structural elements and affect Sparse's Markowitz ordering.
        stamp_if_not_ground(builder, ncp_, np_);
        stamp_if_not_ground(builder, ncp_, nn_);
        stamp_if_not_ground(builder, ncn_, np_);
        stamp_if_not_ground(builder, ncn_, nn_);
    }
}

void VSwitch::assign_offsets(const SparsityPattern& pattern) {
    off_pp_ = offset_if_not_ground(pattern, np_, np_);
    off_pn_ = offset_if_not_ground(pattern, np_, nn_);
    off_np_ = offset_if_not_ground(pattern, nn_, np_);
    off_nn_ = offset_if_not_ground(pattern, nn_, nn_);
    if (model_.control_input_resistance > 0.0) {
        off_cp_cp_ = offset_if_not_ground(pattern, ncp_, ncp_);
        off_cp_cn_ = offset_if_not_ground(pattern, ncp_, ncn_);
        off_cn_cp_ = offset_if_not_ground(pattern, ncn_, ncp_);
        off_cn_cn_ = offset_if_not_ground(pattern, ncn_, ncn_);
        off_np_cp_ = offset_if_not_ground(pattern, np_, ncp_);
        off_np_cn_ = offset_if_not_ground(pattern, np_, ncn_);
        off_nn_cp_ = offset_if_not_ground(pattern, nn_, ncp_);
        off_nn_cn_ = offset_if_not_ground(pattern, nn_, ncn_);
    }
}

void VSwitch::evaluate(const std::vector<double>& voltages,
                       NumericMatrix& mat, std::span<double> rhs) {
    // Read control voltage
    double Vcp = (ncp_ >= 0) ? voltages[ncp_] : 0.0;
    double Vcn = (ncn_ >= 0) ? voltages[ncn_] : 0.0;
    double v_ctrl = Vcp - Vcn;
    const double vp = (np_ >= 0) ? voltages[np_] : 0.0;
    const double vn = (nn_ >= 0) ? voltages[nn_] : 0.0;
    double vout = vp - vn;

    double g;
    double dg_dctrl = 0.0;
    if (model_.smooth) {
        // pswitch exposes both its control and resistive-output ports as
        // analog inputs. MIFload limits each port to 25% of its previous
        // magnitude (at least 0.1 V) and rejects the iteration when clipped.
        // The persistent input values are deliberately not continuation
        // checkpoints; ngspice restores state0 but retains these port values.
        std::vector<double> inputs{v_ctrl, vout};
        const bool bound = state0_ != own_state0_;
        inputs_limited_ = xspice_limit_analog_inputs(
            inputs, last_inputs_, bound ? state0_ : nullptr,
            bound ? state1_ : nullptr);
        v_ctrl = inputs[0];
        vout = inputs[1];
        g = smooth_conductance(v_ctrl, model_.Von, model_.Voff,
                               model_.Ron, model_.Roff, dg_dctrl);
        state_changed_ = false;
    } else {
        // swload.c SWload.
        const int mode = tls_integrator_ctx ? tls_integrator_ctx->mode : 0;
        const double old_current_state = state0_[kSwitchState];
        const double previous_state = state1_[kSwitchState];
        const double current_state = sw_decide_state(
            v_ctrl, model_.Vt, model_.Vh, old_current_state, previous_state,
            mode, initial_on_);
        // CKTnoncon++ ("ensure one more iteration") in MODEINITFLOAT only.
        state_changed_ = (mode & MODEINITFLOAT_BIT) &&
                         !(mode & (MODEINITFIX_BIT | MODEINITJCT_BIT |
                                   MODEINITSMSIG_BIT)) &&
                         current_state != old_current_state;
        state0_[kSwitchState] = current_state;
        state0_[kCtrlValue] = v_ctrl;
        g = (current_state == REALLY_ON || current_state == HYST_ON)
                ? (1.0 / model_.Ron) : off_conductance();
    }
    last_g_ = g;

    double output_jacobian = g;
    double control_jacobian = 0.0;
    double companion_rhs = 0.0;
    if (model_.smooth) {
        // XSPICE code models obtain every analog partial through
        // cm_analog_auto_partial's 1 uV forward difference, including the
        // otherwise-linear output-voltage partial.  Retain that arithmetic:
        // its last-bit rounding is observable in Sparse's pivot selection for
        // ill-conditioned PSpice power-device macromodels.
        constexpr double epsilon = 1e-6;
        const double output = vout * g;
        output_jacobian = ((vout + epsilon) * g - output) / epsilon;
        const double perturbed_g = smooth_conductance_value(
            v_ctrl + epsilon, model_.Von, model_.Voff,
            model_.Ron, model_.Roff);
        control_jacobian = (vout * perturbed_g - output) / epsilon;
        companion_rhs = output_jacobian * vout
                      + control_jacobian * v_ctrl - output;
    }

    // Stamp conductance
    add_if_valid(mat, off_pp_,  output_jacobian);
    add_if_valid(mat, off_pn_, -output_jacobian);
    add_if_valid(mat, off_np_, -output_jacobian);
    add_if_valid(mat, off_nn_,  output_jacobian);

    // XSPICE pswitch is a genuinely nonlinear four-terminal device: output
    // current depends on both output voltage and control voltage.  Stamp the
    // control derivative and its Newton companion, not merely a frozen
    // iteration-to-iteration conductance.
    if (model_.smooth) {
        const double jctrl = control_jacobian;
        add_if_valid(mat, off_np_cp_,  jctrl);
        add_if_valid(mat, off_np_cn_, -jctrl);
        add_if_valid(mat, off_nn_cp_, -jctrl);
        add_if_valid(mat, off_nn_cn_,  jctrl);
        add_rhs_if_valid(rhs, np_,  companion_rhs);
        add_rhs_if_valid(rhs, nn_, -companion_rhs);
    }
    if (model_.control_input_resistance > 0.0) {
        constexpr double epsilon = 1e-6;
        const double control = v_ctrl;
        const double current = control / model_.control_input_resistance;
        const double gc = ((control + epsilon) /
                           model_.control_input_resistance - current) / epsilon;
        add_if_valid(mat, off_cp_cp_,  gc);
        add_if_valid(mat, off_cp_cn_, -gc);
        add_if_valid(mat, off_cn_cp_, -gc);
        add_if_valid(mat, off_cn_cn_,  gc);
    }
}

void VSwitch::ac_stamp(const std::vector<double>& /*voltages*/,
                       NumericMatrix& G, NumericMatrix& /*C*/) {
    // swacload.c SWacLoad: "just propagate the state" written by the
    // MODEINITSMSIG load, which copies state1. Any nonzero integer state,
    // HYST_OFF included, takes the on conductance. The pswitch translation
    // keeps its operating-point conductance.
    double g = last_g_;
    if (!model_.smooth) {
        const int current_state = static_cast<int>(state0_[kSwitchState]);
        g = current_state ? (1.0 / model_.Ron) : off_conductance();
    }
    add_if_valid(G, off_pp_,  g);
    add_if_valid(G, off_pn_, -g);
    add_if_valid(G, off_np_, -g);
    add_if_valid(G, off_nn_,  g);
    if (model_.control_input_resistance > 0.0) {
        const double gc = 1.0 / model_.control_input_resistance;
        add_if_valid(G, off_cp_cp_,  gc);
        add_if_valid(G, off_cp_cn_, -gc);
        add_if_valid(G, off_cn_cp_, -gc);
        add_if_valid(G, off_cn_cn_,  gc);
    }
}

// swnoise.c SWnoise (N_CALC, N_DENS): NevalSrc THERMNOISE between the output
// nodes with the on conductance for any nonzero integer state, else the off
// conductance.
std::vector<Device::NoiseSource> VSwitch::noise_sources(
        double /*freq*/, const std::vector<double>& /*dc_solution*/) const {
    if (model_.smooth) return {};
    const int current_state = static_cast<int>(state0_[kSwitchState]);
    const double g = current_state ? (1.0 / model_.Ron) : off_conductance();
    return {{np_, nn_, 4.0 * BOLTZMANN * sim_temp_ * g}};
}

// ===========================================================================
// CSwitch — Current-controlled switch
// ===========================================================================

CSwitch::CSwitch(std::string name,
                 int32_t node_pos, int32_t node_neg,
                 const VSource* sense,
                 const SwitchModel& model,
                 bool initial_on)
    : Device(std::move(name))
    , np_(node_pos), nn_(node_neg)
    , sense_(sense)
    , model_(model)
    , initial_on_(initial_on)
{
    if (!sense_)
        throw std::invalid_argument("CSwitch: sense pointer must not be null");

    last_g_ = initial_on ? (1.0 / model_.Ron) : off_conductance();
}

void CSwitch::stamp_pattern(SparsityBuilder& builder) const {
    stamp_if_not_ground(builder, np_, np_);
    stamp_if_not_ground(builder, np_, nn_);
    stamp_if_not_ground(builder, nn_, np_);
    stamp_if_not_ground(builder, nn_, nn_);
}

void CSwitch::assign_offsets(const SparsityPattern& pattern) {
    off_pp_ = offset_if_not_ground(pattern, np_, np_);
    off_pn_ = offset_if_not_ground(pattern, np_, nn_);
    off_np_ = offset_if_not_ground(pattern, nn_, np_);
    off_nn_ = offset_if_not_ground(pattern, nn_, nn_);
}

void CSwitch::evaluate(const std::vector<double>& voltages,
                       NumericMatrix& mat, std::span<double> /*rhs*/) {
    // Read sense current
    int32_t bidx = sense_->branch_index();
    double i_ctrl = (bidx >= 0 && bidx < static_cast<int32_t>(voltages.size()))
                    ? voltages[bidx] : 0.0;

    double g;
    if (model_.smooth) {
        double unused_dg = 0.0;
        g = smooth_conductance(i_ctrl, model_.Von, model_.Voff,
                               model_.Ron, model_.Roff, unused_dg);
        state_changed_ = false;
    } else {
        // cswload.c CSWload.
        const int mode = tls_integrator_ctx ? tls_integrator_ctx->mode : 0;
        const double old_current_state = state0_[kSwitchState];
        const double previous_state = state1_[kSwitchState];
        const double current_state = csw_decide_state(
            i_ctrl, model_.Vt, model_.Vh, previous_state, mode, initial_on_);
        // CKTnoncon++ ("ensure one more iteration") in MODEINITFLOAT only.
        state_changed_ = (mode & MODEINITFLOAT_BIT) &&
                         !(mode & (MODEINITFIX_BIT | MODEINITJCT_BIT |
                                   MODEINITSMSIG_BIT)) &&
                         current_state != old_current_state;
        state0_[kSwitchState] = current_state;
        state1_[kSwitchState] = previous_state;
        // 47 leaves the CSWctrlvalue store commented out ("FIXME: without
        // this statement truncation is not used, as with SW"), so the
        // control-value slots stay zero and CSWtrunc never limits the step.
        g = (current_state == REALLY_ON || current_state == HYST_ON)
                ? (1.0 / model_.Ron) : off_conductance();
    }
    last_g_ = g;

    // Stamp conductance
    add_if_valid(mat, off_pp_,  g);
    add_if_valid(mat, off_pn_, -g);
    add_if_valid(mat, off_np_, -g);
    add_if_valid(mat, off_nn_,  g);
}

void CSwitch::ac_stamp(const std::vector<double>& /*voltages*/,
                       NumericMatrix& G, NumericMatrix& /*C*/) {
    // cswacld.c CSWacLoad: the integer state written by the MODEINITSMSIG
    // load. Any nonzero state, HYST_OFF included, takes the on conductance.
    double g = last_g_;
    if (!model_.smooth) {
        const int current_state = static_cast<int>(state0_[kSwitchState]);
        g = current_state ? (1.0 / model_.Ron) : off_conductance();
    }
    add_if_valid(G, off_pp_,  g);
    add_if_valid(G, off_pn_, -g);
    add_if_valid(G, off_np_, -g);
    add_if_valid(G, off_nn_,  g);
}

// cswnoise.c CSWnoise (N_CALC, N_DENS), as SWnoise.
std::vector<Device::NoiseSource> CSwitch::noise_sources(
        double /*freq*/, const std::vector<double>& /*dc_solution*/) const {
    if (model_.smooth) return {};
    const int current_state = static_cast<int>(state0_[kSwitchState]);
    const double g = current_state ? (1.0 / model_.Ron) : off_conductance();
    return {{np_, nn_, 4.0 * BOLTZMANN * sim_temp_ * g}};
}

// ===========================================================================
// compute_trunc — swtrunc.c SWtrunc and cswtrunc.c CSWtrunc
// ===========================================================================

// Limits the next step so that the control value, extrapolated from its
// last change, moves at most 75% of the way to the next switching threshold
// plus a fixed margin.
double VSwitch::compute_trunc(const IntegratorCtx& ctx,
                              const SimOptions& /*opts*/) const {
    double time_step = 1e30;
    if (model_.smooth) return time_step;  // pswitch has no DEVtrunc
    const double lastChange = state0_[kCtrlValue] - state1_[kCtrlValue];
    double maxChange, maxStep, ref;
    if (state0_[kSwitchState] == 0) {
        ref = model_.Vt + model_.Vh;
        if (state0_[kCtrlValue] < ref && lastChange > 0) {
            maxChange = (ref - state0_[kCtrlValue]) * 0.75 + 0.05;
            maxStep = maxChange / lastChange * ctx.delta_old[0];
            if (time_step > maxStep)
                time_step = maxStep;
        }
    } else {
        ref = model_.Vt - model_.Vh;
        if (state0_[kCtrlValue] > ref && lastChange < 0) {
            maxChange = (ref - state0_[kCtrlValue]) * 0.75 - 0.05;
            maxStep = maxChange / lastChange * ctx.delta_old[0];
            if (time_step > maxStep)
                time_step = maxStep;
        }
    }
    return time_step;
}

// CSWtrunc has the same form with a 5e-5 margin, but CSWload never stores
// CSWctrlvalue, so both slots stay zero, lastChange is 0 and neither branch
// can limit the step.
double CSwitch::compute_trunc(const IntegratorCtx& ctx,
                              const SimOptions& /*opts*/) const {
    double time_step = 1e30;
    if (model_.smooth) return time_step;
    const double lastChange = state0_[kCtrlValue] - state1_[kCtrlValue];
    double maxChange, maxStep, ref;
    if (state0_[kSwitchState] == 0) {
        ref = model_.Vt + model_.Vh;
        if (state0_[kCtrlValue] < ref && lastChange > 0) {
            maxChange = (ref - state0_[kCtrlValue]) * 0.75 + 0.00005;
            maxStep = maxChange / lastChange * ctx.delta_old[0];
            if (time_step > maxStep)
                time_step = maxStep;
        }
    } else {
        ref = model_.Vt - model_.Vh;
        if (state0_[kCtrlValue] > ref && lastChange < 0) {
            maxChange = (ref - state0_[kCtrlValue]) * 0.75 - 0.00005;
            maxStep = maxChange / lastChange * ctx.delta_old[0];
            if (time_step > maxStep)
                time_step = maxStep;
        }
    }
    return time_step;
}

} // namespace neospice
