#include "devices/hicum2/hicum2_model_card.hpp"
#include "devices/hicum2/hicum2_def.hpp"
#include "devices/hicum2/hicum2_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<HICUM2ModelCard> to_hicum2_card(const ModelCard& card) {
    auto out = std::make_unique<HICUM2ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"npn", 1}, {"pnp", -1}};
    ucb.HICUMtype = validate_model_type(card, types);

    namespace S = hicum2::Shim;
    // A settable instance parameter on the card becomes an instance default
    // (create_model, inpgmod.c), applied before the element line's own
    // parameters (inpdpar.c). The VERSION text is kept but not
    // used: ngspice 47 has one HICUM level 2 implementation.
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, hicum2::HICUMmPTable, hicum2::HICUMmPTSize,
        hicum2::HICUMmParam, "HICUM", out.get(),
        hicum2::HICUMpTable, hicum2::HICUMpTSize,
        [card_out = out.get()](std::string text) {
            return card_out->string_params.emplace_back(std::move(text)).c_str();
        });

    return out;
}

} // namespace neospice
