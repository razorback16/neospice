#pragma once
#include "devices/bsim2/bsim2_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BSIM2ModelCard> to_bsim2_card(const ModelCard& card);

} // namespace neospice
