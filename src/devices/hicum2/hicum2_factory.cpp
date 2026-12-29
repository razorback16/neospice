#include "hicum2_device.hpp"
#include "hicum2_model_card.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_hicum2(DeviceRegistry& reg) {
    // ngspice 47 INPdomodel selects HICUM level 2 for BJT LEVEL=8.
    reg.add_model_factory({"bjt", 8, 0,
        [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
            return std::make_unique<Circuit::TypedModelCardHolder<HICUM2ModelCard>>(
                to_hicum2_card(card), card.name, card.type);
        }});

    // Device builder
    reg.add_device_builder({
        'q', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<HICUM2ModelCard>*>(&holder);
            if (!h) return nullptr;
            const bool has_temp = nodes.size() > 4;
            auto dev = HICUM2Device::make(std::string(name), nodes[0], nodes[1],
                                        nodes[2], nodes[3],
                                        has_temp ? nodes[4] : GROUND_INTERNAL,
                                        has_temp, *h->card);
            if (auto it = params.find("off"); it != params.end() && it->second != 0.0)
                dev->set_instance_param("off", 1.0);
            return dev;
        }
    });
}

} // namespace neospice
