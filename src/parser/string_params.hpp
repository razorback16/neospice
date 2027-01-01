#pragma once
// String-valued parameters of ngspice 47 numparam (NUPA_STRING):
//   .param table="0111"        X1 a b lut table="0111"      .subckt lut 1 2 table="0000"
// ngspice 47 stores the text and pastes it, without its quotes, where a brace
// group names the parameter. neospice pastes it before subcircuit expansion,
// whose parameters are numbers.
#include "parser/subcircuit.hpp"
#include "parser/tokenizer.hpp"

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace neospice {

/// Join the tokens of a quoted text with blanks in it on .param, .subckt and
/// X cards.
void join_quoted_tokens(std::vector<TokenizedLine>& lines);

/// True when a .param or X card or a .subckt header holds a quoted text.
bool has_string_params(const std::vector<TokenizedLine>& lines);
bool has_string_params(const std::unordered_map<std::string, SubcircuitDef>& defs);

/// Paste the string parameters into `lines` and into the definitions that see
/// them. A definition called with string values gets a copy in `defs` for each
/// set of values, and the X card names the copy. Returns the top-level string
/// parameters.
std::map<std::string, std::string> paste_string_params(std::vector<TokenizedLine>& lines,
    std::unordered_map<std::string, SubcircuitDef>& defs);

}  // namespace neospice
