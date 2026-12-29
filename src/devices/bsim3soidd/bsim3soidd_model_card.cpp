#include "devices/bsim3soidd/bsim3soidd_model_card.hpp"
#include "devices/bsim3soidd/bsim3soidd_def.hpp"
#include "devices/bsim3soidd/bsim3soidd_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

// ngspice 47 INPdomodel selects this device (B3SOIDD) for LEVEL 56.
std::unique_ptr<B3SOIDDModelCard> to_bsim3soidd_card(const ModelCard& card) {
    auto out = std::make_unique<B3SOIDDModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.B3SOIDDtype = validate_model_type(card, types);
    ucb.B3SOIDDtypeGiven = 1;
    // b3soiddcheck.c and b3soiddtemp.c print the model name.
    ucb.B3SOIDDmodName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim3soidd::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim3soidd::B3SOIDDmPTable, bsim3soidd::B3SOIDDmPTSize,
        bsim3soidd::B3SOIDDmParam, "B3SOIDD", out.get(),
        bsim3soidd::B3SOIDDpTable, bsim3soidd::B3SOIDDpTSize);

    return out;
}

} // namespace neospice
