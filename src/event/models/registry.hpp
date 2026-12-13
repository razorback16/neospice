// Lookup of XSPICE code models by SPICE model name.
#pragma once

#include "event/models/ifspec_tables.hpp"

#include <string_view>

namespace neospice::event::models {

struct CodeModelLookup {
    // Null when the name is not a known code model.
    const CodeModelSpec* spec = nullptr;
    // True once the model constructor returns a model; the parser refuses a known but
    // untranslated model with an error naming it.
    bool implemented = false;
};

// Case-insensitive match on the spice model name (e.g. "d_nand").
CodeModelLookup find_code_model(std::string_view spice_model_name);

}  // namespace neospice::event::models
