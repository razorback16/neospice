#pragma once
#include "devices/device_registry.hpp"
#include "devices/bjt/bjt_device.hpp"

namespace neospice {

struct ParsedBJT : ParsedElement {
    int32_t nc, nb, ne, ns;  // collector, base, emitter, substrate
    int32_t nt = -1;         // thermal node (VBIC and HICUM fifth terminal)
    bool nt_given = false;
    BJTDevice::Geom geom;
    double ic_vbe = 0.0, ic_vce = 0.0;
    bool ic_vbe_given = false, ic_vce_given = false;
    double ic_vcs = 0.0;     // third IC entry (HICUM)
    bool ic_vcs_given = false;
    size_t ic_count = 0;     // number of IC entries on the element line
    /// Element-line parameters in order, applied to a BJT (Gummel-Poon), VBIC
    /// or HICUM instance through its ngspice instance table (inpdpar.c). A leading
    /// unlabeled number is stored as "area" and applied last (inp2q.c).
    std::vector<std::pair<std::string, double>> instance_options;
    bool leading_area_given = false;
    double leading_area = 0.0;
};

std::unique_ptr<ParsedElement> parse_bjt_element(
    const std::vector<std::string>& tokens, ParseContext& ctx);

void resolve_bjts(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx);

void register_bjt_parser(DeviceRegistry& reg);

} // namespace neospice
