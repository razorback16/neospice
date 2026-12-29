#include "hisimhv1_device.hpp"
#include "hisimhv1_model_card.hpp"
#include "devices/device.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_hisimhv1(DeviceRegistry& reg) {
    // No model factory: the HiSIM_HV 2.x factory handles LEVEL 73 with the
    // VERSION choice of inpdomod.c.

    // Device builder — HiSIM_HV 1.x has an extra substrate node
    // make(name, nd, ng, ns, nb, n_sub, n_temp, geom, card)
    // where a missing n_sub or n_temp is GROUND_INTERNAL - 1 (sentinel)
    reg.add_device_builder({
        'm', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<HSMHV1ModelCard>*>(&holder);
            if (!h) return nullptr;
            HSMHV1Device::Geom geom;
            if (auto it = params.find("w"); it != params.end()) { geom.W = it->second; geom.wGiven = true; }
            if (auto it = params.find("l"); it != params.end()) { geom.L = it->second; geom.lGiven = true; }
            return HSMHV1Device::make(std::string(name), nodes[0], nodes[1],
                                     nodes[2], nodes[3], GROUND_INTERNAL - 1,
                                     GROUND_INTERNAL - 1,
                                     geom, *h->card);
        }
    });
}

} // namespace neospice
