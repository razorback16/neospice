#pragma once
#include "devices/bsim3soidd/bsim3soidd_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<B3SOIDDModelCard> to_bsim3soidd_card(const ModelCard& card);

} // namespace neospice
