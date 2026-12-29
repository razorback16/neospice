#pragma once
#include "devices/bsim3v0/bsim3v0_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BSIM3v0ModelCard> to_bsim3v0_card(const ModelCard& card);

} // namespace neospice
