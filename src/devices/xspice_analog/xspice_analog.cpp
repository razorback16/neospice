// The analog code models as MIF devices (see the header).
#include "devices/xspice_analog/xspice_analog.hpp"

#include "core/ckt_mode.hpp"
#include "core/circuit.hpp"  // tls_integrator_ctx, Circuit
#include "devices/capacitor.hpp"
#include "devices/inductor.hpp"
#include "devices/vsource.hpp"
#include "event/elaborate.hpp"
#include "parser/xspice_a_card.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace neospice {

namespace xspice_analog {

namespace {

struct ModelEntry {
    const char* name;
    NgspiceDeviceType type;
    std::unique_ptr<event::EventModel> (*make)();  // null without a translation
};

constexpr ModelEntry kModels[] = {
#define XSPICE_ANALOG_MODEL(name, type, factory) {name, NgspiceDeviceType::type, factory},
#define XSPICE_ANALOG_MODEL_MISSING(name, type) {name, NgspiceDeviceType::type, nullptr},
#include "devices/xspice_analog/models.def"
#undef XSPICE_ANALOG_MODEL
#undef XSPICE_ANALOG_MODEL_MISSING
};

const ModelEntry* find_model(std::string_view spice_model_name) {
    for (const ModelEntry& m : kModels) {
        const std::string_view name = m.name;
        if (std::equal(name.begin(), name.end(), spice_model_name.begin(), spice_model_name.end(),
                       [](char a, char b) {
                           return a == static_cast<char>(
                                           std::tolower(static_cast<unsigned char>(b)));
                       }))
            return &m;
    }
    return nullptr;
}

}  // namespace

std::unique_ptr<event::EventModel> make_model(std::string_view spice_model_name) {
    const ModelEntry* m = find_model(spice_model_name);
    return m && m->make ? m->make() : nullptr;
}

NgspiceDeviceType device_type_for(std::string_view spice_model_name) {
    const ModelEntry* m = find_model(spice_model_name);
    return m ? m->type : NgspiceDeviceType::unknown;
}

bool is_analog_model(std::string_view spice_model_name) {
    return find_model(spice_model_name) != nullptr;
}

bool has_translation(std::string_view spice_model_name) {
    const ModelEntry* m = find_model(spice_model_name);
    return m && m->make;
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
    event::MifAnalogLoad::NoiseParams noise;
    // Per connection and port: the %vnam source name and the device found.
    std::vector<std::vector<std::string>> vsource_name;
    std::vector<std::vector<const Device*>> vsource;
};

std::unique_ptr<XspiceAnalogModelDevice> XspiceAnalogModelDevice::create(
    const Circuit& ckt, std::string device_name, std::string mif_name,
    const xspice::AInstance& a, const xspice::AModel& model,
    std::shared_ptr<event::Elaboration> elaboration,
    const std::function<int32_t(const std::string&)>& analog_node) {
    const NgspiceDeviceType type = xspice_analog::device_type_for(model.type);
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
    for (int p = 0; p < spec.num_params; ++p) {  // find_noise_params (mifnoise.c:59-90)
        const std::string_view name = spec.params[p].name;
        if (name == "noise_voltage") owned->noise.voltage = p;
        else if (name == "noise_current") owned->noise.current = p;
        else if (name == "noise_corner") owned->noise.corner = p;
        else if (name == "noise_exponent") owned->noise.exponent = p;
        else if (name == "noise_programmatic") owned->noise.programmatic = p;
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

namespace {

// cm_netlist_get_c and cm_netlist_get_l (ngspice 47 xspice/cm/cmmeters.c):
// the elements at `node`, then those at the other end of every voltage
// source at `node` that has no time function and the DC value 0. `elements`
// and `sources` are in the order of 47's model and instance lists. An element
// counts once for each match, also when both of its ends or two sources lead
// to it; no other element is followed.
template <class Element, class Add>
void walk_netlist(const std::vector<const Element*>& elements,
                  const std::vector<const VSource*>& sources, int32_t node, Add add) {
    const auto add_at = [&](int32_t at) {
        for (const Element* e : elements) {
            const std::vector<int32_t> n = e->external_nodes();
            if (at == n[0] || at == n[1]) add(*e);
        }
    };
    add_at(node);
    for (const VSource* v : sources) {
        if (v->source_function() != SourceFunction::DC || v->dc_value() != 0.0) continue;
        const std::vector<int32_t> n = v->external_nodes();
        if (node == n[0])
            add_at(n[1]);
        else if (node == n[1])
            add_at(n[0]);
    }
}

template <class T>
std::vector<const T*> devices_in_load_order(const Circuit& ckt) {
    std::vector<const T*> out;
    for (const Device* d : ckt.device_load_order())
        if (const auto* t = dynamic_cast<const T*>(d)) out.push_back(t);
    return out;
}

}  // namespace

void XspiceAnalogModelDevice::declare_internal_nodes(Circuit& ckt) {
    // The values are read in the INIT call, after the temperature update.
    // CAPcapac and INDinduct do not include the multiplier M, as in 47.
    if (ngspice_device_type() == NgspiceDeviceType::xspice_cmeter) {
        adapter().set_netlist_meters(
            [caps = devices_in_load_order<Capacitor>(ckt),
             sources = devices_in_load_order<VSource>(ckt)](int32_t node) {
                double c = 0.0;
                walk_netlist(caps, sources, node, [&](const Capacitor& e) { c += e.capac(); });
                return c;
            },
            nullptr);
    } else if (ngspice_device_type() == NgspiceDeviceType::xspice_lmeter) {
        adapter().set_netlist_meters(
            nullptr, [inds = devices_in_load_order<Inductor>(ckt),
                      sources = devices_in_load_order<VSource>(ckt)](int32_t node) {
                double l = 1.0e12;
                walk_netlist(inds, sources, node, [&](const Inductor& e) {
                    l = 1.0 / ((1.0 / l) + (1.0 / e.induct()));
                });
                return l;
            });
    }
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
    // Without event instances and outside a transient, whose driver attaches
    // the breakpoint services, no driver publishes the analysis type.
    event::EventKernel& kernel = adapter().kernel();
    if (kernel.counts().num_insts == 0 && kernel.analog_services() == nullptr)
        kernel.mif().circuit.anal_type = event::Analysis::Dc;
    if (const IntegratorCtx* ctx = tls_integrator_ctx) {
        event::MifAnalogLoad::IntegratorState integ;
        integ.order = ctx->order;
        integ.gear = ctx->integrate_method == 1;
        std::copy_n(ctx->ag, 7, integ.ag);
        adapter().set_integrator(integ);
    }
    XspiceHybridDevice::evaluate(voltages, mat, rhs);
    // MIFauto_partial clears g_mif_info.circuit.anal_init (mifload.c:733-739),
    // which MIFload sets once for all instances of a type. In 47, with
    // `.options autopartial`, every instance after the first of its type
    // therefore keeps a stale state 0 and cannot register its integrals: the
    // second of two equal integrators stays at its initial value. The flag is
    // set again for the instances that follow.
    const IntegratorCtx* ctx = tls_integrator_ctx;
    if (kernel.mif().auto_partial.global && !pass_trailer() && ctx != nullptr &&
        !(ctx->mode & MODEINITFLOAT_BIT))
        kernel.mif().circuit.anal_init = true;
}

bool XspiceAnalogModelDevice::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                                            std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (adapter().kernel().mif().circuit.anal_type != event::Analysis::Ac) return false;
    event::MifAnalogLoad::LoadInputs in = ac_load_inputs();
    in.omega = omega;  // CKTomega
    adapter().load_ac(in, ax);
    return true;
}

double XspiceAnalogModelDevice::compute_trunc(const IntegratorCtx& ctx,
                                              const SimOptions& opts) const {
    if (!adapter().has_integrals()) return HUGE_VAL;
    event::MifAnalogLoad::TruncInputs in;
    in.order = ctx.order;
    in.gear = ctx.integrate_method == 1;
    in.delta = ctx.delta;
    std::copy_n(ctx.delta_old, 7, in.delta_old);
    in.reltol = opts.reltol;
    in.abstol = opts.abstol;
    in.chgtol = opts.chgtol;
    in.trtol = opts.trtol;
    return adapter().trunc(in);
}

std::vector<Device::NoiseSource> XspiceAnalogModelDevice::noise_sources(
    double freq, const std::vector<double>& /*dc_solution*/) const {
    std::vector<NoiseSource> sources;
    if (!owned_->noise.any()) return sources;
    for (const auto& g : adapter().noise(owned_->noise, freq, sim_temp()))
        sources.push_back({g.node1, g.node2, g.density});
    return sources;
}

int32_t XspiceAnalogModelDevice::branch_index() const {
    const std::vector<int32_t>& brs = adapter().branches();
    const std::vector<std::string> names = branch_vector_names();
    for (std::size_t k = 0; k < brs.size() && k < names.size(); ++k)
        if (names[k].find("#branch_") != std::string::npos) return brs[k];
    return -1;
}

}  // namespace neospice
