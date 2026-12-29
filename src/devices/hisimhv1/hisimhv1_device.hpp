#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB HSMHV code.

#include "devices/device.hpp"
#include <span>
#include "devices/hisimhv1/hisimhv1_def.hpp"
#include "devices/hisimhv1/hisimhv1_shim.hpp"
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace neospice {

struct HSMHV1ModelCard : ModelCardRuntime {
    hisimhv1::HSMHV1Model ucb{};   // aggregate UCB model fields

    HSMHV1ModelCard() = default;
    ~HSMHV1ModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    HSMHV1ModelCard(const HSMHV1ModelCard&)            = delete;
    HSMHV1ModelCard& operator=(const HSMHV1ModelCard&) = delete;
};

class HSMHV1Device : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::hsmhv;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double W = 1e-6;
        bool wGiven = false;   // absent W/L take the *set.c defaults
        bool lGiven = false;
        double L = 1e-7;
        double M = 1.0;
        double AD = 0.0;
        double AS = 0.0;
        double PD = 0.0;
        double PS = 0.0;
        double NRD = 0.0;
        double NRS = 0.0;
        double NF = 1.0;
    };

    static std::unique_ptr<HSMHV1Device> make(
        std::string name, int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b, int32_t n_sub, int32_t n_temp,
        const Geom& geom, HSMHV1ModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    // HSMHVnumStates, or HSMHVnumStatesNqs with the NQS charge states (setup).
    int32_t state_vars() const override { return model_ && model_->HSMHV_conqs ? 36 : 31; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    std::optional<double> query_param(const std::string& name) const override;
    bool set_instance_param(std::string_view key, double value) override;
    void reset_temp() override {
        temp_done_ = false;
        model_->neoTempStale = true;
    }

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;

    /// Set initial condition voltages on the underlying UCB instance.
    void set_ic(double vds, bool vds_given,
                double vgs, bool vgs_given,
                double vbs, bool vbs_given);

private:
    explicit HSMHV1Device(std::string name) : Device(std::move(name)) {}

    mutable hisimhv1::HSMHV1Instance inst_{};
    hisimhv1::HSMHV1Model* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    // HSMHVconvTest result for the iterate the last load used.
    mutable bool last_conv_converged_ = true;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
