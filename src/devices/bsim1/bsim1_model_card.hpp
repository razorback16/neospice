#pragma once
#include "devices/bsim1/bsim1_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BSIM1ModelCard> to_bsim1_card(const ModelCard& card);

} // namespace neospice
