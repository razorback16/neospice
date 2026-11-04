#include "devices/bjt/bjt_model_card.hpp"
#include "devices/bjt/bjt_def.hpp"
#include "devices/bjt/bjt_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BJTModelCard> to_bjt_card(const ModelCard& card) {
    auto out = std::make_unique<BJTModelCard>();
    auto& ucb = out->ucb;

    // LPNP (lateral PNP) maps to PNP polarity; ngspice rewrites it to
    // "PNP ... subs=-1" (inpcompat.c:789), and neospice's setup already
    // defaults any PNP to a LATERAL substrate, so no extra handling is needed.
    constexpr ModelCardTypeEntry types[] = {{"npn", 1}, {"pnp", -1}, {"lpnp", -1}};
    ucb.BJTtype = validate_model_type(card, types);

    namespace S = bjt::Shim;
    // ngspice 47 inpgmod.c create_model: a keyword that is not a model
    // parameter but is a settable instance parameter becomes an instance
    // default ("m" and "level" are discarded). They are applied to every
    // instance before its own element-line parameters (inpdpar.c).
    constexpr int kIfSet = 0x200;
    auto is_model_param = [](const std::string& key) {
        for (int i = 0; i < bjt::BJTmPTSize; ++i)
            if (key == bjt::BJTmPTable[i].keyword) return true;
        return false;
    };
    ModelCard model_only = card;
    for (const auto& [key, val] : card.params) {
        if (key == "level" || is_model_param(key)) continue;
        if (key == "m") { model_only.params.erase(key); continue; }
        for (int i = 0; i < bjt::BJTpTSize; ++i) {
            if (key != bjt::BJTpTable[i].keyword) continue;
            if (bjt::BJTpTable[i].dataType & kIfSet)
                out->instance_defaults.emplace_back(key, val);
            model_only.params.erase(key);
            break;
        }
    }
    convert_model_card_params<S::IfParm, S::IfValue>(
        model_only, ucb, bjt::BJTmPTable, bjt::BJTmPTSize,
        bjt::BJTmParam, "BJT", out.get());

    // PSpice T_ABS / T_REL_GLOBAL / T_MEASURED are only recognized in
    // PSpice-compatibility mode; see apply_bjt_pspice_temperature().

    return out;
}

void apply_bjt_pspice_temperature(const ModelCard& card, BJTModelCard& out) {
    // ngspice 47 inpcompat.c rewrites, on each .model line, the first of
    // T_ABS -> temp, T_REL_GLOBAL -> dtemp, T_MEASURED -> tnom (an else-if
    // chain: only one is replaced). temp and dtemp are BJT instance
    // parameters and so become instance defaults; tnom is a model parameter.
    if (card.t_abs) {
        out.instance_defaults.emplace_back("temp", *card.t_abs);
    } else if (card.t_rel_global) {
        out.instance_defaults.emplace_back("dtemp", *card.t_rel_global);
    } else if (card.t_measured) {
        bjt::Shim::IfValue v{};
        v.rValue = *card.t_measured;
        bjt::BJTmParam(bjt::BJT_MOD_TNOM, &v, &out.ucb);
    }
}

} // namespace neospice
