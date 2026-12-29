#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the HICUM level 2 code
// translated from ngspice 47: hicum2setup.c, hicumL2temp.cpp, hicumL2.cpp,
// hicum2conv.c, hicum2getic.c, hicum2acld.c and the parameter routines, plus
// hand ports of hicum2trunc.c, hicum2ask.c, hicum2noise.c and hicum2soachk.c.

#include "devices/device.hpp"
#include <span>
#include "devices/hicum2/hicum2_def.hpp"
#include "devices/hicum2/hicum2_shim.hpp"
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace neospice {

struct HICUM2ModelCard : ModelCardRuntime {
    hicum2::HICUMModel ucb{};   // aggregate UCB model fields
    std::deque<std::string> string_params;  // text of the VERSION parameter

    HICUM2ModelCard() = default;
    ~HICUM2ModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    HICUM2ModelCard(const HICUM2ModelCard&)            = delete;
    HICUM2ModelCard& operator=(const HICUM2ModelCard&) = delete;
};

class HICUM2Device : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::hicum2;
    }
    bool is_nonlinear() const override { return true; }

    /// Build a HICUM instance. @p n_temp is the optional fifth (thermal)
    /// terminal; ngspice 47 INP2Q ties an omitted terminal to ground, which
    /// is what GROUND_INTERNAL gives here. Instance parameters (area, off,
    /// temp, dt, m) are set afterwards through set_instance_param(), as
    /// INPdevParse does.
    static std::unique_ptr<HICUM2Device> make(
        std::string name, int32_t n_coll, int32_t n_base, int32_t n_emit, int32_t n_subs,
        int32_t n_temp, bool temp_terminal_given, HICUM2ModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return HICUMnumStates; }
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

    /// Set the initial condition vector IC=VBE,VCE,VCS (called by the parser).
    void set_ic(double vbe, bool vbe_given, double vce, bool vce_given,
                double vcs, bool vcs_given);

    /// The excess phase node xf carries the diffusion charge in C.
    std::vector<std::pair<int32_t, double>> small_unknowns() const override;

    SoaResult check_soa(const std::vector<double>& solution) const override;

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;

private:
    explicit HICUM2Device(std::string name) : Device(std::move(name)) {}

    mutable hicum2::HICUMInstance inst_{};
    hicum2::HICUMModel* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    mutable bool last_conv_converged_ = true;

    int32_t max_neo_node_ = -1;
    double gmin_ = 1e-12;  // CKTgmin of the last load, for query_param

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
