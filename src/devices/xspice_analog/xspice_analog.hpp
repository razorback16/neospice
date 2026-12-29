#pragma once
// XSPICE analog code models that run through MIFload (ngspice 47
// xspice/icm/analog and xspice/icm/xtradev), built from a direct A card.
// models.def lists them; each translated model has its own file here.
//
// ngspice 47 loads such an instance with MIFload like any other MIF
// instance: input convergence limiting, the model call, the partials as
// controlled sources and, in AC, the AC gains (mifload.c:176-684). The
// device is an XspiceHybridDevice, so it runs the same MIFsetup/MIFload
// translation (event/mif_analog_load.hpp) on the run's event kernel and
// takes its code model's DEVices[] slot. It adds what only analog models
// use: the AC load at every frequency, MIFtrunc and MIFconvTest.
//
// The instance has no event port, so EVTtermInsert never counts it
// (num_insts, evttermi.c:191-224). The drivers publish the analysis type
// (g_mif_info.circuit.anal_type): the transient (core/transient_events.cpp)
// and the small-signal analyses (event::publish_small_signal) in every
// circuit with a MIF device, the other drivers in circuits with event
// instances. In a circuit without event instances every load outside a
// transient and an AC load is MIF_DC (dcop.c:40, dctrcurv.c:170, acan.c:66),
// which the device publishes itself.
#include "devices/xspice_hybrid/xspice_hybrid.hpp"

#include <complex>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace neospice {
class Circuit;
namespace event {
class Elaboration;
class EventModel;
}  // namespace event
namespace xspice {
struct AInstance;
struct AModel;
}  // namespace xspice

namespace xspice_analog {

// The translations (models.def).
#define XSPICE_ANALOG_MODEL(name, type, factory) std::unique_ptr<event::EventModel> factory();
#define XSPICE_ANALOG_MODEL_MISSING(name, type)
#include "devices/xspice_analog/models.def"
#undef XSPICE_ANALOG_MODEL
#undef XSPICE_ANALOG_MODEL_MISSING

// The translated code model of `spice_model_name` (case-insensitive), or
// null when it is not an analog model or has no translation.
std::unique_ptr<event::EventModel> make_model(std::string_view spice_model_name);
// The device type of any model of models.def, translated or not (case-
// insensitive); NgspiceDeviceType::unknown for another name.
NgspiceDeviceType device_type_for(std::string_view spice_model_name);
// Whether the model is in models.def, and whether it has a translation.
bool is_analog_model(std::string_view spice_model_name);
bool has_translation(std::string_view spice_model_name);

}  // namespace xspice_analog

class XspiceAnalogModelDevice : public XspiceHybridDevice {
public:
    struct Owned;

    // MIF_INP2A's MIFinit_inst (mif_inp2.c:577-690) for one A card of an
    // analog code model, and the device that loads it. `model` has its
    // parameter defaults applied (MIFsetup, mifsetup.c:138-218). The
    // connections' nodes come from `analog_node` in connection/port order
    // (INPtermInsert, mif_inp2.c:913-1000). `ckt` holds the devices built
    // so far: the model and instance load order follow from the earlier
    // devices of the same code model (CKTmodCrt head insertion: models in
    // reverse order of first use, instances in reverse card order). Null
    // when `model.type` is not an analog code model with a translation.
    static std::unique_ptr<XspiceAnalogModelDevice> create(
        const Circuit& ckt, std::string device_name, std::string mif_name,
        const xspice::AInstance& a, const xspice::AModel& model,
        std::shared_ptr<event::Elaboration> elaboration,
        const std::function<int32_t(const std::string&)>& analog_node);

    // The .model name the instance uses (lowercase).
    const std::string& model_key() const { return model_key_; }

    // CKTfndBranch of each %vnam input (mifsetup.c:368-377), then the
    // hybrid's load roles.
    void declare_internal_nodes(Circuit& ckt) override;
    void evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                  std::span<double> rhs) override;
    // CKTacLoad calls MIFload at every frequency (cktacld.c, mifload.c), so
    // the whole AC load is in ac_stamp_freq and ac_stamp adds nothing.
    void ac_stamp(const std::vector<double>&, NumericMatrix&, NumericMatrix&) override {}
    bool ac_stamp_freq(double omega, std::vector<double>& ax, int32_t nnz,
                       std::vector<std::complex<double>>& ac_rhs) override;

    // MIFnoise (mifnoise.c): the reserved noise parameters and the sources of
    // cm_noise_add_source. Runs in the noise analysis, after the drivers have
    // published the small-signal analysis type.
    std::vector<NoiseSource> noise_sources(double freq,
                                           const std::vector<double>& dc_solution) const override;

    // MIFtrunc (miftrunc.c): the integrals of cm_analog_integrate.
    bool has_trunc() const override { return true; }
    double compute_trunc(const IntegratorCtx& ctx, const SimOptions& opts) const override;
    bool code_model_conv_test(double reltol, double abstol, bool test) override {
        return adapter().conv_test(reltol, abstol, test);
    }
    void code_model_restart() override { adapter().restart(); }
    void reset() override { adapter().restart(); }

    // The branch of the voltage output (<name>#branch_<conn>_<port>), which
    // the result columns of an analog-only circuit name i(<name>) as ngspice
    // 47's raw file does; -1 when the output is a current. The current-input
    // branches (<name>#ibranch_<conn>_<port>) have no i(<name>) column.
    int32_t branch_index() const override;

private:
    XspiceAnalogModelDevice(std::string name, std::shared_ptr<Owned> owned,
                            std::vector<std::vector<event::MifAnalogPort>> ports,
                            NgspiceDeviceType type, std::string model_key);
    // Kept alive through set_keep_alive, which outlives the adapter.
    Owned* owned_ = nullptr;
    std::string model_key_;
};

}  // namespace neospice
