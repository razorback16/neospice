#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB BSIM4 code
// (ngspice 47 src/spicelib/devices/bsim4, BSIM4.8.3).

#include "devices/device.hpp"
#include <span>
#include "devices/bsim4/bsim4_def.hpp"
#include "devices/bsim4/bsim4_shim.hpp"
#include "devices/ucb_ac_matrix.hpp"
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace neospice {

struct BSIM4ModelCard : ModelCardRuntime {
    bsim4::BSIM4Model ucb{};   // aggregate UCB model fields
    // Storage for the VERSION text (b4mpar.c keeps the pointer, b4set.c and
    // b4check.c compare it).
    std::deque<std::string> string_params;

    BSIM4ModelCard() = default;
    ~BSIM4ModelCard();
    BSIM4ModelCard(BSIM4ModelCard&&) noexcept = delete;

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    BSIM4ModelCard(const BSIM4ModelCard&)            = delete;
    BSIM4ModelCard& operator=(const BSIM4ModelCard&) = delete;
};

class BSIM4Device : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override { return NgspiceDeviceType::bsim4; }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double W = 1e-6;
        bool wGiven = false;   // absent W/L take the *set.c defaults
        bool lGiven = false;
        double L = 1e-7;
        double NF = 1.0;
        double AD = 0.0;
        double AS = 0.0;
        double PD = 0.0;
        double PS = 0.0;
        double NRD = 0.0;
        double NRS = 0.0;
        double SA = 0.0;
        double SB = 0.0;
        double SD = 0.0;
        double M  = 1.0;   // device multiplier (parallel fingers count)
    };

    static std::unique_ptr<BSIM4Device> make(
        std::string name, int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM4ModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    // The first load may run the temperature routine, which changes the model.
    int parallel_load_cost() const override { return temp_done_ ? 1000 : -1; }
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;
    bool ac_stamp_freq(double omega, std::vector<double>& ax, int32_t nnz,
                       std::vector<std::complex<double>>& ac_rhs) override;

    int32_t state_vars() const override { return 29; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    std::optional<double> query_param(const std::string& name) const override;
    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::vector<CorrelatedNoiseSource> correlated_noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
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
    SoaResult check_soa(const std::vector<double>& solution) const override;

    /// Set initial condition voltages on the underlying UCB instance.
    /// Called by the parser after make() when ic=VDS,VGS,VBS is present.
    void set_ic(double vds, bool vds_given,
                double vgs, bool vgs_given,
                double vbs, bool vbs_given);

private:
    explicit BSIM4Device(std::string name) : Device(std::move(name)) {}

    mutable bsim4::BSIM4Instance inst_{};
    bsim4::BSIM4Model* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    // BSIM4convTest result for the iterate the last load used.
    mutable bool last_conv_converged_ = true;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;

    void run_ac_load(UcbAcMatrix& target, double omega);
};

} // namespace neospice
