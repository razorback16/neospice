#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB DIO code.

#include "devices/device.hpp"
#include <span>
#include "devices/dio/dio_def.hpp"
#include "devices/dio/dio_shim.hpp"
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace neospice {

struct DIOModelCard : ModelCardRuntime {
    dio::DIOModel ucb{};   // aggregate UCB model fields

    // Storage for DIOmodName, which the ngspice 47 setup warnings print.
    std::string name;

    DIOModelCard() = default;
    ~DIOModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    DIOModelCard(const DIOModelCard&)            = delete;
    DIOModelCard& operator=(const DIOModelCard&) = delete;
};

class DIODevice : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::dio;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        // ngspice 47 diosetup.c distinguishes given from default values: an
        // explicit AREA=1 or PJ=0 overrides the model's AREA/PJ, and W/L
        // change the area/perimeter defaults. Track "given" explicitly.
        double area = 1.0;
        double pj = 0.0;
        double w = 0.0;
        double l = 0.0;
        double m = 1.0;
        bool area_given = false;
        bool pj_given = false;
        bool w_given = false;
        bool l_given = false;
        bool m_given = false;
        // Level 3 metal/poly capacitor geometry (ngspice 47 DIO_LM..DIO_WP).
        double lm = 0.0, lp = 0.0, wm = 0.0, wp = 0.0;
        bool lm_given = false, lp_given = false, wm_given = false, wp_given = false;
        bool off = false;            // OFF: junction starts off (MODEINITJCT/INITFIX)
        bool thermal = false;        // THERMAL: self-heating with a tj node and RTH0
        std::optional<double> temp;  // Instance temperature in degrees Celsius.
        std::optional<double> dtemp; // Offset from circuit/model temperature.
    };

    static std::unique_ptr<DIODevice> make(
        std::string name, int32_t n_pos, int32_t n_neg,
        const Geom& geom, DIOModelCard& shared_card,
        std::optional<int32_t> n_tj = std::nullopt);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    bool approximate_jacobian() const override { return self_heating(); }
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    // The first load may run the temperature routine, which changes the model.
    int parallel_load_cost() const override { return temp_done_ ? 80 : -1; }
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return DIOnumStates; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    std::optional<double> query_param(const std::string& name) const override;
    bool set_instance_param(std::string_view key, double value) override;
    bool restart() override {
        last_noncon_ = 0;
        last_conv_converged_ = true;
        return true;
    }
    void reset_temp() override {
        temp_done_ = false;
        model_->neoTempStale = true;
    }

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::span<const char* const> noise_generator_names() const override {
        static constexpr const char* kNames[] = {"_rs", "_id", "_1overf", "_rsw", "_idsw", "_1overfsw"};
        return kNames;
    }

    void set_ic(double vd, bool vd_given);

private:
    explicit DIODevice(std::string name) : Device(std::move(name)) {}

    mutable dio::DIOInstance inst_{};
    dio::DIOModel* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    mutable bool last_conv_converged_ = true;

    bool self_heating() const {
        return inst_.DIOtempNode > 0 && inst_.DIOthermal && model_->DIOrth0Given;
    }

    struct ThermalDerivatives {
        double vrs = 0.0, vrssw = 0.0;            // voltages of RS and RSW
        double dIrs_dT = 0.0, dIrssw_dT = 0.0;    // currents of RS and RSW
        double dIdio_dT = 0.0, dIdioSw_dT = 0.0;  // junction currents
    };
    ThermalDerivatives thermal_derivatives(NumericMatrix& unused);

    bool conv_test(const double* rhs_old, int rhs_old_size, const SimOptions& opts) const;

    DIOModelCard* card_ = nullptr;
    bool instance_temp_given_ = false;
    bool instance_dtemp_given_ = false;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
