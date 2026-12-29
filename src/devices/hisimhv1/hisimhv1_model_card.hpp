#pragma once
#include "devices/hisimhv1/hisimhv1_device.hpp"
#include "parser/model_cards.hpp"
#include <memory>

namespace neospice {

std::unique_ptr<HSMHV1ModelCard> to_hisimhv1_card(const ModelCard& card);

} // namespace neospice
