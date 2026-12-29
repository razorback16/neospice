#include "devices/mesa/mesa_model_card.hpp"
#include "devices/mesa/mesa_def.hpp"
#include "devices/mesa/mesa_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<MESAModelCard> to_mesa_card(const ModelCard& card) {
    auto out = std::make_unique<MESAModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmf", 1}, {"pmf", -1}};
    ucb.MESAtype = validate_model_type(card, types);

    namespace S = mesa::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, mesa::MESAmPTable, mesa::MESAmPTSize,
        mesa::MESAmParam, "MESA", out.get(),
        mesa::MESApTable, mesa::MESApTSize);

    return out;
}

} // namespace neospice
