#include "devices/resistor.hpp"
#include <span>
#include "core/types.hpp"
#include "core/circuit.hpp"
#include <cmath>

namespace neospice {

Resistor::Resistor(std::string name, int32_t node_pos, int32_t node_neg, double resistance)
    : Device(std::move(name)), np_(node_pos), nn_(node_neg),
      resistance_nom_(resistance), resistance_eff_(resistance)
{
    // A given resistance passes through the ngspice 47 resparam.c clamp.
    resistance_nom_ = resistance_eff_ = clamp_given_resistance(resistance);
}

double Resistor::clamp_given_resistance(double r) {
    // ngspice 47 resparam.c (RES_RESIST): |R| below RESMIN = 1e-12 becomes
    // +/-RESMIN, keeping the sign; 0 becomes +RESMIN. (ngspice 42 turned 0
    // into 1 mOhm.) The 1 mOhm default of restemp.c applies only when no
    // resistance is given; see set_resistance_not_given().
    constexpr double kResMin = 1e-12;
    if (r >= 0 && r < kResMin) return kResMin;
    if (r < 0 && r > -kResMin) return -kResMin;
    return r;
}

void Resistor::set_resistance_not_given() {
    // ngspice 47 restemp.c RESupdate_conduct: "resistance too low or not
    // given, set to 1 mOhm".
    resistance_nom_ = resistance_eff_ = 1e-3;
}

void Resistor::stamp_pattern(SparsityBuilder& builder) const {
    stamp_if_not_ground(builder, np_, np_);
    stamp_if_not_ground(builder, np_, nn_);
    stamp_if_not_ground(builder, nn_, np_);
    stamp_if_not_ground(builder, nn_, nn_);
}

void Resistor::assign_offsets(const SparsityPattern& pattern) {
    off_pp_ = offset_if_not_ground(pattern, np_, np_);
    off_pn_ = offset_if_not_ground(pattern, np_, nn_);
    off_np_ = offset_if_not_ground(pattern, nn_, np_);
    off_nn_ = offset_if_not_ground(pattern, nn_, nn_);
}

void Resistor::evaluate(const std::vector<double>& /*voltages*/,
                        NumericMatrix& mat, std::span<double> /*rhs*/) {
    // Cache simulation temperature for use in noise_sources().
    if (const IntegratorCtx* ic = tls_integrator_ctx) {
        if (ic->options) sim_temp_ = ic->options->temp;
    }

    const double g = 1.0 / resistance_eff_;
    add_if_valid(mat, off_pp_,  g);
    add_if_valid(mat, off_pn_, -g);
    add_if_valid(mat, off_np_, -g);
    add_if_valid(mat, off_nn_,  g);
}

void Resistor::ac_stamp(const std::vector<double>& /*voltages*/,
                        NumericMatrix& G, NumericMatrix& /*C*/) {
    // Use RAC for AC analysis when set, otherwise fall back to DC resistance
    double r = (rac_ > 0.0) ? rac_ : resistance_eff_;
    const double g = 1.0 / r;
    add_if_valid(G, off_pp_,  g);
    add_if_valid(G, off_pn_, -g);
    add_if_valid(G, off_np_, -g);
    add_if_valid(G, off_nn_,  g);
}

std::vector<Device::NoiseSource> Resistor::noise_sources(
    double freq, const std::vector<double>& dc_solution) const {
    const double G = 1.0 / resistance_eff_;
    // ngspice 47 resnoise.c: NevalSrcInstanceTemp at CKTtemp + dtemp, where
    // dtemp is TEMP - CKTtemp when the instance TEMP is given, else DTEMP.
    const double noise_temp = (temp_ > 0) ? temp_ : sim_temp_ + dtemp_;
    double spectral_density = 4.0 * BOLTZMANN * noise_temp * G;

    // Flicker (1/f) noise: S = Kf * |I_dc|^Af / f
    if (noise_kf != 0.0 && freq > 0.0) {
        const double v_np = (np_ >= 0) ? dc_solution[np_] : 0.0;
        const double v_nn = (nn_ >= 0) ? dc_solution[nn_] : 0.0;
        const double i_dc = (v_np - v_nn) / resistance_eff_;
        const double i_abs = std::abs(i_dc);
        const double i_af = (i_abs > 0.0 || noise_af == 0.0)
                            ? std::pow(i_abs, noise_af) : 0.0;
        spectral_density += noise_kf * i_af / freq;
    }

    return {{np_, nn_, spectral_density}};
}

void Resistor::process_temperature(double sim_temp, double sim_tnom) {
    if (temperature_model_) {
        const ResistorModel& model = *temperature_model_;
        if (!tc1_given_) tc1_ = model.tc1;
        if (!tc2_given_) tc2_ = model.tc2;
        if (!rac_given_ && model.rac > 0.0) rac_ = model.rac;
        noise_kf = model.kf;
        noise_af = model.af;
    }
    // Follows ngspice restemp.c exactly:
    //   difference = (device_temp + dtemp) - tnom
    //   factor = 1 + tc1*diff + tc2*diff^2
    //   conduct = 1/(resist * factor * scale)
    double tnom = sim_tnom;
    double temp = (temp_ > 0) ? temp_ : sim_temp;
    // If temp was explicitly given, dtemp is ignored (ngspice behavior)
    double dtemp = (temp_ > 0) ? 0.0 : dtemp_;
    double difference = (temp + dtemp) - tnom;
    double factor = 1.0 + tc1_ * difference + tc2_ * difference * difference;
    resistance_eff_ = resistance_nom_ * factor * scale_ / m_;
    // Guard only against a zero/non-finite value (division-by-zero); keep
    // legitimately-specified small resistances, matching ngspice restemp.c.
    if (!(std::isfinite(resistance_eff_)) || resistance_eff_ == 0.0)
        resistance_eff_ = 1e-3;
}

} // namespace neospice
