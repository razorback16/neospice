#include "soi3_device.hpp"
#include "soi3_model_card.hpp"
#include "devices/device.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_soi3(DeviceRegistry& reg) {
    // Model card factory: LEVEL 60 of an NSOI or PSOI model (inpdomod.c).
    reg.add_model_factory({"mos", 60, 0,
        [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
            return std::make_unique<Circuit::TypedModelCardHolder<SOI3ModelCard>>(
                to_soi3_card(card), card.name, card.type);
        }});

    // Device builder: six nodes, drain, front gate, source, back gate, body
    // and thermal. 47 aborts when the instance line gives fewer
    // (inp2m.c leaves the others at -1), so this builder needs all six.
    reg.add_device_builder({
        'm', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<SOI3ModelCard>*>(&holder);
            if (!h) return nullptr;
            if (nodes.size() != 6) return nullptr;
            SOI3Device::Geom geom;
            if (auto it = params.find("l"); it != params.end()) { geom.L = it->second; geom.lGiven = true; }
            if (auto it = params.find("w"); it != params.end()) { geom.W = it->second; geom.wGiven = true; }
            if (auto it = params.find("m"); it != params.end()) { geom.M = it->second; geom.mGiven = true; }
            return SOI3Device::make(std::string(name), nodes[0], nodes[1], nodes[2],
                                    nodes[3], nodes[4], nodes[5], geom, *h->card);
        }
    });
}

} // namespace neospice
