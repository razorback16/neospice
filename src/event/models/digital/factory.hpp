// Constructors of the translated XSPICE digital code models, by SPICE model
// name (the spice_model_name of the generated interface tables).
#pragma once

#include "event/model.hpp"

#include <memory>
#include <string_view>

namespace neospice::event::models::digital {

using ModelConstructor = std::unique_ptr<EventModel> (*)();

// Case-insensitive match on the SPICE model name ("d_nand"). Null when the
// model has no translation.
ModelConstructor find_model_constructor(std::string_view spice_model_name);

// find_model_constructor(name)(), or null.
std::unique_ptr<EventModel> make_model(std::string_view spice_model_name);

}  // namespace neospice::event::models::digital
