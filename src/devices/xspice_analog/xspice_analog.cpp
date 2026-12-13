// The analog code models gain and summer as MIF devices (see the header).
#include "devices/xspice_analog/xspice_analog.hpp"

#include "core/ckt_mode.hpp"
#include "core/circuit.hpp"  // tls_integrator_ctx, Circuit
#include "event/elaborate.hpp"
#include "parser/xspice_a_card.hpp"

#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace neospice {

namespace xspice_analog {

std::unique_ptr<event::EventModel> make_model(std::string_view spice_model_name) {
    std::string name(spice_model_name);
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name == "gain") return make_gain();
    if (name == "summer") return make_summer();
    return nullptr;
}

}  // namespace xspice_analog

namespace {

using event::MifPortType;
using event::models::PortType;

// Mif_Port_Type_t of a parsed port type (miftypes.h:100-112).
MifPortType mif_port_type(PortType t) {
    switch (t) {
    case PortType::Voltage: return MifPortType::Voltage;
    case PortType::DiffVoltage: return MifPortType::DiffVoltage;
    case PortType::VsourceCurrent: return MifPortType::VsourceCurrent;
    case PortType::Current: return MifPortType::Current;
    case PortType::DiffCurrent: return MifPortType::DiffCurrent;
    case PortType::Conductance: return MifPortType::Conductance;
    case PortType::DiffConductance: return MifPortType::DiffConductance;
    case PortType::Resistance: return MifPortType::Resistance;
    case PortType::DiffResistance: return MifPortType::DiffResistance;
    case PortType::Digital: return MifPortType::Digital;
    case PortType::UserDefined: return MifPortType::UserDefined;
    }
    return MifPortType::Voltage;
}

}  // namespace

// What the device keeps alive: the run's event side (kernel, conv_limit),
// the translated model and the MIF instance, and the voltage sources the
// %vnam inputs name (found at setup).
struct XspiceAnalogModelDevice::Owned {
    std::shared_ptr<event::Elaboration> elaboration;
    std::unique_ptr<event::EventModel> model;
    event::MifInstance inst;
    // Per connection and port: the %vnam source name and the device found.
    std::vector<std::vector<std::string>> vsource_name;
    std::vector<std::vector<const Device*>> vsource;
};

std::unique_ptr<XspiceAnalogModelDevice> XspiceAnalogModelDevice::create(
    const Circuit& ckt, std::string device_name, std::string mif_name,
    const xspice::AInstance& a, const xspice::AModel& model,
    std::shared_ptr<event::Elaboration> elaboration,
    const std::function<int32_t(const std::string&)>& analog_node) {
    const NgspiceDeviceType type = XspiceHybridDevice::device_type_for(model.type);
    std::unique_ptr<event::EventModel> em = xspice_analog::make_model(model.type);
    if (!em || type == NgspiceDeviceType::unknown || !model.spec) return nullptr;
    const event::models::CodeModelSpec& spec = *model.spec;

    auto owned = std::make_shared<Owned>();
    owned->elaboration = std::move(elaboration);
    owned->model = std::move(em);
    event::MifInstance& inst = owned->inst;
    inst.name = std::move(mif_name);
    inst.model = owned->model.get();

    // MIFinit_inst: connections (mif_inp2.c:632-674); the instance is
    // analog only (mif_inp2.c:333-341).
    std::vector<std::vector<event::MifAnalogPort>> ports(static_cast<std::size_t>(spec.num_ports));
    owned->vsource_name.resize(static_cast<std::size_t>(spec.num_ports));
    owned->vsource.resize(static_cast<std::size_t>(spec.num_ports));
    for (int c = 0; c < spec.num_ports; ++c) {
        const event::models::PortSpec& ps = spec.ports[c];
        const xspice::AConn& ac = a.conn[static_cast<std::size_t>(c)];
        event::MifConnData conn;
        conn.name = ps.name;
        conn.description = ps.description;
        conn.is_null = ac.is_null;
        conn.is_input = ps.direction != event::models::Direction::Out;
        conn.is_output = ps.direction != event::models::Direction::In;
        conn.size = ac.size;
        auto& cports = ports[static_cast<std::size_t>(c)];
        auto& vnames = owned->vsource_name[static_cast<std::size_t>(c)];
        owned->vsource[static_cast<std::size_t>(c)].assign(static_cast<std::size_t>(ac.size), nullptr);
        for (int p = 0; p < ac.size; ++p) {
            const xspice::APort& ap = ac.port[static_cast<std::size_t>(p)];
            event::MifPortData port;
            port.type = mif_port_type(ap.type);
            port.type_str = ap.type_str;
            port.is_null = ap.is_null;
            port.invert = ap.invert;
            event::MifAnalogPort aport;
            if (!ap.is_null) {
                port.pos_node_str = ap.pos_node;
                port.neg_node_str = ap.neg_node;
                port.vsource_str = ap.vsource;
                // INPtermInsert of the port's nodes (mif_inp2.c:913-1000);
                // a %vnam port names a source and has no node.
                if (ap.type == PortType::VsourceCurrent) {
                    const Owned* o = owned.get();
                    const auto ci = static_cast<std::size_t>(c);
                    const auto pi = static_cast<std::size_t>(p);
                    aport.vsource_branch = [o, ci, pi]() -> int32_t {
                        const Device* d = o->vsource[ci][pi];
                        return d ? d->branch_index() : -1;
                    };
                } else {
                    aport.pos_node = analog_node(ap.pos_node);
                    aport.neg_node = analog_node(ap.neg_node);
                }
            }
            vnames.push_back(ap.type == PortType::VsourceCurrent ? ap.vsource : std::string());
            conn.port.push_back(std::move(port));
            cports.push_back(std::move(aport));
        }
        inst.conn.push_back(std::move(conn));
    }
    for (int s = 0; s < spec.num_static_vars; ++s) {
        event::MifInstVarData iv;
        if (!spec.static_vars[s].is_array) {
            iv.size = 1;
            iv.element.resize(1);
        }
        inst.inst_var.push_back(std::move(iv));
    }
    inst.analog = a.analog;
    inst.event_driven = a.event_driven;

    // fast->param = mdfast->param (mif_inp2.c:681-682).
    for (const xspice::AParam& ap : model.params) {
        event::MifParamData pd;
        pd.is_null = ap.is_null;
        pd.size = ap.size;
        for (const xspice::AValue& av : ap.element) {
            event::MifValue v;
            v.bvalue = av.bvalue;
            v.ivalue = av.ivalue;
            v.rvalue = av.rvalue;
            v.cvalue = {av.rvalue, av.imag};
            v.svalue = av.svalue;
            pd.element.push_back(std::move(v));
        }
        inst.param.push_back(std::move(pd));
    }

    // Load order within the type: MIFgetMod creates the model at its first
    // A card; CKTmodCrt and the instance lists insert at the head
    // (Circuit::rebuild_device_load_order applies the reversal).
    const std::string model_key = model.name;
    int model_order = -1;
    int models_seen = 0;
    int instance_order = 0;
    std::vector<std::string> keys;
    for (const auto& dev : ckt.devices()) {
        const auto* other = dynamic_cast<const XspiceAnalogModelDevice*>(dev.get());
        if (!other || other->ngspice_device_type() != type) continue;
        ++instance_order;
        bool fresh = true;
        for (const auto& k : keys) fresh = fresh && k != other->model_key();
        if (fresh) {
            keys.push_back(other->model_key());
            ++models_seen;
        }
        if (other->model_key() == model_key) model_order = other->ngspice_model_order();
    }
    if (model_order < 0) model_order = models_seen;

    std::shared_ptr<Owned> keep = owned;
    std::unique_ptr<XspiceAnalogModelDevice> dev(new XspiceAnalogModelDevice(
        std::move(device_name), std::move(keep), std::move(ports), type, model_key));
    dev->set_ngspice_setup_order(model_order, instance_order);
    return dev;
}

XspiceAnalogModelDevice::XspiceAnalogModelDevice(std::string name, std::shared_ptr<Owned> owned,
                                                 std::vector<std::vector<event::MifAnalogPort>> ports,
                                                 NgspiceDeviceType type, std::string model_key)
    : XspiceHybridDevice(std::move(name), owned->elaboration->kernel, owned->inst,
                         std::move(ports), type, &owned->elaboration->conv_limit),
      owned_(owned.get()),
      model_key_(std::move(model_key)) {
    set_keep_alive(std::move(owned));
}

bool XspiceAnalogModelDevice::publishes_analysis() const {
    return adapter().kernel().counts().num_insts == 0;
}

void XspiceAnalogModelDevice::declare_internal_nodes(Circuit& ckt) {
    // CKTfndBranch (mifsetup.c:368-377): the source of each %vnam input.
    for (std::size_t c = 0; c < owned_->vsource_name.size(); ++c)
        for (std::size_t p = 0; p < owned_->vsource_name[c].size(); ++p)
            if (!owned_->vsource_name[c][p].empty())
                owned_->vsource[c][p] = ckt.find_device_ptr(owned_->vsource_name[c][p]);
    // OPT_MIF_AUTO_PARTIAL (cktsopt.c:240-242) sets the global flag.
    if (ckt.options.autopartial) adapter().kernel().mif().auto_partial.global = true;
    XspiceHybridDevice::declare_internal_nodes(ckt);
}

void XspiceAnalogModelDevice::evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                                       std::span<double> rhs) {
    if (publishes_analysis()) {
        const long mode = tls_integrator_ctx ? tls_integrator_ctx->mode : 0;
        adapter().kernel().mif().circuit.anal_type =
            (mode & MODETRAN_BIT) ? event::Analysis::Tran : event::Analysis::Dc;
    }
    XspiceHybridDevice::evaluate(voltages, mat, rhs);
}

void XspiceAnalogModelDevice::ac_stamp(const std::vector<double>& voltages, NumericMatrix& G,
                                       NumericMatrix& C) {
    if (publishes_analysis()) adapter().kernel().mif().circuit.anal_type = event::Analysis::Ac;
    XspiceHybridDevice::ac_stamp(voltages, G, C);
}

int32_t XspiceAnalogModelDevice::branch_index() const {
    const std::vector<int32_t>& brs = adapter().branches();
    const std::vector<std::string> names = branch_vector_names();
    for (std::size_t k = 0; k < brs.size() && k < names.size(); ++k)
        if (names[k].find("#branch_") != std::string::npos) return brs[k];
    return -1;
}

}  // namespace neospice
