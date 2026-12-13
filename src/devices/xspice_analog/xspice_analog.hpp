#pragma once
// XSPICE analog code models that run through MIFload (ngspice 47
// xspice/icm/analog: gain, summer), built from a direct A card.
//
// ngspice 47 loads such an instance with MIFload like any other MIF
// instance: input convergence limiting, the model call, the partials as
// controlled sources and, in AC, the AC gains (mifload.c:176-684). The
// device is an XspiceHybridDevice, so it runs the same MIFsetup/MIFload
// translation (event/mif_analog_load.hpp) on the run's event kernel and
// takes its code model's DEVices[] slot (gain 56, summer 68: the order of
// xspice/icm/analog/modpath.lst after spice2poly.cm's 52).
//
// The instance has no event port, so EVTtermInsert never counts it
// (num_insts, evttermi.c:191-224). In a circuit with event instances the
// event drivers publish the analysis type (g_mif_info.circuit.anal_type)
// through the kernel as dcop.c and dctran.c do. In a circuit without event
// instances no event driver runs; the device publishes it from the analysis
// itself: MIF_DC for every DC mode (dcop.c:40, dctran.c:174, dctrcurv.c:170,
// acan.c:66), MIF_TRAN in MODETRAN (dctran.c:275), MIF_AC for the AC load
// (acan.c:215, noisean.c:342).
#include "devices/xspice_hybrid/xspice_hybrid.hpp"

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

// The translations (gain.cpp, summer.cpp).
std::unique_ptr<event::EventModel> make_gain();
std::unique_ptr<event::EventModel> make_summer();

// The translated code model of `spice_model_name` (case-insensitive), or
// null when it is not one of these analog models.
std::unique_ptr<event::EventModel> make_model(std::string_view spice_model_name);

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
    void ac_stamp(const std::vector<double>& voltages, NumericMatrix& G,
                  NumericMatrix& C) override;

    // The branch of the voltage output (<name>#branch_<conn>_<port>), which
    // the result columns of an analog-only circuit name i(<name>) as ngspice
    // 47's raw file does; -1 when the output is a current. The current-input
    // branches (<name>#ibranch_<conn>_<port>) have no i(<name>) column.
    int32_t branch_index() const override;

private:
    XspiceAnalogModelDevice(std::string name, std::shared_ptr<Owned> owned,
                            std::vector<std::vector<event::MifAnalogPort>> ports,
                            NgspiceDeviceType type, std::string model_key);
    // No event instance: no event driver publishes the analysis type.
    bool publishes_analysis() const;

    // Kept alive through set_keep_alive, which outlives the adapter.
    Owned* owned_ = nullptr;
    std::string model_key_;
};

}  // namespace neospice
