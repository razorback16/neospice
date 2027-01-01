#pragma once
#include <algorithm>
#include "devices/device.hpp"
#include "devices/random_waveform.hpp"
#include <span>
#include <cmath>
#include <complex>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace neospice {

// ---------------------------------------------------------------------------
// Shared source-function types (used by VSource and ISource)
// ---------------------------------------------------------------------------

enum class SourceFunction { DC, PULSE, SIN, PWL, EXP, SFFM, AM, RANDOM };

struct PulseParams {
    double v1 = 0, v2 = 0, td = 0, tr = -1, tf = -1, pw = -1, per = -1;
    /// Number of values given on the card (ngspice VSRCfunctionOrder). The
    /// ngspice 47 defaults depend on it: exactly five values give PW = 0.
    int nvals = 7;
    /// Eighth value. Outside ngbehavior=xs, ngspice 47 reads it as the number
    /// of pulses; zero or less means an unlimited train.
    double np = 0;
    /// ngspice 47 newcompat.xs (-D ngbehavior=xs): the eighth value is a phase
    /// in degrees (vsrcload.c, vsrcacct.c, isrcload.c, isrcacct.c) and there
    /// is no pulse count.
    bool xs = false;
    /// Resolved time shift of the xs phase, zero or negative (deltat).
    double phase_shift = 0;
    /// Resolved end of the pulse train (PHASE * PER), relative to TD.
    double tmax = 1e99;

    /// ngspice 47 vsrcload.c/isrcload.c parameter limits, applied to the raw
    /// card values:
    ///   TR, TF <= 0 or omitted -> CKTstep
    ///   exactly five values    -> PW = 0
    ///   PW < 0 or omitted      -> CKTfinalTime
    ///   PER <= 0 or omitted    -> CKTfinalTime
    PulseParams resolved(double tstep, double tstop) const {
        PulseParams r = *this;
        r.td = nvals > 2 ? td : 0.0;
        r.tr = nvals > 3 && tr > 0.0 ? tr : tstep;
        r.tf = nvals > 4 && tf > 0.0 ? tf : tstep;
        if (nvals == 5)
            r.pw = 0.0;
        else
            r.pw = nvals > 5 && pw >= 0.0 ? pw : tstop;
        r.per = nvals > 6 && per > 0.0 ? per : tstop;
        r.np = nvals > 7 ? np : 0.0;
        r.tmax = !xs && r.np > 0.0 ? r.np * r.per : 1e99;
        r.phase_shift = 0.0;
        if (xs) {
            // normalize the phase to cycles; a positive phase delays the train
            double deltat = std::fmod(r.np / 360.0, 1.0) * r.per;
            while (deltat > 0)
                deltat -= r.per;
            r.phase_shift = deltat;
        }
        return r;
    }

    // After resolved(): preserve ngspice VSRC/ISRC period reduction,
    // endpoint ordering and arithmetic order, including near-zero ramps.
    double value_at(double t) const {
        double local = t - td;
        if (xs) local += phase_shift;
        if (local > tmax) return v1;
        if (per > 0 && local > per)
            local -= per * std::floor(local / per);
        if (local <= 0 || local >= tr + pw + tf) return v1;
        if (local >= tr && local <= tr + pw) return v2;
        if (local > 0 && local < tr)
            return v1 + (v2 - v1) * local / tr;
        return v2 + (v1 - v2) * (local - (tr + pw)) / tf;
    }

    // ngspice 47 VSRCaccept: calculate the next corner from the accepted
    // time, preserving floating-point operation order and minimum spacing.
    // Returns NaN once the pulse train has ended.
    double next_breakpoint(double t, double min_break) const {
        double local = t - td;
        if (xs) local += phase_shift;
        if (local > tmax) return std::nan("");
        if (per > 0 && local >= per)
            local -= per * std::floor(local / per);
        const double adjusted = local + min_break;
        double wait;
        if (adjusted < 0) wait = -local;
        else if (adjusted < tr) wait = tr - local;
        else if (adjusted < tr + pw) wait = tr + pw - local;
        else if (adjusted < tr + pw + tf) wait = tr + pw + tf - local;
        else wait = per - local;
        return t + wait;
    }

    // ngspice 47 ISRCaccept keeps the older corner rule. A corner is
    // requested only when the accepted point is a breakpoint (CKTbreak) and
    // lies within TIMETOL*PW of a pulse corner. With PW = 0 the comparison is
    // exact, so ngspice 47 may stop scheduling corners; this is reproduced.
    std::optional<double> isrc_breakpoint(double t, bool at_break) const {
        if (!at_break) return std::nullopt;
        constexpr double kTimeTol = 1e-7;
        const auto same = [this](double a, double b) {
            return std::fabs(a - b) <= kTimeTol * pw;
        };
        double time = t - td;
        double tshift = td;
        if (xs) {
            time += phase_shift;
            tshift = td - phase_shift;
        }
        double basetime = 0;
        if (time > tmax) return std::nullopt;
        if (time >= per) {
            basetime = per * std::floor(time / per);
            time -= basetime;
        }
        if (time <= 0.0 || time >= tr + pw + tf) {
            if (same(time, 0.0)) return basetime + tr + tshift;
            if (same(tr + pw + tf, time)) return basetime + per + tshift;
            if (time == -tshift) return basetime + tshift;
            if (same(per, time)) return basetime + tshift + tr + per;
        } else if (time >= tr && time <= tr + pw) {
            if (same(time, tr)) return basetime + tshift + tr + pw;
            if (same(tr + pw, time)) return basetime + tshift + tr + pw + tf;
        } else if (time > 0 && time < tr) {
            if (same(time, 0)) return basetime + tshift + tr;
            if (same(time, tr)) return basetime + tshift + tr + pw;
        } else {
            if (same(time, tr + pw)) return basetime + tshift + tr + pw + tf;
            if (same(time, tr + pw + tf)) return basetime + tshift + per;
        }
        return std::nullopt;
    }
};

struct SinParams {
    double v0 = 0, va = 0, freq = 0, td = 0, theta = 0, phase = 0;
    /// Number of values given (ngspice VSRCfunctionOrder).
    int nvals = 6;

    /// ngspice 47 vsrcload.c/isrcload.c SINE defaults: FREQ omitted or
    /// exactly 0 -> 1/CKTfinalTime; a negative FREQ is kept. TD, THETA and
    /// PHASE default to 0 only when omitted.
    SinParams resolved(double tstop) const {
        SinParams r = *this;
        r.freq = nvals > 2 && freq != 0.0 ? freq : 1 / tstop;
        r.td = nvals > 3 ? td : 0.0;
        r.theta = nvals > 4 ? theta : 0.0;
        r.phase = nvals > 5 ? phase : 0.0;
        return r;
    }

    /// After resolved(); ngspice 47 operation order.
    double value_at(double t) const {
        const double ph = phase * M_PI / 180.0;
        const double time = t - td;
        if (time <= 0) return v0 + va * std::sin(ph);
        return v0 + va * std::sin(freq * time * 2.0 * M_PI + ph) * std::exp(-time * theta);
    }
};

struct PwlParams {
    /// The coefficient vector as given (VSRCcoeffs/ISRCcoeffs): time and value
    /// alternate, and an odd count leaves a dangling final time. ngspice 47
    /// reads the end time, the repeat start and the final value by position in
    /// this vector, so an odd vector is read the same way.
    std::vector<double> coeffs;
    /// ngspice 47 `td=` (VSRCrdelay/ISRCrdelay): shifts the whole waveform.
    double rdelay = 0.0;
    /// ngspice 47 `r=`: repeat from the coefficient at VSRCrBreakpt to the end time.
    bool r_given = false;
    size_t r_breakpt = 0;  // VSRCrBreakpt: an even index into coeffs

    /// vsrcload.c/vsrcacct.c index the vector at i+1 up to i = order - 1, so
    /// an odd vector is read one past its end (heap memory, a size field that
    /// reads as a denormal, 0). That read is taken as 0.
    double at(size_t i) const { return i < coeffs.size() ? coeffs[i] : 0.0; }

    /// Map an absolute time onto the waveform, applying the delay and the
    /// repeat interval. Returns false once a non-repeating waveform ends.
    bool local_time(double t, double& time) const {
        time = t - rdelay;
        const double end_time = at(coeffs.size() - 2);
        if (time > end_time) {
            if (!r_given) return false;
            const double start = at(r_breakpt);
            const double period = end_time - start;
            time -= start;
            time -= period * std::floor(time / period);
            time += start;
        }
        return true;
    }

    /// ngspice 47 vsrcload.c/isrcload.c PWL evaluation.
    double value_at(double t) const {
        const size_t n = coeffs.size();
        if (t - rdelay <= at(0)) return at(1);
        double time;
        if (!local_time(t, time)) return at(n - 1);
        for (size_t i = 2; i < n; i += 2) {
            if (at(i) >= time) {
                time -= at(i - 2);
                time /= at(i) - at(i - 2);
                return at(i - 1) + time * (at(i + 1) - at(i - 1));
            }
        }
        return 0.0;  // `value` is 0.0 when no segment is reached
    }

    /// ngspice 47 VSRCaccept/ISRCaccept PWL corner scheduling. `break_time`
    /// is VSRCbreak_time; `tstop` is CKTfinalTime.
    std::optional<double> next_breakpoint(double t, double min_break,
                                          double& break_time, double tstop) const {
        if (coeffs.empty() || t < break_time) return std::nullopt;
        double time;
        if (!local_time(t, time)) {
            break_time = tstop;
            return std::nullopt;
        }
        const double atime = time + min_break;
        for (size_t i = 0; i < coeffs.size(); i += 2) {
            if (coeffs[i] > atime) {
                const double next = t + coeffs[i] - time;
                break_time = next - min_break;
                return next;
            }
        }
        return std::nullopt;
    }
};

struct ExpParams {
    double v1 = 0, v2 = 0, td1 = 0, tau1 = 0, td2 = 0, tau2 = 0;
    /// Number of values given (ngspice VSRCfunctionOrder).
    int nvals = 6;

    /// ngspice 47 vsrcload.c/isrcload.c EXP defaults: each of TD1, TAU1, TD2
    /// and TAU2 is replaced only when omitted or exactly 0 (TD1, TAU1, TAU2
    /// -> CKTstep, TD2 -> TD1 + CKTstep); negative values are kept.
    ExpParams resolved(double tstep) const {
        ExpParams r = *this;
        r.td1 = nvals > 2 && td1 != 0.0 ? td1 : tstep;
        r.tau1 = nvals > 3 && tau1 != 0.0 ? tau1 : tstep;
        r.td2 = nvals > 4 && td2 != 0.0 ? td2 : r.td1 + tstep;
        r.tau2 = nvals > 5 && tau2 != 0.0 ? tau2 : tstep;
        return r;
    }

    /// After resolved(); ngspice 47 operation order.
    double value_at(double t) const {
        if (t <= td1) return v1;
        if (t <= td2) return v1 + (v2 - v1) * (1 - std::exp(-(t - td1) / tau1));
        return v1 + (v2 - v1) * (1 - std::exp(-(t - td1) / tau1)) +
               (v1 - v2) * (1 - std::exp(-(t - td2) / tau2));
    }
};

struct SffmParams {
    // ngspice 47 order: VO VA FC MDI FM TD PHASEM PHASEC. `fs` is FM.
    double vo = 0, va = 0, fc = -1, mdi = 0, fs = -1;
    double td = 0, phasem = 0, phasec = 0;
    /// Number of values given (ngspice VSRCfunctionOrder); omission and zero differ.
    int nvals = 5;

    /// ngspice 47 vsrcload.c/isrcload.c defaults and the modulation-index clamp:
    /// FC omitted -> 5/CKTfinalTime; MDI omitted -> 90; FM omitted or 0 ->
    /// 500/CKTfinalTime; MDI is limited to [0, FC/FM].
    SffmParams resolved(double tstop) const {
        SffmParams r = *this;
        r.fc = nvals > 2 ? fc : 5. / tstop;
        r.mdi = nvals > 3 ? mdi : 90.0;
        r.fs = nvals > 4 && fs != 0.0 ? fs : 500. / tstop;
        r.td = nvals > 5 ? td : 0.0;
        r.phasem = nvals > 6 ? phasem : 0.0;
        r.phasec = nvals > 7 ? phasec : 0.0;
        if (r.mdi > r.fc / r.fs) r.mdi = r.fc / r.fs;
        else if (r.mdi < 0) r.mdi = 0;
        return r;
    }

    /// After resolved(). ngspice 47 outputs 0, not VO, until TD has passed.
    double value_at(double t) const {
        const double time = t - td;
        if (time <= 0) return 0;
        const double pc = phasec * M_PI / 180.0;
        const double pm = phasem * M_PI / 180.0;
        return vo + va * std::sin((2.0 * M_PI * fc * time + pc) +
                                  mdi * std::sin(2.0 * M_PI * fs * time + pm));
    }
};

struct AmParams {
    // ngspice 47: output offset, modulation offset/amplitude, frequencies,
    // delay and independent phases in degrees. Omission differs from zero.
    double vo = 0, vmo = 0, vma = 1;
    std::optional<double> fm, fc;
    double td = 0, phasem = 0, phasec = 0;

    double value_at(double t, double tstop) const {
        const double time = t - td;
        if (time <= 0) return 0.0;
        const double mod_freq = fm.value_or(tstop > 0 ? 5.0 / tstop : 0.0);
        const double carrier_freq = fc.value_or(tstop > 0 ? 500.0 / tstop : 0.0);
        return vo + (vmo + vma * std::sin(2.0 * M_PI * mod_freq * time + phasem * M_PI / 180.0))
            * std::sin(2.0 * M_PI * carrier_freq * time + phasec * M_PI / 180.0);
    }
};

// ---------------------------------------------------------------------------
// VSource — ideal voltage source with MNA branch variable
// ---------------------------------------------------------------------------

class VSource : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::vsrc;
    }
    VSource(std::string name, int32_t node_pos, int32_t node_neg, double dc_value);
    bool has_trunc() const override { return false; }

    /// Assign the branch (extra) variable index in the MNA system.
    void set_branch_index(int32_t idx);
    int32_t branch_index() const override { return branch_idx_; }
    void apply_ac_excitation(std::vector<std::complex<double>>& ac_rhs,
                             int32_t n) override;

    /// Node accessors (needed by .tf analysis).
    int32_t pos_node() const { return np_; }
    int32_t neg_node() const { return nn_; }

    /// AC analysis parameters.
    void set_ac(double mag, double phase_deg = 0.0);
    double ac_mag() const { return ac_mag_; }
    /// VSRCacGiven: the card has an AC keyword.
    bool ac_given() const { return ac_given_; }
    double ac_phase_rad() const { return ac_phase_deg_ * (M_PI / 180.0); }

    /// Time-domain waveforms.
    void set_pulse(PulseParams p);
    void set_sin(SinParams p);
    void set_pwl(PwlParams p);
    void set_exp(ExpParams p);
    void set_sffm(SffmParams p);
    void set_am(AmParams p);
    /// TRNOISE or TRRANDOM.
    void set_random(std::unique_ptr<RandomWaveform> w);
    /// The random waveform, or null.
    RandomWaveform* random_waveform() const { return random_.get(); }
    /// VSRCaccept of a random waveform: requests its breakpoints and draws its
    /// next values. Returns the first CKTsetBreak error, else 0.
    int accept_random(double t, double min_break,
                      const RandomWaveform::SetBreak& set_break) {
        return func_ == SourceFunction::RANDOM
                   ? random_->accept_vsrc(t, min_break, set_break) : 0;
    }

    /// Override the DC value (used during DC sweep analysis).
    void set_dc_value(double v) { dc_value_ = v; }
    double dc_value() const { return dc_value_; }

    /// Whether an explicit DC value was given (ngspice VSRCdcGiven). When true,
    /// the DC operating point and DC-transfer-curve solves use dc_value_ rather
    /// than the transient waveform's time=0 value.
    void set_dc_given(bool b) { dc_given_ = b; }
    bool dc_given() const { return dc_given_; }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }
    std::optional<double> primary_value() const override { return dc_value_; }
    /// A random source is not restarted.
    bool restart() override {
        current_time_ = 0.0;
        return !random_;
    }
    bool set_value(double value) override { dc_value_ = value; return true; }

    /// Called before evaluate() during transient analysis.
    void set_time(double t) { current_time_ = t; }

    /// Evaluate the source value at time t.
    double value_at(double t) const;

    /// Resolve the waveform defaults that ngspice 47 vsrcload.c takes from
    /// CKTstep and CKTfinalTime, from the card values, for this .tran.
    void resolve_defaults(double tstep, double tstop);

    /// Return source breakpoints in (tstart, tstop].
    std::vector<double> get_breakpoints(double tstart, double tstop) const;

    /// Request the next PULSE or PWL corner after an accepted point (ngspice
    /// 47 VSRCaccept). Reset on each resolve_defaults() so a reused circuit
    /// starts with a fresh schedule.
    std::optional<double> accept_pulse_breakpoint(double t, double min_break) {
        return accept_breakpoint(pulse_, t, min_break);
    }
    /// VSRCaccept with CKTstep = `step`: OPtran sets CKTstep to its own step
    /// size (optran.c:363) and VSRCaccept takes the TR and TF defaults from
    /// CKTstep at every call (vsrcacct.c:58-63). PW and PER keep CKTfinalTime.
    std::optional<double> accept_pulse_breakpoint(double t, double min_break, double step) {
        if (func_ != SourceFunction::PULSE) return accept_breakpoint(pulse_, t, min_break);
        return accept_breakpoint(pulse_spec_.resolved(step, tstop_), t, min_break);
    }

    /// Return the source function type (DC, PULSE, SIN, etc.).
    SourceFunction source_function() const { return func_; }

    // Device interface
    int32_t extra_vars() const override { return 1; }
    void assign_branch_index(int32_t& next) override {
        if (branch_index() < 0) {
            set_branch_index(next); next += extra_vars();
        }
    }
    std::vector<std::string> output_currents() const override;

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

private:
    // VSRCaccept (vsrcacct.c:47-147 PULSE, 177-226 PWL) with the PULSE
    // parameters `pulse`.
    std::optional<double> accept_breakpoint(const PulseParams& pulse, double t,
                                            double min_break) {
        if (func_ == SourceFunction::PWL)
            return pwl_.next_breakpoint(t, min_break, pwl_break_time_, tstop_);
        if (func_ != SourceFunction::PULSE || pulse.per <= 0 || t < pulse_next_request_)
            return std::nullopt;
        const double next = pulse.next_breakpoint(t, min_break);
        if (std::isnan(next)) return std::nullopt;
        pulse_next_request_ = next - min_break;
        return next;
    }

    int32_t np_;           // positive node (GROUND_INTERNAL = -1)
    int32_t nn_;           // negative node (GROUND_INTERNAL = -1)
    double  dc_value_;
    bool    dc_given_ = false;  // ngspice VSRCdcGiven
    int32_t branch_idx_ = -1;  // index of the branch current variable

    // AC
    bool   ac_given_     = false;
    double ac_mag_       = 0.0;
    double ac_phase_deg_ = 0.0;

    // Transient
    SourceFunction func_ = SourceFunction::DC;
    PulseParams    pulse_spec_;  // card values
    PulseParams    pulse_;       // resolved for the current .tran
    double pulse_next_request_ = 0.0;
    double pwl_break_time_ = -1.0;  // VSRCbreak_time (vsrcset.c)
    double tstop_ = 0.0;
    SinParams      sin_spec_;  // card values
    SinParams      sin_;       // resolved for the current .tran
    PwlParams      pwl_;
    ExpParams      exp_spec_;  // card values
    ExpParams      exp_;       // resolved for the current .tran
    SffmParams     sffm_spec_;  // card values
    SffmParams     sffm_;       // resolved for the current .tran
    AmParams       am_;
    std::unique_ptr<RandomWaveform> random_;
    double         am_tstop_ = 0.0;
    double         current_time_ = 0.0;

    // Cached offsets (assigned after pattern is built)
    MatrixOffset off_np_branch_ = -1;  // (np, branch)
    MatrixOffset off_nn_branch_ = -1;  // (nn, branch)
    MatrixOffset off_branch_np_ = -1;  // (branch, np)
    MatrixOffset off_branch_nn_ = -1;  // (branch, nn)
};

} // namespace neospice
