#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB B3SOIPD code
// (ngspice 47 src/spicelib/devices/bsim3soi_pd, BSIMPD 2.2.3).

#include "devices/device.hpp"
#include <span>
#include "devices/bsim3soipd/bsim3soipd_def.hpp"
#include "devices/bsim3soipd/bsim3soipd_shim.hpp"
#include <complex>
#include <deque>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace neospice {

struct B3SOIPDModelCard : ModelCardRuntime {
    bsim3soipd::B3SOIPDModel ucb{};   // aggregate UCB model fields
    std::deque<std::string> string_params;   // text the UCB model points at

    B3SOIPDModelCard() = default;
    ~B3SOIPDModelCard();
    B3SOIPDModelCard(B3SOIPDModelCard&&) noexcept = delete;

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    B3SOIPDModelCard(const B3SOIPDModelCard&)            = delete;
    B3SOIPDModelCard& operator=(const B3SOIPDModelCard&) = delete;
};

class B3SOIPDDevice : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::b3soipd;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double W = 5e-6;
        bool wGiven = false;   // absent W/L take the *set.c defaults
        bool lGiven = false;
        double L = 5e-6;
        double M = 1.0;
        double AD = 0.0;
        double AS = 0.0;
        double PD = 0.0;
        double PS = 0.0;
        double NRD = 0.0;
        double NRS = 0.0;
    };

    /// Terminal value for a fifth, sixth or seventh node the instance line
    /// does not give. ngspice 47 inp2m.c leaves such nodes at -1, and
    /// b3soipdset.c selects floating body, body tie and the internal
    /// temperature node from that.
    static constexpr int32_t ABSENT_NODE = GROUND_INTERNAL - 1;

    /// The terminals after n_e follow the instance line (5th, 6th, 7th); pass
    /// ABSENT_NODE for each the line does not give. ngspice 47 binds them by
    /// position to the instance fields in the order b3soipddef.h declares
    /// them: the 5th is bNodeExt, the 6th tempNodeExt and the 7th pNodeExt,
    /// whatever B3SOIPDnames calls them.
    static std::unique_ptr<B3SOIPDDevice> make(
        std::string name, int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_e,
        int32_t n_5, int32_t n_6, int32_t n_7, const Geom& geom,
        B3SOIPDModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return 25; }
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

    void set_ic(double vds, bool vds_given,
                double vgs, bool vgs_given,
                double vbs, bool vbs_given);
    /// The fourth and fifth values of the ic vector (b3soipdpar.c IC).
    void set_ic_ves_vps(double ves, bool ves_given, double vps, bool vps_given);

private:
    void run_ac_load(UcbAcMatrix& target, double omega);
    explicit B3SOIPDDevice(std::string name) : Device(std::move(name)) {}

    mutable bsim3soipd::B3SOIPDInstance inst_{};
    bsim3soipd::B3SOIPDModel* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    // B3SOIPDconvTest result for the iterate the last load used.
    mutable bool last_conv_converged_ = true;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
