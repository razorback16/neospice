#include "devices/hisimhv/hisimhv_model_card.hpp"
#include "devices/hisimhv/hisimhv_def.hpp"
#include "devices/hisimhv/hisimhv_shim.hpp"
#include "devices/model_card_utils.hpp"
#include "core/types.hpp"
#include <cstdio>
#include <string>

namespace neospice {

namespace {

// The VERSION text that ngspice 47 INPfindVer (inpfindv.c) reads from a
// .model line: the token after the "version" keyword, or "default" when the
// keyword is absent or has no value. One pair of quotes is removed, so a
// quoted 1.x version is refused as well.
std::string hisimhv_card_version(const ModelCard& card) {
    for (size_t i = 0; i < card.tokens.size(); ++i) {
        if (card.tokens[i].text != "version") continue;
        if (i + 1 >= card.tokens.size()) return "default";
        const ModelCardToken& value = card.tokens[i + 1];
        if (!value.text.empty()) {
            std::string text = value.text;
            if (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') &&
                text.back() == text.front())
                text = text.substr(1, text.size() - 2);
            return text;
        }
        if (value.number) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%g", *value.number);
            return buf;
        }
        return "default";
    }
    if (card.tokens.empty()) {
        // A card built in code has no source tokens, only numeric params.
        if (auto it = card.params.find("version"); it != card.params.end()) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%g", it->second);
            return buf;
        }
    }
    return "default";
}

} // namespace

std::unique_ptr<HSMHVModelCard> to_hisimhv_card(const ModelCard& card) {
    // ngspice 47 INPdomodel (inpdomod.c, case 73) sends a level-73 card whose
    // VERSION starts with "1.1" or "1.2" to the HiSIMHV1 model (HiSIM_HV
    // 1.x). neospice has only the HiSIMHV2 (2.20) model, so such a card is
    // refused instead of being simulated as 2.20.
    const std::string version = hisimhv_card_version(card);
    if (version.rfind("1.1", 0) == 0 || version.rfind("1.2", 0) == 0) {
        throw UnsupportedInputError(
            "Model '" + card.name + "': LEVEL=73 VERSION=" + version +
            " selects HiSIM_HV 1.x (the ngspice 47 HiSIMHV1 model), which neospice does not "
            "implement; only HiSIM_HV 2.x (VERSION 2.0, 2.1, 2.2 or default) is available");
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
