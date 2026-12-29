#include "devices/bsim2/bsim2_model_card.hpp"
#include "devices/bsim2/bsim2_def.hpp"
#include "devices/bsim2/bsim2_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BSIM2ModelCard> to_bsim2_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM2ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.B2type = validate_model_type(card, types);
    ucb.B2typeGiven = 1;
    ucb.B2modName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim2::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim2::B2mPTable, bsim2::B2mPTSize,
        bsim2::B2mParam, "B2", out.get(),
        bsim2::B2pTable, bsim2::B2pTSize);

    return out;
}

} // namespace neospice
