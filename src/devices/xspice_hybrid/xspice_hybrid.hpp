#pragma once
// XspiceHybridDevice: the analog side of a hybrid XSPICE A instance (an
// instance with analog and event connections, such as adc_bridge,
// dac_bridge and bidi_bridge) as an ordinary neospice Device. It owns the
// MIFsetup/MIFload adapter (event/mif_analog_load.hpp) of one MifInstance
// registered in the run's EventKernel; the instance's event side runs in the
// kernel.
//
// Load order: the device takes the DEVices[] slot of its code model
// (Circuit::rebuild_device_load_order). Within the type, instances keep the
// ngspice model/instance order given through set_ngspice_setup_order.
//
// The MIFload pieces that act once per code-model type or once per CKTload
// (see event/mif_analog_load.hpp) are decided from the load order in
// declare_internal_nodes: the first device of its type is the type leader,
// the last hybrid in the load order the pass trailer.
//
// The circuit driver publishes the analysis type and the other g_mif_info
// fields through the kernel (EventKernel::mif()); the mode, time and
// previous steps come from tls_integrator_ctx, the temperature from its
// options.
#include "devices/device.hpp"
#include "event/mif_analog_load.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace neospice {

class XspiceHybridDevice : public Device {
public:
    // The device type of a hybrid code model by SPICE model name, or
    // NgspiceDeviceType::unknown when the model is not a hybrid with a slot.
    static NgspiceDeviceType device_type_for(std::string_view spice_model_name);

    // `inst` must already be registered in `kernel` (EVTtermInsert) and must
    // outlive the device; so must `conv_limit` when not null.
    XspiceHybridDevice(std::string name, event::EventKernel& kernel, event::MifInstance& inst,
                       std::vector<std::vector<event::MifAnalogPort>> ports,
                       NgspiceDeviceType type, const event::EnhConvLimit* conv_limit = nullptr);

    NgspiceDeviceType ngspice_device_type() const override { return type_; }
    std::string device_type() const override { return "A"; }
    bool is_xspice_a_device() const override { return true; }
    bool is_nonlinear() const override { return true; }

    std::vector<int32_t> external_nodes() const override { return adapter_.analog_nodes(); }
    void declare_internal_nodes(Circuit& ckt) override;

    int32_t extra_vars() const override { return adapter_.num_branches(); }
    void assign_branch_index(int32_t& next) override;
    int32_t branch_index() const override {
        return adapter_.branches().empty() ? -1 : adapter_.branches().front();
    }
    // The ngspice 47 vector name of each created branch, parallel to
    // adapter().branches(): <name>#branch_<conn>_<port> or
    // <name>#ibranch_<conn>_<port> (mifsetup.c:301-358).
    std::vector<std::string> branch_vector_names() const;
    // One current vector per created branch: branch_vector_names().
    std::vector<std::string> output_currents() const override;

    void stamp_pattern(SparsityBuilder& builder) const override { adapter_.stamp_pattern(builder); }
    void assign_offsets(const SparsityPattern& pattern) override { adapter_.assign_offsets(pattern); }
    void evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                  std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages, NumericMatrix& G,
                  NumericMatrix& C) override;

    int32_t state_vars() const override { return adapter_.num_states(); }
    void set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) override {
        adapter_.bind_states(s0, s1, s2, s3, base);
    }
    void append_non_numeric_states(std::vector<int32_t>& out, int32_t base) const override {
        adapter_.non_numeric_states(out, base);
    }
    bool has_trunc() const override { return false; }
    // CKTnoncon from MIFload's input limiting and cm_analog_not_converged.
    bool device_converged() const override { return adapter_.noncon() == 0; }

    event::MifAnalogLoad& adapter() { return adapter_; }
    const event::MifAnalogLoad& adapter() const { return adapter_; }
    bool type_leader() const { return type_leader_; }
    bool pass_trailer() const { return pass_trailer_; }
    void set_load_roles(bool type_leader, bool pass_trailer) {
        type_leader_ = type_leader;
        pass_trailer_ = pass_trailer;
    }

    // The LoadInputs evaluate() builds from tls_integrator_ctx.
    event::MifAnalogLoad::LoadInputs load_inputs() const;

    // Keeps the owner of the kernel and the MifInstance (event/elaborate.hpp)
    // alive until the adapter is gone; declared before it, so released after.
    void set_keep_alive(std::shared_ptr<const void> owner) { keep_alive_ = std::move(owner); }

private:
    std::shared_ptr<const void> keep_alive_;
    NgspiceDeviceType type_;
    event::MifAnalogLoad adapter_;
    bool type_leader_ = true;
    bool pass_trailer_ = true;
};

}  // namespace neospice
