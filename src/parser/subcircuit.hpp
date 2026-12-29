#pragma once
#include "parser/tokenizer.hpp"
#include <map>
#include <unordered_map>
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
    // The string parameters its body sees (paste_string_params).
    std::map<std::string, std::string> string_params;
};

// The parameters of the subcircuit instances by their qualified name
// ("x1.x2.vcc"), as ngspice 47 keeps them in inst_symbols (xpressn.c,
// dicostack_pop).
struct InstanceParams {
    std::unordered_map<std::string, double> numbers;
    std::unordered_map<std::string, std::string> strings;
};

} // namespace neospice
