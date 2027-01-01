#pragma once
#include "devices/model_card_runtime.hpp"
// Adapter bridging the neospice Device interface to the UCB JFET2 code.

#include "devices/device.hpp"
#include <span>
#include "devices/jfet2/jfet2_def.hpp"
#include "devices/jfet2/jfet2_shim.hpp"
#include <complex>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace neospice {

struct JFET2ModelCard : ModelCardRuntime {
    jfet2::JFET2Model ucb{};   // aggregate UCB model fields

    JFET2ModelCard() = default;
    ~JFET2ModelCard();

    // Non-copyable / non-movable: UCB model is threaded with raw
    // pointers; copying would alias them.
    JFET2ModelCard(const JFET2ModelCard&)            = delete;
    JFET2ModelCard& operator=(const JFET2ModelCard&) = delete;
};

class JFET2Device : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::jfet2;
    }
    bool is_nonlinear() const override { return true; }
    struct Geom {
        double area = 1.0;
        double m = 1.0;
        bool area_given = false;
        bool m_given = false;
    };

    static std::unique_ptr<JFET2Device> make(
        std::string name, int32_t n_drain, int32_t n_gate, int32_t n_source,
        const Geom& geom, JFET2ModelCard& shared_card);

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

    int32_t state_vars() const override { return 18; }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override;
    double compute_trunc(const IntegratorCtx& ctx,
                         const SimOptions& opts) const override;
    bool device_converged() const override;
    // CKTnoncon increments of the last load (*load.c), for the event trace.
    int last_load_noncon() const override { return last_noncon_; }
    std::optional<double> query_param(const std::string& name) const override;
    /// ngspice 47 JFET2param through JFET2pTable (TEMP, DTEMP, OFF, ...).
    bool set_instance_param(std::string_view key, double value) override;
    bool restart() override {
        last_noncon_ = 0;
        return true;
    }
    void reset_temp() override {
        temp_done_ = false;
        model_->neoTempStale = true;
    }

    /// Set initial condition voltages on the underlying UCB instance.
    void set_ic(double vds, bool vds_given, double vgs, bool vgs_given);

    std::vector<NoiseSource> noise_sources(
        double freq, const std::vector<double>& dc_solution) const override;
    std::span<const char* const> noise_generator_names() const override {
        static constexpr const char* kNames[] = {"_rd", "_rs", "_id", "_1overf"};
        return kNames;
    }

private:
    void run_ac_load(UcbAcMatrix& target, double omega);
    explicit JFET2Device(std::string name) : Device(std::move(name)) {}

    mutable jfet2::JFET2Instance inst_{};
    jfet2::JFET2Model* model_ = nullptr;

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
