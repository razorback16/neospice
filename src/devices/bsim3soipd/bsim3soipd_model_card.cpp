#include "devices/bsim3soipd/bsim3soipd_model_card.hpp"
#include "devices/bsim3soipd/bsim3soipd_def.hpp"
#include "devices/bsim3soipd/bsim3soipd_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

// ngspice 47 INPdomodel selects this device (B3SOIPD) for LEVEL 57.
std::unique_ptr<B3SOIPDModelCard> to_bsim3soipd_card(const ModelCard& card) {
    auto out = std::make_unique<B3SOIPDModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.B3SOIPDtype = validate_model_type(card, types);
    ucb.B3SOIPDtypeGiven = 1;
    // b3soipdcheck.c and b3soipdtemp.c print the model name.
    ucb.B3SOIPDmodName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim3soipd::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim3soipd::B3SOIPDmPTable, bsim3soipd::B3SOIPDmPTSize,
        bsim3soipd::B3SOIPDmParam, "B3SOIPD", out.get(),
        bsim3soipd::B3SOIPDpTable, bsim3soipd::B3SOIPDpTSize);

    return out;
}

} // namespace neospice
