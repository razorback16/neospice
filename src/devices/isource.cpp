#include "devices/isource.hpp"
#include <span>
#include "core/circuit.hpp"
#include "core/ckt_mode.hpp"
#include <cmath>

namespace neospice {

ISource::ISource(std::string name, int32_t node_pos, int32_t node_neg, double dc_value)
    : Device(std::move(name)), np_(node_pos), nn_(node_neg), dc_value_(dc_value)
{}

void ISource::set_ac(double mag, double phase_deg) {
    ac_given_     = true;
    ac_mag_       = mag;
    ac_phase_deg_ = phase_deg;
}

void ISource::set_pulse(PulseParams p) {
    func_  = SourceFunction::PULSE;
    pulse_spec_ = p;
    pulse_ = p;
}

void ISource::set_sin(SinParams p) {
    func_ = SourceFunction::SIN;
    sin_spec_ = p;
    // CKTfinalTime is 0 until a .tran sets it.
    sin_ = p.resolved(0.0);
}

void ISource::set_pwl(PwlParams p) {
    func_ = SourceFunction::PWL;
    pwl_  = std::move(p);
}

void ISource::set_exp(ExpParams p) {
    func_ = SourceFunction::EXP;
    exp_spec_ = p;
    // CKTstep is 0 until a .tran sets it.
    exp_ = p.resolved(0.0);
}

void ISource::set_sffm(SffmParams p) {
    func_ = SourceFunction::SFFM;
    sffm_spec_ = p;
    sffm_ = p;
}

void ISource::set_am(AmParams p) {
    func_ = SourceFunction::AM;
    am_   = p;
}

void ISource::set_random(std::unique_ptr<RandomWaveform> w) {
    func_ = SourceFunction::RANDOM;
    random_ = std::move(w);
}

void ISource::resolve_defaults(double tstep, double tstop) {
    pwl_break_time_ = 0.0;
    tstop_ = tstop;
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

double ISource::value_at(double t) const {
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
        // isrcload.c adds the DC value to TRNOISE and TRRANDOM.
        double value = random_->value_at(t, tstop_);
        if (dc_given_) value += dc_value_;
        return value;
    }
    }
    return dc_value_;
}

// No matrix entries needed for a current source.
void ISource::stamp_pattern(SparsityBuilder& /*builder*/) const {}

void ISource::assign_offsets(const SparsityPattern& /*pattern*/) {}

void ISource::evaluate(const std::vector<double>& /*voltages*/,
                       NumericMatrix& /*mat*/, std::span<double> rhs) {
    // Convention: current flows from np to nn through the source.
    // KCL: current leaves np  -> -I at np
    //      current enters nn  -> +I at nn
    // ngspice 47 isrcload.c (built without XSPICE_EXP). In MODEDCOP and
    // MODEDCTRANCURVE a source with a DC value loads DC * CKTsrcFact.
    // Otherwise the waveform is evaluated, at time 0 in any MODEDC solve;
    // a source with no waveform loads DC * CKTsrcFact, and MODETRANOP then
    // scales the value by CKTsrcFact again (so a DC source loads
    // DC * CKTsrcFact^2 in MODETRANOP). A source with no waveform and no DC
    // value loads 0, so it is treated here as DC-given.
    const int mode = tls_integrator_ctx ? tls_integrator_ctx->mode : 0;
    const double src_fact = tls_integrator_ctx && tls_integrator_ctx->options
                                ? tls_integrator_ctx->options->src_fact : 1.0;
    double I;
    if ((mode & (MODEDCOP_BIT | MODEDCTRANCURVE_BIT)) &&
        (dc_given_ || func_ == SourceFunction::DC)) {
        I = dc_value_ * src_fact;
    } else {
        if (func_ == SourceFunction::DC)
            I = dc_value_ * src_fact;
        else
            I = value_at((mode & MODEDC_BIT) ? 0.0 : current_time_);
        if (mode & MODETRANOP_BIT) I *= src_fact;
    }
    // isrcload.c: the RHS gets m * value.
    I = m_ * I;
    add_rhs_if_valid(rhs, np_, -I);
    add_rhs_if_valid(rhs, nn_,  I);
}

void ISource::apply_ac_excitation(std::vector<std::complex<double>>& ac_rhs,
                                  int32_t n) {
    if (ac_mag_ != 0.0) {
        // isrcacld.c: m * acReal and m * acImag.
        // std::polar is undefined for a negative magnitude (NaN in libc++).
        auto exc = m_ * (ac_mag_ * std::polar(1.0, ac_phase_deg_ * (M_PI / 180.0)));
        if (np_ >= 0 && np_ < n) ac_rhs[np_] -= exc;
        if (nn_ >= 0 && nn_ < n) ac_rhs[nn_] += exc;
    }
}

std::vector<double> ISource::get_breakpoints(double tstart, double tstop) const {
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
