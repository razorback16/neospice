#include "devices/bsim4v7/bsim4v7_model_card.hpp"
#include "devices/bsim4v7/bsim4v7_def.hpp"
#include "devices/bsim4v7/bsim4v7_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BSIM4v7ModelCard> to_bsim4_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM4v7ModelCard>();
    auto& ucb = out->ucb;

    // ngspice 47 INPdomodel (inpdomod.c:297-314, case 14/54): VERSION 4.7
    // selects BSIM4v7, 4.8 or none BSIM4 (4.8.x). neospice evaluates both with
    // its BSIM4v7 code, but the setup/load position follows the 47 type.
    // VERSION 4.0-4.6 and unknown texts are refused before this conversion
    // (mosfet_common.cpp check_bsim4_version).
    {
        const std::string version = ngspice_model_version(card);
        out->ngspice_type = version.rfind("4.7", 0) == 0 ? NgspiceDeviceType::bsim4v7
                                                         : NgspiceDeviceType::bsim4;
    }

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.BSIM4v7type = validate_model_type(card, types);
    ucb.BSIM4v7typeGiven = 1;

    namespace S = bsim4v7::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim4v7::BSIM4v7mPTable, bsim4v7::BSIM4v7mPTSize,
        bsim4v7::BSIM4v7mParam, "BSIM4v7", out.get(),
        bsim4v7::BSIM4v7pTable, bsim4v7::BSIM4v7pTSize);

    return out;
}

} // namespace neospice
