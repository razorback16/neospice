#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB B2 code.

#include "devices/device.hpp"
#include <span>
#include "devices/bsim2/bsim2_def.hpp"
#include "devices/bsim2/bsim2_shim.hpp"
#include "devices/ucb_ac_matrix.hpp"
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace neospice {

struct BSIM2ModelCard : ModelCardRuntime {
    bsim2::B2Model ucb{};   // aggregate UCB model fields
    // Text that ucb points into: the model name (B2modName).
    std::deque<std::string> string_params;

    BSIM2ModelCard() = default;
    ~BSIM2ModelCard();
    BSIM2ModelCard(BSIM2ModelCard&&) noexcept = delete;

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    BSIM2ModelCard(const BSIM2ModelCard&)            = delete;
    BSIM2ModelCard& operator=(const BSIM2ModelCard&) = delete;
};

class BSIM2Device : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::bsim2;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double W = 5e-6;
        bool wGiven = false;   // absent W/L take the b2set.c defaults
        bool lGiven = false;
        double L = 5e-6;
        double AD = 0.0;
        double AS = 0.0;
        double PD = 0.0;
        double PS = 0.0;
        double NRD = 0.0;
        double NRS = 0.0;
        double M  = 1.0;   // device multiplier
    };

    static std::unique_ptr<BSIM2Device> make(
        std::string name, int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM2ModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return 35; }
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

private:
    explicit BSIM2Device(std::string name) : Device(std::move(name)) {}

    mutable bsim2::B2Instance inst_{};
    bsim2::B2Model* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    // B2convTest result for the iterate the last load used.
    mutable bool last_conv_converged_ = true;
    mutable double sim_temp_ = 300.15;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;

    void run_ac_load(UcbAcMatrix& target, double omega);
};

} // namespace neospice
