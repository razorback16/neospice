#include "mesa_device.hpp"
#include "mesa_model_card.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_mesa(DeviceRegistry& reg) {
    // Model card factory: ngspice 47 selects MESA for LEVEL 2, 3 and 4 of an
    // NMF or PMF card (inpdomod.c).
    auto factory = [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
        return std::make_unique<Circuit::TypedModelCardHolder<MESAModelCard>>(
            to_mesa_card(card), card.name, card.type);
    };
    reg.add_model_factory({"mes", 2, 0, factory});
    reg.add_model_factory({"mes", 3, 0, factory});
    reg.add_model_factory({"mes", 4, 0, factory});

    // Device builder: 3 nodes, drain, gate, source.
    reg.add_device_builder({
        'z', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<MESAModelCard>*>(&holder);
            if (!h) return nullptr;
            MESADevice::Geom geom;
            if (auto it = params.find("l"); it != params.end()) {
                geom.length = it->second;
                geom.length_given = true;
            }
            if (auto it = params.find("w"); it != params.end()) {
                geom.width = it->second;
                geom.width_given = true;
            }
            if (auto it = params.find("m"); it != params.end()) {
                geom.m = it->second;
                geom.m_given = true;
            }
            return MESADevice::make(std::string(name), nodes[0], nodes[1],
                                    nodes[2], geom, *h->card);
        }
    });
}

} // namespace neospice
