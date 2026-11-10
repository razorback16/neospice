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
    conduct_ = ac_conduct_ = 1.0 / resistance_eff_;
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
    // RESresGiven stays false; RESupdate_conduct (restemp.c) chooses the
    // value. Until then it is the last fallback, 1 mOhm.
    res_given_ = false;
    resistance_nom_ = resistance_eff_ = 1e-3;
    conduct_ = ac_conduct_ = 1.0 / resistance_eff_;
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

    const double g = conduct_;
    add_if_valid(mat, off_pp_,  g);
    add_if_valid(mat, off_pn_, -g);
    add_if_valid(mat, off_np_, -g);
    add_if_valid(mat, off_nn_,  g);
}

void Resistor::ac_stamp(const std::vector<double>& /*voltages*/,
                        NumericMatrix& G, NumericMatrix& /*C*/) {
    // resacld.c: RESacConduct when AC is given, else RESconduct.
    const double g = ac_conduct_;
    add_if_valid(G, off_pp_,  g);
    add_if_valid(G, off_pn_, -g);
    add_if_valid(G, off_np_, -g);
    add_if_valid(G, off_nn_,  g);
}

// ngspice 47 resnoise.c (N_CALC, N_DENS). A resistor with NOISY=0 is skipped.
//   thermal: NevalSrcInstanceTemp(THERMNOISE, RESconduct, dtemp), where dtemp
//            is TEMP - CKTtemp when the instance TEMP is given, else DTEMP.
//   flicker: RESm * KF * |REScurrent / RESm|^AF / (RESeffNoiseArea * f^EF),
//            with REScurrent = (V+ - V-) * RESconduct (resload.c) at the
//            operating point.
std::vector<Device::NoiseSource> Resistor::noise_sources(
    double freq, const std::vector<double>& dc_solution) const {
    if (!noisy_) return {};
    const ResistorModel& model = temperature_model_ ? *temperature_model_ : model_;
    const double dtemp = temp_given_ ? temp_ - sim_temp_ : dtemp_;
    const double thermal = 4.0 * BOLTZMANN * (sim_temp_ + dtemp) * conduct_;

    const double v_np = (np_ >= 0) ? dc_solution[np_] : 0.0;
    const double v_nn = (nn_ >= 0) ? dc_solution[nn_] : 0.0;
    const double current = (v_np - v_nn) * conduct_;
    const double flicker = m_ * model.kf * std::pow(std::fabs(current / m_), model.af) /
                           (eff_noise_area_ * std::pow(freq, model.ef));

    return {{np_, nn_, thermal}, {np_, nn_, flicker}};
}

void Resistor::process_temperature(double sim_temp, double sim_tnom) {
    const ResistorModel& model = temperature_model_ ? *temperature_model_ : model_;
    // RESsetup (ressetup.c): model TNOM defaults to CKTnomTemp; instance W
    // and L default to the model DEFW and DEFL.
    const double tnom = model.tnom_given ? model.tnom : sim_tnom;
    const double width = width_given_ ? width_ : model.defw;
    const double length = length_given_ ? length_ : model.defl;
    // RESsetup: RESeffNoiseArea from the instance geometry when W or L is
    // given on the instance, else 1.
    if (width_given_ || length_given_)
        eff_noise_area_ = std::pow(length - 2 * model.short_length, model.lf) *
                          std::pow(width - 2 * model.narrow, model.wf);
    else
        eff_noise_area_ = 1.0;

    // REStemp (restemp.c): an instance TEMP overrides DTEMP.
    const double temp = temp_given_ ? temp_ : sim_temp;
    const double dtemp = temp_given_ ? 0.0 : (dtemp_given_ ? dtemp_ : 0.0);

    // RESupdate_conduct (restemp.c), line for line.
    if (!res_given_) {
        if (length * width * model.rsh > 0.0) {
            resistance_nom_ = (length - 2 * model.short_length) /
                              (width - 2 * model.narrow) * model.rsh;
        } else if (model.r_given) {
            resistance_nom_ = model.r;
        } else {
            resistance_nom_ = 1e-03;
        }
    }

    const double difference = (temp + dtemp) - tnom;

    // Instance TC1, TC2 and TCE override the model parameters.
    const double tc1 = tc1_given_ ? tc1_ : model.tc1;
    const double tc2 = tc2_given_ ? tc2_ : model.tc2;
    const double tce = tce_given_ ? tce_ : model.tce;

    double factor;
    if (tce_given_ || model.tce_given)
        factor = std::pow(1.01, tce * difference);
    else
        factor = (((tc2 * difference) + tc1) * difference) + 1.0;

    const double scale = scale_given_ ? scale_ : 1.0;

    conduct_ = m_ / (resistance_nom_ * factor * scale);
    if (ac_given_)
        ac_conduct_ = m_ / (ac_resist_ * factor * scale);
    else
        ac_conduct_ = conduct_;

    resistance_eff_ = resistance_nom_ * factor * scale / m_;
    // Guard only against a zero/non-finite value (division-by-zero); keep
    // legitimately-specified small resistances, matching ngspice restemp.c.
    if (!(std::isfinite(resistance_eff_)) || resistance_eff_ == 0.0) {
        resistance_eff_ = 1e-3;
        conduct_ = ac_conduct_ = 1.0 / resistance_eff_;
    }
    temperature_resistance_ = resistance_eff_;
    temperature_conduct_ = conduct_;
    temperature_ac_conduct_ = ac_conduct_;
}

} // namespace neospice
