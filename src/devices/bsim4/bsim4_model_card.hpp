#pragma once
#include "devices/bsim4/bsim4_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BSIM4ModelCard> to_bsim4_card(const ModelCard& card);

} // namespace neospice
