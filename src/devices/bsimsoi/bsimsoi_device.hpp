#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB B4SOI code.

#include "devices/device.hpp"
#include <span>
#include "devices/bsimsoi/bsimsoi_def.hpp"
#include "devices/bsimsoi/bsimsoi_shim.hpp"
#include <complex>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace neospice {

struct B4SOIModelCard : ModelCardRuntime {
    bsimsoi::B4SOIModel ucb{};   // aggregate UCB model fields

    B4SOIModelCard() = default;
    ~B4SOIModelCard();
    B4SOIModelCard(B4SOIModelCard&&) noexcept = delete;

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    B4SOIModelCard(const B4SOIModelCard&)            = delete;
    B4SOIModelCard& operator=(const B4SOIModelCard&) = delete;
};

class B4SOIDevice : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::b4soi;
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
        double SA = 0.0;
        double SB = 0.0;
        double SD = 0.0;
        double NF = 1.0;
    };

    /// Terminal value for a p, b or temperature node the instance line does
    /// not give. ngspice 47 inp2m.c leaves such nodes at -1, and
    /// b4soiset.c:2262-2362 selects floating body, body tie and the internal
    /// temperature node from that.
    static constexpr int32_t ABSENT_NODE = GROUND_INTERNAL - 1;

    /// Nodes after n_e follow the instance line (5th, 6th, 7th terminal);
    /// pass ABSENT_NODE for each terminal the line does not give.
    static std::unique_ptr<B4SOIDevice> make(
        std::string name, int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_e, int32_t n_p, int32_t n_b,
        int32_t n_t, const Geom& geom, B4SOIModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    // The first load may run the temperature routine, which changes the model.
    // A debug instance assigns its internal values to extra nodes.
    int parallel_load_cost() const override {
        if (!temp_done_) return -1;
        return inst_.B4SOIdebugMod != 0 ? 0 : 1500;
    }
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return 38; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    SoaResult check_soa(const std::vector<double>& solution) const override;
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

private:
    void run_ac_load(UcbAcMatrix& target, double omega);
    explicit B4SOIDevice(std::string name) : Device(std::move(name)) {}

    mutable bsimsoi::B4SOIInstance inst_{};
    bsimsoi::B4SOIModel* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    // B4SOIconvTest result for the iterate the last load used.
    mutable bool last_conv_converged_ = true;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
