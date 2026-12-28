#pragma once
#include "devices/bsim4v6/bsim4v6_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<BSIM4v6ModelCard> to_bsim4v6_card(const ModelCard& card);

} // namespace neospice
