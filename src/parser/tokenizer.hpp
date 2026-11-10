#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace neospice {

struct TokenizedLine {
    std::vector<std::string> tokens;
    int line_number;
    // Index in tokens[0] of the device designator: the first character of the
    // instance name as written in the netlist.  Top-level cards use 0.
    // Subcircuit expansion sets it past the instance hierarchy, so x1.r_1.5
    // still dispatches on the 'r'; a dot inside the name is not a separator.
    std::size_t designator_pos = 0;
    // True when the card comes from a file read through .include or .lib.
    // After pass 0 it is true only for such a card at the top level of that
    // file: a card inside a .subckt body is reached only by instantiation.
    // A top-level library card that cannot be built is library text the
    // circuit does not use (docs/source-compatibility.md, "Input errors").
    bool library_text = false;
};

// The lines that resolve_includes() puts around the text of each included
// file. tokenize() consumes them: they set TokenizedLine::library_text on the
// cards between them, and they do not count as netlist lines, so every card
// keeps its line number. The leading control character cannot start a line
// of SPICE input.
inline constexpr const char* kLibraryTextBegin = "\x01neospice-library-text-begin";
inline constexpr const char* kLibraryTextEnd = "\x01neospice-library-text-end";

// Tokenize a SPICE netlist string into logical lines.
// Handles: title line (skipped), comments (* and $), line continuations (+),
// .end (skipped), and whitespace splitting.
std::vector<TokenizedLine> tokenize(const std::string& netlist);

// Split the text of one card into tokens as tokenize() does: on white space,
// keeping each {...} group whole.
std::vector<std::string> split_card_tokens(const std::string& text);

// Parse a SPICE number with optional suffix (k, meg, u, n, p, f, etc.)
double parse_spice_number(const std::string& str);

/// parse_spice_number truncated to int, as ngspice does for integer fields.
/// Throws ParseError when the value is not finite or does not fit in an int.
int parse_spice_int(const std::string& str);

} // namespace neospice
