#pragma once
#include "devices/device_registry.hpp"
#include "devices/bsim4v7/bsim4v7_device.hpp"

namespace neospice {

struct ParsedMosfet : ParsedElement {
    int32_t nd, ng, ns, nb;
    int32_t nsub = GROUND_INTERNAL;
    bool nsub_given = false;
    int32_t npnode = GROUND_INTERNAL;
    int32_t nbulk = GROUND_INTERNAL;
    bool nbulk_given = false;
    /// 7th terminal (BSIMSOI temperature node, ngspice 47 B4SOInames).
    int32_t ntemp = GROUND_INTERNAL;
    bool ntemp_given = false;
    BSIM4v7Device::Geom geom;
    bool wGiven = false, lGiven = false;
    // Instance initial conditions from ic=VDS,VGS,VBS
    double ic_vds = 0.0, ic_vgs = 0.0, ic_vbs = 0.0;
    bool ic_vds_given = false, ic_vgs_given = false, ic_vbs_given = false;
    /// ngspice 47 VDMOS instance flag enabling self-heating (vdmosset.c:401,
    /// active only when the model also gives Rthjc).
    bool thermal_flag = false;
    /// Every element-line key that is not geometry or ic (TEMP, DTEMP, OFF,
    /// DELVTO, MULU0, ...), applied through the device's own ngspice
    /// parameter table after construction, as INPdevParse does. A level
    /// whose table lacks one is rejected, as ngspice 47 reports "unknown
    /// parameter".
    std::vector<std::pair<std::string, double>> instance_options;
    /// Geometry keywords of the element line in source order. They are
    /// applied through the instance table after the .model line's instance
    /// defaults (INPdevParse, inpdpar.c), which sets each given flag by
    /// presence. A keyword missing from a level's table is rejected.
    std::vector<std::pair<std::string, double>> geometry_params;
};

std::unique_ptr<ParsedElement> parse_mosfet_element(
    const std::vector<std::string>& tokens, ParseContext& ctx);

void resolve_mosfets(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx);

void register_mosfet_parser(DeviceRegistry& reg);

/// ngspice 47 INPdomodel (inpdomod.c:297-314) BSIM4 choice for LEVEL 14 or
/// 54: true for BSIM4v7 (VERSION 4.7), false for BSIM4 ("default" or 4.8).
/// VERSION 4.0 to 4.6 throws UnsupportedInputError (BSIM4v5, BSIM4v6) and any
/// other text ParseError, both reported at `line`.
bool bsim4_selects_v7(const ModelCard& card, int line);

} // namespace neospice
