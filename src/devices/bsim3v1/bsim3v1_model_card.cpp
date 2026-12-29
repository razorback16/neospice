#include "devices/bsim3v1/bsim3v1_model_card.hpp"
#include "devices/bsim3v1/bsim3v1_def.hpp"
#include "devices/bsim3v1/bsim3v1_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BSIM3v1ModelCard> to_bsim3v1_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM3v1ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.BSIM3v1type = validate_model_type(card, types);
    ucb.BSIM3v1typeGiven = 1;
    ucb.BSIM3v1modName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim3v1::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim3v1::BSIM3v1mPTable, bsim3v1::BSIM3v1mPTSize,
        bsim3v1::BSIM3v1mParam, "BSIM3v1", out.get(),
        bsim3v1::BSIM3v1pTable, bsim3v1::BSIM3v1pTSize);

    return out;
}

} // namespace neospice
