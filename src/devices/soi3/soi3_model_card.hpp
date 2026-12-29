#pragma once
#include "devices/soi3/soi3_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<SOI3ModelCard> to_soi3_card(const ModelCard& card);

} // namespace neospice
