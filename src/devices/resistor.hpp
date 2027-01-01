#pragma once
#include "devices/device.hpp"
#include "devices/resistor_model.hpp"
#include <span>

namespace neospice {

class Resistor : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::res;
    }
    Resistor(std::string name, int32_t node_pos, int32_t node_neg, double resistance);
    bool has_trunc() const override { return false; }

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    /// ngspice 47 resnoise.c thermal and flicker noise.
    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::span<const char* const> noise_generator_names() const override {
        static constexpr const char* kNames[] = {"_thermal", "_1overf"};
        return kNames;
    }

    double resistance() const { return resistance_eff_; }
    double resistance_nom() const { return resistance_nom_; }
    /// Replace the effective resistance (sensitivity perturbation). Setting
    /// back the value process_temperature() computed restores its exact
    /// conductances.
    void set_resistance(double r) {
        resistance_eff_ = r;
        if (r == temperature_resistance_) {
            conduct_ = temperature_conduct_;
            ac_conduct_ = temperature_ac_conduct_;
        } else {
            conduct_ = ac_conduct_ = 1.0 / r;
        }
    }

    // Instance parameters (ngspice 47 resparam.c). Each setter marks the
    // parameter given, as RESparam does; RESupdate_conduct then prefers it
    // over the model value.
    void set_tc1(double tc1) { tc1_ = tc1; tc1_given_ = true; }
    void set_tc2(double tc2) { tc2_ = tc2; tc2_given_ = true; }
    void set_tce(double tce) { tce_ = tce; tce_given_ = true; }
    void set_scale(double s) { scale_ = s; scale_given_ = true; }
    void set_multiplier(double m) { m_ = m; }
    /// TEMP in kelvin. RES_TEMP clamps a value below 1e-6 K to 0 and keeps
    /// it given.
    void set_temp(double kelvin) {
        temp_ = kelvin < 1e-6 ? 0.0 : kelvin;
        temp_given_ = true;
    }
    void set_dtemp(double dt) { dtemp_ = dt; dtemp_given_ = true; }
    /// The AC resistance (instance parameter AC, RES_ACRESIST).
    void set_ac_resistance(double r) { ac_resist_ = r; ac_given_ = true; }
    bool ac_resistance_given() const { return ac_given_; }
    void set_width(double w) { width_ = w; width_given_ = true; }
    void set_length(double l) { length_ = l; length_given_ = true; }
    /// NOISY / NOISE (RES_NOISY, IF_INTEGER): 0 makes the resistor noiseless.
    void set_noisy(int noisy) { noisy_ = noisy; }

    int32_t neg_node() const { return nn_; }

    std::vector<int32_t> external_nodes() const override { return {np_, nn_}; }
    std::optional<double> primary_value() const override { return resistance_eff_; }
    bool restart() override { return true; }
    bool set_value(double value) override {
        resistance_nom_ = resistance_eff_ = clamp_given_resistance(value);
        res_given_ = true;
        return true;
    }

    /// ngspice 47 resparam.c RESMIN clamp for a given resistance value.
    static double clamp_given_resistance(double r);
    /// No resistance on the card: RESupdate_conduct takes it from the sheet
    /// resistance, the model R or 1 mOhm.
    void set_resistance_not_given();

    /// The model the instance belongs to (RESmodPtr). Without a model card
    /// the instance uses the default model, ResistorModel{}.
    void set_model(const ResistorModel& model) {
        model_ = model;
    }
    /// A model with TEMPER expressions, updated before each analysis
    /// (inp_evaluate_temper). It replaces the model given to set_model().
    void set_temperature_model(const ResistorModel* model) { temperature_model_ = model; }

    /// Apply temperature-dependent adjustment to effective resistance.
    /// Called once during circuit finalize (or whenever temperature changes).
    void process_temperature(double sim_temp, double sim_tnom) override;

private:
    int32_t np_;          // positive node (GROUND_INTERNAL = -1 for ground)
    int32_t nn_;          // negative node (GROUND_INTERNAL = -1 for ground)
    double resistance_nom_;    // original (nominal) resistance value
    double resistance_eff_;    // effective value after temperature/scale adjustment

    double conduct_ = 0.0;     // RESconduct
    double ac_conduct_ = 0.0;  // RESacConduct
    // The values process_temperature() computed (see set_resistance()).
    double temperature_resistance_ = 0.0;
    double temperature_conduct_ = 0.0;
    double temperature_ac_conduct_ = 0.0;

    bool res_given_ = true;    // RESresGiven
    double tc1_ = 0.0;        // temperature coefficient 1 (1/K)
    double tc2_ = 0.0;        // temperature coefficient 2 (1/K^2)
    double tce_ = 0.0;        // exponential temperature coefficient
    bool tc1_given_ = false;
    bool tc2_given_ = false;
    bool tce_given_ = false;
    double scale_ = 1.0;      // instance scale factor
    bool scale_given_ = false;
    double m_ = 1.0;          // multiplier (m instances in parallel)
    double temp_ = 0.0;       // device temperature in K (when temp_given_)
    bool temp_given_ = false;
    double dtemp_ = 0.0;      // delta temperature in K
    bool dtemp_given_ = false;
    double ac_resist_ = 0.0;  // AC resistance (when ac_given_)
    bool ac_given_ = false;
    double width_ = 0.0;
    bool width_given_ = false;
    double length_ = 0.0;
    bool length_given_ = false;
    int noisy_ = 1;              // RESnoisy (RESsetup default 1)
    double eff_noise_area_ = 1.0;  // RESeffNoiseArea
    ResistorModel model_;
    const ResistorModel* temperature_model_ = nullptr;

    MatrixOffset off_pp_ = -1;
    MatrixOffset off_pn_ = -1;
    MatrixOffset off_np_ = -1;
    MatrixOffset off_nn_ = -1;
};

} // namespace neospice
