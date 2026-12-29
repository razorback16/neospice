#pragma once
#include "devices/bsim3v1/bsim3v1_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BSIM3v1ModelCard> to_bsim3v1_card(const ModelCard& card);

} // namespace neospice
