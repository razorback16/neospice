#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB SOI3 (STAG) code.

#include "devices/device.hpp"
#include <span>
#include "devices/soi3/soi3_def.hpp"
#include "devices/soi3/soi3_shim.hpp"
#include <complex>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace neospice {

struct SOI3ModelCard : ModelCardRuntime {
    soi3::SOI3Model ucb{};   // aggregate UCB model fields
    std::string name_storage; // ucb.SOI3modName points here

    SOI3ModelCard() = default;
    ~SOI3ModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    SOI3ModelCard(const SOI3ModelCard&)            = delete;
    SOI3ModelCard& operator=(const SOI3ModelCard&) = delete;
};

class SOI3Device : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::soi3;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double L = 0.0;
        double W = 0.0;
        double M = 1.0;
        bool lGiven = false;
        bool wGiven = false;
        bool mGiven = false;
    };

    /// Nodes in the order of SOI3names: drain, front gate, source, back gate,
    /// body, thermal (tout).
    static std::unique_ptr<SOI3Device> make(
        std::string name, int32_t n_d, int32_t n_gf, int32_t n_s, int32_t n_gb,
        int32_t n_b, int32_t n_t, const Geom& geom, SOI3ModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return 64; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    bool device_converged(const std::vector<double>& solution) const override;
    /// The current of the zero-voltage source that grounds the thermal node of
    /// an instance with RT = 0 (the "m1#branch" vector of 47); -1 otherwise.
    int32_t branch_index() const override {
        return inst_.SOI3branch > 0 ? inst_.SOI3branch - 1 : -1;
    }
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

    /// IC=vds,vgfs,vgbs,vbs: the first one to four values.
    void set_ic(const std::vector<double>& values);

private:
    void run_ac_load(UcbAcMatrix& target, double omega);
    explicit SOI3Device(std::string name) : Device(std::move(name)) {}

    mutable soi3::SOI3Instance inst_{};
    soi3::SOI3Model* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    double conv_reltol_ = 1e-3;
    double conv_abstol_ = 1e-12;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
