#include "parser/subcircuit_expand.hpp"
#include "parser/xspice_a_card.hpp"
#include "parser/conditionals.hpp"
#include "parser/expression.hpp"
#include "parser/freq_card.hpp"
#include "parser/mos_binning.hpp"
#include "parser/passive_compat.hpp"
#include "core/types.hpp"
#include <iterator>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <functional>
#include <optional>
#include <unordered_set>

namespace neospice {

namespace {
// The message travels hex-encoded in a single token so that no tokenizer or
// preprocessing step can split or rewrite it.
constexpr const char* kInputErrorKeyword = ".neospice_input_error";
constexpr const char* kCardErrorKeyword = ".neospice_card_error";
} // namespace

std::string input_error_card(const std::string& message) {
    static const char* hex = "0123456789abcdef";
    std::string card = std::string(kInputErrorKeyword) + " ";
    for (unsigned char c : message) {
        card += hex[c >> 4];
        card += hex[c & 0xf];
    }
    return card;
}

TokenizedLine input_error_line(const std::string& message, int line_number) {
    TokenizedLine line;
    line.line_number = line_number;
    std::string card = input_error_card(message);
    const size_t sp = card.find(' ');
    line.tokens = {card.substr(0, sp), card.substr(sp + 1)};
    return line;
}

TokenizedLine card_error_line(const std::string& message, const TokenizedLine& card) {
    TokenizedLine line = input_error_line(message, card.line_number);
    line.tokens[0] = kCardErrorKeyword;
    line.library_text = card.library_text;
    line.source_file = card.source_file;
    return line;
}

bool is_card_error_line(const TokenizedLine& line) {
    return line.tokens.size() == 2 && line.tokens[0] == kCardErrorKeyword;
}

std::optional<std::string> input_error_message(const TokenizedLine& line) {
    if (line.tokens.size() != 2 ||
        (line.tokens[0] != kInputErrorKeyword && line.tokens[0] != kCardErrorKeyword))
        return std::nullopt;
    const std::string& h = line.tokens[1];
    auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::string message;
    for (size_t i = 0; i + 1 < h.size(); i += 2)
        message += static_cast<char>((nibble(h[i]) << 4) | nibble(h[i + 1]));
    return message;
}

namespace {

[[noreturn]] void throw_unknown_subckt(const TokenizedLine& line) {
    std::string card;
    for (const auto& tok : line.tokens) card += (card.empty() ? "" : " ") + tok;
    // ngspice 47 subckt.c doit(): "Error: unknown subckt: <card>".
    throw ParseError("Line " + std::to_string(line.line_number) +
                     ": unknown subckt: " + card);
}

// Value of a parameter assignment on an X card, evaluated in the caller's
// scope. A value that does not evaluate fails the deck, as numparam does.
double instance_param_value(const std::string& text,
                            const std::unordered_map<std::string, double>& scope,
                            int line_number) {
    try {
        return eval_expression_unchecked(text, scope);
    } catch (const ParseError& eval_error) {
        try {
            return parse_numparam_number(text);
        } catch (const ParseError&) {
            throw ParseError("Line " + std::to_string(line_number) +
                             ": subcircuit parameter value '" + text + "': " +
                             eval_error.what());
        }
    }
}

std::string to_lower(const std::string& s) {
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}

// Accept both `.param` and `.params` — ngspice matches via ciprefix.
bool is_param_card(const std::string& tok) {
    std::string l = to_lower(tok);
    return l == ".param" || l == ".params";
}

/// Return the index of the first PSpice parameter-section keyword
/// (PARAMS:/OPTIONAL:/TEXT:) in an X-element token list, or tokens.size()
/// if none.  The subcircuit name and connection nodes precede this boundary;
/// everything at or after it is a parameter assignment.  Without this boundary
/// the "scan from end for a known subckt name" loop can latch onto a parameter
/// key that happens to share a name with a defined subcircuit (e.g. a CMRR
/// subckt invoked as "X a b c CMRR PARAMS: CMRR=150 ...").
size_t x_param_section_start(const std::vector<std::string>& tokens) {
    for (size_t i = 1; i < tokens.size(); ++i) {
        std::string lt = to_lower(tokens[i]);
        if (lt == "params:" || lt == "optional:" || lt == "text:")
            return i;
    }
    return tokens.size();
}

// ngspice 47 get_number_terminals() counts M-card nodes from the end of
// the positional fields, before instance assignments or flags. Model-name
// lookup here would confuse a formal/internal node with a global model.
int mos_terminal_count(const std::vector<std::string>& tokens) {
    size_t end = tokens.size();
    for (size_t i = 5; i < tokens.size(); ++i) {
        const auto token = to_lower(tokens[i]);
        if (token == "off" || token == "thermal" || token == "tnodeout" ||
            token.find('=') != std::string::npos ||
            (i + 1 < tokens.size() && !tokens[i + 1].empty() && tokens[i + 1][0] == '=')) {
            end = i;
            break;
        }
    }
    return end >= 2 ? static_cast<int>(end - 2) : 0;
}

// A D card has a third terminal, the self-heating node, when its fourth token
// is no model and its fifth token is one (INP2D). `is_model` tells whether a
// lower-case name is a model that the card can name.
template <class IsModel>
int diode_terminal_count(const std::vector<std::string>& tokens, const IsModel& is_model) {
    return tokens.size() > 4 && !is_model(to_lower(tokens[3])) &&
                   is_model(to_lower(tokens[4]))
               ? 3
               : 2;
}

/// Check whether a node name is global (ground or declared via .global).
/// Global nodes are never substituted during subcircuit expansion. A "gnd"
/// that means ground was already rewritten to "0" by fix_gnd_names(); one
/// that survives to expansion is an ordinary formal or local node.
bool is_global_node(const std::string& name,
                    const std::unordered_set<std::string>& global_nodes) {
    std::string lower = to_lower(name);
    return lower == "0" || global_nodes.count(lower) > 0;
}

/// Determine the number of node tokens for an element line based on the
/// first character of the device name.
/// Returns the number of tokens after the device name that are node names.
/// For X elements, this is determined by looking up the subcircuit port count.
/// Returns 0 for unknown element types.
int node_count_for_element(char elem_type) {
    switch (elem_type) {
        case 'r': case 'c': case 'l':
        case 'v': case 'i':
        case 'd':
            return 2;
        case 'm':
        case 'e': case 'g':
            return 4;
        case 'b':
            return 2;
        case 'h': case 'f':
            return 2;
        case 'q':
            return 4;  // Q has 4 node tokens (C B E S) — substrate should be explicit in subcircuits
        case 'j':
            return 3;  // J has 3 node tokens (D G S)
        case 'z':
            return 3;  // Z (MESFET/HFET) has 3 node tokens (D G S)
        case 't': case 'o': case 'y':
            return 4;  // T (transmission line), O (LTRA) and Y (TXL) have 4 node tokens
        case 'u':
            return 3;  // U (uniform RC line): n1 n2 n-common
        case 's':
            return 4;  // S (voltage switch): n+ n- nc+ nc-
        case 'w':
            return 2;  // W (current switch): n+ n- (then Vname model)
        case 'k':
            return 0;  // K has no node tokens (references inductor device names, not nodes)
        default:
            return 0;
    }
}

/// The number of node tokens of a P card (coupled lines): every token between
/// the name and the model, which stands before LEN or LENGTH or is the last
/// token without '=' (devmodtranslate, ngspice 47 subckt.c).
int cpl_terminal_count(const std::vector<std::string>& tokens) {
    size_t end = 1;
    while (end < tokens.size() && tokens[end].find('=') == std::string::npos) {
        const std::string word = to_lower(tokens[end]);
        if (word == "len" || word == "length") break;
        ++end;
    }
    return end > 2 ? static_cast<int>(end) - 2 : 0;
}

/// Return the '=' in a device key=value token.  An equality operator inside
/// a braced value (for example {L*if(flag==99,0,1)}) is not an assignment.
size_t parameter_assignment_pos(const std::string& token) {
    const size_t pos = token.find('=');
    if (pos == std::string::npos || pos == 0 ||
        (pos + 1 < token.size() && token[pos + 1] == '='))
        return std::string::npos;
    for (size_t i = 0; i < pos; ++i) {
        const unsigned char c = static_cast<unsigned char>(token[i]);
        if (!std::isalnum(c) && c != '_')
            return std::string::npos;
    }
    return pos;
}

/// Extract up to `want` node atoms from `tokens` starting at token index
/// `start`, following ngspice gettok_node semantics: '(', ')', ',' and
/// whitespace ALL delimit. This makes "(n+,n-) (nc+,nc-)", "(n+ n-)",
/// "n+ n-" and bare "n+,n-" all yield the same atom list. On return,
/// `tokens_consumed` is the number of whole tokens fully consumed (so the
/// caller can resume reading non-node tokens, e.g. an S model name) — a
/// partially-consumed token is NOT counted as consumed.
std::vector<std::string> extract_node_atoms(
    const std::vector<std::string>& tokens, size_t start, int want,
    size_t& tokens_consumed, size_t start_off = 0) {
    std::vector<std::string> atoms;
    size_t idx = start;
    size_t off = start_off;
    std::string cur;
    auto flush = [&]() {
        if (!cur.empty()) { atoms.push_back(cur); cur.clear(); }
    };
    while (idx < tokens.size() && static_cast<int>(atoms.size()) < want) {
        const std::string& tok = tokens[idx];
        bool stop = false;
        for (; off < tok.size(); ++off) {
            char c = tok[off];
            if (c == '(' || c == ')' || c == ',') {
                flush();
                if (static_cast<int>(atoms.size()) >= want) { ++off; stop = true; break; }
            } else {
                cur += c;
            }
        }
        if (stop) {
            // If the delimiter that satisfied `want` was the last char of this
            // token, the whole token is consumed; advance so the caller resumes
            // at the next token.
            if (off >= tok.size()) { ++idx; off = 0; }
            break;
        }
        // Reached end of token → whitespace delimiter.
        flush();
        ++idx;
        off = 0;
    }
    flush();
    // Determine the next whole token the caller should resume from. If we are
    // mid-token (off in the interior), the remaining chars are part of the same
    // physical token and the caller (which works token-by-token) must skip it.
    if (idx < tokens.size() && off > 0 && off < tokens[idx].size())
        tokens_consumed = (idx - start) + 1;
    else
        tokens_consumed = idx - start;
    return atoms;
}

/// ngspice 47 translate() (frontend/subckt.c, case e/f/g/h) reads the two
/// output nodes of a subcircuit E/F/G/H card with gettok_node, then the next
/// token with gettok_noparens, which stops at whitespace, '(', ')' and ','.
/// When that token is "poly", get_l_paren() moves forward to the next '(' on
/// the rest of the card. If there is none, as in the SPICE2 form with a bare
/// count ("poly 2 a 0 b 0 ..."), translation stops the whole run with
/// "Error: no left paren after POLY". Outside subcircuits the XSPICE POLY
/// translation reads the bare count instead (see parse_poly_header).
void reject_poly_without_left_paren(const TokenizedLine& line) {
    size_t consumed = 0;
    extract_node_atoms(line.tokens, 1, 2, consumed);
    const size_t k = 1 + consumed;
    if (k >= line.tokens.size()) return;
    const std::string& tok = line.tokens[k];
    const size_t word_end = std::min(tok.find_first_of("(),"), tok.size());
    if (to_lower(tok.substr(0, word_end)) != "poly") return;
    // get_l_paren scans from the start of the POLY token to the end of the card.
    if (tok.find('(') != std::string::npos) return;
    for (size_t i = k + 1; i < line.tokens.size(); ++i)
        if (line.tokens[i].find('(') != std::string::npos) return;
    std::string card;
    for (const auto& t : line.tokens) {
        if (!card.empty()) card += ' ';
        card += t;
    }
    throw ParseError("Line " + std::to_string(line.line_number) +
                     ": Error: no left paren after POLY " + card);
}

/// Replace every {expr} in a string with its evaluated numeric value,
/// preserving all surrounding text (parens, punctuation, etc.).
std::string subst_brace_params(
    const std::string& token,
    const std::unordered_map<std::string, double>& params) {
    std::string result;
    result.reserve(token.size());
    size_t i = 0;
    while (i < token.size()) {
        if (token[i] == '{') {
            // Find the MATCHING close brace, not the first one: braces nest in
            // vendor model temperature formulas, e.g. {2.1*{-0.0016*TEMP+1.04}}.
            // A naive find('}') stops at the inner brace, yielding a truncated
            // unbalanced expression that fails to evaluate — the parameter then
            // falls back to a wrong default (e.g. MOSFET VTO -> 0, conducting in
            // cut-off). Track depth to capture the full braced group.
            int depth = 0;
            size_t close = std::string::npos;
            for (size_t j = i; j < token.size(); ++j) {
                if (token[j] == '{') ++depth;
                else if (token[j] == '}' && --depth == 0) { close = j; break; }
            }
            if (close == std::string::npos) {
                result += token.substr(i);
                break;
            }
            std::string expr = token.substr(i, close - i + 1); // includes braces
            try {
                if (has_temperature_identifier(expr)) {
                    // Model temperature expressions are evaluated by the model
                    // runtime. Substitute local constants without freezing TEMP.
                    result += subst_param_names(expr, params);
                } else {
                    result += format_numparam_value(eval_expression(expr, params));
                }
            } catch (...) {
                result += expr;
            }
            i = close + 1;
        } else {
            result += token[i];
            ++i;
        }
    }
    return result;
}

/// ngspice 47 inp_change_quotes() (inpcom.c) turns alternate single quotes on
/// every netlist line into '{' and '}' before subcircuit expansion. A quoted
/// .model parameter expression inside a subcircuit is therefore a brace
/// expression evaluated with that subcircuit's parameters. `open` carries the
/// quote state across the tokens of one line.
std::string quotes_to_braces(const std::string& token, bool& open) {
    std::string result = token;
    for (char& c : result) {
        if (c == '\'') {
            c = open ? '}' : '{';
            open = !open;
        }
    }
    return result;
}

// subst_param_names and subst_params_outside_probes come from
// parser/expression.{hpp,cpp}, so the top-level E/G/B path and this path stay
// in step.

/// Check if a token looks like a parameter expression (contains braces or
/// references a known parameter name).
/// Substitute node references inside an ABM expression string.
/// Finds V(name), V(name,name), and I(Vname) patterns and applies subst_node
/// to each node/device name.  Also substitutes bare parameter names.
std::string subst_expr_nodes(
    const std::string& expr,
    const std::function<std::string(const std::string&)>& subst_node,
    const std::string& instance_prefix) {

    std::string result;
    result.reserve(expr.size() * 2);
    size_t i = 0;
    size_t len = expr.size();

    while (i < len) {
        // Look for V( or I( patterns (case-insensitive)
        if (i + 1 < len &&
            (std::tolower(static_cast<unsigned char>(expr[i])) == 'v' ||
             std::tolower(static_cast<unsigned char>(expr[i])) == 'i') &&
            expr[i + 1] == '(') {

            char func_char = expr[i];
            bool is_current = (std::tolower(static_cast<unsigned char>(func_char)) == 'i');

            // Make sure this is a standalone function call, not part of a longer
            // identifier like "VMID" or "IF".  The preceding character (if any)
            // must be non-alphanumeric and non-underscore.
            if (i > 0) {
                char prev = expr[i - 1];
                if (std::isalnum(static_cast<unsigned char>(prev)) || prev == '_') {
                    result += expr[i];
                    ++i;
                    continue;
                }
            }

            // Find the matching close paren
            size_t paren_start = i + 2;
            int depth = 1;
            size_t j = paren_start;
            while (j < len && depth > 0) {
                if (expr[j] == '(') ++depth;
                else if (expr[j] == ')') --depth;
                ++j;
            }
            if (depth != 0) {
                // Unmatched paren — pass through
                result += expr[i];
                ++i;
                continue;
            }
            // j now points past the closing ')'
            std::string inner = expr.substr(paren_start, j - 1 - paren_start);

            if (is_current) {
                // I(Vname) — prefix the device name
                std::string dev_lower = to_lower(inner);
                std::string subst = instance_prefix + "." + dev_lower;
                result += func_char;
                result += '(';
                result += subst;
                result += ')';
            } else {
                // V(name) or V(name,name)
                size_t comma = inner.find(',');
                if (comma != std::string::npos) {
                    std::string n1 = inner.substr(0, comma);
                    std::string n2 = inner.substr(comma + 1);
                    // Trim whitespace
                    while (!n1.empty() && std::isspace(static_cast<unsigned char>(n1.back()))) n1.pop_back();
                    while (!n2.empty() && std::isspace(static_cast<unsigned char>(n2.front()))) n2.erase(0, 1);
                    result += func_char;
                    result += '(';
                    result += subst_node(n1);
                    result += ',';
                    result += subst_node(n2);
                    result += ')';
                } else {
                    result += func_char;
                    result += '(';
                    result += subst_node(inner);
                    result += ')';
                }
            }
            i = j;
        } else {
            result += expr[i];
            ++i;
        }
    }
    return result;
}

/// Emit the value/expression tokens of an E/G-ABM (VALUE=/TABLE) or B-source
/// line, inlining subcircuit-local .func calls and substituting node and
/// parameter references.
///
/// The value tokens (line.tokens[value_start..]) are joined into a single
/// expression string first, because a user-function call (and the braced
/// VALUE={...} body) can be split across several whitespace-separated tokens.
/// Per-token func expansion would miss those split calls and leave dangling
/// V(.,.) fragments. Operating on the joined string lets expand_funcs match
/// whole `fname(...)` calls, after which node refs that came from the inlined
/// func arguments still flow through subst_expr_nodes (so they get the
/// instance prefix) and subckt-local params are replaced numerically.
void emit_abm_expr_tokens(
    TokenizedLine& new_line,
    const TokenizedLine& line,
    size_t value_start,
    const std::unordered_map<std::string, FuncDef>& local_funcs,
    const std::function<std::string(const std::string&)>& subst_node,
    const std::string& instance_prefix,
    const std::unordered_map<std::string, double>& params) {
    if (value_start >= line.tokens.size()) return;

    std::string joined;
    for (size_t i = value_start; i < line.tokens.size(); ++i) {
        if (!joined.empty()) joined += ' ';
        joined += line.tokens[i];
    }

    if (!local_funcs.empty()) {
        joined = expand_funcs(joined, local_funcs);
    }
    if (joined.find('(') != std::string::npos) {
        joined = subst_expr_nodes(joined, subst_node, instance_prefix);
    }
    joined = subst_params_outside_probes(joined, params);

    // Re-split into the same token structure the original tokenizer produced,
    // so the downstream E/G/B parser sees the keyword, the braced expression,
    // and any following table-point tokens as distinct tokens.
    //
    // The downstream parser identifies the source form by the FIRST value token
    // ("VALUE", "VALUE=", "TABLE", "I=", ...). Crucially, the E/G TABLE form
    //   E name np nn TABLE {expr} (x1,y1) (x2,y2) ...
    // requires the keyword, the {expr} body, and each (x,y) point to remain
    // separate whitespace-delimited tokens (it counts tokens and scans points
    // positionally). A whole-line join with only a leading-keyword split would
    // glue every table point into one token and the TABLE parse would fail.
    //
    // Re-split on whitespace but keep any {...} brace group as a single token
    // (the braced expression may contain spaces, e.g. "{ v(a) + v(b) }"),
    // matching split_tokens() in the tokenizer.
    size_t i = 0;
    const size_t n = joined.size();
    while (i < n) {
        while (i < n && (joined[i] == ' ' || joined[i] == '\t')) ++i;
        if (i >= n) break;
        size_t start = i;
        int brace_depth = 0;
        while (i < n) {
            char c = joined[i];
            if (c == '{') ++brace_depth;
            else if (c == '}') { if (brace_depth > 0) --brace_depth; }
            else if ((c == ' ' || c == '\t') && brace_depth == 0) break;
            ++i;
        }
        new_line.tokens.push_back(joined.substr(start, i - start));
    }
}

bool is_param_expr(const std::string& token,
                   const std::unordered_map<std::string, double>& params) {
    if (token.find('{') != std::string::npos) return true;
    // Check if the entire token is a parameter name
    std::string lower = to_lower(token);
    return params.find(lower) != params.end();
}

/// Try to evaluate a value token. If it contains a parameter reference or
/// braced expression, evaluate it. Otherwise return the token as-is.
std::string eval_value_token(const std::string& token,
                             const std::unordered_map<std::string, double>& params) {
    if (!is_param_expr(token, params)) {
        return token;
    }
    // If the token contains '{...}' groups embedded in other text (e.g. a
    // source-function arg glued to its keyword like "PULSE({Ua/Ri}" or a
    // brace with a trailing ')'), evaluating the whole token as one expression
    // fails. Substitute each balanced '{...}' group in place instead, leaving
    // the surrounding keyword/paren text intact so the downstream parser sees
    // numeric arguments.
    if (token.find('{') != std::string::npos) {
        std::string out;
        out.reserve(token.size());
        size_t i = 0;
        bool any_fail = false;
        while (i < token.size()) {
            if (token[i] == '{') {
                int depth = 0;
                size_t j = i;
                for (; j < token.size(); ++j) {
                    if (token[j] == '{') ++depth;
                    else if (token[j] == '}') { if (--depth == 0) { ++j; break; } }
                }
                std::string group = token.substr(i, j - i); // includes braces
                try {
                    out += format_numparam_value(eval_expression(group, params));
                } catch (...) {
                    out += group;
                    any_fail = true;
                }
                i = j;
            } else {
                out += token[i++];
            }
        }
        (void)any_fail;
        return out;
    }
    // Bare parameter name (no braces): evaluate the whole token.
    try {
        return format_numparam_value(eval_expression(token, params));
    } catch (...) {
        return token;
    }
}

} // namespace

std::string substitute_value_braces(const std::string& token,
                                    const std::unordered_map<std::string, double>& params) {
    return subst_brace_params(token, params);
}

std::vector<std::string> subckt_header_fields(const std::vector<std::string>& tokens) {
    std::vector<std::string> fields;
    for (size_t i = 2; i < tokens.size(); ++i) {
        const std::string& tok = tokens[i];
        if (!fields.empty() && !tok.empty() &&
            (tok.front() == '=' || (!fields.back().empty() && fields.back().back() == '='))) {
            fields.back() += tok;
        } else {
            fields.push_back(tok);
        }
    }
    return fields;
}

void declare_subcircuit(std::unordered_map<std::string, SubcircuitDef>& defs,
                        std::unordered_set<std::string>& declared,
                        SubcircuitDef&& def) {
    if (!declared.insert(def.name).second) {
        // The first definition stays bound to the name, but takes its call
        // parameter values from the newest definition of that name.
        auto first = defs.find(def.name);
        if (first != defs.end())
            first->second.redefined_call_params = def.default_params;
        if (def.name[0] != '_') {
            def.name[0] = '_';
            def.renamed_redefinition = true;
        }
    }
    std::string key = def.name;
    defs[key] = std::move(def);
}

namespace {

/// Extract subcircuit definitions from a body (handles nested .subckt/.ends).
/// Returns the definitions and the remaining lines (with .subckt/.ends removed).
void extract_nested_defs(
    const std::vector<TokenizedLine>& body,
    std::unordered_map<std::string, SubcircuitDef>& nested_defs,
    std::vector<TokenizedLine>& remaining) {

    int depth = 0;
    SubcircuitDef current_def;
    std::vector<SubcircuitDef> def_stack;
    // Names declared directly in this body (one ngspice 47 nscope). The
    // redefinition warning was already given once when the deck was read.
    std::unordered_set<std::string> declared;

    for (const auto& line : body) {
        if (line.tokens.empty()) {
            if (depth > 0) {
                current_def.body.push_back(line);
            } else {
                remaining.push_back(line);
            }
            continue;
        }

        std::string first = to_lower(line.tokens[0]);

        if (first == ".subckt") {
            if (depth > 0) {
                // Nested .subckt — push current onto stack
                def_stack.push_back(std::move(current_def));
                current_def = SubcircuitDef{};
            }

            current_def.name = to_lower(line.tokens[1]);
            current_def.ports.clear();
            current_def.default_params.clear();
            current_def.optional_nodes.clear();
            current_def.body.clear();
            current_def.source_line = line.line_number;

            bool seen_param = false;
            bool in_optional = false;  // inside a PSpice OPTIONAL: section
            const std::vector<std::string> fields = subckt_header_fields(line.tokens);
            for (size_t i = 0; i < fields.size(); ++i) {
                std::string tok = fields[i];
                std::string tok_lower = to_lower(tok);
                // A PSpice section keyword may be glued to the first parameter,
                // e.g. "Params:B0=1" — strip the prefix so the remainder ("B0=1")
                // parses as a normal key=value.
                for (const char* kw : {"params:", "optional:", "text:"}) {
                    size_t kl = std::char_traits<char>::length(kw);
                    if (tok_lower.size() > kl && tok_lower.compare(0, kl, kw) == 0) {
                        if (kw[0] == 'p') seen_param = true;
                        in_optional = kw[0] == 'o';
                        tok = tok.substr(kl);
                        tok_lower = to_lower(tok);
                        break;
                    }
                }
                // PSpice section keywords — skip the keyword itself
                if (tok_lower == "params:" || tok_lower == "optional:" || tok_lower == "text:") {
                    if (tok_lower == "params:") seen_param = true;
                    in_optional = tok_lower == "optional:";
                    continue;
                }
                auto eq_pos = tok.find('=');
                if (eq_pos != std::string::npos) {
                    std::string key = to_lower(tok.substr(0, eq_pos));
                    std::string val = tok.substr(eq_pos + 1);
                    if (key.empty()) continue;  // warned when the deck was read
                    if (in_optional) {
                        // OPTIONAL: declares interface nodes with default node
                        // connections, not parameters (PSpice .SUBCKT syntax).
                        current_def.optional_nodes.emplace_back(key, to_lower(val));
                        continue;
                    }
                    current_def.default_params.emplace_back(key, val);
                    seen_param = true;
                } else {
                    current_def.ports.push_back(to_lower(tok));
                }
            }
            depth++;

        } else if (first == ".ends") {
            if (depth == 0) {
                // Shouldn't happen in a well-formed body, but pass through
                remaining.push_back(line);
                continue;
            }

            depth--;

            if (depth == 0) {
                declare_subcircuit(nested_defs, declared, std::move(current_def));
                current_def = SubcircuitDef{};
            } else {
                // End of a doubly-nested subcircuit
                SubcircuitDef inner_def = std::move(current_def);
                current_def = std::move(def_stack.back());
                def_stack.pop_back();

                // Reconstruct .subckt header for the inner def
                TokenizedLine subckt_hdr;
                subckt_hdr.line_number = inner_def.source_line;
                subckt_hdr.tokens.push_back(".subckt");
                subckt_hdr.tokens.push_back(inner_def.name);
                for (const auto& port : inner_def.ports) {
                    subckt_hdr.tokens.push_back(port);
                }
                if (!inner_def.optional_nodes.empty()) {
                    subckt_hdr.tokens.push_back("optional:");
                    for (const auto& [node, dflt] : inner_def.optional_nodes)
                        subckt_hdr.tokens.push_back(node + "=" + dflt);
                    // Close the OPTIONAL: section so defaults stay parameters.
                    subckt_hdr.tokens.push_back("params:");
                }
                for (const auto& [key, val] : inner_def.default_params) {
                    subckt_hdr.tokens.push_back(key + "=" + val);
                }
                current_def.body.push_back(subckt_hdr);
                for (const auto& bl : inner_def.body) {
                    current_def.body.push_back(bl);
                }
                current_def.body.push_back(line);
            }
        } else {
            if (depth > 0) {
                current_def.body.push_back(line);
            } else {
                remaining.push_back(line);
            }
        }
    }
}

/// Collect all node names that appear in element lines of the body.
/// Returns the set of internal node names (not ports, not ground, not .global).
std::unordered_set<std::string> collect_internal_nodes(
    const std::vector<TokenizedLine>& body,
    const std::unordered_set<std::string>& port_set,
    const std::unordered_map<std::string, SubcircuitDef>& all_defs,
    const std::unordered_set<std::string>& global_nodes) {

    std::unordered_set<std::string> internal_nodes;

    for (const auto& line : body) {
        if (line.tokens.empty()) continue;
        std::string first = to_lower(line.tokens[0]);

        // Skip dot commands
        if (first[0] == '.') continue;

        char elem_type = std::tolower(static_cast<unsigned char>(first[0]));

        // Determine which token positions are nodes
        std::vector<size_t> node_positions;

        if (elem_type == 'x') {
            // X instance: Xname n1 n2 ... subckt_name [key=val ...]
            // Find subcircuit name: last token without '=' that's a known
            // subcircuit, searching only before any PSpice parameter section.
            std::string subckt_name;
            size_t subckt_pos = 0;
            for (size_t i = x_param_section_start(line.tokens); i > 1; --i) {
                const std::string& tok = line.tokens[i - 1];
                if (tok.find('=') != std::string::npos) continue;
                std::string lower_tok = to_lower(tok);
                if (all_defs.find(lower_tok) != all_defs.end()) {
                    subckt_name = lower_tok;
                    subckt_pos = i - 1;
                    break;
                }
            }
            if (!subckt_name.empty()) {
                // Nodes are tokens[1] through tokens[subckt_pos-1]
                for (size_t i = 1; i < subckt_pos; ++i) {
                    node_positions.push_back(i);
                }
            }
        } else {
            int ncount = elem_type == 'm' ? mos_terminal_count(line.tokens)
                             : elem_type == 'p' ? cpl_terminal_count(line.tokens)
                                                : node_count_for_element(elem_type);
            if (elem_type == 'u' && is_pspice_digital_primitive(line.tokens)) ncount = 0;

            // E/G POLY: only 2 output nodes, then POLY(N) + 2*N control node
            // atoms. Handles control pairs as "(cp,cn)", "(cp cn)", bare
            // "cp cn", and the comma-glued "POLY(N),(cp,cn),..." form via the
            // gettok_node atom scanner.
            if ((elem_type == 'e' || elem_type == 'g') &&
                line.tokens.size() > 3 &&
                to_lower(line.tokens[3]).substr(0, 4) == "poly") {
                ncount = 2;  // output nodes only
                std::string pt = to_lower(line.tokens[3]);
                int pdim = 1;
                bool dim_in_token = false;
                size_t paren = pt.find('(');
                if (paren != std::string::npos) {
                    size_t close = pt.find(')');
                    if (close != std::string::npos && close > paren) {
                        pdim = std::stoi(pt.substr(paren + 1, close - paren - 1));
                        dim_in_token = true;
                    }
                }
                size_t scan_tok = 3, scan_off = 0;
                if (dim_in_token) {
                    scan_off = pt.find(')') + 1;  // resume after the glued count
                } else {
                    scan_tok = 4;
                    if (scan_tok < line.tokens.size() && line.tokens[scan_tok].front() == '(')
                        ++scan_tok;  // skip split "(N)" token
                }
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, scan_tok, 2 * pdim,
                                                consumed, scan_off);
                for (const auto& a : atoms) {
                    std::string an = to_lower(a);
                    if (!is_global_node(an, global_nodes) &&
                        port_set.find(an) == port_set.end())
                        internal_nodes.insert(an);
                }
            }

            // S (VSWITCH): 4 node atoms (n+ n- nc+ nc-) which may use any
            // gettok_node form, including two parenthesized groups
            // "(n+,n-) (nc+,nc-)" (cadlab regulators). Collect via atom scan.
            if (elem_type == 's') {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 4, consumed);
                for (const auto& a : atoms) {
                    std::string an = to_lower(a);
                    if (!is_global_node(an, global_nodes) &&
                        port_set.find(an) == port_set.end())
                        internal_nodes.insert(an);
                }
                continue;  // node_positions path below not used for S
            }

            // W (CSWITCH): 2 node atoms in any gettok_node form; the
            // controlling source after them is a device name, not a node.
            if (elem_type == 'w') {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 2, consumed);
                for (const auto& a : atoms) {
                    std::string an = to_lower(a);
                    if (!is_global_node(an, global_nodes) &&
                        port_set.find(an) == port_set.end())
                        internal_nodes.insert(an);
                }
                continue;
            }

            // F/H with a parenthesized OUTPUT group, e.g. "Fl (Ground,0) Vmon 3e-4":
            // collect the 2 output node atoms (control is a Vsense name, not a node).
            if ((elem_type == 'f' || elem_type == 'h') &&
                line.tokens.size() > 1 &&
                line.tokens[1].size() > 1 && line.tokens[1][0] == '(') {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 2, consumed);
                for (const auto& a : atoms) {
                    std::string an = to_lower(a);
                    if (!is_global_node(an, global_nodes) &&
                        port_set.find(an) == port_set.end())
                        internal_nodes.insert(an);
                }
                continue;
            }

            // E/G linear form with a parenthesized OUTPUT group, e.g.
            // "Ebg (102,0) (Input,Ground) 1" — read all 4 nodes via atom scan.
            if ((elem_type == 'e' || elem_type == 'g') &&
                line.tokens.size() > 1 &&
                to_lower(line.tokens.size() > 3 ? line.tokens[3] : "").substr(0, 4) != "poly" &&
                line.tokens[1].size() > 1 && line.tokens[1][0] == '(' &&
                to_lower(line.tokens[1]).substr(0, 4) != "poly") {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 4, consumed);
                for (const auto& a : atoms) {
                    std::string an = to_lower(a);
                    if (!is_global_node(an, global_nodes) &&
                        port_set.find(an) == port_set.end())
                        internal_nodes.insert(an);
                }
                continue;
            }

            // E/G linear form with parenthesized control nodes — handles both
            // comma "(nc+,nc-)" and space "(nc+ nc-)" forms (the latter spans
            // two whitespace-split tokens). Output nodes np, nn stay at 1,2.
            if ((elem_type == 'e' || elem_type == 'g') &&
                line.tokens.size() > 3 &&
                to_lower(line.tokens[3]).substr(0, 4) != "poly") {
                const std::string& t3 = line.tokens[3];
                if (t3.size() > 1 && t3[0] == '(') {
                    ncount = 2;  // only np, nn are output nodes
                    size_t consumed = 0;
                    auto atoms = extract_node_atoms(line.tokens, 3, 2, consumed);
                    for (const auto& a : atoms) {
                        std::string an = to_lower(a);
                        if (!is_global_node(an, global_nodes) &&
                            port_set.find(an) == port_set.end())
                            internal_nodes.insert(an);
                    }
                }
            }

            for (int i = 0; i < ncount; ++i) {
                node_positions.push_back(static_cast<size_t>(1 + i));
            }
        }

        // Check each node position
        for (size_t pos : node_positions) {
            if (pos >= line.tokens.size()) continue;
            std::string node = to_lower(line.tokens[pos]);
            if (!is_global_node(node, global_nodes) && port_set.find(node) == port_set.end()) {
                internal_nodes.insert(node);
            }
        }
    }

    return internal_nodes;
}

[[noreturn]] void throw_call_param_mismatch(int line_number, size_t formal, size_t actual) {
    throw ParseError("Line " + std::to_string(line_number) + ": Mismatch: " +
                     std::to_string(formal) + " formal but " + std::to_string(actual) +
                     " actual params.");
}

/// Parameter values of a call to a redefined or renamed subcircuit, as ngspice
/// 47 inpcom.c inp_fix_inst_calls_for_numparam() and numparam's
/// nupa_subcktcall() produce them. When the bound (first) definition has
/// parameters, the X line is rewritten to the values of the newest
/// definition's header, each replaced by an X assignment of the same name;
/// other X assignments are dropped. The values then bind by position to the
/// bound definition's parameters, and a count difference is fatal. An 'm' on
/// the X line first appends m=1 to the newest header (inp_fix_subckt_multiplier).
/// Without parameters on the bound definition the X line is not rewritten,
/// so any X assignment is an actual with no formal. A formal that takes an X
/// assignment goes to `bound` with its value, the others are returned as text.
std::vector<std::pair<std::string, std::string>> redefined_subckt_call_params(
    const SubcircuitDef& def,
    const std::unordered_map<std::string, double>& instance_params,
    int line_number,
    std::unordered_map<std::string, double>& bound) {
    const size_t formal = def.default_params.size();
    // A renamed definition is not in the add_subckt() list under its new
    // name: its X lines are never filled in.
    if (def.renamed_redefinition) {
        if (formal != 0 || !instance_params.empty())
            throw_call_param_mismatch(line_number, formal, instance_params.size());
        return {};
    }
    auto call = *def.redefined_call_params;
    if (instance_params.count("m") &&
        std::none_of(call.begin(), call.end(),
                     [](const auto& kv) { return kv.first == "m"; }))
        call.emplace_back("m", "1");
    if (formal == 0) {
        if (!instance_params.empty())
            throw_call_param_mismatch(line_number, 0, instance_params.size());
        return {};
    }
    if (call.size() != formal)
        throw_call_param_mismatch(line_number, formal, call.size());
    std::vector<std::pair<std::string, std::string>> raw_params;
    raw_params.reserve(formal);
    for (size_t i = 0; i < formal; ++i) {
        auto it = instance_params.find(call[i].first);
        if (it == instance_params.end())
            raw_params.emplace_back(def.default_params[i].first, call[i].second);
        else
            bound[def.default_params[i].first] = it->second;
    }
    return raw_params;
}

/// One X call of the chain that leads to a body: where its name ends in the
/// instance prefix, and the chain level whose body defines the .subckt it
/// calls (0: the top-level deck, k: the body of the k-th call of the chain).
struct ChainLevel {
    std::uint32_t prefix_end = 0;
    int def_level = 0;
};

/// Levels of the definitions nested in a body of the chain, by name. A name
/// not in the map is a top-level definition (level 0).
using DefLevels = std::unordered_map<std::string, int>;

/// TokenizedLine::name_groups of a card in the body of the last call of
/// `chain`, as ngspice 47 doit() (frontend/subckt.c) names it. A deck is the
/// top-level deck or the body of a .subckt. doit() expands the definitions of
/// a deck first (subckt.c:545-548), so a call whose .subckt is defined in a
/// body is replaced inside that body before the body is copied. The deck then
/// replaces its own calls, outer before inner, repeating until none is left
/// (subckt.c:568-759); a call of a definition of an outer deck stays in the
/// text until that deck replaces it. Every replacement renames the copied
/// body's cards with the call's current name as scname: an X card becomes
/// "<scname>.<name>", any other card "<letter>.<scname>.<name>"
/// (translate_inst_name, subckt.c:1131-1143). A "<letter>." therefore starts
/// a group each time the card's name grows by a replacement made while the
/// card itself, not an enclosing X card, is in the copied text.
std::vector<std::uint32_t> name_groups_for(const std::vector<ChainLevel>& chain) {
    const int n = static_cast<int>(chain.size());
    if (std::all_of(chain.begin(), chain.end(),
                    [](const ChainLevel& c) { return c.def_level == 0; }))
        return {};
    // The card of the chain that deck g holds, as the chain index of its
    // name (n + 1: the card itself), and what the replacements so far put
    // before that name: chain indices of instance names, -1 for "<letter>.".
    struct Text {
        int index;
        std::vector<int> prefix;
    };
    std::function<Text(int)> deck = [&](int g) {
        Text card{g + 1, {}};
        // The call is replaced in deck g when deck g defines its .subckt; the
        // top-level deck replaces whatever is left.
        while (card.index <= n && (g == 0 || chain[card.index - 1].def_level == g)) {
            const int i = card.index;
            Text inner = deck(i);
            Text out{inner.index, {}};
            if (inner.index == n + 1) out.prefix.push_back(-1);
            out.prefix.insert(out.prefix.end(), card.prefix.begin(), card.prefix.end());
            out.prefix.push_back(i);
            out.prefix.insert(out.prefix.end(), inner.prefix.begin(), inner.prefix.end());
            card = std::move(out);
        }
        return card;
    };
    const Text name = deck(0);
    std::vector<std::uint32_t> groups;
    for (std::size_t j = 1; j + 1 < name.prefix.size(); ++j) {
        if (name.prefix[j] != -1) continue;
        const int k = name.prefix[j + 1];
        groups.push_back(k == 1 ? 0 : chain[static_cast<std::size_t>(k - 2)].prefix_end + 1);
    }
    return groups;
}

/// Expand a single X instance into flat element lines (internal helper).
///
/// @param instance_prefix  Hierarchical name prefix (e.g., "x1" or "x1.xinv")
/// @param def              The subcircuit definition to expand
/// @param connections      Actual node names for each port
/// @param instance_params  Parameter overrides from X line (merged with defaults)
/// @param all_defs         All known subcircuit definitions (for recursive X expansion)
/// @param depth            Recursion depth (for infinite recursion detection)
/// @param line_number      Source line number of the X element (for error messages)
/// @param global_params    Top-level .param values (base for parameter resolution)
/// Models visible from an enclosing definition: original lower-case name ->
/// the instance-prefixed name the enclosing expansion gave it.
using ModelScope = std::unordered_map<std::string, std::string>;

/// @param global_nodes     Node names declared via .global (never prefixed)
/// @param scope_models     Models of the definitions that lexically enclose
///                         `def`. A nested subcircuit's devices resolve a model
///                         of an enclosing subcircuit there. ngspice 47
///                         subckt.c flattens nested instances into the
///                         enclosing body before modtranslate() renames that
///                         body's models, so the enclosing models are visible.
///                         A top-level definition sees none of them.
/// @param def_model_scopes The enclosing-model scope of every definition
///                         nested in an ancestor, by name. A sibling nested
///                         definition instantiated from a nested body uses it.
/// @param chain            The X calls that lead to this body, this one last.
/// @param def_levels       The chain level of every definition nested in an
///                         ancestor, by name (see name_groups_for).
/// @param instance_scope   Receives this instance's own parameters, or null
///                         (see expand_all_instances).
std::vector<TokenizedLine> expand_instance(
    const std::string& instance_prefix,
    const SubcircuitDef& def,
    const std::vector<std::string>& connections,
    const std::unordered_map<std::string, double>& instance_params,
    const std::unordered_map<std::string, SubcircuitDef>& all_defs,
    int depth,
    int line_number,
    const std::unordered_map<std::string, double>& global_params,
    const std::unordered_set<std::string>& global_nodes,
    const std::unordered_set<std::string>& global_model_names,
    const ModelScope& scope_models,
    const std::unordered_map<std::string, ModelScope>& def_model_scopes,
    const std::vector<ChainLevel>& chain,
    const DefLevels& def_levels,
    InstanceParams* instance_scope) {

    if (depth > MAX_SUBCIRCUIT_DEPTH) {
        throw ParseError("Line " + std::to_string(line_number) +
                         ": Maximum subcircuit nesting depth (" +
                         std::to_string(MAX_SUBCIRCUIT_DEPTH) +
                         ") exceeded — possible infinite recursion in subcircuit '" +
                         def.name + "'");
    }

    // PSpice OPTIONAL: interface nodes. ngspice 47 removes an OPTIONAL:
    // section only when it translates a digital (U-device) subcircuit
    // (inpcompat.c). Elsewhere the section stays on the .subckt line: the
    // keyword is read as a port and each node=default entry as a parameter
    // whose node-name value fails numparam evaluation, so every instance of
    // such a subcircuit is fatal in ngspice 47. Treating the entries as
    // parameters that default to 0 would also be wrong. They are nodes, and the
    // body's references to them would become floating local nodes. Refuse the
    // instance explicitly instead.
    //
    // A body that holds digital primitives is the case ngspice 47 translates in
    // PSpice mode. Expansion continues; outside that mode the primitive itself
    // is rejected with the accurate diagnostic.
    const bool digital_body =
        std::any_of(def.body.begin(), def.body.end(), [](const TokenizedLine& line) {
            return is_pspice_digital_primitive(line.tokens);
        });
    if (!def.optional_nodes.empty() && !digital_body) {
        std::string nodes;
        for (const auto& [node, dflt] : def.optional_nodes)
            nodes += (nodes.empty() ? "" : ", ") + node + "=" + dflt;
        throw ParseError("Line " + std::to_string(line_number) + ": instance '" +
                         instance_prefix + "' of subcircuit '" + def.name +
                         "' requires PSpice OPTIONAL: interface nodes (" + nodes +
                         "), which are not supported (ngspice 47 also rejects "
                         "them outside digital U-device translation)");
    }

    // ngspice 47 subckt.c translate() fails the deck when the connection
    // count differs from the definition's port count ("Too many parameters
    // for subcircuit type" / "Too few parameters for subcircuit type").
    //
    // A digital body that the U-device translator did not replace keeps its
    // OPTIONAL: section on the .subckt line in ngspice 47 (the section is
    // removed only by the translation, inpcompat.c), so the keyword itself
    // is one more formal node there: settrans() counts it, and each
    // node=default entry is a parameter (inp_fix_subckt). The count check
    // uses that formal list.
    const std::vector<std::string>& conns = connections;
    const std::size_t formals =
        def.ports.size() + (!def.optional_nodes.empty() && digital_body ? 1 : 0);
    if (conns.size() != formals)
        throw ParseError("Line " + std::to_string(line_number) + ": " +
                         (conns.size() > formals ? "Too many" : "Too few") +
                         " parameters for subcircuit type \"" + def.name + "\" (instance: " +
                         instance_prefix + "): " + std::to_string(formals) +
                         " port(s), " + std::to_string(conns.size()) + " connection(s)");

    // Build port-to-connection map
    std::unordered_map<std::string, std::string> node_map;
    for (size_t i = 0; i < def.ports.size(); ++i) {
        node_map[def.ports[i]] = conns[i];
    }

    // Extract nested subcircuit definitions from the body
    std::unordered_map<std::string, SubcircuitDef> nested_defs;
    std::vector<TokenizedLine> body_lines;
    extract_nested_defs(def.body, nested_defs, body_lines);

    // An instance of a definition whose own text is defective (an unresolved
    // include, unbalanced .subckt/.ends) would run a partial circuit. Defects
    // inside nested definitions are reached only if those are instantiated.
    for (const auto& bl : body_lines)
        if (const auto msg = input_error_message(bl))
            throw ParseError("Line " + std::to_string(line_number) + ": instance '" +
                             instance_prefix + "' of subcircuit '" + def.name +
                             "' uses defective input: " + *msg);

    // Normalize a stray leading '(' glued onto the POLY keyword of an E/G
    // element (e.g. "E4 97 22 (POLY(1) (99,98) ..." in some ADI macromodels).
    // Strip it once here so both the internal-node collection pass and the
    // emit pass below see a clean "POLY(1)" token and take the POLY path.
    // ngspice 47 translate() reads the instance name of an ordinary body card
    // with gettok_node (frontend/subckt.c:1445, default branch), where '('
    // ')' ',' separate names: "V_(a) p q 1" is the source v_ with the nodes
    // a and p. The E, F, G and H branch reads the name with gettok
    // (subckt.c:1302), and the A and X cards have their own readers.
    for (auto& bl : body_lines) {
        if (bl.tokens.empty() || bl.tokens[0].empty()) continue;
        const char et = std::tolower(static_cast<unsigned char>(bl.tokens[0][0]));
        if (std::strchr(".*$aefghx", et) != nullptr) continue;
        if (bl.tokens[0].find_first_of("(),") == std::string::npos) continue;
        size_t consumed = 0;
        auto atoms = extract_node_atoms({bl.tokens[0]}, 0, 1 << 20, consumed);
        if (atoms.empty()) continue;
        bl.tokens.erase(bl.tokens.begin());
        bl.tokens.insert(bl.tokens.begin(), atoms.begin(), atoms.end());
    }

    for (auto& bl : body_lines) {
        if (bl.tokens.size() <= 3 || bl.tokens[0].empty()) continue;
        char et = std::tolower(static_cast<unsigned char>(bl.tokens[0][0]));
        if (et != 'e' && et != 'g') continue;
        std::string& t3 = bl.tokens[3];
        if (t3.size() > 1 && t3[0] == '(' &&
            to_lower(t3).compare(1, 4, "poly") == 0)
            t3.erase(0, 1);
    }

    // Merge nested defs with all_defs (nested take precedence locally). Copy
    // the definitions only when a nested scope exists: libraries can hold
    // hundreds of subcircuits, and every instance expansion passes through here.
    std::unordered_map<std::string, SubcircuitDef> scoped_defs;
    if (!nested_defs.empty()) {
        scoped_defs = all_defs;
        for (auto& [name, ndef] : nested_defs) {
            scoped_defs[name] = ndef;
        }
    }
    const auto& merged_defs = nested_defs.empty() ? all_defs : scoped_defs;

    // Build port set for internal node detection
    std::unordered_set<std::string> port_set(def.ports.begin(), def.ports.end());

    // Collect internal nodes from body
    auto internal_nodes = collect_internal_nodes(body_lines, port_set, merged_defs, global_nodes);

    // Map internal nodes to prefixed names
    for (const auto& inode : internal_nodes) {
        node_map[inode] = instance_prefix + "." + inode;
    }

    // Build merged parameter map: defaults + overrides. nupa_subcktcall puts
    // each X assignment into the instance dictionary as the double numparam
    // read, so an X value binds as a number. Writing it out as text and
    // reading it back would move its last bit each time a value is passed
    // down another subcircuit level. The defaults the X card does not
    // replace are evaluated from their text.
    std::vector<std::pair<std::string, std::string>> raw_params;
    std::unordered_map<std::string, double> bound;
    if (def.renamed_redefinition || def.redefined_call_params) {
        raw_params = redefined_subckt_call_params(def, instance_params, line_number, bound);
    } else {
        for (const auto& [key, expr] : def.default_params) {
            if (!instance_params.count(key))
                raw_params.emplace_back(key, expr);
        }
        bound = instance_params;
    }

    // Resolve parameters — start from global_params as a base so that
    // subcircuit expressions can reference top-level .param values.
    // Default expressions may refer to top-level parameters and to the X
    // values, so they are resolved with that scope as their enclosing scope.
    std::unordered_map<std::string, double> params = global_params;
    for (const auto& [key, val] : bound) params[key] = val;
    if (!raw_params.empty())
        params = resolve_params(raw_params, &params);

    // Body .param lines, as ngspice 47 reads them. inp_reorder_params_subckt
    // (inpcom.c:5630) moves every .param card of a subcircuit body ahead of
    // its elements; inp_sort_params (inpcom.c:5466) drops each earlier
    // definition of a name that is defined again (only the last one is ever
    // evaluated) and orders the rest by dependency; inp_add_params_to_subckt
    // then appends them to the .subckt header, so numparam evaluates all of
    // them when the instance is entered, before any element line. The card
    // position of a .param therefore never matters: an element sees the final
    // value of every body parameter, whether it comes before or after the
    // card that defines it.
    {
        std::vector<std::pair<std::string, std::string>> body_raw;
        for (const auto& bline : body_lines) {
            if (bline.tokens.empty()) continue;
            if (!is_param_card(bline.tokens[0])) continue;
            for (size_t i = 1; i < bline.tokens.size(); ++i) {
                auto eq = bline.tokens[i].find('=');
                if (eq != std::string::npos) {
                    std::string key = to_lower(bline.tokens[i].substr(0, eq));
                    std::string val = bline.tokens[i].substr(eq + 1);
                    if (val.empty() && i + 1 < bline.tokens.size())
                        val = bline.tokens[++i];
                    if (!key.empty() && !val.empty())
                        body_raw.emplace_back(key, val);
                } else if (bline.tokens[i] != "=" &&
                           i + 1 < bline.tokens.size() &&
                           bline.tokens[i + 1] == "=" &&
                           i + 2 < bline.tokens.size()) {
                    body_raw.emplace_back(to_lower(bline.tokens[i]), bline.tokens[i + 2]);
                    i += 2;
                } else if (bline.tokens[i] != "=" &&
                           i + 1 < bline.tokens.size() &&
                           bline.tokens[i + 1].size() > 1 &&
                           bline.tokens[i + 1].front() == '=') {
                    // Glued form: "key", "=val"  (e.g. ".Param Vpp =525mV")
                    body_raw.emplace_back(to_lower(bline.tokens[i]),
                                          bline.tokens[i + 1].substr(1));
                    i += 1;
                }
            }
        }
        // Being header parameters, they take the value an X card gives them
        // by name (inp_fix_inst_line, inpcom.c:4148). That value is already
        // in `params`, which resolve_params uses for every name it does not
        // define.
        if (!def.renamed_redefinition && !def.redefined_call_params) {
            body_raw.erase(std::remove_if(body_raw.begin(), body_raw.end(),
                                          [&](const auto& kv) {
                                              return instance_params.count(kv.first) != 0;
                                          }),
                           body_raw.end());
        }
        if (!body_raw.empty()) {
            // resolve_params keeps the last definition of each name and
            // evaluates in dependency order; names it does not define come
            // from the instance scope. A body parameter that cannot be
            // evaluated is left undefined (resolve_params reports it), so a
            // use of it fails as an undefined parameter.
            params = resolve_params(body_raw, &params);
        }
        if (instance_scope) {
            const auto keep = [&](const std::string& name) {
                if (const auto it = params.find(name); it != params.end())
                    instance_scope->numbers[instance_prefix + "." + name] = it->second;
            };
            for (const auto& [name, text] : def.default_params) keep(name);
            for (const auto& [name, text] : body_raw) keep(name);
            for (const auto& [name, text] : def.string_params)
                instance_scope->strings[instance_prefix + "." + name] = text;
        }
    }

    // Helper: substitute a node name using the node_map
    auto subst_node = [&](const std::string& name) -> std::string {
        std::string lower = to_lower(name);
        if (is_global_node(lower, global_nodes)) return name;  // global node — never prefix
        auto it = node_map.find(lower);
        if (it != node_map.end()) return it->second;
        // Not a known port or internal node — treat as internal (prefix)
        return instance_prefix + "." + lower;
    };

    // Pre-collect .model names from the subcircuit body so we can
    // distinguish model references from node names on Q/J cards.
    std::unordered_set<std::string> local_model_names;
    for (const auto& line : body_lines) {
        if (line.tokens.size() >= 2 && to_lower(line.tokens[0]) == ".model") {
            local_model_names.insert(to_lower(line.tokens[1]));
        }
    }

    // Models a device in this body can name: this body's own (which shadow an
    // enclosing one of the same name), then those of enclosing definitions.
    ModelScope visible_models = scope_models;
    for (const auto& name : local_model_names)
        visible_models[name] = instance_prefix + "." + name;
    auto resolve_model = [&](const std::string& lower) -> const std::string* {
        auto it = visible_models.find(lower);
        return it == visible_models.end() ? nullptr : &it->second;
    };
    // The model an M card names: translate() takes the innermost body with a
    // model of that name or with a binned model "<name>.<digits>"
    // (model_name_match), and prefixes the name itself. The bin is chosen on
    // the expanded card.
    std::unordered_map<std::string, std::string> visible_bins;
    for (const auto& [name, resolved] : visible_models) {
        const std::size_t length = mos_bin_base_length(name);
        if (length == 0) continue;
        const std::string base = name.substr(0, length);
        std::string target = resolved.substr(0, resolved.size() - (name.size() - length));
        // Of the nested instance prefixes the longest is the innermost one.
        std::string& kept = visible_bins[base];
        if (target.size() > kept.size()) kept = std::move(target);
    }
    auto resolve_mos_model = [&](const std::string& lower) -> const std::string* {
        const std::string* exact = resolve_model(lower);
        const auto bins = visible_bins.find(lower);
        if (bins == visible_bins.end()) return exact;
        return exact && exact->size() >= bins->second.size() ? exact : &bins->second;
    };
    // Append a resolved model name (`lower` is the name on the card) and
    // record it for the listing.
    auto push_model = [](TokenizedLine& out, const std::string& lower,
                         const std::string& resolved) {
        out.listing_refs.push_back({static_cast<std::uint32_t>(out.tokens.size()),
                                    static_cast<std::uint32_t>(resolved.size() - lower.size() - 1),
                                    true});
        out.tokens.push_back(resolved);
    };
    // Append an instance name of this body (a controlling source) with the
    // instance prefix, recorded for the listing.
    auto push_instance = [&](TokenizedLine& out, const std::string& name) {
        out.listing_refs.push_back({static_cast<std::uint32_t>(out.tokens.size()),
                                    static_cast<std::uint32_t>(instance_prefix.size()), false});
        out.tokens.push_back(instance_prefix + "." + to_lower(name));
    };

    // Definitions nested here see this body's models and those it sees.
    std::unordered_map<std::string, ModelScope> nested_model_scopes;
    if (!nested_defs.empty()) {
        nested_model_scopes = def_model_scopes;
        for (const auto& [name, ndef] : nested_defs)
            nested_model_scopes[name] = visible_models;
    }
    const auto& child_model_scopes = nested_defs.empty() ? def_model_scopes : nested_model_scopes;
    DefLevels nested_def_levels;
    if (!nested_defs.empty()) {
        nested_def_levels = def_levels;
        for (const auto& [name, ndef] : nested_defs)
            nested_def_levels[name] = static_cast<int>(chain.size());
    }
    const auto& child_def_levels = nested_defs.empty() ? def_levels : nested_def_levels;
    const std::vector<std::uint32_t> card_name_groups = name_groups_for(chain);

    // Pre-collect subcircuit-local .func definitions so that user-function
    // calls inside device VALUE/expression tokens (E/G ABM, B-sources) can be
    // textually inlined here — the downstream ASRC expression parser has no
    // user-func concept. Without this, subckt-local .func lines are dropped at
    // the "skip dot commands" continue below and the calls reach the runtime
    // unexpanded, killing the affected sources.
    std::unordered_map<std::string, FuncDef> local_funcs;
    for (const auto& line : body_lines) {
        if (!line.tokens.empty() && to_lower(line.tokens[0]) == ".func") {
            parse_func_def(line.tokens, local_funcs);
        }
    }

    std::vector<TokenizedLine> result;

    for (const auto& line : body_lines) {
        if (line.tokens.empty()) continue;
        std::string first = to_lower(line.tokens[0]);

        // .param lines were all evaluated above, before any element.
        if (is_param_card(line.tokens[0])) {
            continue;
        }

        // numparam (nupa_eval) substitutes every brace of every body card,
        // after inp_fix_param_values (inpcom.c:4922) has braced each value
        // that does not read as a number; a brace that does not evaluate
        // stops ngspice 47 with "Cannot compute substitute". neospice
        // evaluates braces when a device needs them, so it checks here only
        // the digital cards it does not simulate: the PSpice digital
        // interface devices N and O and the .model card of an XSPICE code
        // model (d_state(state_file=count16.txt) is {count16.txt}).
        if (first[0] == 'n' || first[0] == 'o' ||
            (first == ".model" && line.tokens.size() >= 3 &&
             xspice::is_ngspice_code_model(
                 to_lower(line.tokens[2].substr(0, line.tokens[2].find('(')))))) {
            std::string text;
            for (const auto& t : line.tokens) text += (text.empty() ? "" : " ") + t;
            text = inp_fix_param_values_text(inp_remove_ws(text));
            for (std::size_t open = text.find('{'); open != std::string::npos;) {
                int depth = 0;
                std::size_t close = std::string::npos;
                for (std::size_t j = open; j < text.size(); ++j) {
                    if (text[j] == '{') ++depth;
                    else if (text[j] == '}' && --depth == 0) { close = j; break; }
                }
                if (close == std::string::npos) break;
                const std::string expr = text.substr(open, close - open + 1);
                if (!has_temperature_identifier(expr)) {
                    try {
                        (void)eval_expression(expr, params);
                    } catch (...) {
                        throw ParseError("Line " + std::to_string(line.line_number) +
                                         ": Cannot compute substitute: " + expr);
                    }
                }
                open = text.find('{', close + 1);
            }
        }

        // .model lines: prefix name with instance hierarchy to avoid
        // collisions between different instances, and evaluate {param}
        // expressions in the model parameters.
        if (first == ".model") {
            TokenizedLine new_line;
            new_line.line_number = line.line_number;
            new_line.tokens.push_back(line.tokens[0]);  // ".model"
            new_line.name_groups = card_name_groups;
            if (line.tokens.size() >= 2) {
                new_line.tokens.push_back(instance_prefix + "." + to_lower(line.tokens[1]));
                new_line.listing_refs.push_back(
                    {1, static_cast<std::uint32_t>(instance_prefix.size()), true});
            }
            // Remaining tokens: substitute {param} and 'param' references
            // in-place, preserving surrounding syntax like parens:
            // D(IS={KAIS} ...)
            bool quote_open = false;
            for (size_t i = 2; i < line.tokens.size(); ++i) {
                new_line.tokens.push_back(subst_brace_params(
                    quotes_to_braces(line.tokens[i], quote_open), params));
            }
            result.push_back(new_line);
            continue;
        }

        // numparam conditionals: substitute the condition with this
        // instance's parameters and keep the control lines for apply_dot_if,
        // which removes the branches not taken from the flattened deck.
        switch (dot_if_kind(line.tokens)) {
        case DotIfKind::If:
        case DotIfKind::ElseIf:
            result.push_back(substitute_dot_if(line, params));
            continue;
        case DotIfKind::Else:
        case DotIfKind::EndIf:
            result.push_back(line);
            continue;
        case DotIfKind::None:
            break;
        }

        // ngspice 47 translate() (frontend/subckt.c:1231-1246) keeps a .ic or
        // .nodeset card of the body and translates the text between each '('
        // and the next ')' as a node name (translate_node_name): a formal
        // node becomes its actual, a global node stays, and any other text
        // gets the instance prefix. A '(' with no ')' after it stops the run.
        // Before that, inp_fix_param_values (inpcom.c:4922) has braced each
        // value that is not a number and numparam has evaluated it with this
        // instance's parameters (".ic v(tj)=tambient").
        if (first == ".ic" || first == ".nodeset") {
            std::string text;
            for (const auto& t : line.tokens) text += (text.empty() ? "" : " ") + t;
            text = subst_brace_params(inp_fix_param_values_text(inp_remove_ws(text)), params);
            std::string out;
            size_t s = 0;
            for (size_t open; (open = text.find('(', s)) != std::string::npos;) {
                const size_t close = text.find(')', open + 1);
                if (close == std::string::npos)
                    throw ParseError("Line " + std::to_string(line.line_number) +
                                     ": Error: missing closing ')' for .ic|.nodeset "
                                     "statement " + text);
                out += text.substr(s, open + 1 - s);
                out += subst_node(text.substr(open + 1, close - open - 1));
                s = close;
            }
            out += text.substr(s);
            TokenizedLine ic_line = line;
            ic_line.tokens = split_card_tokens(out);
            result.push_back(std::move(ic_line));
            continue;
        }

        // Skip other dot commands that aren't element lines
        if (first[0] == '.') continue;

        char elem_type = std::tolower(static_cast<unsigned char>(first[0]));

        if (elem_type == 'x') {
            // Recursive X expansion
            // Parse: Xname n1 n2 ... subckt_name [key=val ...]
            std::string x_name = to_lower(line.tokens[0]);

            // Find subcircuit name: scan from end (before any PSpice parameter
            // section), first token without '=' that matches a known subcircuit
            std::string subckt_name;
            size_t subckt_pos = 0;
            for (size_t i = x_param_section_start(line.tokens); i > 1; --i) {
                const std::string& tok = line.tokens[i - 1];
                if (tok.find('=') != std::string::npos) continue;
                std::string lower_tok = to_lower(tok);
                if (merged_defs.find(lower_tok) != merged_defs.end()) {
                    subckt_name = lower_tok;
                    subckt_pos = i - 1;
                    break;
                }
            }

            if (subckt_name.empty())
                throw_unknown_subckt(line);

            const SubcircuitDef& sub_def = merged_defs.at(subckt_name);

            // ngspice 47 translate() renames numnodes() tokens of a body X
            // card as nodes, and numnodes() is the formal count of the
            // called subcircuit (frontend/subckt.c:1672-1700, 1430-1470).
            // When the card has fewer nodes than that, the subcircuit name
            // itself is renamed, and the call fails as an unknown subcircuit
            // (doit, "unknown subckt"). When the card has fewer tokens after
            // its name than that, gettok_node() runs out first and translate()
            // stops with "Error: too few nodes: <card>" (subckt.c:1455-1463).
            // An untranslated digital body counts its OPTIONAL: keyword as a
            // formal (see expand_instance).
            {
                const bool sub_digital = std::any_of(
                    sub_def.body.begin(), sub_def.body.end(),
                    [](const TokenizedLine& l) { return is_pspice_digital_primitive(l.tokens); });
                const std::size_t sub_formals =
                    sub_def.ports.size() +
                    (!sub_def.optional_nodes.empty() && sub_digital ? 1 : 0);
                std::string card = to_lower(line.tokens[0]);
                std::size_t node_tokens = 0;  // gettok_node() tokens after the name
                for (size_t i = 1; i < line.tokens.size(); ++i) {
                    const std::string lower = to_lower(line.tokens[i]);
                    card += ' ';
                    card += lower;
                    bool in_token = false;
                    for (const char c : lower) {
                        const bool sep = std::isspace(static_cast<unsigned char>(c)) ||
                                         c == '(' || c == ')' || c == ',';
                        if (!sep && !in_token) ++node_tokens;
                        in_token = !sep;
                    }
                }
                if (node_tokens < sub_formals)
                    throw ParseError("Line " + std::to_string(line.line_number) +
                                     ": Error: too few nodes: " + card);
                if (subckt_pos - 1 < sub_formals) {
                    std::string text = instance_prefix + "." + x_name;
                    for (size_t i = 1; i < line.tokens.size(); ++i) {
                        const std::string lower = to_lower(line.tokens[i]);
                        text += ' ';
                        text += i <= sub_formals ? subst_node(lower) : lower;
                    }
                    throw ParseError("Line " + std::to_string(line.line_number) +
                                     ": Error: unknown subckt: " + text);
                }
            }

            // Connections: tokens[1..subckt_pos-1]
            std::vector<std::string> sub_connections;
            for (size_t i = 1; i < subckt_pos; ++i) {
                // ngspice 47 holds "null" as a global node (subckt.c:148-151),
                // so a NULL passed down to an A port stays NULL.
                sub_connections.push_back(to_lower(line.tokens[i]) == "null"
                                              ? std::string("null")
                                              : subst_node(line.tokens[i]));
            }

            // Param overrides from this X line
            std::unordered_map<std::string, double> sub_params;
            for (size_t i = subckt_pos + 1; i < line.tokens.size(); ++i) {
                // Skip PSpice PARAMS: keyword separator
                std::string lower_ti = to_lower(line.tokens[i]);
                if (lower_ti == "params:" || lower_ti == "optional:") continue;
                auto eq_pos = line.tokens[i].find('=');
                if (eq_pos != std::string::npos) {
                    std::string key = to_lower(line.tokens[i].substr(0, eq_pos));
                    std::string val_str = line.tokens[i].substr(eq_pos + 1);
                    if (val_str.empty() && i + 1 < line.tokens.size()) {
                        val_str = line.tokens[++i];
                    }
                    if (!key.empty() && !val_str.empty()) {
                        sub_params[key] = instance_param_value(val_str, params, line.line_number);
                    }
                } else if (line.tokens[i] != "=" &&
                           i + 1 < line.tokens.size() && line.tokens[i + 1] == "=" &&
                           i + 2 < line.tokens.size()) {
                    std::string key = to_lower(line.tokens[i]);
                    std::string val_str = line.tokens[i + 2];
                    if (!key.empty() && !val_str.empty()) {
                        sub_params[key] = instance_param_value(val_str, params, line.line_number);
                    }
                    i += 2;
                } else if (line.tokens[i] != "=" && i + 1 < line.tokens.size() &&
                           line.tokens[i + 1].size() > 1 && line.tokens[i + 1].front() == '=') {
                    sub_params[to_lower(line.tokens[i])] = instance_param_value(
                        line.tokens[i + 1].substr(1), params, line.line_number);
                    ++i;
                }
            }

            // Recursive expansion
            std::string sub_prefix = instance_prefix + "." + x_name;
            static const ModelScope no_enclosing_models;
            auto scope = child_model_scopes.find(subckt_name);
            std::vector<ChainLevel> sub_chain = chain;
            const auto level = child_def_levels.find(subckt_name);
            sub_chain.push_back({static_cast<std::uint32_t>(sub_prefix.size()),
                                 level == child_def_levels.end() ? 0 : level->second});
            auto expanded = expand_instance(sub_prefix, sub_def, sub_connections,
                                            sub_params, merged_defs, depth + 1,
                                            line.line_number, global_params,
                                            global_nodes, global_model_names,
                                            scope == child_model_scopes.end()
                                                ? no_enclosing_models : scope->second,
                                            child_model_scopes, sub_chain,
                                            child_def_levels, instance_scope);
            result.insert(result.end(), expanded.begin(), expanded.end());

        } else {
            // Regular element line — substitute nodes and evaluate param expressions
            if (elem_type == 'e' || elem_type == 'f' || elem_type == 'g' ||
                elem_type == 'h')
                reject_poly_without_left_paren(line);

            int ncount = elem_type == 'm' ? mos_terminal_count(line.tokens)
                             : elem_type == 'p' ? cpl_terminal_count(line.tokens)
                                                : node_count_for_element(elem_type);

            // A digital primitive stays as written for its diagnostic, unless
            // the card is a URC line with a node named like a primitive.
            if (elem_type == 'u' && is_pspice_digital_primitive(line.tokens)) {
                const std::string model =
                    line.tokens.size() > 4 ? to_lower(line.tokens[4]) : std::string();
                if (!resolve_model(model) && !global_model_names.count(model)) ncount = 0;
            }

            // Q cards can also name their model after three terminals.
            // MOS terminal counts above follow the reference's positional
            // grammar, including optional thermal/SOI terminals.
            if (elem_type == 'q' && line.tokens.size() > 4) {
                std::string tok4_lower = to_lower(line.tokens[4]);
                // token[4] is the model (3-node Q) if it names a model defined
                // either in the subckt body OR at top level (ngspice resolves
                // the model against the global table regardless of scope).
                if (resolve_model(tok4_lower) ||
                    global_model_names.count(tok4_lower)) {
                    ncount = 3;  // token[4] is model, not a fourth node
                }
            }

            if (elem_type == 'd')
                ncount = diode_terminal_count(line.tokens, [&](const std::string& name) {
                    return resolve_model(name) || global_model_names.count(name) != 0;
                });

            // E/G POLY form: E name np nn POLY(N) vc1+ vc1- ... coeffs
            // In POLY form, only tokens 1-2 are output nodes; token[3] is
            // POLY(N) and the control node pairs follow it.
            bool eg_poly = false;
            int eg_poly_dim = 0;
            if ((elem_type == 'e' || elem_type == 'g') &&
                line.tokens.size() > 3 &&
                to_lower(line.tokens[3]).substr(0, 4) == "poly") {
                eg_poly = true;
                ncount = 2;  // only np, nn are output nodes
                std::string pt = to_lower(line.tokens[3]);
                size_t paren = pt.find('(');
                if (paren != std::string::npos) {
                    size_t close = pt.find(')');
                    if (close != std::string::npos && close > paren)
                        eg_poly_dim = std::stoi(pt.substr(paren + 1, close - paren - 1));
                }
            }

            // E/G VALUE= form: E name np nn VALUE={expr} or VALUE = {expr}
            // E/G TABLE form: E name np nn TABLE {V(in)} = (x,y)...
            // These forms have only 2 output nodes (np, nn), not 4.
            bool eg_abm = false;
            if ((elem_type == 'e' || elem_type == 'g') && !eg_poly &&
                line.tokens.size() > 3) {
                std::string t3 = to_lower(line.tokens[3]);
                if (t3 == "value" || t3.substr(0, 6) == "value=" ||
                    t3.substr(0, 6) == "value{" ||
                    t3 == "table" || t3.substr(0, 6) == "table{" ||
                    t3.substr(0, 6) == "table=") {
                    eg_abm = true;
                    ncount = 2;
                }
            }

            // E/G FREQ form (replace_freq): E name n1 [n2] FREQ {expr} table.
            // The output nodes precede FREQ; the expression and the table
            // follow it. 47 rewrites the card before subcircuit expansion, so
            // the nodes of the expression take the instance prefix.
            std::optional<FreqCard> eg_freq;
            if ((elem_type == 'e' || elem_type == 'g') && !eg_poly && !eg_abm &&
                line.tokens.size() > 3) {
                std::string text;
                for (const auto& t : line.tokens) {
                    if (!text.empty()) text += ' ';
                    text += t;
                }
                eg_freq = parse_freq_card(text);
                if (eg_freq) {
                    eg_abm = true;
                    ncount = eg_freq->n2.empty() ? 1 : 2;
                }
            }

            // E/G linear form with parenthesized control nodes:
            // E name np nn (nc+,nc-) gain  /  G name np nn (nc+,nc-) gm
            // token[3] is a single token containing (nc+,nc-) — only 2 output nodes.
            // Triggers for both "(nc+,nc-)" and space-in-parens "(nc+ nc-)".
            bool eg_paren_ctrl = false;
            if ((elem_type == 'e' || elem_type == 'g') && !eg_poly && !eg_abm &&
                line.tokens.size() > 3) {
                const std::string& t3 = line.tokens[3];
                if (t3.size() > 1 && t3[0] == '(') {
                    eg_paren_ctrl = true;
                    ncount = 2;  // only np, nn are output nodes
                }
            }

            // E/G linear form with a parenthesized OUTPUT group, e.g.
            // "Ebg (102,0) (Input,Ground) 1" or "Gq (Input,Ground) (Input,9) 2e-5"
            // (cadlab regulators). The output pair is its own token, so the
            // by-position logic above mis-detects the control pair. Read all 4
            // nodes with the gettok_node atom scanner; the gain/gm follows.
            bool eg_linear_paren_out = false;
            if ((elem_type == 'e' || elem_type == 'g') && !eg_poly && !eg_abm &&
                !eg_paren_ctrl && line.tokens.size() > 1) {
                const std::string& t1 = line.tokens[1];
                if (t1.size() > 1 && t1[0] == '(')
                    eg_linear_paren_out = true;
            }

            // F/H (CCCS/CCVS) with a parenthesized OUTPUT group, e.g.
            // "Fl (Ground,0) Vmon 3.0E-4" (cadlab). The output pair is its own
            // token; read the 2 output node atoms then resume with the Vsense
            // name(s) / coeffs via the existing F/H handling below.
            bool fh_paren_out = false;
            if ((elem_type == 'f' || elem_type == 'h') && line.tokens.size() > 1) {
                const std::string& t1 = line.tokens[1];
                if (t1.size() > 1 && t1[0] == '(')
                    fh_paren_out = true;
            }

            TokenizedLine new_line;
            new_line.line_number = line.line_number;

            // Token 0: device name — prefix with instance hierarchy.
            // Convention: R1 in instance x1 becomes "x1.r1". The name itself
            // can hold dots (R_1.5), so the type cannot be recovered from the
            // joined string: the designator position is recorded with the line,
            // as ngspice 47's translate_inst_name keeps the type letter.
            std::string orig_name = to_lower(line.tokens[0]);
            new_line.tokens.push_back(instance_prefix + "." + orig_name);
            new_line.designator_pos = instance_prefix.size() + 1;
            new_line.name_groups = card_name_groups;

            // A (XSPICE code model): ngspice 47 translate() reads the card
            // with MIFgettok (frontend/subckt.c:1258-1332). '[', ']' and '~'
            // are copied, a '%' and its port type become one token, the
            // token after %vnam is an instance name, every other token but
            // the last is a node, and the last token is the model, which
            // devmodtranslate() renames when this body defines it
            // (subckt.c:1845-1880). "0" and "null" are global nodes
            // (subckt.c:148-151).
            if (elem_type == 'a') {
                // numparam has substituted the braces of the card before
                // translate() reads it ("td={td}" is "td=2.000000000000000e-09"
                // there, which MIFgettok reads as two tokens).
                std::string text;
                for (const auto& t : line.tokens) {
                    if (!text.empty()) text += ' ';
                    text += t.find('{') == std::string::npos ? t : subst_brace_params(t, params);
                }
                xspice::MifTokenReader reader(text);
                const auto a_name = reader.gettok();
                new_line.tokens[0] = instance_prefix + "." + to_lower(a_name ? *a_name : orig_name);
                std::optional<std::string> name;
                std::optional<std::string> next_name = reader.gettok();
                bool got_vnam = false;
                for (;;) {
                    name = next_name;
                    next_name = reader.gettok();
                    if (!next_name || !name) break;
                    const char c = name->empty() ? '\0' : (*name)[0];
                    if (c == '[' || c == ']' || c == '~') {
                        new_line.tokens.push_back(*name);
                    } else if (c == '%') {
                        name = next_name;
                        if (*name == "vnam") got_vnam = true;
                        next_name = reader.gettok();
                        new_line.tokens.push_back("%" + *name);
                        if (!next_name) { name.reset(); break; }
                    } else if (got_vnam) {
                        push_instance(new_line, *name);
                        got_vnam = false;
                    } else {
                        const std::string lower = to_lower(*name);
                        new_line.tokens.push_back(lower == "null" ? lower : subst_node(*name));
                    }
                }
                if (name) {
                    const std::string lower = to_lower(*name);
                    if (const std::string* model = resolve_model(lower))
                        push_model(new_line, lower, *model);
                    else
                        new_line.tokens.push_back(*name);
                }
                result.push_back(new_line);
                continue;
            }

            // S (VSWITCH): emit 4 substituted node atoms (handling any
            // gettok_node form incl. two parenthesized groups) followed by the
            // model name and any trailing tokens, then continue. Must stay in
            // sync with the node-collection pass above.
            if (elem_type == 's') {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 4, consumed);
                for (const auto& a : atoms)
                    new_line.tokens.push_back(subst_node(a));
                for (size_t i = 1 + consumed; i < line.tokens.size(); ++i) {
                    std::string tok_lower = to_lower(line.tokens[i]);
                    if (const std::string* model = resolve_model(tok_lower))
                        push_model(new_line, tok_lower, *model);
                    else
                        new_line.tokens.push_back(line.tokens[i]);
                }
                result.push_back(new_line);
                continue;
            }

            // E/G linear form with a parenthesized output group: emit the 4
            // substituted nodes (out+ out- nc+ nc-) followed by the gain and
            // any trailing tokens. Emitted as bare nodes — the netlist parser's
            // atom scanner accepts this just like the original parenthesized
            // form.
            if (eg_linear_paren_out) {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 4, consumed);
                for (const auto& a : atoms)
                    new_line.tokens.push_back(subst_node(a));
                for (size_t i = 1 + consumed; i < line.tokens.size(); ++i) {
                    std::string tok = line.tokens[i];
                    tok = subst_param_names(tok, params);
                    new_line.tokens.push_back(tok);
                }
                result.push_back(new_line);
                continue;
            }

            // F/H with parenthesized output group: emit the 2 substituted
            // output node atoms and advance value_start past them so the F/H
            // Vsense/POLY handling below resumes at the right token.
            size_t value_start = static_cast<size_t>(1 + ncount);
            if (elem_type == 'w') {
                // W (CSWITCH): ngspice 47 translate() reads the 2 nodes with
                // gettok_node and, since numdevs() counts one controlling
                // source for W (frontend/subckt.c, "2 lines here added to fix
                // w bug"), renames the next gettok_node token with
                // translate_inst_name. The model and any trailing tokens go
                // through the value loop below.
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 2, consumed);
                for (const auto& a : atoms)
                    new_line.tokens.push_back(subst_node(a));
                value_start = 1 + consumed;
                size_t ctrl_consumed = 0;
                auto ctrl = extract_node_atoms(line.tokens, value_start, 1, ctrl_consumed);
                for (const auto& c : ctrl)
                    push_instance(new_line, c);
                value_start += ctrl_consumed;
            } else if (fh_paren_out) {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, 2, consumed);
                for (const auto& a : atoms)
                    new_line.tokens.push_back(subst_node(a));
                value_start = 1 + consumed;
            } else {
                // The ncount node names. ngspice 47 translate() reads them
                // with gettok_node (frontend/subckt.c, default and e/f/g/h
                // branches), so '(' ')' ',' separate them: "(a)" is node a.
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, 1, ncount, consumed);
                for (const auto& a : atoms)
                    new_line.tokens.push_back(subst_node(a));
                value_start = 1 + consumed;
            }

            // E/G POLY form: emit "POLY(N)", substitute the 2*N control node
            // atoms, then let remaining coefficients fall through to the normal
            // value-evaluation path below. Handles the comma-glued
            // "POLY(N),(cp,cn),..." form where control nodes are stuck onto the
            // POLY token.
            if (eg_poly && value_start < line.tokens.size()) {
                const std::string& poly_tok = line.tokens[value_start];
                std::string poly_lc = to_lower(poly_tok);
                size_t close = poly_lc.find(')');
                bool dim_in_token = (poly_lc.find('(') != std::string::npos &&
                                     close != std::string::npos);
                size_t scan_tok = value_start;
                size_t scan_off = 0;
                if (dim_in_token) {
                    if (eg_poly_dim == 0) {
                        size_t op = poly_lc.find('(');
                        eg_poly_dim = std::stoi(poly_lc.substr(op + 1, close - op - 1));
                    }
                    // Emit just "POLY(N)" — drop any glued control nodes.
                    new_line.tokens.push_back(poly_tok.substr(0, close + 1));
                    scan_off = close + 1;  // resume after the count in same token
                } else {
                    new_line.tokens.push_back(poly_tok);  // "POLY"
                    value_start++;
                    scan_tok = value_start;
                    // Separate "(N)" dimension token (number only, no comma).
                    if (value_start < line.tokens.size() &&
                        line.tokens[value_start].front() == '(' &&
                        line.tokens[value_start].find(',') == std::string::npos) {
                        if (eg_poly_dim == 0) {
                            const std::string& dt = line.tokens[value_start];
                            size_t c2 = dt.find(')');
                            if (c2 != std::string::npos && c2 > 1)
                                eg_poly_dim = std::stoi(dt.substr(1, c2 - 1));
                        }
                        new_line.tokens.push_back(line.tokens[value_start]);
                        value_start++;
                        scan_tok = value_start;
                    }
                }
                // Substitute the 2*N control node atoms.
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, scan_tok,
                                                2 * eg_poly_dim, consumed, scan_off);
                for (const auto& a : atoms)
                    new_line.tokens.push_back(subst_node(a));
                value_start = scan_tok + consumed;
            }

            // E/G linear form with parenthesized control nodes: read the 2
            // control node atoms (handling comma "(nc+,nc-)" and space-in-parens
            // "(nc+ nc-)" forms) and emit them as bare substituted nodes. The
            // gain/gm token(s) follow at the resume index.
            if (eg_paren_ctrl && value_start < line.tokens.size()) {
                size_t consumed = 0;
                auto atoms = extract_node_atoms(line.tokens, value_start, 2, consumed);
                for (const auto& a : atoms)
                    new_line.tokens.push_back(subst_node(a));
                value_start += consumed;
            }

            // E/G ABM (VALUE=/TABLE) form: substitute node references
            // inside the expression, then pass through.
            if (eg_abm && eg_freq) {
                // A node-name expression names the A instance's input node
                // directly; take the prefix for it here, since the expression
                // pass below only reads v(...) references.
                TokenizedLine freq_line = line;
                if (!eg_freq->in.empty() && !eg_freq->diff &&
                    eg_freq->in == eg_freq->expr) {
                    std::string text;
                    for (size_t i = value_start; i < line.tokens.size(); ++i) {
                        if (!text.empty()) text += ' ';
                        text += line.tokens[i];
                    }
                    const size_t close = text.find('}');
                    freq_line.tokens.resize(value_start);
                    freq_line.tokens.push_back("freq");
                    freq_line.tokens.push_back("{" + subst_node(eg_freq->in) + "}");
                    freq_line.tokens.push_back(text.substr(close + 1));
                    value_start = freq_line.tokens.size() - 3;
                }
                emit_abm_expr_tokens(new_line, freq_line, value_start, local_funcs,
                                     subst_node, instance_prefix, params);
                result.push_back(new_line);
                continue;
            }
            if (eg_abm) {
                emit_abm_expr_tokens(new_line, line, value_start, local_funcs,
                                     subst_node, instance_prefix, params);
                result.push_back(new_line);
                continue;  // skip the normal value-evaluation loop below
            }

            // B-source (ASRC) expressions: like E/G ABM, the I=/V= expression
            // references node voltages and subcircuit-local .param values.
            // Substitute node names (so v(local) -> v(x1.local)) and inline
            // local params so the runtime expression evaluator resolves them.
            if (elem_type == 'b') {
                emit_abm_expr_tokens(new_line, line, value_start, local_funcs,
                                     subst_node, instance_prefix, params);
                result.push_back(new_line);
                continue;  // skip the normal value-evaluation loop below
            }

            // Special handling for H (CCVS) and F (CCCS) elements:
            // In simple form, token[3] is a Vsense device name that must be
            // prefixed with the instance hierarchy.
            // In POLY(N) form, token[3] is "POLY(N)" followed by N Vsense
            // names that each need prefixing, then polynomial coefficients.
            if ((elem_type == 'h' || elem_type == 'f') &&
                value_start < line.tokens.size()) {
                std::string tok3 = to_lower(line.tokens[value_start]);
                if (tok3.substr(0, 4) == "poly") {
                    // POLY(N) form. The N Vsense names may be plain space-
                    // separated tokens, or glued onto / parenthesised around the
                    // POLY keyword via commas and parens (e.g. "POLY(1),(V1)" or
                    // "POLY(1) (V1)"). ngspice's MIFgettok treats ( ) , as
                    // whitespace, so collect the VS names with extract_node_atoms
                    // (which mirrors that) and emit each one prefixed as a clean
                    // separate token, preceded by a bare "POLY(N)" keyword.
                    int poly_dim = 1;
                    bool dim_in_token = false;
                    size_t paren = tok3.find('(');
                    size_t close = tok3.find(')');
                    if (paren != std::string::npos && close != std::string::npos &&
                        close > paren) {
                        poly_dim = std::stoi(tok3.substr(paren + 1,
                                                         close - paren - 1));
                        dim_in_token = true;
                    }
                    size_t scan_tok = value_start;
                    size_t scan_off = 0;
                    if (dim_in_token) {
                        // Emit just "POLY(N)" — drop any glued VS names.
                        new_line.tokens.push_back(
                            line.tokens[value_start].substr(0, close + 1));
                        scan_off = close + 1;  // resume after ')' in same token
                    } else {
                        new_line.tokens.push_back(line.tokens[value_start]);
                        value_start++;
                        scan_tok = value_start;
                        // Separate "(N)" dimension token.
                        if (value_start < line.tokens.size() &&
                            !line.tokens[value_start].empty() &&
                            line.tokens[value_start].front() == '(') {
                            const std::string& dt = line.tokens[value_start];
                            size_t c2 = dt.find(')');
                            if (c2 != std::string::npos && c2 > 1)
                                poly_dim = std::stoi(dt.substr(1, c2 - 1));
                            new_line.tokens.push_back(dt);
                            value_start++;
                            scan_tok = value_start;
                        }
                    }
                    size_t consumed = 0;
                    auto vs_names = extract_node_atoms(line.tokens, scan_tok,
                                                       poly_dim, consumed, scan_off);
                    for (const auto& vs : vs_names)
                        push_instance(new_line, vs);
                    value_start = scan_tok + consumed;
                } else {
                    // Simple form: single Vsense name
                    push_instance(new_line, tok3);
                    value_start++;
                }
            }

            // Special handling for K (coupled inductor) elements: every token
            // before the last one is an inductor device name and is prefixed
            // with the instance hierarchy.  The last token (the coupling
            // coefficient) passes through the value evaluation path below.
            // The front end has already split a card with more than two
            // inductors into pairs, as ngspice 47 inp_compat does.
            if (elem_type == 'k' && value_start + 1 < line.tokens.size()) {
                while (value_start + 1 < line.tokens.size()) {
                    push_instance(new_line, line.tokens[value_start]);
                    value_start++;
                }
            }

            // Remaining tokens: values, model names, key=val pairs — evaluate
            // param expressions where applicable
            for (size_t i = value_start; i < line.tokens.size(); ++i) {
                const std::string& tok = line.tokens[i];
                auto eq_pos = parameter_assignment_pos(tok);
                if (eq_pos != std::string::npos) {
                    // key=value pair — evaluate the value part
                    std::string key = tok.substr(0, eq_pos);
                    std::string val_str = tok.substr(eq_pos + 1);
                    std::string eval_val = eval_value_token(val_str, params);
                    new_line.tokens.push_back(key + "=" + eval_val);
                } else {
                    // A model of this body or an enclosing one — use its
                    // instance-prefixed name. A V or I card names no model
                    // (translate() copies its value text), so "IBA 7 10 DC
                    // 50UA" keeps its DC keyword beside a ".MODEL DC D".
                    std::string tok_lower = to_lower(tok);
                    const std::string* model =
                        elem_type == 'v' || elem_type == 'i' ? nullptr
                        : elem_type == 'm'                    ? resolve_mos_model(tok_lower)
                                                              : resolve_model(tok_lower);
                    if (model) {
                        push_model(new_line, tok_lower, *model);
                    } else {
                        // Could be a value or a model name — try param evaluation
                        new_line.tokens.push_back(eval_value_token(tok, params));
                    }
                }
            }

            result.push_back(new_line);
        }
    }

    return result;
}

} // anonymous namespace

std::vector<TokenizedLine> expand_all_instances(
    std::vector<TokenizedLine> lines,
    const std::unordered_map<std::string, SubcircuitDef>& all_defs,
    const std::unordered_map<std::string, double>& global_params,
    const std::unordered_set<std::string>& global_nodes,
    InstanceParams* instance_scope) {

    std::vector<TokenizedLine> result;
    result.reserve(lines.size());

    // Collect top-level (global) .model names so the Q-card node/model
    // disambiguation inside subcircuits can recognize models defined outside
    // the subcircuit body (ngspice resolves against the global model table).
    std::unordered_set<std::string> global_model_names;
    for (const auto& line : lines) {
        if (line.tokens.size() >= 2 && line.tokens[0].starts_with('.') &&
            to_lower(line.tokens[0]) == ".model")
            global_model_names.insert(to_lower(line.tokens[1]));
    }

    for (auto& line : lines) {
        if (line.tokens.empty()) {
            result.push_back(std::move(line));
            continue;
        }

        std::string first = to_lower(line.tokens[0]);
        char elem_type = std::tolower(static_cast<unsigned char>(first[0]));

        if (first[0] != '.' && elem_type == 'x') {
            // Parse X element: Xname n1 n2 ... subckt_name [key=val ...]
            std::string x_name = to_lower(line.tokens[0]);

            // Find subcircuit name: scan from the parameter-section boundary
            // backward, first token without '=' that's a known subcircuit.
            // Tokens at/after PARAMS:/OPTIONAL:/TEXT: are parameter
            // assignments and must never be treated as the subckt name (e.g.
            // a "CMRR" subckt called as "X a b c CMRR PARAMS: CMRR=150 ...").
            std::string subckt_name;
            size_t subckt_pos = 0;
            for (size_t i = x_param_section_start(line.tokens); i > 1; --i) {
                const std::string& tok = line.tokens[i - 1];
                if (tok.find('=') != std::string::npos) continue;
                std::string lower_tok = to_lower(tok);
                if (all_defs.find(lower_tok) != all_defs.end()) {
                    subckt_name = lower_tok;
                    subckt_pos = i - 1;
                    break;
                }
            }

            if (subckt_name.empty())
                throw_unknown_subckt(line);

            const SubcircuitDef& def = all_defs.at(subckt_name);

            // Connections: tokens[1..subckt_pos-1]
            std::vector<std::string> connections;
            for (size_t i = 1; i < subckt_pos; ++i) {
                connections.push_back(to_lower(line.tokens[i]));
            }


            // Parse parameter overrides — use global_params so that
            // expressions like R={myR} can reference top-level .param values.
            std::unordered_map<std::string, double> instance_params;
            for (size_t i = subckt_pos + 1; i < line.tokens.size(); ++i) {
                auto eq_pos = line.tokens[i].find('=');
                // inp_remove_ws (inpcom.c) drops the blanks around a '='.
                std::string key;
                if (eq_pos == std::string::npos && i + 1 < line.tokens.size() &&
                    line.tokens[i + 1].starts_with("=")) {
                    key = to_lower(line.tokens[i++]);
                    eq_pos = 0;
                } else if (eq_pos != std::string::npos) {
                    key = to_lower(line.tokens[i].substr(0, eq_pos));
                }
                if (eq_pos != std::string::npos) {
                    std::string val_str = line.tokens[i].substr(eq_pos + 1);
                    if (val_str.empty() && i + 1 < line.tokens.size()) val_str = line.tokens[++i];
                    try {
                        instance_params[key] = parse_numparam_number(val_str);
                    } catch (const ParseError&) {
                        instance_params[key] =
                            instance_param_value(val_str, global_params, line.line_number);
                    }
                }
            }

            // Expand
            auto expanded = expand_instance(x_name, def, connections,
                                            instance_params, all_defs, 1,
                                            line.line_number, global_params,
                                            global_nodes, global_model_names,
                                            {}, {},
                                            {ChainLevel{static_cast<std::uint32_t>(x_name.size()), 0}},
                                            {}, instance_scope);
            result.insert(result.end(), std::make_move_iterator(expanded.begin()),
                          std::make_move_iterator(expanded.end()));
        } else {
            result.push_back(std::move(line));
        }
    }

    return result;
}

} // namespace neospice
