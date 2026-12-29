#include "devices/bsim1/bsim1_model_card.hpp"
#include "devices/bsim1/bsim1_def.hpp"
#include "devices/bsim1/bsim1_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BSIM1ModelCard> to_bsim1_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM1ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.B1type = validate_model_type(card, types);
    ucb.B1typeGiven = 1;
    ucb.B1modName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim1::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim1::B1mPTable, bsim1::B1mPTSize,
        bsim1::B1mParam, "B1", out.get(),
        bsim1::B1pTable, bsim1::B1pTSize);

    return out;
}

} // namespace neospice
