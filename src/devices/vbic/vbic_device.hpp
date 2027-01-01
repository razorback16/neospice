#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB VBIC code
// translated from ngspice 47 (vbicsetup.c, vbictemp.c, vbicload.c) plus
// hand ports of vbicacld.c, vbicconv.c, vbictrunc.c, vbicask.c and
// vbicnoise.c.

#include "devices/device.hpp"
#include <span>
#include "devices/vbic/vbic_def.hpp"
#include "devices/vbic/vbic_shim.hpp"
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace neospice {

struct VBICModelCard : ModelCardRuntime {
    vbic::VBICModel ucb{};   // aggregate UCB model fields

    VBICModelCard() = default;
    ~VBICModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    VBICModelCard(const VBICModelCard&)            = delete;
    VBICModelCard& operator=(const VBICModelCard&) = delete;
};

class VBICDevice : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::vbic;
    }
    bool is_nonlinear() const override { return true; }

    /// Build a VBIC instance. @p n_temp is the optional fifth (thermal)
    /// terminal; ngspice 47 INP2Q ties an omitted terminal to ground, which
    /// is what GROUND_INTERNAL gives here. Instance parameters (area, off,
    /// icvbe, icvce, temp, dtemp, m) are set afterwards through
    /// set_instance_param(), as INPdevParse does.
    static std::unique_ptr<VBICDevice> make(
        std::string name, int32_t n_coll, int32_t n_base, int32_t n_emit, int32_t n_subs,
        int32_t n_temp, bool temp_terminal_given, VBICModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return VBICnumStates; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    std::optional<double> query_param(const std::string& name) const override;
    bool set_instance_param(std::string_view key, double value) override;
    /// With both TEMP and DTEMP on the card, VBICtemp adds DTEMP again each
    /// time it runs, as in ngspice 47.
    bool restart() override {
        last_noncon_ = 0;
        last_conv_converged_ = true;
        return !(inst_.VBICtempGiven && inst_.VBICdtempGiven);
    }
    void reset_temp() override {
        temp_done_ = false;
        model_->neoTempStale = true;
    }

    /// neospice diagnostic (not an ngspice query keyword): the stored
    /// junction voltage "vbei", "vbci" or "vbcx" from state0.
    std::optional<double> junction_state(std::string_view key) const;

    /// Set initial condition voltages (called by parser when ic=VBE,VCE is present).
    void set_ic(double vbe, bool vbe_given, double vce, bool vce_given);

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;

private:
    explicit VBICDevice(std::string name) : Device(std::move(name)) {}

    bool conv_test(const double* rhs_old, int rhs_old_size, const SimOptions& opts) const;

    mutable vbic::VBICInstance inst_{};
    vbic::VBICModel* model_ = nullptr;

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

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
