#pragma once
#include "parser/subcircuit.hpp"
#include "parser/tokenizer.hpp"
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace neospice {

/// Maximum recursion depth for nested subcircuit expansion.
constexpr int MAX_SUBCIRCUIT_DEPTH = 100;

/// Expand all X instances in a list of tokenized lines.
/// Returns a new list with all X elements replaced by their expanded primitives.
/// Subcircuit definitions are looked up from all_defs plus any nested defs found
/// in subcircuit bodies.
///
/// @param global_params  Top-level .param values resolved before expansion;
///                       used as a base for parameter evaluation in instances.
/// @param global_nodes   Node names declared via .global that should never be
///                       prefixed during subcircuit expansion (case-insensitive,
///                       stored as lowercase).
/// @param instance_scope Receives the parameters of every instance; null when
///                       nothing reads them.
/// Is this tokenized card a PSpice digital primitive (U device)?
/// Defined in netlist_parser.cpp beside the digital-primitive rejection.
bool is_pspice_digital_primitive(const std::vector<std::string>& tokens);

/// Return the tokens of a .subckt header after the subcircuit name, with the
/// white space around each '=' removed, so "tt =200n", "tt= 200n" and
/// "tt = 200n" all become the single assignment "tt=200n". ngspice 47
/// inp_fix_subckt (inpcom.c) finds each parameter name by scanning back over
/// white space from its '=', and inp_remove_ws then drops the white space
/// around '='; the name before a spaced '=' is therefore a parameter, never a
/// port.
std::vector<std::string> subckt_header_fields(const std::vector<std::string>& tokens);

/// Input errors whose fatality depends on reachability.
///
/// ngspice 47 stops on a missing include file or an unbalanced
/// .subckt/.ends anywhere in the deck. neospice stops only when the defect lies
/// in text the circuit uses: top-level text, or the body of a subcircuit that
/// is instantiated (docs/source-compatibility.md, "Input errors"). The front
/// end therefore records such a defect as a reserved card in place, and the
/// card fails the parse when it is reached: at top level before expansion, or
/// when expand_instance() instantiates the definition that holds it.
///
/// input_error_card() returns the text of that card (one line, no newline)
/// for the include resolver; input_error_line() returns it tokenized.
/// input_error_message() returns the message of such a card, or nothing for
/// any other card.
std::string input_error_card(const std::string& message);
TokenizedLine input_error_line(const std::string& message, int line_number);
std::optional<std::string> input_error_message(const TokenizedLine& line);

/// The same record for one element card that cannot be built, put in place of
/// `card` (for example a malformed behavioral R or C card). It keeps the
/// card's line number and library_text, because such a card at the top level
/// of an included file is unused library text, not a defect of used input.
/// input_error_message() also returns its message.
TokenizedLine card_error_line(const std::string& message, const TokenizedLine& card);
bool is_card_error_line(const TokenizedLine& line);

/// Store a completed .subckt definition in the definitions of one scope.
/// `declared` holds the names already declared in that scope. As in ngspice 47
/// add_subckt() (inpcom.c), a later definition of a declared name is renamed
/// by replacing its first character with '_', so the first definition keeps
/// the name. subckt.c then binds a name to the newest definition that holds
/// it, which the map assignment reproduces for the renamed names.
void declare_subcircuit(std::unordered_map<std::string, SubcircuitDef>& defs,
                        std::unordered_set<std::string>& declared,
                        SubcircuitDef&& def);

std::vector<TokenizedLine> expand_all_instances(
    const std::vector<TokenizedLine>& lines,
    const std::unordered_map<std::string, SubcircuitDef>& all_defs,
    const std::unordered_map<std::string, double>& global_params = {},
    const std::unordered_set<std::string>& global_nodes = {},
    InstanceParams* instance_scope = nullptr);

/// Replace each {expression} in a value token by its number, as numparam does.
/// A TEMPER expression, or one that does not evaluate, stays in braces.
std::string substitute_value_braces(const std::string& token,
                                    const std::unordered_map<std::string, double>& params);

} // namespace neospice
