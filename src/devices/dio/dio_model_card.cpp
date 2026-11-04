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
        dio::DIOmParam(dio::DIO_MOD_LEVEL, &v, &ucb);
    }

    // PSpice per-device temperature. ngspice 47 inpcompat.c rewrites only the
    // first of T_ABS, T_REL_GLOBAL and T_MEASURED found on the card, and only
    // in PSpice compatibility mode. The device applies them when the circuit
    // mode is known (DIODevice::declare_internal_nodes).
    if (card.t_abs)
        out->pspice_t_abs = *card.t_abs;
    else if (card.t_rel_global)
        out->pspice_t_rel_global = *card.t_rel_global;
    else if (card.t_measured)
        out->pspice_t_measured = *card.t_measured;

    return out;
}

} // namespace neospice
