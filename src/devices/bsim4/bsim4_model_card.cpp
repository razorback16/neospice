#include "devices/bsim4/bsim4_model_card.hpp"
#include "devices/bsim4/bsim4_def.hpp"
#include "devices/bsim4/bsim4_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

// ngspice 47 INPdomodel (inpdomod.c:297-314, cases 14 and 54) selects this
// device (BSIM4, 4.8.x) for VERSION "default" (also an absent VERSION) or a
// VERSION text that starts with 4.8; mosfet_common.cpp bsim4_selects_v7
// makes that choice.
std::unique_ptr<BSIM4ModelCard> to_bsim4_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM4ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.BSIM4type = validate_model_type(card, types);
    ucb.BSIM4typeGiven = 1;
    // b4check.c and b4temp.c print the model name.
    ucb.BSIM4modName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim4::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim4::BSIM4mPTable, bsim4::BSIM4mPTSize,
        bsim4::BSIM4mParam, "BSIM4", out.get(),
        bsim4::BSIM4pTable, bsim4::BSIM4pTSize,
        // b4mpar.c BSIM4_MOD_VERSION keeps the version text, which b4set.c
        // and b4check.c compare by prefix.
        [card_out = out.get()](std::string text) {
            return card_out->string_params.emplace_back(std::move(text)).c_str();
        });

    return out;
}

} // namespace neospice
