#include "devices/bsim4v6/bsim4v6_model_card.hpp"
#include "devices/bsim4v6/bsim4v6_def.hpp"
#include "devices/bsim4v6/bsim4v6_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

// ngspice 47 INPdomodel (inpdomod.c:297-314, cases 14 and 54) selects this
// device (BSIM4v6) for a VERSION text that starts with 4.6;
// mosfet_common.cpp select_bsim4 makes that choice.
std::unique_ptr<BSIM4v6ModelCard> to_bsim4v6_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM4v6ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.BSIM4v6type = validate_model_type(card, types);
    ucb.BSIM4v6typeGiven = 1;
    // b4v6check.c and b4v6temp.c print the model name.
    ucb.BSIM4v6modName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim4v6::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim4v6::BSIM4v6mPTable, bsim4v6::BSIM4v6mPTSize,
        bsim4v6::BSIM4v6mParam, "BSIM4v6", out.get(),
        bsim4v6::BSIM4v6pTable, bsim4v6::BSIM4v6pTSize,
        // b4v6mpar.c BSIM4v6_MOD_VERSION keeps the version text, which
        // b4v6check.c compares by prefix.
        [card_out = out.get()](std::string text) {
            return card_out->string_params.emplace_back(std::move(text)).c_str();
        });

    return out;
}

} // namespace neospice
