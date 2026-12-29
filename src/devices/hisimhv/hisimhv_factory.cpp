#include "hisimhv_device.hpp"
#include "hisimhv_model_card.hpp"
#include "devices/device.hpp"
#include "devices/device_registry.hpp"
#include "devices/hisimhv1/hisimhv1_model_card.hpp"
#include "devices/mosfet_common.hpp"

namespace neospice {

void register_hisimhv(DeviceRegistry& reg) {
    // Model card factory — LEVEL 73 with the inpdomod.c VERSION choice:
    // 1.1 and 1.2 select HiSIM_HV 1.x (hisimhv1), "default" and 2.0 to 2.2
    // select HiSIM_HV 2.x.
    reg.add_model_factory({
        "mos", 73, 0,
        [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
            if (select_hisimhv(card, 0) == HisimhvKind::v1)
                return std::make_unique<Circuit::TypedModelCardHolder<HSMHV1ModelCard>>(
                    to_hisimhv1_card(card), card.name, card.type);
            return std::make_unique<Circuit::TypedModelCardHolder<HSMHVModelCard>>(
                to_hisimhv_card(card), card.name, card.type);
        }
    });

    // Device builder — HSMHV has an extra substrate node
    // make(name, nd, ng, ns, nb, n_sub, n_temp, geom, card)
    // where a missing n_sub or n_temp is GROUND_INTERNAL - 1 (sentinel)
    reg.add_device_builder({
        'm', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<HSMHVModelCard>*>(&holder);
            if (!h) return nullptr;
            HSMHVDevice::Geom geom;
            if (auto it = params.find("w"); it != params.end()) { geom.W = it->second; geom.wGiven = true; }
            if (auto it = params.find("l"); it != params.end()) { geom.L = it->second; geom.lGiven = true; }
            return HSMHVDevice::make(std::string(name), nodes[0], nodes[1],
                                     nodes[2], nodes[3], GROUND_INTERNAL - 1,
                                     GROUND_INTERNAL - 1,
                                     geom, *h->card);
        }
    });
}

} // namespace neospice
