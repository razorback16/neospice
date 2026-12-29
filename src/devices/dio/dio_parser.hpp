#pragma once
#include "devices/device_registry.hpp"
#include "devices/dio/dio_device.hpp"

namespace neospice {

struct ParsedDiode : ParsedElement {
    int32_t anode = GROUND_INTERNAL;
    int32_t cathode = GROUND_INTERNAL;
    std::optional<int32_t> tj;  // self-heating node, the optional third terminal
    DIODevice::Geom geom;
    double ic_vd = 0.0;
    bool ic_vd_given = false;
    // ngspice 47 finds the model name on this card (get_number_terminals).
    bool model_name_found = true;
};

std::unique_ptr<ParsedElement> parse_diode_element(
    const std::vector<std::string>& tokens, ParseContext& ctx);

void resolve_diodes(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx);

void register_dio_parser(DeviceRegistry& reg);

} // namespace neospice
