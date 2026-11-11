#include "devices/bsim4v7/bsim4v7_model_card.hpp"
#include "devices/bsim4v7/bsim4v7_def.hpp"
#include "devices/bsim4v7/bsim4v7_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BSIM4v7ModelCard> to_bsim4_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM4v7ModelCard>();
    auto& ucb = out->ucb;

    // ngspice 47 INPdomodel (inpdomod.c, case 14/54) picks the BSIM4
    // implementation by VERSION prefix: 4.0-4.5 BSIM4v5, 4.6 BSIM4v6, 4.7
    // BSIM4v7, 4.8 or none BSIM4. neospice evaluates every one with its
    // BSIM4v7 code, but the setup/load position follows the 47 type. 47
    // rejects any other VERSION; such a card keeps the BSIM4v7 position.
    {
        const std::string version = ngspice_model_version(card);
        auto has = [&](const char* p) { return version.rfind(p, 0) == 0; };
        if (has("4.0") || has("4.1") || has("4.2") || has("4.3") || has("4.4") || has("4.5"))
            out->ngspice_type = NgspiceDeviceType::bsim4v5;
        else if (has("4.6"))
            out->ngspice_type = NgspiceDeviceType::bsim4v6;
        else if (has("4.7"))
            out->ngspice_type = NgspiceDeviceType::bsim4v7;
        else if (version.find("default") != std::string::npos || has("4.8"))
            out->ngspice_type = NgspiceDeviceType::bsim4;
        else
            out->ngspice_type = NgspiceDeviceType::bsim4v7;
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
