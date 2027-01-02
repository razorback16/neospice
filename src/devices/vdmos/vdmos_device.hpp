#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB VDMOS code.

#include "devices/device.hpp"
#include <span>
#include "devices/vdmos/vdmos_def.hpp"
#include "devices/vdmos/vdmos_shim.hpp"
#include <complex>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace neospice {

struct VDMOSModelCard : ModelCardRuntime {
    vdmos::VDMOSModel ucb{};   // aggregate UCB model fields

    VDMOSModelCard() = default;
    ~VDMOSModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    VDMOSModelCard(const VDMOSModelCard&)            = delete;
    VDMOSModelCard& operator=(const VDMOSModelCard&) = delete;
};

class VDMOSDevice : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::vdmos;
    }
    struct Geom {
        double M = 1.0;
    };

    static std::unique_ptr<VDMOSDevice> make(
        std::string name, int32_t n_d, int32_t n_g, int32_t n_s,
        std::optional<int32_t> n_tj, std::optional<int32_t> n_tc,
        const Geom& geom, VDMOSModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    bool approximate_jacobian() const override { return self_heating(); }
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    // The first load may run the temperature routine, which changes the model.
    int parallel_load_cost() const override { return temp_done_ ? 250 : -1; }
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return VDMOSnumStates; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    bool device_converged(const std::vector<double>& solution) const override;
    std::optional<double> query_param(const std::string& name) const override;
    bool set_instance_param(std::string_view key, double value) override;
    bool restart() override {
        last_noncon_ = 0;
        last_diode_converged_ = true;
        return true;
    }
    void reset_temp() override {
        temp_done_ = false;
        model_->neoTempStale = true;
    }

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::span<const char* const> noise_generator_names() const override {
        static constexpr const char* kNames[] = {"_rd", "_rs", "_id", "_1overf"};
        return kNames;
    }

private:
    bool self_heating() const {
        return inst_.VDMOSthermal && model_->VDMOSrthjcGiven;
    }
    void compute_thermal_derivatives(const std::vector<double>& voltages,
                                     const NumericMatrix& pattern);
    void run_ac_load(UcbAcMatrix& target, double omega);
    explicit VDMOSDevice(std::string name) : Device(std::move(name)) {}

    mutable vdmos::VDMOSInstance inst_{};
    vdmos::VDMOSModel* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    bool diode_conv_test(double deldelTemp) const;
    bool last_diode_converged_ = true;
    double last_reltol_ = 1e-3;
    double last_abstol_ = 1e-12;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
    std::vector<int32_t> ghost_nodes_;
    void bind_ghost_nodes(int n_ghost);
};

} // namespace neospice
