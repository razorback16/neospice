#include "dio_device.hpp"
#include "dio_model_card.hpp"
#include "devices/device_registry.hpp"

namespace neospice {

void register_dio(DeviceRegistry& reg) {
    // Model card factory
    reg.add_model_factory({
        "d", 0, 0,
        [](const ModelCard& card) -> std::unique_ptr<Circuit::ModelCardHolder> {
            return std::make_unique<Circuit::TypedModelCardHolder<DIOModelCard>>(
                to_dio_card(card), card.name, card.type);
        }
    });

    // Device builder
    reg.add_device_builder({
        'd', 0,
        [](std::string_view name,
           std::span<const int32_t> nodes,
           const std::unordered_map<std::string, double>& params,
           Circuit::ModelCardHolder& holder) -> std::unique_ptr<Device> {
            auto* h = dynamic_cast<Circuit::TypedModelCardHolder<DIOModelCard>*>(&holder);
            if (!h) return nullptr;
            DIODevice::Geom geom;
            if (auto it = params.find("temp"); it != params.end()) geom.temp = it->second;
            if (auto it = params.find("dtemp"); it != params.end()) geom.dtemp = it->second;
            const auto given = [&](const char* key, double& value, bool& flag) {
                if (auto it = params.find(key); it != params.end()) {
                    value = it->second;
                    flag = true;
                }
            };
            given("area", geom.area, geom.area_given);
            given("pj", geom.pj, geom.pj_given);
            given("perim", geom.pj, geom.pj_given);
            given("w", geom.w, geom.w_given);
            given("l", geom.l, geom.l_given);
            given("m", geom.m, geom.m_given);
            given("lm", geom.lm, geom.lm_given);
            given("lp", geom.lp, geom.lp_given);
            given("wm", geom.wm, geom.wm_given);
            given("wp", geom.wp, geom.wp_given);
            if (auto it = params.find("off"); it != params.end()) geom.off = it->second != 0.0;
            if (auto it = params.find("thermal"); it != params.end())
                geom.thermal = it->second != 0.0;
            std::optional<int32_t> tj;
            if (nodes.size() > 2) tj = nodes[2];
            return DIODevice::make(std::string(name), nodes[0], nodes[1],
                                   geom, *h->card, tj);
        }
    });
}

} // namespace neospice
