#pragma once
#include "devices/hicum2/hicum2_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<HICUM2ModelCard> to_hicum2_card(const ModelCard& card);


} // namespace neospice
