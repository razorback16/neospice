#include "devices/mos6/mos6_model_card.hpp"
#include "devices/mos6/mos6_def.hpp"
#include "devices/mos6/mos6_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<MOS6ModelCard> to_mos6_card(const ModelCard& card) {
    auto out = std::make_unique<MOS6ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.MOS6type = validate_model_type(card, types);
    ucb.MOS6typeGiven = 1;

    // W, L and the other settable instance parameters on the card become
    // instance defaults (create_model, inpgmod.c).
    namespace S = mos6::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, mos6::MOS6mPTable, mos6::MOS6mPTSize,
        mos6::MOS6mParam, "MOS6", out.get(),
        mos6::MOS6pTable, mos6::MOS6pTSize);

    return out;
}

} // namespace neospice
