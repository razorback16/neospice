#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace neospice {

// A token that subcircuit expansion gave an instance prefix and that ngspice
// 47's expanded deck spells differently (frontend/subckt.c): a model name,
// which modtranslate() writes as "x1:x2:name", or an instance name named on
// another card (an A card's %vnam source, a controlling source), which
// translate_inst_name() writes as "v.x1.v.x2.name". `prefix` is the length of
// the instance prefix in the token ("x1.x2"). Only the `--dump-stage expand`
// listing reads it.
struct ListingRef {
    std::uint32_t token = 0;
    std::uint32_t prefix = 0;
    bool model = false;
};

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
    // The file the card's first line comes from: an index into the
    // SourceFile table that tokenize() fills. 0 is the netlist text itself;
    // k > 0 is the k-th file inclusion (.include, or a .lib section) in
    // reading order. Each inclusion gets its own index, also when the same
    // file is included twice.
    int source_file = 0;
    // Set by subcircuit expansion; see ListingRef.
    std::vector<ListingRef> listing_refs;
};

// One entry of the table that tokenize() fills: the path that
// resolve_includes() wrote after kLibraryTextBegin (the canonical path of the
// included file; empty for entry 0, the netlist text), and the index of the
// file that included it (-1 for entry 0).
struct SourceFile {
    std::string path;
    int parent = -1;
};

// The lines that resolve_includes() puts around the text of each included
// file. tokenize() consumes them: they set TokenizedLine::library_text and
// TokenizedLine::source_file on the cards between them, and they do not count
// as netlist lines, so every card keeps its line number. A begin line may
// carry the file's path after one space. The leading control character cannot
// start a line of SPICE input.
inline constexpr const char* kLibraryTextBegin = "\x01neospice-library-text-begin";
inline constexpr const char* kLibraryTextEnd = "\x01neospice-library-text-end";

struct TokenizeOptions {
    // ngspice 47 newcompat.ps (an `ngbehavior` value that contains "ps"):
    // '$' is then an ordinary character, except as the first character of a
    // line. Otherwise a '$' after a blank, tab or ',' starts an end-of-line
    // comment (inpcom.c:3625-3634).
    bool ps_mode = false;
    // Leave the single-quote rewrite (inp_change_quotes) and the .param
    // regrouping to finish_card_tokens(). ngspice 47 runs its PSpice
    // U-device translator before inp_fix_for_numparam (inpcom.c:1106 versus
    // 1124), so the translator reads `B=='1` with its quote; prepare() calls
    // finish_card_tokens() after that stage.
    bool defer_card_rewrites = false;
};

// Tokenize a SPICE netlist string into logical lines.
// Handles: title line (skipped), comment lines, end-of-line comments as
// ngspice 47 inp_stripcomments_line strips them, continuation lines (+) as
// inp_stitch_continuation_lines joins them, .end (skipped), and white-space
// splitting. When source_files is given it receives the file table.
std::vector<TokenizedLine> tokenize(const std::string& netlist,
                                    const TokenizeOptions& options = {},
                                    std::vector<SourceFile>* source_files = nullptr);

// The per-card rewrites that tokenize() applies unless
// TokenizeOptions::defer_card_rewrites: the single-quote rewrite, then the
// .param regrouping, on every card.
void finish_card_tokens(std::vector<TokenizedLine>& lines);

// ngspice 47 inp_casefix (frontend/inpcom.c:3476-3535) on the text of one
// card, in the C locale: a card that is one character that is neither
// printable nor white space, alone or followed by white space, becomes a
// comment ('*' replaces that character). Otherwise every character outside a
// double-quoted string that is neither printable nor white space becomes '_',
// and letters are lowercased. A double quote becomes a blank unless the card
// keeps its quotes (.param cards, .subckt cards with `="`, x cards with a
// quote); a card that keeps its quotes has no quoted string, so its quoted
// text is converted too. In a .model card the first `file="..."` (XSPICE
// file input) is left as it is. blank_quotes = false leaves the quote
// characters in place and changes nothing else.
void inp_casefix(std::string& card, bool blank_quotes = true);

// inp_casefix on every card, as inp_spsource applies it after inp_readall
// (frontend/inp.c:813-817), before subcircuit expansion: every card except
// .plot and .print (whose text 47 leaves as it is). The cards keep their
// double quotes, which later steps read as 47 reads its blanks. A card that
// becomes a comment is removed.
void casefix_cards(std::vector<TokenizedLine>& lines);

// Split the text of one card into tokens: on white space, keeping each {...}
// group whole. A ';' outside braces ends the card, and so does a first token
// that begins with '$'.
std::vector<std::string> split_card_tokens(const std::string& text);

// Parse a SPICE number with optional suffix (k, meg, u, n, p, f, etc.)
double parse_spice_number(const std::string& str);

// The node name ngspice 47 INPgetNetTok (spicelib/parser/inpgtok.c:150-232)
// reads from one white-space token. It skips a leading run of '=', '(', ')'
// and ',' and ends the name at '=', ',', ')' or '\r'; '(' inside the name is
// kept. So "(x)" is "x", "(0)" is ground "0" and "net_(analog)" is
// "net_(analog". Every INP2x device parser reads its nodes this way.
inline std::string inp_net_tok_name(const std::string& tok) {
    std::size_t b = 0;
    while (b < tok.size() && (tok[b] == '=' || tok[b] == '(' || tok[b] == ')' ||
                              tok[b] == ',' || tok[b] == ' ' || tok[b] == '\t'))
        ++b;
    std::size_t e = b;
    while (e < tok.size() && tok[e] != ' ' && tok[e] != '\t' && tok[e] != '\r' &&
           tok[e] != '=' && tok[e] != ',' && tok[e] != ')')
        ++e;
    if (e == b && e < tok.size()) ++e;  // "Weird items, 1 char"
    if (b == 0 && e == tok.size()) return tok;
    return tok.substr(b, e - b);
}

/// parse_spice_number truncated to int, as ngspice does for integer fields.
/// Throws ParseError when the value is not finite or does not fit in an int.
int parse_spice_int(const std::string& str);

} // namespace neospice
