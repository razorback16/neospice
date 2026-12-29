// The SPICE adapter of hybrid XSPICE code models. The MIFload translation is
// in event/mif_analog_load.cpp (ngspice 47 src/xspice/mif/mifload.c).
#include "devices/xspice_hybrid/xspice_hybrid.hpp"

#include "core/circuit.hpp"  // tls_integrator_ctx, Circuit
#include "devices/xspice_analog/xspice_analog.hpp"

#include <cctype>
#include <cmath>
#include <complex>
#include <string>

namespace neospice {

NgspiceDeviceType XspiceHybridDevice::device_type_for(std::string_view spice_model_name) {
    std::string name(spice_model_name);
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name == "adc_bridge") return NgspiceDeviceType::xspice_adc_bridge;
    if (name == "dac_bridge") return NgspiceDeviceType::xspice_dac_bridge;
    if (name == "bidi_bridge") return NgspiceDeviceType::xspice_bidi_bridge;
    if (name == "d_osc") return NgspiceDeviceType::xspice_d_osc;
    if (name == "d_pwm") return NgspiceDeviceType::xspice_d_pwm;
    if (name == "real_to_v") return NgspiceDeviceType::xspice_real_to_v;
    return xspice_analog::device_type_for(name);
}

XspiceHybridDevice::XspiceHybridDevice(std::string name, event::EventKernel& kernel,
                                       event::MifInstance& inst,
                                       std::vector<std::vector<event::MifAnalogPort>> ports,
                                       NgspiceDeviceType type,
                                       const event::EnhConvLimit* conv_limit)
    : Device(std::move(name)), type_(type), adapter_(kernel, inst, std::move(ports), conv_limit) {}

// The type leader is the first MIF device of its ngspice type in the load
// order; the pass trailer is the last hybrid (see the header). A device of
// the type that is not one (XspicePwl of an E TABLE card) makes no MIFload.
void XspiceHybridDevice::declare_internal_nodes(Circuit& ckt) {
    const std::vector<Device*>& order = ckt.device_load_order();
    const Device* prev_hybrid = nullptr;
    const Device* last_hybrid = nullptr;
    bool found = false;
    for (const Device* dev : order) {
        if (dev == this) {
            found = true;
            type_leader_ =
                (prev_hybrid == nullptr || prev_hybrid->ngspice_device_type() != type_);
        }
        if (dynamic_cast<const XspiceHybridDevice*>(dev)) prev_hybrid = last_hybrid = dev;
    }
    if (found) pass_trailer_ = (last_hybrid == this);
}

// MIFsetup's CKTmkCur calls and CKTfndBranch lookups (mifsetup.c:301-380).
// An instance that creates no branch still runs them: a %vnam input reads the
// branch of the source it names (mifsetup.c:368-377).
void XspiceHybridDevice::assign_branch_index(int32_t& next) {
    if (adapter_.branches().empty()) adapter_.assign_branches(next);
}

// The ngspice 47 vector name of every created branch, in creation order:
// MIFsetup makes them with CKTmkCur(ckt, &tmp, here->MIFname, suffix), the
// suffix "branch_<conn>_<port>" for a voltage output or a resistance port and
// "ibranch_<conn>_<port>" for a current input (mifsetup.c:301-358), and
// IFnewUid joins name and suffix with '#'. So the two outputs of
// auto_dac3 are auto_dac3#branch_1_0 and auto_dac3#branch_1_1. The raw file
// shortens these names (output/raw_writer.hpp, ngspice_raw_variable).
std::vector<std::string> XspiceHybridDevice::branch_vector_names() const {
    // branch_current_key gives the ngspice instance name, lowercased and
    // with the designator of a subcircuit instance (a.x1.a1).
    const std::string key = branch_current_key();
    const std::string base = key.substr(2, key.size() - 3);
    std::vector<std::string> names;
    const event::MifInstance& inst = adapter_.instance();
    for (int i = 0; i < inst.num_conn(); i++) {
        const event::MifConnData& conn = inst.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        for (int j = 0; j < conn.size; j++) {
            const event::MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            const event::MifPortType type = port.type;
            const std::string ij = std::to_string(i) + "_" + std::to_string(j);
            if ((conn.is_output && (type == event::MifPortType::Voltage ||
                                    type == event::MifPortType::DiffVoltage)) ||
                (type == event::MifPortType::Resistance ||
                 type == event::MifPortType::DiffResistance))
                names.push_back(base + "#branch_" + ij);
            if (conn.is_input && (type == event::MifPortType::Current ||
                                  type == event::MifPortType::DiffCurrent))
                names.push_back(base + "#ibranch_" + ij);
        }
    }
    return names;
}

std::vector<std::string> XspiceHybridDevice::output_currents() const {
    return branch_vector_names();
}

event::MifAnalogLoad::LoadInputs XspiceHybridDevice::load_inputs() const {
    event::MifAnalogLoad::LoadInputs in;
    if (const IntegratorCtx* ctx = tls_integrator_ctx) {
        in.mode = ctx->mode;
        in.time = ctx->current_time;
        for (int i = 0; i < 7; ++i) in.delta_old[i] = ctx->delta_old[i];
        in.omega = 2.0 * M_PI * ctx->ac_freq;  // CKTomega; ac_freq is in hertz
        if (ctx->options) {
            in.temp = ctx->options->temp;
            in.ramptime = ctx->options->ramptime;
        }
    }
    // CKTstep and CKTfinalTime (mifload.c:211-214): the event transient
    // publishes TSTEP and TSTOP, and OPtran its opstepsize as CKTstep
    // (optran.c:363) with CKTfinalTime unchanged; .op leaves both as the
    // circuit has them.
    const event::HostState& host = adapter_.kernel().host();
    in.step = host.step;
    in.final_time = host.final_time;
    in.type_leader = type_leader_;
    in.pass_trailer = pass_trailer_;
    return in;
}

event::MifAnalogLoad::LoadInputs XspiceHybridDevice::ac_load_inputs() const {
    event::MifAnalogLoad::LoadInputs in = load_inputs();
    if (tls_integrator_ctx == nullptr) {
        const event::HostState& host = adapter_.kernel().host();
        in.mode = host.mode;
        in.temp = host.temp;
    }
    return in;
}

int XspiceHybridDevice::ckt_noncon(const std::vector<Device*>& load_order,
                                   const event::MifInstance* current) {
    int noncon = 0;
    for (const Device* dev : load_order) {
        noncon += dev->last_load_noncon();
        if (const auto* h = dynamic_cast<const XspiceHybridDevice*>(dev))
            if (&h->adapter().instance() == current) return noncon;
    }
    return 0;
}

void XspiceHybridDevice::evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                                  std::span<double> rhs) {
    adapter_.load(load_inputs(), std::span<const double>(voltages.data(), voltages.size()), mat,
                  rhs);
}

// MIFload with the AC analysis type stamps the AC gains and the +-1 KCL/KVL
// entries (mifload.c:279-287, 528-538, 618-673); it runs only when the event
// small-signal operating point (core/ac_events.cpp) has set the AC analysis
// type in the kernel. ngspice 47 calls MIFload at every frequency; neospice
// stamps once, outside the frequency loop, into the real matrix G (plan
// decision D5). That is the same result only for frequency-independent real
// gains, so an imaginary ac_gain is refused. The drivers build G after the
// event path has published the small-signal CKTmode (MODEAC, with
// MODEACNOISE for noise) and CKTtemp in the kernel's host state; no
// integrator context is active then.
void XspiceHybridDevice::ac_stamp(const std::vector<double>& voltages, NumericMatrix& G,
                                  NumericMatrix& /*C*/) {
    if (adapter_.kernel().mif().circuit.anal_type != event::Analysis::Ac) return;
    const event::MifAnalogLoad::LoadInputs in = ac_load_inputs();
    std::vector<double> rhs(voltages.size(), 0.0);
    adapter_.load(in, std::span<const double>(voltages.data(), voltages.size()), G,
                  std::span<double>(rhs.data(), rhs.size()));
    const event::MifInstance& inst = adapter_.instance();
    for (const event::MifConnData& conn : inst.conn) {
        if (conn.is_null || !conn.is_output) continue;
        for (const event::MifPortData& port : conn.port) {
            if (port.is_null) continue;
            for (const auto& row : port.ac_gain)
                for (const std::complex<double>& gain : row)
                    if (gain.imag() != 0.0)
                        throw UnsupportedInputError(
                            "AC analysis: XSPICE instance '" + inst.name +
                            "' sets an imaginary AC gain; neospice stamps the small-signal "
                            "gains of event-driven instances once as real values (ngspice 47 "
                            "calls MIFload at every frequency)");
        }
    }
}

}  // namespace neospice
