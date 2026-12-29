#include "devices/vsource.hpp"
#include <span>
#include "core/circuit.hpp"
#include "core/ckt_mode.hpp"
#include <cmath>
#include <stdexcept>

namespace neospice {

VSource::VSource(std::string name, int32_t node_pos, int32_t node_neg, double dc_value)
    : Device(std::move(name)), np_(node_pos), nn_(node_neg), dc_value_(dc_value)
{}

void VSource::set_branch_index(int32_t idx) {
    branch_idx_ = idx;
}

void VSource::set_ac(double mag, double phase_deg) {
    ac_given_     = true;
    ac_mag_       = mag;
    ac_phase_deg_ = phase_deg;
}

void VSource::set_pulse(PulseParams p) {
    func_  = SourceFunction::PULSE;
    pulse_spec_ = p;
    pulse_ = p;
}

void VSource::set_sin(SinParams p) {
    func_ = SourceFunction::SIN;
    sin_spec_ = p;
    // CKTfinalTime is 0 until a .tran sets it.
    sin_ = p.resolved(0.0);
}

void VSource::set_pwl(PwlParams p) {
    func_ = SourceFunction::PWL;
    pwl_  = std::move(p);
}

void VSource::set_exp(ExpParams p) {
    func_ = SourceFunction::EXP;
    exp_spec_ = p;
    // CKTstep is 0 until a .tran sets it.
    exp_ = p.resolved(0.0);
}

void VSource::set_sffm(SffmParams p) {
    func_ = SourceFunction::SFFM;
    sffm_spec_ = p;
    sffm_ = p;
}

void VSource::set_am(AmParams p) {
    func_ = SourceFunction::AM;
    am_   = p;
}

void VSource::set_random(std::unique_ptr<RandomWaveform> w) {
    func_ = SourceFunction::RANDOM;
    random_ = std::move(w);
}

void VSource::resolve_defaults(double tstep, double tstop) {
    pwl_break_time_ = -1.0;
    tstop_ = tstop;
    pulse_next_request_ = 0.0;
    if (func_ == SourceFunction::PULSE) {
        // ngspice 47 vsrcload.c/isrcload.c: see PulseParams::resolved().
        pulse_ = pulse_spec_.resolved(tstep, tstop);
    } else if (func_ == SourceFunction::SIN) {
        sin_ = sin_spec_.resolved(tstop);
    } else if (func_ == SourceFunction::EXP) {
        exp_ = exp_spec_.resolved(tstep);
    } else if (func_ == SourceFunction::SFFM) {
        sffm_ = sffm_spec_.resolved(tstop);
    } else if (func_ == SourceFunction::AM) {
        // Preserve omitted frequencies so a subsequent .tran duration can
        // resolve its own defaults; explicit zero/negative values stay given.
        am_tstop_ = tstop;
    }
}

double VSource::value_at(double t) const {
    switch (func_) {
    case SourceFunction::DC:
        return dc_value_;

    case SourceFunction::PULSE:
        return pulse_.value_at(t);

    case SourceFunction::SIN:
        return sin_.value_at(t);

    case SourceFunction::PWL:
        if (pwl_.coeffs.empty()) return dc_value_;
        return pwl_.value_at(t);

    case SourceFunction::EXP:
        return exp_.value_at(t);

    case SourceFunction::SFFM:
        return sffm_.value_at(t);

    case SourceFunction::AM:
        return am_.value_at(t, am_tstop_);

    case SourceFunction::RANDOM: {
        // vsrcload.c adds the DC value to TRNOISE and TRRANDOM.
        double value = random_->value_at(t, tstop_);
        if (dc_given_) value += dc_value_;
        return value;
    }
    }
    return dc_value_;
}

std::vector<std::string> VSource::output_currents() const {
    return { "I(" + name_ + ")" };
}

void VSource::stamp_pattern(SparsityBuilder& builder) const {
    if (branch_idx_ < 0)
        throw std::logic_error("VSource::stamp_pattern called before set_branch_index");
    // (np, branch) and (branch, np)
    stamp_if_not_ground(builder, np_, branch_idx_);
    stamp_if_not_ground(builder, branch_idx_, np_);
    // (nn, branch) and (branch, nn)
    stamp_if_not_ground(builder, nn_, branch_idx_);
    stamp_if_not_ground(builder, branch_idx_, nn_);
}

void VSource::assign_offsets(const SparsityPattern& pattern) {
    off_np_branch_ = offset_if_not_ground(pattern, np_, branch_idx_);
    off_nn_branch_ = offset_if_not_ground(pattern, nn_, branch_idx_);
    off_branch_np_ = offset_if_not_ground(pattern, branch_idx_, np_);
    off_branch_nn_ = offset_if_not_ground(pattern, branch_idx_, nn_);
}

void VSource::evaluate(const std::vector<double>& /*voltages*/,
                       NumericMatrix& mat, std::span<double> rhs) {
    // KCL rows: np gets +I_branch contribution, nn gets -I_branch
    add_if_valid(mat, off_np_branch_,  1.0);
    add_if_valid(mat, off_nn_branch_, -1.0);
    // Branch equation: V(np) - V(nn) = V_source
    add_if_valid(mat, off_branch_np_,  1.0);
    add_if_valid(mat, off_branch_nn_, -1.0);
    // RHS for the branch equation row, as ngspice 47 vsrcload.c (built
    // without XSPICE_EXP). In MODEDCOP and MODEDCTRANCURVE a source with a
    // DC value loads DC * CKTsrcFact. Otherwise the waveform is evaluated,
    // at time 0 in any MODEDC solve, and only MODETRANOP scales it by
    // CKTsrcFact; a waveform source without a DC value is not scaled in
    // MODEDCOP. A source with no waveform and no DC value loads 0, so it is
    // treated here as DC-given.
    if (branch_idx_ >= 0) {
        const int mode = tls_integrator_ctx ? tls_integrator_ctx->mode : 0;
        const double src_fact = tls_integrator_ctx && tls_integrator_ctx->options
                                    ? tls_integrator_ctx->options->src_fact : 1.0;
        double val;
        if ((mode & (MODEDCOP_BIT | MODEDCTRANCURVE_BIT)) &&
            (dc_given_ || func_ == SourceFunction::DC)) {
            val = dc_value_ * src_fact;
        } else {
            val = value_at((mode & MODEDC_BIT) ? 0.0 : current_time_);
            if (mode & MODETRANOP_BIT) val *= src_fact;
        }
        rhs[branch_idx_] += val;
    }
}

void VSource::ac_stamp(const std::vector<double>& /*voltages*/,
                       NumericMatrix& G, NumericMatrix& /*C*/) {
    // Same ±1 coupling as DC evaluate — stamp into G matrix
    add_if_valid(G, off_np_branch_,  1.0);
    add_if_valid(G, off_nn_branch_, -1.0);
    add_if_valid(G, off_branch_np_,  1.0);
    add_if_valid(G, off_branch_nn_, -1.0);
}

void VSource::apply_ac_excitation(std::vector<std::complex<double>>& ac_rhs,
                                  int32_t n) {
    if (ac_mag_ != 0.0) {
        int32_t br = branch_idx_;
        if (br >= 0 && br < n) {
            // std::polar is undefined for a negative magnitude (NaN in libc++).
            ac_rhs[br] = ac_mag_ * std::polar(1.0, ac_phase_deg_ * (M_PI / 180.0));
        }
    }
}

std::vector<double> VSource::get_breakpoints(double tstart, double tstop) const {
    std::vector<double> bps;

    if (func_ == SourceFunction::PWL) {
        for (size_t k = 0; k < pwl_.coeffs.size(); k += 2) {
            const double tp = pwl_.coeffs[k];
            if (tp > tstart && tp <= tstop) {
                bps.push_back(tp);
            }
        }
        return bps;
    }

    if (func_ != SourceFunction::PULSE) return bps;

    const auto& p = pulse_;
    if (p.per <= 0.0) return bps;

    int max_periods = static_cast<int>((tstop - p.td) / p.per) + 2;

    for (int k = 0; k < max_periods; ++k) {
        double t0 = p.td + k * p.per;
        if (t0 > tstop) break;

        double edges[] = { t0, t0 + p.tr, t0 + p.tr + p.pw, t0 + p.tr + p.pw + p.tf };
        for (double e : edges) {
            if (e > tstart && e <= tstop) {
                bps.push_back(e);
            }
        }
    }
    return bps;
}

} // namespace neospice
