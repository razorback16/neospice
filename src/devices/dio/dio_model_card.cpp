#include "devices/dio/dio_model_card.hpp"
#include "devices/dio/dio_def.hpp"
#include "devices/dio/dio_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<DIOModelCard> to_dio_card(const ModelCard& card) {
    auto out = std::make_unique<DIOModelCard>();
    auto& ucb = out->ucb;
    out->name = card.name;
    ucb.DIOmodName = out->name.c_str();

    namespace S = dio::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, dio::DIOmPTable, dio::DIOmPTSize,
        dio::DIOmParam, "DIO", out.get(),
        dio::DIOpTable, dio::DIOpTSize);

    // LEVEL is a diode model parameter in ngspice 47 (diompar.c), set by
    // the conversion above like any other. Level 3 derives area and
    // perimeter from instance W/L (diosetup.c) and changes the breakdown
    // current scaling (diotemp.c). ngspice 47 rejects level 2 as unsupported
    // (diosetup.c).
    if (ucb.DIOlevelGiven && ucb.DIOlevel == 2)
        throw ParseError("Diode model '" + card.name + "': level 2 is not supported "
                         "(ngspice 47 rejects it)");

    return out;
}

} // namespace neospice
