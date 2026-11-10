#pragma once
#include "parser/tokenizer.hpp"
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace neospice {

struct SubcircuitDef {
    std::string name;
    std::vector<std::string> ports;          // port names in order
    std::vector<std::pair<std::string, std::string>> default_params;  // (name, expr)
    std::vector<std::pair<std::string, std::string>> optional_nodes;  // OPTIONAL: node=default
    std::vector<std::pair<std::string, std::string>> text_params;     // TEXT: name=value
    std::vector<TokenizedLine> body;         // raw lines between .subckt and .ends
    int source_line = 0;                     // line number of the .subckt header
    // ngspice 47 add_subckt() keeps the first .subckt of a name in a scope and
    // renames each later one by overwriting its first character with '_'.
    // inp_fix_inst_calls_for_numparam() still fills an X call's parameter
    // values from the header of the last of them (find_subckt returns the
    // newest entry). Set on the first definition when it was redefined.
    std::optional<std::vector<std::pair<std::string, std::string>>> redefined_call_params;
    // This definition is such a renamed redefinition. Its new name is not in
    // the add_subckt() list, so a call by that name gets no parameter values.
    bool renamed_redefinition = false;
};

} // namespace neospice
