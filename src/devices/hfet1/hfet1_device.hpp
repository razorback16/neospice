#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB HFETA (HFET1) code.

#include "devices/device.hpp"
#include <span>
#include "devices/hfet1/hfet1_def.hpp"
#include "devices/hfet1/hfet1_shim.hpp"
#include <complex>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace neospice {

struct HFETAModelCard : ModelCardRuntime {
    hfet1::HFETAModel ucb{};   // aggregate UCB model fields

    HFETAModelCard() = default;
    ~HFETAModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    HFETAModelCard(const HFETAModelCard&)            = delete;
    HFETAModelCard& operator=(const HFETAModelCard&) = delete;
};

class HFETADevice : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::hfeta;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double length = 1e-6;
        double width  = 20e-6;
        double m      = 1.0;
        bool length_given = false;
        bool width_given  = false;
        bool m_given      = false;
    };

    static std::unique_ptr<HFETADevice> make(
        std::string name, int32_t n_drain, int32_t n_gate, int32_t n_source,
        const Geom& geom, HFETAModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;
    bool ac_stamp_freq(double omega, std::vector<double>& ax, int32_t nnz,
                       std::vector<std::complex<double>>& ac_rhs) override;

    int32_t state_vars() const override { return 24; }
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

    /// Set initial condition voltages on the underlying UCB instance.
    void set_ic(double vds, bool vds_given, double vgs, bool vgs_given);

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;

private:
    void run_ac_load(UcbAcMatrix& target, double omega);
    explicit HFETADevice(std::string name) : Device(std::move(name)) {}

    mutable hfet1::HFETAInstance inst_{};
    hfet1::HFETAModel* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
