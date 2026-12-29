#pragma once
#include "devices/bsim3soipd/bsim3soipd_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<B3SOIPDModelCard> to_bsim3soipd_card(const ModelCard& card);

} // namespace neospice
