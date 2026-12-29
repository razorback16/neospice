#include "devices/bsim3v0/bsim3v0_model_card.hpp"
#include "devices/bsim3v0/bsim3v0_def.hpp"
#include "devices/bsim3v0/bsim3v0_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BSIM3v0ModelCard> to_bsim3v0_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM3v0ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.BSIM3v0type = validate_model_type(card, types);
    ucb.BSIM3v0typeGiven = 1;
    ucb.BSIM3v0modName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim3v0::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim3v0::BSIM3v0mPTable, bsim3v0::BSIM3v0mPTSize,
        bsim3v0::BSIM3v0mParam, "BSIM3v0", out.get(),
        bsim3v0::BSIM3v0pTable, bsim3v0::BSIM3v0pTSize);

    return out;
}

} // namespace neospice
