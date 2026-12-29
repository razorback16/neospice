#pragma once
#include "devices/switch.hpp"
#include "devices/resistor_model.hpp"
#include "devices/capacitor_model.hpp"
#include "devices/inductor_model.hpp"
#include "parser/tokenizer.hpp"
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace neospice {

/// PSpice DEV/LOT tolerance annotation on a .MODEL parameter.
/// Preserved for round-trip fidelity; not used in simulation.
struct ToleranceAnnotation {
    std::string param_name;
    std::string kind;          // "dev" or "lot"
    std::string distribution;  // "gauss", "uniform", or custom name (empty = default)
    double value = 0.0;
    bool is_percent = false;
};

/// One parameter-field token of a .model line, after the model type, as
/// ngspice 47 create_model (inpgmod.c) reads it with INPgetTok: '=', '(',
/// ')' and ',' separate tokens and are not tokens themselves.
struct ModelCardToken {
    std::string text;              // Lowercase token text.
    std::optional<double> number;  // INPevaluate result when the token is a number
                                   // (numparam has substituted expressions).
    bool deferred = false;         // TEMPER expression, applied by the temperature pass.
};

struct ModelCard {
    std::string name;
    std::string type; // "d", "nmos", "pmos", "npn", "pnp" (lowercase)
    int source_order = 0; // Flat .model card order after subcircuit expansion.
    int setup_order = -1; // Order in which an instance first references it.
    [[nodiscard]] int effective_setup_order() const {
        return setup_order >= 0 ? setup_order : source_order;
    }
    // The card was written VSWITCH or ISWITCH. Only that spelling goes through
    // the PSpice translation of inpcompat.c.
    bool pspice_switch = false;
    std::string ako_base; // PSpice AKO: base model name (empty if not AKO)
    // Stored lowercase for case-insensitive lookup.  Values are parsed as
    // doubles; integer/flag BSIM4 parameters cast from double at dispatch.
    std::unordered_map<std::string, double> params;
    // Names that appeared with no value after them. They are stored in
    // params as 1.0 (a flag); a real or integer parameter of the device
    // reads 0 instead, as ngspice's INPevaluate does on a missing number.
    std::unordered_set<std::string> valueless_params;
    // Preserve source order and duplicate assignments. ngspice evaluates
    // deferred temperature expressions after ordinary parameters, in reverse
    // order, so the first temperature assignment takes final precedence.
    // Constants are substituted before these expressions are stored.
    std::vector<std::pair<std::string, std::string>> temperature_expressions;

    // Parameter tokens in source order, which convert_model_card_params walks
    // as create_model does: the device tables decide how many tokens each
    // name consumes. DEV/LOT annotations are removed. Empty for a card built
    // in code, which is then read from params.
    std::vector<ModelCardToken> tokens;

    // PSpice tolerance annotations (DEV/LOT on parameters)
    std::vector<ToleranceAnnotation> tolerances;

    // PSpice temperature metadata
    std::optional<double> t_measured;
    std::optional<double> t_abs;
    std::optional<double> t_rel_global;
    std::optional<double> t_rel_local;
};

ModelCard parse_model_card(const std::vector<std::string>& tokens,
                          const std::unordered_map<std::string, double>& params = {},
                          bool pspice_temperature_alias = false,
                          bool ps_mos_level_remap = false);

/// The token stream of a card built in code (no source line): each parameter
/// name in sorted order, followed by its value unless it was given without one.
std::vector<ModelCardToken> model_card_tokens_from_params(const ModelCard& card);

/// Convert a LEVEL model parameter to the device level as ngspice 47
/// INPfindLev (inpfindl.c) does: round with (int)(x + 0.5), and use level 1
/// for a value below 0 or above 99.
int model_level_value(double value);

/// Detect the MOSFET level from a parsed .model card.
/// Returns 1 for MOS1, 14 (default) for BSIM4.
/// Only valid for NMOS/PMOS type cards.
int detect_mosfet_level(const ModelCard& card);

/// Translate a parsed .model card (SW or CSW) into a SwitchModel.
/// card.type must be "sw" (voltage-controlled) or "csw" (current-controlled).
/// Throws ParseError for unsupported model types.
SwitchModel to_switch_model(const ModelCard& card);

/// Translate a parsed .model card (R) into a ResistorModel.
ResistorModel to_resistor_model(const ModelCard& card);

/// Translate a parsed .model card (C) into a CapacitorModel.
CapacitorModel to_capacitor_model(const ModelCard& card);

/// Translate a parsed .model card (L) into an InductorModel.
InductorModel to_inductor_model(const ModelCard& card);

// ---------------------------------------------------------------------------
// Backward-compatible forward declarations for per-device to_xxx_card()
// functions.  The implementations now live in each device's *_model_card.cpp
// file; callers that only need the declaration can include this header
// without pulling in the full device headers.
// ---------------------------------------------------------------------------
struct BSIM4v5ModelCard;
struct BSIM4v6ModelCard;
struct BSIM4v7ModelCard;
struct MOS1ModelCard;
struct MOS2ModelCard;
struct MOS3ModelCard;
struct BSIM1ModelCard;
struct BSIM2ModelCard;
struct MOS6ModelCard;
struct MOS9ModelCard;
struct BSIM3ModelCard;
struct BSIM3v0ModelCard;
struct BSIM3v1ModelCard;
struct BSIM3v32ModelCard;
struct BJTModelCard;
struct JFETModelCard;
struct DIOModelCard;
struct VBICModelCard;
struct HICUM2ModelCard;
struct HFET2ModelCard;

std::unique_ptr<BSIM4v5ModelCard> to_bsim4v5_card(const ModelCard& card);
std::unique_ptr<BSIM4v6ModelCard> to_bsim4v6_card(const ModelCard& card);
std::unique_ptr<BSIM4v7ModelCard> to_bsim4v7_card(const ModelCard& card);
std::unique_ptr<MOS1ModelCard> to_mos1_card(const ModelCard& card);
std::unique_ptr<MOS2ModelCard> to_mos2_card(const ModelCard& card);
std::unique_ptr<MOS3ModelCard> to_mos3_card(const ModelCard& card);
std::unique_ptr<BSIM1ModelCard> to_bsim1_card(const ModelCard& card);
std::unique_ptr<BSIM2ModelCard> to_bsim2_card(const ModelCard& card);
std::unique_ptr<MOS6ModelCard> to_mos6_card(const ModelCard& card);
std::unique_ptr<MOS9ModelCard> to_mos9_card(const ModelCard& card);
std::unique_ptr<BSIM3ModelCard> to_bsim3_card(const ModelCard& card);
std::unique_ptr<BSIM3v0ModelCard> to_bsim3v0_card(const ModelCard& card);
std::unique_ptr<BSIM3v1ModelCard> to_bsim3v1_card(const ModelCard& card);
std::unique_ptr<BSIM3v32ModelCard> to_bsim3v32_card(const ModelCard& card);
std::unique_ptr<BJTModelCard> to_bjt_card(const ModelCard& card);
std::unique_ptr<JFETModelCard> to_jfet_card(const ModelCard& card);
std::unique_ptr<DIOModelCard> to_dio_card(const ModelCard& card);
std::unique_ptr<VBICModelCard> to_vbic_card(const ModelCard& card);
std::unique_ptr<HICUM2ModelCard> to_hicum2_card(const ModelCard& card);
std::unique_ptr<HFET2ModelCard> to_hfet2_card(const ModelCard& card);

} // namespace neospice
