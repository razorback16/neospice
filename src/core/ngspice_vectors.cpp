// The analog vector list of an ngspice 47 plot. See core/ngspice_vectors.hpp.
#include "core/ngspice_vectors.hpp"

#include "core/circuit.hpp"
#include "devices/ltra.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace neospice {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

}  // namespace

std::vector<NgspiceVector> ngspice_vectors(const Circuit& ckt) {
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();
    std::vector<NgspiceVector> out;
    for (int32_t i = 0; i < num_nodes; ++i) {
        if (ckt.is_internal_node(i)) continue;
        out.push_back({lower(ckt.node_name(i)), false, i});
    }
    std::map<int32_t, std::string> branch_names;
    // The vector name of a device branch: the instance name and suffix
    // joined by '#', as IFnewUid builds it (va#branch, t1#i1).
    auto vector_name = [](const std::string& key, const std::string& suffix) {
        return key.substr(2, key.size() - 3) + "#" + suffix;
    };
    for (const auto& dev : ckt.devices()) {
        if (auto* hybrid = dynamic_cast<const XspiceHybridDevice*>(dev.get())) {
            const std::vector<std::string> names = hybrid->branch_vector_names();
            const std::vector<int32_t>& brs = hybrid->adapter().branches();
            for (std::size_t k = 0; k < brs.size() && k < names.size(); ++k)
                branch_names[brs[k]] = names[k];
            continue;
        }
        if (const auto ports = dev->published_port_currents(); !ports.empty()) {
            for (const auto& [suffix, br] : ports)
                if (br >= 0) branch_names[br] = vector_name(dev->branch_current_key(), suffix.substr(1));
            continue;
        }
        if (dev->branch_index() >= 0)
            branch_names[dev->branch_index()] = vector_name(dev->branch_current_key(), "branch");
    }
    // Every current equation in equation order. The current equations of
    // voltage-mode behavioral sources come first: ASRCsetup makes them
    // before the setup of later devices makes their internal nodes and
    // branches (Circuit::finalize keeps them below num_nodes() as
    // early-branch slots), and the raw file lists them by equation number
    // like any other branch (outitf.c beginPlot).
    for (const auto& [br, name] : branch_names)
        if (br >= 0 && br < n && (br >= num_nodes || !ckt.is_voltage_variable(br)))
            out.push_back({name, true, br});
    return out;
}

bool uses_ngspice_vectors(const Circuit& ckt) {
    if (ckt.has_event_instances()) return true;
    for (const auto& dev : ckt.devices()) {
        const NgspiceDeviceType type = dev->ngspice_device_type();
        if (type == NgspiceDeviceType::txl || type == NgspiceDeviceType::cpl ||
            dynamic_cast<const XspiceHybridDevice*>(dev.get()))
            return true;
    }
    return false;
}

std::vector<HybridResultVector> hybrid_result_vectors(const Circuit& ckt) {
    const int32_t n = ckt.num_vars();
    std::vector<HybridResultVector> out;
    for (const auto& dev : ckt.devices()) {
        const auto* hybrid = dynamic_cast<const XspiceHybridDevice*>(dev.get());
        if (!hybrid) continue;
        const std::vector<std::string> names = hybrid->branch_vector_names();
        const std::vector<int32_t>& brs = hybrid->adapter().branches();
        for (std::size_t k = 0; k < brs.size() && k < names.size(); ++k) {
            if (brs[k] < 0 || brs[k] >= n) continue;
            const std::string& name = names[k];
            const std::size_t cut = name.find("#branch");
            HybridResultVector v;
            v.voltage = cut == std::string::npos;
            v.key = v.voltage ? "v(" + name + ")" : "i(" + name.substr(0, cut) + ")";
            v.equation = brs[k];
            bool seen = false;
            for (const auto& o : out) seen = seen || o.key == v.key;
            if (!seen) out.push_back(std::move(v));
        }
    }
    return out;
}

}  // namespace neospice
