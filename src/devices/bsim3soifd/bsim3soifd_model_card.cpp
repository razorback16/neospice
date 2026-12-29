#include "devices/bsim3soifd/bsim3soifd_model_card.hpp"
#include "devices/bsim3soifd/bsim3soifd_def.hpp"
#include "devices/bsim3soifd/bsim3soifd_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

// ngspice 47 INPdomodel selects this device (B3SOIFD) for LEVEL 55.
std::unique_ptr<B3SOIFDModelCard> to_bsim3soifd_card(const ModelCard& card) {
    auto out = std::make_unique<B3SOIFDModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.B3SOIFDtype = validate_model_type(card, types);
    ucb.B3SOIFDtypeGiven = 1;
    // b3soifdcheck.c and b3soifdtemp.c print the model name.
    ucb.B3SOIFDmodName = out->string_params.emplace_back(card.name).c_str();

    namespace S = bsim3soifd::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim3soifd::B3SOIFDmPTable, bsim3soifd::B3SOIFDmPTSize,
        bsim3soifd::B3SOIFDmParam, "B3SOIFD", out.get(),
        bsim3soifd::B3SOIFDpTable, bsim3soifd::B3SOIFDpTSize);

    return out;
}

} // namespace neospice
