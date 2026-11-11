#include "devices/hisimhv/hisimhv_model_card.hpp"
#include "devices/hisimhv/hisimhv_def.hpp"
#include "devices/hisimhv/hisimhv_shim.hpp"
#include "devices/model_card_utils.hpp"
#include "core/types.hpp"
#include <cstdio>
#include <string>

namespace neospice {

std::unique_ptr<HSMHVModelCard> to_hisimhv_card(const ModelCard& card) {
    // ngspice 47 INPdomodel (inpdomod.c:371-381, case 73): VERSION 1.1 or 1.2
    // selects HiSIMHV1, which neospice does not implement, so such a card is
    // refused as UnsupportedInputError. "default" and 2.0, 2.1, 2.2 select
    // HiSIMHV2 (2.20). Any other VERSION leaves the type unset and 47 reports
    // "Device type HiSIMHV version X not available in this binary"; the first
    // M card that uses the model then fails. This conversion runs only for a
    // model that an instance uses, so an unused card stays harmless as in 47.
    const std::string version = ngspice_model_version(card);
    auto has = [&](const char* p) { return version.rfind(p, 0) == 0; };
    if (has("1.1") || has("1.2")) {
        throw UnsupportedInputError(
            "Model '" + card.name + "': LEVEL=73 VERSION=" + version +
            " selects HiSIM_HV 1.x (the ngspice 47 HiSIMHV1 model), which neospice does not "
            "implement; only HiSIM_HV 2.x (VERSION 2.0, 2.1, 2.2 or default) is available");
    }
    if (!(version.find("default") != std::string::npos || has("2.0") || has("2.1") ||
          has("2.2"))) {
        throw ParseError("Device type HiSIMHV version " + version +
                         " not available in this binary");
    }

    auto out = std::make_unique<HSMHVModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.HSMHV_type = validate_model_type(card, types);
    ucb.HSMHV_type_Given = 1;

    namespace S = hisimhv::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, hisimhv::HSMHVmPTable, hisimhv::HSMHVmPTSize,
        hisimhv::HSMHVmParam, "HSMHV", out.get(),
        hisimhv::HSMHVpTable, hisimhv::HSMHVpTSize);

    return out;
}

} // namespace neospice
