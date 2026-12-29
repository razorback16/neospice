#pragma once
#include "devices/bsim3soifd/bsim3soifd_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<B3SOIFDModelCard> to_bsim3soifd_card(const ModelCard& card);

} // namespace neospice
