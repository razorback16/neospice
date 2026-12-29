#include "devices/hisimhv1/hisimhv1_model_card.hpp"
#include "devices/hisimhv1/hisimhv1_def.hpp"
#include "devices/hisimhv1/hisimhv1_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<HSMHV1ModelCard> to_hisimhv1_card(const ModelCard& card) {
    auto out = std::make_unique<HSMHV1ModelCard>();
    auto& ucb = out->ucb;

    constexpr ModelCardTypeEntry types[] = {{"nmos", 1}, {"pmos", -1}};
    ucb.HSMHV_type = validate_model_type(card, types);
    ucb.HSMHV_type_Given = 1;

    namespace S = hisimhv1::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, hisimhv1::HSMHVmPTable, hisimhv1::HSMHVmPTSize,
        hisimhv1::HSMHVmParam, "HSMHV", out.get(),
        hisimhv1::HSMHVpTable, hisimhv1::HSMHVpTSize);

    return out;
}

} // namespace neospice
