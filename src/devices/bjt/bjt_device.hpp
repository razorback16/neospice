#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB BJT code.

#include "devices/device.hpp"
#include <span>
#include "devices/bjt/bjt_def.hpp"
#include "devices/bjt/bjt_shim.hpp"
#include <complex>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace neospice {

struct BJTModelCard : ModelCardRuntime {
    bjt::BJTModel ucb{};   // aggregate UCB model fields

    BJTModelCard() = default;
    ~BJTModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    BJTModelCard(const BJTModelCard&)            = delete;
    BJTModelCard& operator=(const BJTModelCard&) = delete;
};

class BJTDevice : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::bjt;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double area = 1.0;
        double areab = 1.0;  // defaults to area if not given
        double areac = 1.0;  // defaults to area if not given
        double m = 1.0;
        bool area_given = false;
        bool areab_given = false;
        bool areac_given = false;
        bool m_given = false;
        bool off = false; // Zero junction bias during operating-point initialization.
    };

    static std::unique_ptr<BJTDevice> make(
        std::string name, int32_t n_col, int32_t n_base, int32_t n_emit, int32_t n_subst,
        const Geom& geom, BJTModelCard& shared_card);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void set_uic_initial_conditions(double* rhs) override;
    void assign_offsets(const SparsityPattern& pattern) override;
    // The first load may run the temperature routine, which changes the model.
    int parallel_load_cost() const override { return temp_done_ ? 150 : -1; }
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    int32_t state_vars() const override { return BJTnumStates; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    std::optional<double> query_param(const std::string& name) const override;
    bool set_instance_param(std::string_view key, double value) override;
    bool ac_stamp_freq(double omega, std::vector<double>& ax, int32_t nnz,
                       std::vector<std::complex<double>>& ac_rhs) override;
    bool restart() override {
        last_noncon_ = 0;
        last_conv_converged_ = true;
        return true;
    }
    void reset_temp() override {
        temp_done_ = false;
        model_->neoTempStale = true;
    }

    /// Set initial condition voltages on the underlying UCB instance.
    /// Called by the parser after make() when ic=VBE,VCE is present.
    void set_ic(double vbe, bool vbe_given, double vce, bool vce_given);

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::span<const char* const> noise_generator_names() const override {
        static constexpr const char* kNames[] = {"_rc", "_rb", "_re", "_ic", "_ib", "_1overf"};
        return kNames;
    }
    SoaResult check_soa(const std::vector<double>& solution) const override;

private:
    explicit BJTDevice(std::string name) : Device(std::move(name)) {}

    mutable bjt::BJTInstance inst_{};
    bjt::BJTModel* model_ = nullptr;

    std::vector<std::pair<int,int>> journal_;

    double* state0_ = nullptr;
    double* state1_ = nullptr;
    double* state2_ = nullptr;
    double* state3_ = nullptr;
    int32_t state_base_ = -1;

    mutable bool temp_done_ = false;
    mutable int last_noncon_ = 0;
    mutable bool last_conv_converged_ = true;

    bool conv_test(const double* rhs_old, int rhs_old_size, const SimOptions& opts) const;

    int32_t max_neo_node_ = -1;

    std::vector<double> ghost_voltages_;
    std::vector<double> ghost_rhs_;
};

} // namespace neospice
