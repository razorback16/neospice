// The SPICE adapter of hybrid XSPICE code models. The MIFload translation is
// in event/mif_analog_load.cpp (ngspice 47 src/xspice/mif/mifload.c).
#include "devices/xspice_hybrid/xspice_hybrid.hpp"

#include "core/circuit.hpp"  // tls_integrator_ctx, Circuit

#include <cctype>
#include <cmath>
#include <string>

namespace neospice {

NgspiceDeviceType XspiceHybridDevice::device_type_for(std::string_view spice_model_name) {
    std::string name(spice_model_name);
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name == "adc_bridge") return NgspiceDeviceType::xspice_adc_bridge;
    if (name == "dac_bridge") return NgspiceDeviceType::xspice_dac_bridge;
    if (name == "bidi_bridge") return NgspiceDeviceType::xspice_bidi_bridge;
    return NgspiceDeviceType::unknown;
}

XspiceHybridDevice::XspiceHybridDevice(std::string name, event::EventKernel& kernel,
                                       event::MifInstance& inst,
                                       std::vector<std::vector<event::MifAnalogPort>> ports,
                                       NgspiceDeviceType type,
                                       const event::EnhConvLimit* conv_limit)
    : Device(std::move(name)), type_(type), adapter_(kernel, inst, std::move(ports), conv_limit) {}

// The type leader is the first device of its ngspice type in the load
// order; the pass trailer is the last hybrid (see the header).
void XspiceHybridDevice::declare_internal_nodes(Circuit& ckt) {
    const std::vector<Device*>& order = ckt.device_load_order();
    const Device* prev = nullptr;
    const Device* last_hybrid = nullptr;
    bool found = false;
    for (const Device* dev : order) {
        if (dev == this) {
            found = true;
            type_leader_ = (prev == nullptr || prev->ngspice_device_type() != type_);
        }
        if (dynamic_cast<const XspiceHybridDevice*>(dev)) last_hybrid = dev;
        prev = dev;
    }
    if (found) pass_trailer_ = (last_hybrid == this);
}

void XspiceHybridDevice::assign_branch_index(int32_t& next) {
    if (adapter_.branches().empty() && adapter_.num_branches() > 0) adapter_.assign_branches(next);
}

std::vector<std::string> XspiceHybridDevice::output_currents() const {
    return std::vector<std::string>(adapter_.branches().size(), "I(" + name_ + ")");
}

event::MifAnalogLoad::LoadInputs XspiceHybridDevice::load_inputs() const {
    event::MifAnalogLoad::LoadInputs in;
    if (const IntegratorCtx* ctx = tls_integrator_ctx) {
        in.mode = ctx->mode;
        in.time = ctx->current_time;
        for (int i = 0; i < 7; ++i) in.delta_old[i] = ctx->delta_old[i];
        in.omega = 2.0 * M_PI * ctx->ac_freq;  // CKTomega; ac_freq is in hertz
        if (ctx->options) in.temp = ctx->options->temp;
    }
    in.type_leader = type_leader_;
    in.pass_trailer = pass_trailer_;
    return in;
}

void XspiceHybridDevice::evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                                  std::span<double> rhs) {
    adapter_.load(load_inputs(), std::span<const double>(voltages.data(), voltages.size()), mat,
                  rhs);
}

// MIFload with the AC analysis type stamps the AC gains and the +-1 KCL/KVL
// entries; it runs only when the driver has set the AC analysis type in the
// kernel. Small-signal analyses of event circuits are refused until phase 6,
// so the imaginary parts are not used.
void XspiceHybridDevice::ac_stamp(const std::vector<double>& voltages, NumericMatrix& G,
                                  NumericMatrix& /*C*/) {
    if (adapter_.kernel().mif().circuit.anal_type != event::Analysis::Ac) return;
    std::vector<double> rhs(voltages.size(), 0.0);
    adapter_.load(load_inputs(), std::span<const double>(voltages.data(), voltages.size()), G,
                  std::span<double>(rhs.data(), rhs.size()));
}

}  // namespace neospice
