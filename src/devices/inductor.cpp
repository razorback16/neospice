#include "devices/inductor.hpp"
#include <span>
#include "devices/ckt_terr.hpp"
#include "core/circuit.hpp"
#include "core/ckt_mode.hpp"
#include <cmath>
#include <algorithm>
#include <stdexcept>

namespace neospice {

Inductor::Inductor(std::string name, int32_t node_pos, int32_t node_neg, double inductance)
    : Device(std::move(name)), np_(node_pos), nn_(node_neg),
      inductance_nom_(inductance), inductance_eff_(inductance), induct_(inductance)
{}

void Inductor::set_branch_index(int32_t idx) {
    branch_idx_ = idx;
}

void Inductor::stamp_pattern(SparsityBuilder& builder) const {
    if (branch_idx_ < 0)
        throw std::logic_error("Inductor::stamp_pattern called before set_branch_index");
    // KCL coupling: (np, branch) and (nn, branch)
    stamp_if_not_ground(builder, np_, branch_idx_);
    stamp_if_not_ground(builder, nn_, branch_idx_);
    // Branch equation: (branch, np) and (branch, nn)
    stamp_if_not_ground(builder, branch_idx_, np_);
    stamp_if_not_ground(builder, branch_idx_, nn_);
    // (branch, branch) — always needed for transient R_eq term
    builder.add(branch_idx_, branch_idx_);
}

void Inductor::assign_offsets(const SparsityPattern& pattern) {
    off_p_br_  = offset_if_not_ground(pattern, np_,        branch_idx_);
    off_n_br_  = offset_if_not_ground(pattern, nn_,        branch_idx_);
    off_br_p_  = offset_if_not_ground(pattern, branch_idx_, np_);
    off_br_n_  = offset_if_not_ground(pattern, branch_idx_, nn_);
    off_br_br_ = pattern.offset(branch_idx_, branch_idx_);
}

void Inductor::evaluate(const std::vector<double>& voltages,
                        NumericMatrix& mat, std::span<double> rhs) {
    // KCL coupling ±1 stamps (always present)
    add_if_valid(mat, off_p_br_,  1.0);
    add_if_valid(mat, off_n_br_, -1.0);
    add_if_valid(mat, off_br_p_,  1.0);
    add_if_valid(mat, off_br_n_, -1.0);

    if (state0_) {
        // State-vector path (matches ngspice indload.c)
        const IntegratorCtx* ic = tls_integrator_ctx;
        if (!ic) return;


        // indload.c: newmind = INDinduct / INDm. inductance_eff_ already
        // holds that quotient (process_temperature), so m is not applied here.
        const double newmind = inductance_eff_;

        // indload.c: the flux is newmind * i, plus MUTfactor times the
        // partner's current for every K device on this inductor, added in
        // the order of 47's mutual instance list (newest K first, as
        // CKTcrtElt inserts at the head). Under UIC on the first time point
        // the currents are the IC= values (INDinitCond).
        if (!(ic->mode & (MODEDC_BIT | MODEINITPRED_BIT))) {
            if ((ic->mode & MODEUIC_BIT) && (ic->mode & MODEINITTRAN_BIT)) {
                state0_[0] = newmind * initial_current();
                for (auto it = mutuals_.rbegin(); it != mutuals_.rend(); ++it)
                    state0_[0] += *it->factor * it->partner->initial_current();
            } else {
                double i_branch = (branch_idx_ >= 0 ?
                    voltages[branch_idx_] : 0.0);
                state0_[0] = newmind * i_branch;
                for (auto it = mutuals_.rbegin(); it != mutuals_.rend(); ++it) {
                    const int32_t br = it->partner->branch_index();
                    state0_[0] += *it->factor * (br >= 0 ? voltages[br] : 0.0);
                }
            }
        }

        if (ic->mode & MODEDC_BIT) {
            // DC: short circuit (no R_eq, no V_eq)
            return;
        }

        if (ic->mode & MODEINITPRED_BIT) {
            state0_[0] = state1_[0];
        } else if (ic->mode & MODEINITTRAN_BIT) {
            state1_[0] = state0_[0];
        }

        // NIintegrate inline
        double req, veq;
        {
            int order = ic->order;
            if (order < 1) order = 1;
            if (order > 2) order = 2;

            double deriv;
            if (order == 1) {
                deriv = ic->ag[0] * state0_[0] + ic->ag[1] * state1_[0];
            } else if (ic->integrate_method == 0) {
                deriv = -state1_[1] * ic->ag[1]
                      + ic->ag[0] * (state0_[0] - state1_[0]);
            } else {
                // Gear order 2, summed from the oldest state as niinteg.c does
                deriv = ic->ag[2] * state2_[0] + ic->ag[1] * state1_[0]
                      + ic->ag[0] * state0_[0];
            }
            state0_[1] = deriv;

            req = ic->ag[0] * newmind;
            veq = state0_[1] - ic->ag[0] * state0_[0];
        }

        if (ic->mode & MODEINITTRAN_BIT) {
            state1_[1] = state0_[1];
        }

        // rhs[br] += veq (ngspice sign convention)
        if (branch_idx_ >= 0)
            rhs[branch_idx_] += veq;

        // mat[br,br] -= req
        mat.add(off_br_br_, -req);
        return;
    }

    // Legacy path: explicit companion model
    if (transient_) {
        double r_eq, v_eq;

        if (integration_method_ == 1 && gear_ready_) {
            double r = (dt_prev_ > 0.0) ? dt_prev_ / dt_ : 1.0;
            double ag0 = (2.0 + r) / ((1.0 + r) * dt_);
            r_eq = ag0 * inductance_eff_;
            double ag1 = -(1.0 + r) / (r * dt_);
            double ag2 = 1.0 / ((1.0 + r) * r * dt_);
            v_eq = -inductance_eff_ * (ag1 * i_prev_ + ag2 * i_prev2_);
        } else if (integrator_order_ <= 1) {
            r_eq = inductance_eff_ / dt_;
            v_eq = r_eq * i_prev_;
        } else {
            r_eq = 2.0 * inductance_eff_ / dt_;
            v_eq = r_eq * i_prev_ + v_prev_;
        }

        mat.add(off_br_br_, -r_eq);
        if (branch_idx_ >= 0)
            rhs[branch_idx_] -= v_eq;
    }
}

void Inductor::ac_stamp(const std::vector<double>& /*voltages*/,
                        NumericMatrix& G, NumericMatrix& C) {
    // KCL coupling into G: same ±1 as DC
    add_if_valid(G, off_p_br_,  1.0);
    add_if_valid(G, off_n_br_, -1.0);
    // Branch equation coupling into G
    add_if_valid(G, off_br_p_,  1.0);
    add_if_valid(G, off_br_n_, -1.0);
    // Inductance into C: branch equation gets -L at (branch, branch)
    // This represents V(np)-V(nn) = jwL * I_branch in frequency domain
    C.add(off_br_br_, -inductance_eff_);
}

void Inductor::set_transient(double dt) {
    transient_ = true;
    dt_ = dt;
}

void Inductor::clear_transient() {
    transient_ = false;
    dt_ = 0.0;
    gear_ready_ = false;
}

void Inductor::set_integration_method(int method) {
    integration_method_ = method;
}

void Inductor::accept_step(double i_branch, double v_across) {
    // Track flux history for LTE (before i_prev_ is overwritten)
    phi_prev3_ = phi_prev2_;
    phi_prev2_ = phi_prev_;
    phi_prev_ = inductance_eff_ * i_prev_;
    dt_prev_ = dt_;

    v_prev2_ = v_prev_;
    i_prev2_ = i_prev_;
    i_prev_ = i_branch;
    v_prev_ = v_across;
    if (integration_method_ == 1 && !gear_ready_) {
        gear_ready_ = true;
    }
}

void Inductor::accept_step_from_solution(const std::vector<double>& sol) {
    if (state0_) return;
    double va = (np_ >= 0) ? sol[np_] : 0.0;
    double vc = (nn_ >= 0) ? sol[nn_] : 0.0;
    double i  = (branch_idx_ >= 0) ? sol[branch_idx_] : 0.0;
    accept_step(i, va - vc);
}

void Inductor::init_dc_state(const std::vector<double>& sol) {
    double va = (np_ >= 0) ? sol[np_] : 0.0;
    double vc = (nn_ >= 0) ? sol[nn_] : 0.0;
    double i  = (branch_idx_ >= 0) ? sol[branch_idx_] : 0.0;
    i_prev_ = i;
    v_prev_ = va - vc;
    i_prev2_ = i;
    v_prev2_ = va - vc;
    gear_ready_ = false;

    // Initialize flux history
    phi_prev_ = inductance_eff_ * i_prev_;
    phi_prev2_ = phi_prev_;
    phi_prev3_ = phi_prev_;
}

void Inductor::init_dc_state_gear(double i_prev, double v_prev,
                                   double i_prev2, double v_prev2) {
    i_prev_ = i_prev;
    v_prev_ = v_prev;
    i_prev2_ = i_prev2;
    v_prev2_ = v_prev2;
    gear_ready_ = true;
}

void Inductor::apply_ic_override(std::vector<double>& sol) {
    if (!has_ic()) return;
    i_prev_ = ic_;
    i_prev2_ = ic_;
    // Also update solution vector so the initial branch current is correct
    if (branch_idx_ >= 0 && branch_idx_ < static_cast<int32_t>(sol.size()))
        sol[branch_idx_] = ic_;
    phi_prev_ = inductance_eff_ * ic_;
    phi_prev2_ = phi_prev_;
    phi_prev3_ = phi_prev_;
}

std::vector<std::string> Inductor::output_currents() const {
    return { "i(" + name_ + ")" };
}

// ---------------------------------------------------------------------------
// compute_trunc — LTE-based timestep control for inductor flux
// ---------------------------------------------------------------------------
double Inductor::compute_trunc(const IntegratorCtx& ctx,
                               const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0) return 1e30;

    if (state0_ && state1_ && state2_ && state3_) {
        const double* states[] = {state0_, state1_, state2_, state3_};
        double dt_min = 1e30;
        ckt_terr(0, states, ctx, opts, dt_min);
        return dt_min;
    }

    if (!transient_) return 1e30;

    const double h0 = ctx.delta;
    const double h1 = ctx.delta_old[1];
    if (h1 <= 0.0) return 1e30;

    double phi0 = inductance_eff_ * i_prev_;
    double phi1 = phi_prev_;
    double phi2 = phi_prev2_;

    double volttol = opts.abstol + opts.reltol * std::abs(v_prev_);
    double chargetol = opts.reltol *
                       std::max(std::abs(phi0), opts.chgtol) / h0;
    double tol = std::max(volttol, chargetol);
    if (tol <= 0.0) return 1e30;

    double dd2 = ((phi0 - phi1) / h0 - (phi1 - phi2) / h1) / (h0 + h1);
    double factor = (ctx.integrate_method == 1) ? 0.2222222222 : 0.5;
    if (ctx.order >= 2)
        factor = (ctx.integrate_method == 1) ? 0.2222222222 : 0.08333333333;
    double del = opts.trtol * tol / std::max(opts.abstol, factor * std::abs(dd2));
    if (ctx.order == 2) del = std::sqrt(del);
    else if (ctx.order == 3) del = std::cbrt(del);
    else if (ctx.order > 3) del = std::exp(std::log(del) / ctx.order);
    return del;
}

void Inductor::process_temperature(double sim_temp, double sim_tnom) {
    const InductorModel& model = temperature_model_ ? *temperature_model_ : model_;
    // INDsetup (indsetup.c): model TNOM defaults to CKTnomTemp. INDtemp
    // (indtemp.c) follows, line for line.
    const double tnom = model.tnom_given ? model.tnom : sim_tnom;
    const double temp = temp_given_ ? temp_ : sim_temp;
    const double dtemp = temp_given_ ? 0.0 : dtemp_;

    double induct;
    if (!ind_given_) { /* No instance inductance given */
        if (nt_given_)
            induct = model.spec_ind * nt_ * nt_;
        else
            induct = model.ind;
        inductance_nom_ = induct;
    }
    else
        induct = inductance_nom_; /* reset inductance to instance value */

    const double difference = (temp + dtemp) - tnom;

    /* instance parameters tc1 and tc2 will override
       model parameters tc1 and tc2 */
    const double tc1 = tc1_given_ ? tc1_ : model.tc1;
    const double tc2 = tc2_given_ ? tc2_ : model.tc2;

    const double factor = 1.0 + tc1*difference + tc2*difference*difference;

    // induct_ is INDinduct, which MUTtemp reads. The m parallel devices are
    // folded in once here: inductance_eff_ is indload.c's newmind =
    // INDinduct / INDm, used by the load, the flux state, the AC stamp
    // (indacld.c) and the legacy companion model.
    induct_ = induct * factor * scale_;
    inductance_eff_ = induct_ / m_;
}

void Inductor::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0 + base;
    state1_ = s1 + base;
    state2_ = s2 + base;
    state3_ = s3 + base;
    state_base_ = base;
}

} // namespace neospice
