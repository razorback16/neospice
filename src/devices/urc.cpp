// Uniform distributed RC line, from ngspice 47 spicelib/devices/urc.
#include "devices/urc.hpp"

#include "core/circuit.hpp"
#include "core/types.hpp"
#include "devices/capacitor.hpp"
#include "devices/device_registry.hpp"
#include "devices/model_card_utils.hpp"
#include "devices/resistor.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace neospice {

namespace {

struct IfParm {
    const char* keyword;
    int id;
    int dataType;
    const char* description;
};
union IfValue {
    int iValue;
    double rValue;
    const char* sValue;
};

enum { kK = 101, kFmax, kRperl, kCperl, kIsperl, kRsperl, kUrc };

// URCmPTable (urc.c).
const IfParm kUrcModelTable[] = {
    {"k", kK, ucb_if::REAL, "Propagation constant"},
    {"fmax", kFmax, ucb_if::REAL, "Maximum frequency of interest"},
    {"rperl", kRperl, ucb_if::REAL, "Resistance per unit length"},
    {"cperl", kCperl, ucb_if::REAL, "Capacitance per unit length"},
    {"isperl", kIsperl, ucb_if::REAL, "Saturation current per length"},
    {"rsperl", kRsperl, ucb_if::REAL, "Diode resistance per length"},
    {"urc", kUrc, ucb_if::FLAG, "Uniform R.C. line model"},
};

// URCmParam (urcmpar.c).
int urc_mparam(int id, IfValue* value, UrcModel* model) {
    switch (id) {
    case kK: model->k = value->rValue; break;
    case kFmax: model->fmax = value->rValue; break;
    case kRperl: model->r_per_l = value->rValue; break;
    case kCperl: model->c_per_l = value->rValue; break;
    case kIsperl:
        model->is_per_l = value->rValue;
        model->is_per_l_given = true;
        break;
    case kRsperl: model->rs_per_l = value->rValue; break;
    default: break;
    }
    return ucb_if::OK;
}

// The C conversion (int)x as x86-64 does it: INT_MIN for a value that does
// not fit.
int to_int(double x) {
    if (!(x > -2147483649.0 && x < 2147483648.0)) return std::numeric_limits<int>::min();
    return static_cast<int>(x);
}

} // namespace

UrcModel to_urc_model(const ModelCard& card) {
    // URCsetup reads the model once, when it builds the line.
    if (!card.temperature_expressions.empty())
        throw UnsupportedInputError("Model '" + card.name +
                                    "': temperature expressions on URC models are not implemented");
    UrcModel model;
    convert_model_card_params<IfParm, IfValue>(card, model, kUrcModelTable,
                                               static_cast<int>(std::size(kUrcModelTable)),
                                               urc_mparam, "URC");
    return model;
}

UrcLine::UrcLine(std::string name, int32_t pos, int32_t neg, int32_t gnd, double length, int lumps,
                 bool lumps_given, std::string model_name, const UrcModel& model)
    : Device(std::move(name)), pos_(pos), neg_(neg), gnd_(gnd), length_(length), lumps_(lumps),
      model_name_(std::move(model_name)), model_(model) {
    if (lumps_given) return;
    const double p = model_.k;
    const double r0 = length_ * model_.r_per_l;
    const double c0 = length_ * model_.c_per_l;
    const double wnorm = model_.fmax * r0 * c0 * 2.0 * M_PI;
    const double estimate = std::log(wnorm * (((p - 1) / p) * ((p - 1) / p))) / std::log(p);
    lumps_ = to_int(3.0 > estimate ? 3.0 : estimate);
    if (wnorm < 35) lumps_ = 3;
}

void UrcLine::expand(Circuit& ckt,
                     const std::function<void(Device&, const std::string&)>& added) const {
    const double p = model_.k;
    const double r0 = length_ * model_.r_per_l;
    const double c0 = length_ * model_.c_per_l;
    const double i0 = length_ * model_.is_per_l;
    const double r1 = (r0 * (p - 1)) / ((2 * (std::pow(p, static_cast<double>(lumps_)))) - 2);
    const double c1 = (c0 * (p - 1)) /
                      ((std::pow(p, static_cast<double>(lumps_ - 1))) * (p + 1) - 2);
    const double i1 = (i0 * (p - 1)) /
                      ((std::pow(p, static_cast<double>(lumps_ - 1))) * (p + 1) - 2);
    const double rd = length_ * lumps_ * model_.rs_per_l;

    const DeviceRegistry& registry = DeviceRegistry::get_default();
    Circuit::ModelCardHolder* diode_model = nullptr;
    const std::string shunt_model = name() + (model_.is_per_l_given ? "#diodemod" : "#capmod");
    if (model_.is_per_l_given) {
        ModelCard card;
        card.name = shunt_model;
        card.type = "d";
        card.params = {{"cjo", c1}, {"rs", rd}, {"is", i1}};
        auto holder = registry.create_model_card("d", 1, card);
        diode_model = holder.get();
        ckt.add_model_card_raw(std::move(holder), shunt_model, "d");
    }

    // CKTmkVolt names the node <instance>#<suffix>, with the name ngspice
    // gives a subcircuit instance (u.x1.u1).
    std::string prefix = branch_current_key("#");
    prefix = prefix.substr(2, prefix.size() - 3);
    const auto make_node = [&](const char* suffix, int i) {
        const std::string node_name = prefix + suffix + std::to_string(i);
        const int32_t before = ckt.num_nodes();
        const auto index = static_cast<int32_t>(ckt.node(node_name));
        if (ckt.num_nodes() == before)
            throw ParseError(name() + ": the circuit already has a node '" + node_name + "'");
        return index;
    };
    const auto element_name = [&](const char* suffix, int i) {
        return name() + "#" + suffix + std::to_string(i);
    };
    const auto add = [&](std::unique_ptr<Device> dev, const std::string& model_key) {
        added(*dev, model_key);
        ckt.add_device(std::move(dev));
    };
    double prop = 1;
    const auto add_resistor = [&](const char* suffix, int i, int32_t from, int32_t to) {
        add(std::make_unique<Resistor>(element_name(suffix, i), from, to,
                                       Resistor::clamp_given_resistance(prop * r1)),
            "r:" + name() + "#resmod");
    };
    const auto add_shunt = [&](const char* suffix, int i, int32_t node) {
        const std::string element = element_name((std::string(diode_model ? "d" : "c") + suffix).c_str(), i);
        if (diode_model) {
            const std::array<int32_t, 2> nodes{node, gnd_};
            add(registry.build_device('d', element, nodes, {{"area", prop}}, *diode_model),
                "d:" + shunt_model);
        } else {
            add(std::make_unique<Capacitor>(element, node, gnd_, prop * c1), "c:" + shunt_model);
        }
    };

    int32_t lowl = pos_;
    int32_t hir = neg_;
    for (int i = 1; i <= lumps_; i++) {
        const int32_t hil = make_node("hi", i);
        const int32_t lowr = i == lumps_ ? hil : make_node("lo", i);
        add_resistor("rlo", i, lowl, lowr);
        add_resistor("rhi", i, hil, hir);
        add_shunt("lo", i, lowr);
        if (i != lumps_) add_shunt("hi", i, hil);
        prop *= p;
        lowl = lowr;
        hir = hil;
    }
}

} // namespace neospice
