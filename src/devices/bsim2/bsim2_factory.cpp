#include "bsim2_device.hpp"
#include "bsim2_model_card.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_bsim2(DeviceRegistry& reg) {
    // Model card factory — level 5
    reg.add_model_factory({
        "mos", 5, 0,
        [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
            return std::make_unique<Circuit::TypedModelCardHolder<BSIM2ModelCard>>(
                to_bsim2_card(card), card.name, card.type);
        }
    });

    // Device builder
    reg.add_device_builder({
        'm', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<BSIM2ModelCard>*>(&holder);
            if (!h) return nullptr;
            BSIM2Device::Geom geom;
            if (auto it = params.find("w"); it != params.end()) { geom.W = it->second; geom.wGiven = true; }
            if (auto it = params.find("l"); it != params.end()) { geom.L = it->second; geom.lGiven = true; }
            return BSIM2Device::make(std::string(name), nodes[0], nodes[1],
                                     nodes[2], nodes[3], geom, *h->card);
        }
    });
}

} // namespace neospice
