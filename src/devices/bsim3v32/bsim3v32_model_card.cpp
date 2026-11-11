#include "devices/bsim3v32/bsim3v32_model_card.hpp"
#include "devices/bsim3v32/bsim3v32_def.hpp"
#include "devices/bsim3v32/bsim3v32_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<BSIM3v32ModelCard> to_bsim3v32_card(const ModelCard& card) {
    auto out = std::make_unique<BSIM3v32ModelCard>();
    auto& ucb = out->ucb;

    // ngspice 47 INPdomodel (inpdomod.c, case 8/49) sends VERSION 3.0 to
    // BSIM3v0 and 3.1 to BSIM3v1. neospice evaluates both with its BSIM3v32
    // code, but the setup/load position follows the 47 type.
    {
        const std::string version = ngspice_model_version(card);
        if (version.rfind("3.0", 0) == 0)
            out->ngspice_type = NgspiceDeviceType::bsim3v0;
        else if (version.rfind("3.1", 0) == 0)
            out->ngspice_type = NgspiceDeviceType::bsim3v1;
    }

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.BSIM3v32type = validate_model_type(card, types);
    ucb.BSIM3v32typeGiven = 1;

    namespace S = bsim3v32::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, bsim3v32::BSIM3v32mPTable, bsim3v32::BSIM3v32mPTSize,
        bsim3v32::BSIM3v32mParam, "BSIM3v32", out.get(),
        bsim3v32::BSIM3v32pTable, bsim3v32::BSIM3v32pTSize,
        // b3v32mpar.c BSIM3v32_MOD_VERSION keeps the version text, which
        // b3v32set.c and b3v32check.c compare by prefix.
        [card_out = out.get()](std::string text) {
            return card_out->string_params.emplace_back(std::move(text)).c_str();
        });

    return out;
}

} // namespace neospice
