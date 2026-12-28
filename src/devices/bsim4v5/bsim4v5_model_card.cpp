#include "devices/bsim4v5/bsim4v5_model_card.hpp"
#include "devices/bsim4v5/bsim4v5_def.hpp"
#include "devices/bsim4v5/bsim4v5_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

// ngspice 47 INPdomodel (inpdomod.c:297-314, cases 14 and 54) selects this
// device (BSIM4v5) for a VERSION text that starts with 4.0 to 4.5;
// mosfet_common.cpp select_bsim4 makes that choice.
std::unique_ptr<BSIM4v5ModelCard> to_bsim4v5_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM4v5ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.BSIM4v5type = validate_model_type(card, types);
    ucb.BSIM4v5typeGiven = 1;
    // b4v5check.c and b4v5temp.c print the model name.
    ucb.BSIM4v5modName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim4v5::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim4v5::BSIM4v5mPTable, bsim4v5::BSIM4v5mPTSize,
        bsim4v5::BSIM4v5mParam, "BSIM4v5", out.get(),
        bsim4v5::BSIM4v5pTable, bsim4v5::BSIM4v5pTSize,
        // b4v5mpar.c BSIM4v5_MOD_VERSION keeps the version text, which
        // b4v5check.c compares by prefix.
        [card_out = out.get()](std::string text) {
            return card_out->string_params.emplace_back(std::move(text)).c_str();
        });

    return out;
}

} // namespace neospice
