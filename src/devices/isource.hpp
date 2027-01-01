#pragma once
#include "devices/device.hpp"
#include <span>
#include "devices/vsource.hpp"  // for PulseParams, SinParams, SourceFunction
#include <complex>

namespace neospice {

// ---------------------------------------------------------------------------
// ISource — ideal current source (RHS-only stamp, no branch variable)
// ---------------------------------------------------------------------------

class ISource : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::isrc;
    }
    ISource(std::string name, int32_t node_pos, int32_t node_neg, double dc_value);
    bool has_trunc() const override { return false; }

    /// AC analysis parameters.
    void set_ac(double mag, double phase_deg = 0.0);
    double ac_mag() const { return ac_mag_; }
    /// ISRCacGiven: the card has an AC keyword.
    bool ac_given() const { return ac_given_; }
    double ac_phase_rad() const { return ac_phase_deg_ * (M_PI / 180.0); }

    int32_t pos_node() const { return np_; }
    int32_t neg_node() const { return nn_; }

    /// Override the DC value (used during sensitivity analysis).
    void set_dc_value(double v) { dc_value_ = v; }
    double dc_value() const { return dc_value_; }

    /// Whether an explicit DC value was given (ngspice ISRCdcGiven). When true,
    /// the DC operating point and DC-transfer-curve solves use dc_value_ rather
    /// than the transient waveform's time=0 value.
    void set_dc_given(bool b) { dc_given_ = b; }
    /// ISRC_M, the parallel multiplier (isrcpar.c). isrcload.c and
    /// isrcacld.c multiply the source value by it.
    void set_multiplier(double m) { m_ = m; }
    double multiplier() const { return m_; }
    bool dc_given() const { return dc_given_; }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }
    std::optional<double> primary_value() const override { return dc_value_; }
    /// A random source is not restarted.
    bool restart() override {
        current_time_ = 0.0;
        return !random_;
    }
    bool set_value(double value) override { dc_value_ = value; return true; }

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
    /// ISRCaccept of a random waveform: requests its breakpoints and draws its
    /// next values. Returns the first CKTsetBreak error, else 0.
    int accept_random(double t, bool at_break,
                      const RandomWaveform::SetBreak& set_break) {
        return func_ == SourceFunction::RANDOM
                   ? random_->accept_isrc(t, at_break, set_break) : 0;
    }

    /// Resolve the waveform defaults that ngspice 47 isrcload.c takes from
    /// CKTstep and CKTfinalTime, from the card values, for this .tran.
    void resolve_defaults(double tstep, double tstop);

    /// Called before evaluate() during transient analysis.
    void set_time(double t) { current_time_ = t; }

    /// Evaluate the source value at time t.
    double value_at(double t) const;

    /// Return source breakpoints in (tstart, tstop].
    std::vector<double> get_breakpoints(double tstart, double tstop) const;

    /// Request the next PULSE or PWL corner after an accepted point. PWL
    /// follows the same rule as VSRCaccept. For PULSE, ngspice 47 ISRCaccept
    /// still uses the older rule (see PulseParams::isrc_breakpoint):
    /// `at_break` is ngspice's CKTbreak, set when the accepted step was cut to
    /// land on a breakpoint and at the initial t = 0 point.
    std::optional<double> accept_pulse_breakpoint(double t, double min_break, bool at_break) {
        if (func_ == SourceFunction::PWL)
            return pwl_.next_breakpoint(t, min_break, pwl_break_time_, tstop_);
        if (func_ != SourceFunction::PULSE) return std::nullopt;
        return pulse_.isrc_breakpoint(t, at_break);
    }
    /// ISRCaccept with CKTstep = `step`: OPtran sets CKTstep to its own step
    /// size (optran.c:363) and ISRCaccept takes the TR and TF defaults from
    /// CKTstep at every call (isrcacct.c:62-67). PW and PER keep CKTfinalTime.
    std::optional<double> accept_pulse_breakpoint(double t, double min_break, bool at_break,
                                                  double step) {
        if (func_ != SourceFunction::PULSE) return accept_pulse_breakpoint(t, min_break, at_break);
        return pulse_spec_.resolved(step, tstop_).isrc_breakpoint(t, at_break);
    }

    /// Return the source function type (DC, PULSE, SIN, etc.).
    SourceFunction source_function() const { return func_; }

    // Device interface — no matrix entries, RHS only
    void apply_ac_excitation(std::vector<std::complex<double>>& ac_rhs,
                             int32_t n) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;

private:
    int32_t np_;       // positive node (conventional current exits here)
    int32_t nn_;       // negative node (conventional current enters here)
    double  dc_value_;
    bool    dc_given_ = false;  // ngspice ISRCdcGiven
    double  m_ = 1.0;           // ngspice ISRCmValue

    // AC
    bool   ac_given_     = false;
    double ac_mag_       = 0.0;
    double ac_phase_deg_ = 0.0;

    // Transient
    SourceFunction func_ = SourceFunction::DC;
    PulseParams    pulse_spec_;  // card values
    PulseParams    pulse_;       // resolved for the current .tran
    double pwl_break_time_ = 0.0;  // ISRCbreak_time (zero-initialized)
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
};

} // namespace neospice
