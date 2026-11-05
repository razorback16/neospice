#pragma once
#include "devices/vbic/vbic_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<VBICModelCard> to_vbic_card(const ModelCard& card);

/// PSpice-compatibility T_ABS / T_REL_GLOBAL / T_MEASURED handling
/// (ngspice 47 inpcompat.c), applied only in PSpice-compatibility mode.
void apply_vbic_pspice_temperature(const ModelCard& card, VBICModelCard& out);

} // namespace neospice
