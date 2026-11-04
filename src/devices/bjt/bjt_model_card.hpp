#pragma once
#include "devices/bjt/bjt_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BJTModelCard> to_bjt_card(const ModelCard& card);

/// Apply the PSpice T_ABS/T_REL_GLOBAL/T_MEASURED model keywords as ngspice 47
/// does in PSpice-compatibility mode (inpcompat.c). Call only in that mode.
void apply_bjt_pspice_temperature(const ModelCard& card, BJTModelCard& out);

} // namespace neospice
