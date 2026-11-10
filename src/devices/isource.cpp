#include "devices/isource.hpp"
#include <span>
#include "core/circuit.hpp"
#include <cmath>

namespace neospice {

ISource::ISource(std::string name, int32_t node_pos, int32_t node_neg, double dc_value)
    : Device(std::move(name)), np_(node_pos), nn_(node_neg), dc_value_(dc_value)
{}

void ISource::set_ac(double mag, double phase_deg) {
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
    sin_  = p;
}

void ISource::set_pwl(PwlParams p) {
    func_ = SourceFunction::PWL;
    pwl_  = std::move(p);
}

void ISource::set_exp(ExpParams p) {
    func_ = SourceFunction::EXP;
    exp_  = p;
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

void ISource::resolve_defaults(double tstep, double tstop) {
    pwl_break_time_ = 0.0;
    tstop_ = tstop;
    if (func_ == SourceFunction::PULSE) {
        // ngspice 47 vsrcload.c/isrcload.c: see PulseParams::resolved().
        pulse_ = pulse_spec_.resolved(tstep, tstop);
    } else if (func_ == SourceFunction::SIN) {
        if (sin_.freq <= 0) sin_.freq = (tstop > 0) ? 1.0 / tstop : 0.0;
    } else if (func_ == SourceFunction::EXP) {
        // ngspice (vsrcload.c): all EXP params treat explicit 0 as "unspecified".
        // TD1 defaults to tstep, TAU1 to tstep, TD2 to TD1+tstep, TAU2 to tstep.
        if (exp_.td1  <= 0) exp_.td1  = tstep;
        if (exp_.tau1 <= 0) exp_.tau1 = tstep;
        if (exp_.td2  <= 0) exp_.td2  = exp_.td1 + tstep;
        if (exp_.tau2 <= 0) exp_.tau2 = tstep;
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

    case SourceFunction::SIN: {
        const auto& s    = sin_;
        double phase_rad = s.phase * (M_PI / 180.0);
        if (t < s.td) {
            return s.v0 + s.va * std::sin(phase_rad);
        }
        double dt = t - s.td;
        return s.v0 + s.va * std::sin(2.0 * M_PI * s.freq * dt + phase_rad)
                           * std::exp(-s.theta * dt);
    }

    case SourceFunction::PWL:
        if (pwl_.points.empty()) return dc_value_;
        return pwl_.value_at(t);

    case SourceFunction::EXP: {
        const auto& e = exp_;
        if (t <= e.td1) {
            return e.v1;
        } else if (t <= e.td2) {
            return e.v1 + (e.v2 - e.v1) * (1.0 - std::exp(-(t - e.td1) / e.tau1));
        } else {
            return e.v1 + (e.v2 - e.v1) * (1.0 - std::exp(-(t - e.td1) / e.tau1))
                        + (e.v1 - e.v2) * (1.0 - std::exp(-(t - e.td2) / e.tau2));
        }
    }

    case SourceFunction::SFFM:
        return sffm_.value_at(t);

    case SourceFunction::AM:
        return am_.value_at(t, am_tstop_);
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
    // Match ngspice isrcload.c: in the DC operating-point and DC-transfer-curve
    // solves, a source with an explicit DC value uses that value instead of the
    // transient waveform's time=0 value. MODEDCOP=0x10, MODEDCTRANCURVE=0x40.
    double I;
    if (dc_given_ && func_ != SourceFunction::DC &&
        tls_integrator_ctx &&
        (tls_integrator_ctx->mode & (0x10 | 0x40))) {
        I = dc_value_;
    } else {
        I = value_at(current_time_);
    }
    if (tls_integrator_ctx && tls_integrator_ctx->options)
        I *= tls_integrator_ctx->options->src_fact;
    // isrcload.c: the RHS gets m * value.
    I = m_ * I;
    add_rhs_if_valid(rhs, np_, -I);
    add_rhs_if_valid(rhs, nn_,  I);
}

void ISource::apply_ac_excitation(std::vector<std::complex<double>>& ac_rhs,
                                  int32_t n) {
    if (ac_mag_ != 0.0) {
        // isrcacld.c: m * acReal and m * acImag.
        auto exc = m_ * std::polar(ac_mag_, ac_phase_deg_ * (M_PI / 180.0));
        if (np_ >= 0 && np_ < n) ac_rhs[np_] -= exc;
        if (nn_ >= 0 && nn_ < n) ac_rhs[nn_] += exc;
    }
}

std::vector<double> ISource::get_breakpoints(double tstart, double tstop) const {
    std::vector<double> bps;

    if (func_ == SourceFunction::PWL) {
        for (const auto& [tp, vp] : pwl_.points) {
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
