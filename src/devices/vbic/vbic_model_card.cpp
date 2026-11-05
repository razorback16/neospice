#include "devices/vbic/vbic_model_card.hpp"
#include "devices/vbic/vbic_def.hpp"
#include "devices/vbic/vbic_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<VBICModelCard> to_vbic_card(const ModelCard& card) {
    auto out = std::make_unique<VBICModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"npn", 1}, {"pnp", -1}};
    ucb.VBICtype = validate_model_type(card, types);

    namespace S = vbic::Shim;
    // ngspice 47 inpgmod.c create_model: a keyword that is not a model
    // parameter but is a settable instance parameter becomes an instance
    // default ("m" and "level" are discarded). They are applied to every
    // instance before its own element-line parameters (inpdpar.c).
    constexpr int kIfSet = 0x200;
    auto is_model_param = [](const std::string& key) {
        for (int i = 0; i < vbic::VBICmPTSize; ++i)
            if (key == vbic::VBICmPTable[i].keyword) return true;
        return false;
    };
    ModelCard model_only = card;
    for (const auto& [key, val] : card.params) {
        if (key == "level" || is_model_param(key)) continue;
        if (key == "m") { model_only.params.erase(key); continue; }
        for (int i = 0; i < vbic::VBICpTSize; ++i) {
            if (key != vbic::VBICpTable[i].keyword) continue;
            if (vbic::VBICpTable[i].dataType & kIfSet)
                out->instance_defaults.emplace_back(key, val);
            model_only.params.erase(key);
            break;
        }
    }
    convert_model_card_params<S::IfParm, S::IfValue>(
        model_only, ucb, vbic::VBICmPTable, vbic::VBICmPTSize,
        vbic::VBICmParam, "VBIC", out.get());

    return out;
}

void apply_vbic_pspice_temperature(const ModelCard& card, VBICModelCard& out) {
    // ngspice 47 inpcompat.c rewrites, on each .model line, the first of
    // T_ABS -> temp, T_REL_GLOBAL -> dtemp, T_MEASURED -> tnom. "temp" is a
    // VBIC instance parameter and becomes an instance default; "dtemp" and
    // "tnom" are VBIC model parameters.
    if (card.t_abs) {
        out.instance_defaults.emplace_back("temp", *card.t_abs);
    } else if (card.t_rel_global) {
        vbic::Shim::IfValue v{};
        v.rValue = *card.t_rel_global;
        vbic::VBICmParam(vbic::VBIC_MOD_DTEMP, &v, &out.ucb);
    } else if (card.t_measured) {
        vbic::Shim::IfValue v{};
        v.rValue = *card.t_measured;
        vbic::VBICmParam(vbic::VBIC_MOD_TNOM, &v, &out.ucb);
    }
}

} // namespace neospice
