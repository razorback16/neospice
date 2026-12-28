#include "bsim4v5_device.hpp"
#include "bsim4v5_model_card.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_bsim4v5(DeviceRegistry& reg) {
    // No model factory — the BSIM4 factory handles LEVEL 14 and 54 with the
    // VERSION choice of inpdomod.c.

    // Device builder — only builds BSIM4v5
    reg.add_device_builder({
        'm', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<BSIM4v5ModelCard>*>(&holder);
            if (!h) return nullptr;
            BSIM4v5Device::Geom geom;
            if (auto it = params.find("w"); it != params.end()) { geom.W = it->second; geom.wGiven = true; }
            if (auto it = params.find("l"); it != params.end()) { geom.L = it->second; geom.lGiven = true; }
            return BSIM4v5Device::make(std::string(name), nodes[0], nodes[1],
                                        nodes[2], nodes[3], geom, *h->card);
        }
    });
}

} // namespace neospice
