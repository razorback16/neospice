#pragma once
#include "devices/mesa/mesa_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<MESAModelCard> to_mesa_card(const ModelCard& card);

} // namespace neospice
