#include "devices/dio/dio_model_card.hpp"
#include "devices/dio/dio_def.hpp"
#include "devices/dio/dio_shim.hpp"
#include "devices/model_card_utils.hpp"

namespace neospice {

std::unique_ptr<DIOModelCard> to_dio_card(const ModelCard& card) {
    auto out = std::make_unique<DIOModelCard>();
    auto& ucb = out->ucb;

    namespace S = dio::Shim;
    convert_model_card_params<S::IfParm, S::IfValue>(
        card, ucb, dio::DIOmPTable, dio::DIOmPTSize,
        dio::DIOmParam, "DIO", out.get());

    // LEVEL is a real diode model parameter in ngspice 47 (diompar.c), not
    // only a family selector. The generic conversion skips it, so pass it
    // here. Level 3 derives area and perimeter from instance W/L (diosetup.c)
    // and changes the breakdown current scaling (diotemp.c). ngspice 47
    // rejects level 2 as unsupported (diosetup.c).
    if (auto it = card.params.find("level"); it != card.params.end()) {
        const int level = model_level_value(it->second);
        if (level == 2)
            throw ParseError("Diode model '" + card.name + "': level 2 is not supported "
                             "(ngspice 47 rejects it)");
        S::IfValue v{};
        v.iValue = level;
        dio::DIOmParam(DIO_MOD_LEVEL, &v, &ucb);
    }

    // PSpice per-device temperature (ngspice rewrites these to temp/tnom on the
    // model card, inpcompat.c:1014): T_ABS forces the operating temperature of
    // all instances; T_MEASURED is the parameter-measurement temperature (TNOM).
    if (card.t_abs) {
        ucb.DIOtempModel = *card.t_abs + 273.15;
        ucb.DIOtempModelGiven = 1;
    }
    if (card.t_measured) {
        ucb.DIOnomTemp = *card.t_measured + 273.15;
        ucb.DIOnomTempGiven = 1;
    }

    return out;
}

} // namespace neospice
