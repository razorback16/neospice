#pragma once
#include "devices/bsim4v5/bsim4v5_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BSIM4v5ModelCard> to_bsim4v5_card(const ModelCard& card);

} // namespace neospice
