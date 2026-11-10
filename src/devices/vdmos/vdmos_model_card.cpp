#include "devices/vdmos/vdmos_model_card.hpp"
#include "devices/vdmos/vdmos_def.hpp"
#include "devices/vdmos/vdmos_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<VDMOSModelCard> to_vdmos_card(const ModelCard& card) {
    auto out = std::make_unique<VDMOSModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"vdmos", 1}, {"vdmosn", 1}, {"vdmosp", -1}};
    ucb.VDMOStype = validate_model_type(card, types);
    ucb.VDMOStypeGiven = 1;

    // ngspice 47 inp_vdmos_model (inpcom.c) rewrites a VDMOS card before
    // model parsing: a PCHAN flag anywhere selects VDMOSP, and the PCHAN,
    // NCHAN, RON, VDS, QG and MFG datasheet annotations are dropped.
    ModelCard filtered = card;
    if (filtered.params.count("pchan")) ucb.VDMOStype = -1;
    for (const char* annotation : {"pchan", "nchan", "ron", "vds", "qg", "mfg"})
        filtered.params.erase(annotation);
    filtered.tokens.clear();
    for (size_t i = 0; i < card.tokens.size(); ++i) {
        const auto& text = card.tokens[i].text;
        if (text.starts_with("pchan") || text.starts_with("nchan")) continue;
        if (text == "ron" || text == "vds" || text == "qg" || text == "mfg") {
            ++i;  // The annotation and its value form one token there.
            continue;
        }
        filtered.tokens.push_back(card.tokens[i]);
    }

    namespace S = vdmos::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        filtered, ucb, vdmos::VDMOSmPTable, vdmos::VDMOSmPTSize,
        vdmos::VDMOSmParam, "VDMOS", out.get(),
        vdmos::VDMOSpTable, vdmos::VDMOSpTSize);

    return out;
}

} // namespace neospice
