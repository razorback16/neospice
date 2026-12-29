#pragma once
#include "devices/device_registry.hpp"

namespace neospice {

struct ParsedHFET : ParsedElement {
    int32_t nd = GROUND_INTERNAL;
    int32_t ng = GROUND_INTERNAL;
    int32_t ns = GROUND_INTERNAL;
    double length = 1e-6, width = 20e-6, m = 1.0, area = 1.0;
    bool length_given = false, width_given = false, m_given = false, area_given = false;
    double ic_vds = 0, ic_vgs = 0;
    bool ic_vds_given = false, ic_vgs_given = false;
    // ngspice 47 INP2Z applies an unlabeled leading value as AREA except on
    // MES instances, which ignore it.
    bool area_from_leading_value = false;
    bool off = false;
    /// TEMP and DTEMP from the element line, applied through the instance
    /// table (INPdevParse); a level without them rejects the card.
    std::vector<std::pair<std::string, double>> instance_options;
    /// Element parameters only MESA's instance table has (TD and TS).
    std::vector<std::pair<std::string, double>> mesa_options;
    /// The element line gave IC=; only MES and the HFETs accept it.
    bool ic_vector_given = false;
};

std::unique_ptr<ParsedElement> parse_hfet_element(
    const std::vector<std::string>& tokens, ParseContext& ctx);

void resolve_hfets(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx);

void register_hfet_parser(DeviceRegistry& reg);

} // namespace neospice
