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
    // A settable instance parameter on the card becomes an instance default
    // (create_model, inpgmod.c), applied before the element line's own
    // parameters (inpdpar.c). PSpice T_ABS, T_REL_GLOBAL and T_MEASURED are
    // renamed to temp, dtemp and tnom in compatibility mode before this.
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, vbic::VBICmPTable, vbic::VBICmPTSize,
        vbic::VBICmParam, "VBIC", out.get(),
        vbic::VBICpTable, vbic::VBICpTSize);

    return out;
}

} // namespace neospice
