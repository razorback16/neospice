#include "devices/soi3/soi3_model_card.hpp"
#include "devices/soi3/soi3_def.hpp"
#include "devices/soi3/soi3_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<SOI3ModelCard> to_soi3_card(const ModelCard& card) {
    auto out = std::make_unique<SOI3ModelCard>();
    auto& ucb = out->ucb;
    out->name_storage = card.name;
    ucb.SOI3modName = out->name_storage.c_str();

    constexpr ModelCardTypeEntry types[] = {{"nsoi", 1}, {"psoi", -1}};
    ucb.SOI3type = validate_model_type(card, types);
    ucb.SOI3typeGiven = 1;

    namespace S = soi3::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, soi3::SOI3mPTable, soi3::SOI3mPTSize,
        soi3::SOI3mParam, "SOI3", out.get(),
        soi3::SOI3pTable, soi3::SOI3pTSize);

    return out;
}

} // namespace neospice
