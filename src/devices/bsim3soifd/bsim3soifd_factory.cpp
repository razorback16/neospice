#include "bsim3soifd_device.hpp"
#include "bsim3soifd_model_card.hpp"
#include "devices/device.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_bsim3soifd(DeviceRegistry& reg) {
    // Model card factory: LEVEL 55
    auto factory = [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
        return std::make_unique<Circuit::TypedModelCardHolder<B3SOIFDModelCard>>(
            to_bsim3soifd_card(card), card.name, card.type);
    };
    reg.add_model_factory({"mos", 55, 0, factory});

    // Device builder: nodes are d, g, s, e and then the optional fifth, sixth
    // and seventh terminals in instance-line order. ngspice 47 binds those by
    // position to the instance's bNodeExt, tempNodeExt and pNodeExt (the
    // declaration order of b3soifddef.h). Terminals not passed are absent, as
    // inp2m.c leaves them at -1.
    reg.add_device_builder({
        'm', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<B3SOIFDModelCard>*>(&holder);
            if (!h) return nullptr;
            B3SOIFDDevice::Geom geom;
            if (auto it = params.find("w"); it != params.end()) { geom.W = it->second; geom.wGiven = true; }
            if (auto it = params.find("l"); it != params.end()) { geom.L = it->second; geom.lGiven = true; }
            if (nodes.size() < 4 || nodes.size() > 7) return nullptr;
            const auto opt = [&](std::size_t i) {
                return i < nodes.size() ? nodes[i] : B3SOIFDDevice::ABSENT_NODE;
            };
            return B3SOIFDDevice::make(std::string(name), nodes[0], nodes[1], nodes[2],
                                     nodes[3], opt(4), opt(5), opt(6),
                                     geom, *h->card);
        }
    });
}

} // namespace neospice
