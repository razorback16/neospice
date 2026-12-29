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
    /// Every value of ic=..., in order. SOI3 reads up to four (VDS, VGFS,
    /// VGBS, VBS).
    std::vector<double> ic_values;
    /// The fourth and fifth ic values (the B3SOI devices take VES and VPS).
    double ic_ves = 0.0, ic_vps = 0.0;
    bool ic_ves_given = false, ic_vps_given = false;
    /// Number of values the ic list gives.
    int ic_count = 0;
    /// ngspice 47 VDMOS instance flag enabling self-heating (vdmosset.c:401,
    /// active only when the model also gives Rthjc).
    bool thermal_flag = false;
    bool nb_given = false;  // false on a three-terminal VDMOS card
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

/// The BSIM3 devices of ngspice 47.
enum class Bsim3Kind { v0, v1, v32, v33 };

/// The device that ngspice 47 INPdomodel selects by the VERSION prefix of a
/// LEVEL 8 or 49 card: BSIM3v0 (3.0), BSIM3v1 (3.1), BSIM3v32 (3.2) or BSIM3
/// (absent, "default" or 3.3). Any other text is a ParseError reported at
/// `line`.
Bsim3Kind select_bsim3(const ModelCard& card, int line);

/// The BSIM4 devices of ngspice 47 that neospice has.
enum class Bsim4Kind { v5, v6, v7, v48 };

/// The device that ngspice 47 INPdomodel selects by the VERSION prefix of a
/// LEVEL 14 or 54 card: BSIM4v5 (4.0 to 4.5), BSIM4v6 (4.6), BSIM4v7 (4.7) or
/// BSIM4 (absent, "default" or 4.8). Any other text throws ParseError. `line`
/// goes into the message.
Bsim4Kind select_bsim4(const ModelCard& card, int line);

/// The HiSIM_HV devices of ngspice 47.
enum class HisimhvKind { v1, v2 };

/// The device that ngspice 47 INPdomodel (inpdomod.c case 73) selects by the
/// VERSION prefix of a LEVEL 73 card: HiSIM_HV 1.x (1.1, 1.2) or HiSIM_HV 2.x
/// ("default", 2.0, 2.1, 2.2). Any other text throws ParseError, reported at
/// `line`.
HisimhvKind select_hisimhv(const ModelCard& card, int line);

} // namespace neospice
