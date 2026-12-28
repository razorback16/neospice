#pragma once
#include "devices/mos6/mos6_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<MOS6ModelCard> to_mos6_card(const ModelCard& card);

} // namespace neospice
