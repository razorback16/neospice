#include "bsim4_device.hpp"
#include "bsim4_model_card.hpp"
#include "devices/bsim4v5/bsim4v5_model_card.hpp"
#include "devices/bsim4v6/bsim4v6_model_card.hpp"
#include "devices/bsim4v7/bsim4v7_model_card.hpp"
#include "devices/device_registry.hpp"
#include "devices/mosfet_common.hpp"

namespace neospice {

void register_bsim4(DeviceRegistry& reg) {
    // Model card factory — LEVEL 14 and 54 with the inpdomod.c VERSION choice:
    // 4.0 to 4.5 select BSIM4v5, 4.6 BSIM4v6, 4.7 BSIM4v7, "default" or 4.8 BSIM4 (4.8.x).
    auto factory = [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
        const auto kind = select_bsim4(card, 0);
        if (kind == Bsim4Kind::v5)
            return std::make_unique<Circuit::TypedModelCardHolder<BSIM4v5ModelCard>>(
                to_bsim4v5_card(card), card.name, card.type);
        if (kind == Bsim4Kind::v6)
            return std::make_unique<Circuit::TypedModelCardHolder<BSIM4v6ModelCard>>(
                to_bsim4v6_card(card), card.name, card.type);
        if (kind == Bsim4Kind::v7)
            return std::make_unique<Circuit::TypedModelCardHolder<BSIM4v7ModelCard>>(
                to_bsim4v7_card(card), card.name, card.type);
        return std::make_unique<Circuit::TypedModelCardHolder<BSIM4ModelCard>>(
            to_bsim4_card(card), card.name, card.type);
    };
    reg.add_model_factory({"mos", 14, 0, factory});
    reg.add_model_factory({"mos", 54, 0, factory});

    // Device builder — only builds BSIM4 (not BSIM4v5, BSIM4v6 or BSIM4v7)
    reg.add_device_builder({
        'm', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<BSIM4ModelCard>*>(&holder);
            if (!h) return nullptr;
            BSIM4Device::Geom geom;
            if (auto it = params.find("w"); it != params.end()) { geom.W = it->second; geom.wGiven = true; }
            if (auto it = params.find("l"); it != params.end()) { geom.L = it->second; geom.lGiven = true; }
            return BSIM4Device::make(std::string(name), nodes[0], nodes[1],
                                     nodes[2], nodes[3], geom, *h->card);
        }
    });
}

} // namespace neospice
