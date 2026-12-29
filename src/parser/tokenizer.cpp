#include "parser/tokenizer.hpp"
#include "core/types.hpp"
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace neospice {

static std::string to_lower(const std::string& s) {
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}

// Extract the next whitespace-delimited token from `line` starting at `pos`.
// On return, `pos` points just past the token (at the delimiter or end).
// Returns false if no further token exists.
static inline bool next_ws_token(const std::string& line, size_t& pos, std::string& out) {
    size_t n = line.size();
    while (pos < n) {
        char c = line[pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v')
            ++pos;
        else
            break;
    }
    if (pos >= n) return false;
    size_t begin = pos;
    while (pos < n) {
        char c = line[pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v')
            break;
        ++pos;
    }
    out.assign(line, begin, pos - begin);
    return true;
}

// ngspice 47 inp_split_multi_param_lines (inpcom.c:5746-5826) ends the value
// of a .param assignment at white space unless a '(' is still open, so
// ".param ags1=(scale*15.6E-12 + 13.1E-12) x=1" gives ags1 the whole
// parenthesised group, and an unclosed '(' runs to the end of the line.
// Join the tokens of a .param card the same way, after its continuation
// lines are appended. Braced groups are already
// one token; only '(' and ')' outside braces count, as in 47.
static void regroup_param_parens(std::vector<std::string>& tokens) {
    if (tokens.size() < 3 || tokens[0].size() < 5) return;
    if (to_lower(tokens[0].substr(0, 5)) != ".para") return;
    std::vector<std::string> out;
    out.reserve(tokens.size());
    out.push_back(std::move(tokens[0]));
    int paren_depth = 0;
    bool joining = false;
    for (size_t i = 1; i < tokens.size(); ++i) {
        // In a token with '=' the parentheses count after the first '='; a
        // token without one is part of a value (or a name) and counts whole.
        size_t from = 0;
        if (!joining) {
            const size_t eq = tokens[i].find('=');
            from = eq == std::string::npos ? 0 : eq + 1;
        }
        int expr_depth = 0;
        for (size_t k = from; k < tokens[i].size(); ++k) {
            const char c = tokens[i][k];
            if (c == '{') ++expr_depth;
            else if (c == '}') { if (expr_depth > 0) --expr_depth; }
            else if (expr_depth == 0) {
                if (c == '(') ++paren_depth;
                else if (c == ')' && paren_depth > 0) --paren_depth;
            }
        }
        if (joining) {
            out.back() += ' ';
            out.back() += tokens[i];
        } else {
            out.push_back(std::move(tokens[i]));
        }
        joining = paren_depth > 0;
    }
    tokens = std::move(out);
}

// Split one card on white space, keeping each {...} group whole. tokenize()
// passes text whose comments strip_eol_comment() already removed
// (comments = false). split_card_tokens() keeps its earlier contract
// (comments = true): a '$'-led first token or a ';' outside braces ends the
// text.
static std::vector<std::string> split_tokens(const std::string& line, size_t pos = 0,
                                             bool comments = true) {
    std::vector<std::string> tokens;
    tokens.reserve(8);
    std::string tok;
    int brace_depth = 0;
    std::string brace_accum;

    while (next_ws_token(line, pos, tok)) {
        if (comments && brace_depth == 0 && tok[0] == '$' && tokens.empty()) break;
        if (comments && brace_depth == 0) {
            int d = 0;
            size_t sc = std::string::npos;
            for (size_t i = 0; i < tok.size(); ++i) {
                if (tok[i] == '{') ++d;
                else if (tok[i] == '}') { if (d > 0) --d; }
                else if (tok[i] == ';' && d == 0) { sc = i; break; }
            }
            if (sc != std::string::npos) {
                tok.erase(sc);
                if (!tok.empty()) tokens.push_back(tok);
                break;
            }
        }

        if (brace_depth > 0) {
            // A ';' after the brace that closes the group ("...)}; note")
            // starts a comment, as it does in a token outside braces.
            bool comment = false;
            size_t keep = tok.size();
            for (size_t i = 0; i < tok.size(); ++i) {
                const char c = tok[i];
                if (c == '{') ++brace_depth;
                else if (c == '}') --brace_depth;
                else if (comments && c == ';' && brace_depth <= 0) { comment = true; keep = i; break; }
            }
            brace_accum += ' ';
            brace_accum.append(tok, 0, keep);
            if (comment) {
                brace_depth = 0;
                tokens.push_back(std::move(brace_accum));
                brace_accum.clear();
                break;
            }
            if (brace_depth <= 0) {
                brace_depth = 0;
                tokens.push_back(std::move(brace_accum));
                brace_accum.clear();
            }
            continue;
        }

        // Count braces in this token
        int opens = 0, closes = 0;
        for (char c : tok) {
            if (c == '{') ++opens;
            else if (c == '}') ++closes;
        }
        if (opens > closes) {
            brace_depth = opens - closes;
            brace_accum = tok;
            continue;
        }

        tokens.push_back(tok);
    }

    if (!brace_accum.empty()) {
        tokens.push_back(std::move(brace_accum));
    }

    return tokens;
}

// ngspice 47 inp_change_quotes (inpcom.c): inp_fix_for_numparam turns each
// pair of single quotes on a card into '{' and '}' after comments are
// stripped and continuation lines are joined, and skips .lib cards and the
// .control section (dropped before this point). The braces then group the
// quoted text in one token, as for any {expr}, and every later step reads
// 'expr' as {expr}. An odd quote leaves a brace open to the end of the card.
static void change_quotes(std::vector<std::string>& tokens) {
    bool any = false;
    for (const auto& token : tokens)
        if (token.find('\'') != std::string::npos) { any = true; break; }
    if (!any) return;
    if (tokens[0].size() >= 4 && to_lower(tokens[0].substr(0, 4)) == ".lib") return;
    std::string text;
    bool open = false;
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i > 0) text += ' ';
        for (char c : tokens[i]) {
            if (c == '\'') {
                c = open ? '}' : '{';
                open = !open;
            }
            text += c;
        }
    }
    // The comments of the card are already stripped; a ';' still in it is
    // text (strip_eol_comment).
    tokens = split_tokens(text, 0, false);
}

// ngspice 47 inp_read (inpcom.c:1704-1825) lowercases every physical input
// line as it reads it, so node, instance, model and parameter names are case
// insensitive: "A" and "a" are one node.  tolower_c is the C-locale tolower,
// ASCII only.  The prefixes are tested at the first character of the raw line
// (ciprefix, no white-space skip).  The reference build defines XSPICE and not
// CIDER, so the Cider branches (inpcom.c:1694-1708, 1790-1797) do not apply,
// and the .control and command-file exemptions (inpcom.c:1806-1816) concern
// lines tokenize() drops.
static char lower_c(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

static bool line_ciprefix(const char* prefix, const std::string& line, std::size_t at = 0) {
    for (; *prefix; ++prefix, ++at)
        if (at >= line.size() || lower_c(line[at]) != *prefix) return false;
    return true;
}

static void lower_all(std::string& line) {
    for (char& c : line) c = lower_c(c);
}

// keep_case_of_cider_param (inpcom.c:220-252): with exactly one pair of
// double quotes the quoted text keeps its case, otherwise the whole line is
// lowercased.
static void lower_outside_one_quote_pair(std::string& line) {
    if (std::count(line.begin(), line.end(), '"') != 2) {
        lower_all(line);
        return;
    }
    bool keep = false;
    for (char& c : line) {
        if (c == '"') keep = !keep;
        if (!keep) c = lower_c(c);
    }
}

// is_xspice_model (inpcom.c:415-437): a .model line naming one of these code
// models on the same line.
static bool is_xspice_model_line(const std::string& line) {
    if (!line_ciprefix(".model", line)) return false;
    std::string lower = line;
    lower_all(lower);
    for (const char* kind : {"filesource", "table2d", "table3d", "d_state", "d_source",
                             "d_process", "d_cosim"})
        if (lower.find(kind) != std::string::npos) return true;
    return false;
}

// The plot / gnuplot / hardcopy branch (inpcom.c:1710-1773): the token after
// "title", "xlabel" or "ylabel" keeps its case; a quote opening it extends it
// to the matching quote.  The end of the line stands for 47's '\n'.
static void lower_plot_line(std::string& line) {
    const std::size_t n = line.size();
    auto at = [&](std::size_t i) { return i < n ? line[i] : '\n'; };
    for (std::size_t s = 0; s < n; ++s) {
        line[s] = lower_c(line[s]);
        std::size_t keyword = 0;
        if (line_ciprefix("title", line, s)) keyword = 5;
        else if (line_ciprefix("xlabel", line, s) || line_ciprefix("ylabel", line, s)) keyword = 6;
        if (keyword == 0) continue;
        for (std::size_t j = 0; j < keyword; ++j) {
            ++s;
            if (s < n) line[s] = lower_c(line[s]);
        }
        while (at(s) == ' ') ++s;
        if (at(s) == '\n') break;
        char t = ' ';
        if (at(s) == '\'' || at(s) == '"') {
            t = at(s);
            ++s;
        }
        while (at(s) != '\n' && at(s) != t) ++s;
        if (s >= n) break;
    }
}

static void ngspice_case_fold(std::string& line) {
    if (line_ciprefix("plot", line) || line_ciprefix("gnuplot", line) ||
        line_ciprefix("hardcopy", line)) {
        lower_plot_line(line);
    } else if (line_ciprefix("print", line) || line_ciprefix("eprint", line) ||
               line_ciprefix("eprvcd", line) || line_ciprefix("asciiplot", line)) {
        // Output redirection: the text from the first '>' on keeps its case.
        for (char& c : line) {
            if (c == '>') break;
            c = lower_c(c);
        }
    } else if (is_xspice_model_line(line)) {
        lower_outside_one_quote_pair(line);
    } else if (!(line_ciprefix(".lib", line) || line_ciprefix(".inc", line))) {
        lower_all(line);
    }
}

// A kLibraryTextBegin line, with or without a path after one space.
static bool is_library_begin(const std::string& line) {
    const std::size_t n = std::char_traits<char>::length(kLibraryTextBegin);
    return line.compare(0, n, kLibraryTextBegin) == 0 && (line.size() == n || line[n] == ' ');
}

// A kLibraryTextBegin or kLibraryTextEnd line (trailing white space and CR
// already removed).
static bool is_library_marker(const std::string& line) {
    return !line.empty() && line[0] == '\x01' &&
           (is_library_begin(line) || line == kLibraryTextEnd);
}

static bool opens_string_or_comment(char c) {
    return c == '"' || c == '\'' || c == ';' || c == '$' || c == '/';
}

// ngspice 47 inp_stripcomments_line(s, cs = FALSE, inc = FALSE)
// (inpcom.c:3581-3678), outside a .control section (neospice refuses those).
// `s` is one physical line without its leading blanks, as readline() returns
// it (inpcom.c:2304-2341). Returns false when the line is (or becomes) a
// comment line; otherwise `len` is the length of the text to keep.
//
// The scan reads one character c and then tests the next one, *d:
//  - a quoted string ("..." or '...', a quote after '\\' does not close it)
//    is skipped whole, and the character right after its closing quote is
//    never tested for ';';
//  - *d == ';' starts a comment, in every mode and inside braces;
//  - outside ps mode, c == '$' after ' ', ',' or '\t' starts a comment
//    (inpcom.c:3625-3634); in ps mode '$' is text;
//  - c == '/' with *d == '/' starts a comment.
// The blanks before the comment go with it. When nothing is left the line is
// a comment line ('*'). A line that begins with '*' is one already, and one
// that begins with '#' is made one.
static bool strip_eol_comment(const std::string& s, bool ps_mode, std::size_t& len) {
    const std::size_t n = s.size();
    len = n;
    if (n == 0) return true;
    if (s[0] == '*' || s[0] == '#') return false;

    // Only these characters can open a string or a comment. The scan starts
    // one character before the first of them, because it tests the character
    // after c; a line without any is kept whole.
    std::size_t d = 0;
    while (d < n && !opens_string_or_comment(s[d])) ++d;
    if (d > 0 && d < n) --d;
    while (d < n) {
        const char c = s[d];
        ++d;
        if (c == '"' || c == '\'') {
            while (d < n && (s[d] != c || s[d - 1] == '\\')) ++d;
            if (d < n) ++d;
            continue;
        }
        if (d < n && s[d] == ';') {
            break;
        } else if (c == '$' && !ps_mode) {
            if (d >= 2 && (s[d - 2] == ' ' || s[d - 2] == ',' || s[d - 2] == '\t')) {
                --d;
                break;
            }
        } else if (c == '/' && d < n && s[d] == '/') {
            --d;
            break;
        }
    }
    // d is the first comment character, or n.
    if (d == 0) return false;
    while (d > 0 && (s[d - 1] == ' ' || s[d - 1] == '\t')) --d;
    if (d == 0) return false;
    len = d;
    return true;
}

// inp_check_syntax (inpcom.c:9063-9091) turns a card (after continuation
// lines are joined) that begins with one of these characters, or with ';',
// into a comment. '$' never gets there as the first character of a card:
// inp_stitch_continuation_lines already skips such a line.
static bool comment_card_lead(char c) {
    return c == ';' || (c != '\0' && std::strchr("=[]?()&%$\"!:,\f", c) != nullptr);
}

// Determine whether the first line should be skipped as a title line.
// In SPICE, the first line of a netlist is the title. However, for single-
// statement inputs (e.g. a single device line), we do not skip it.
// Rule: skip the first line only if there are more than one non-empty,
// non-continuation (not starting with '+') lines in the input.
static bool should_skip_title(const std::string& netlist) {
    std::istringstream stream(netlist);
    std::string line;
    int count = 0;
    while (std::getline(stream, line)) {
        // Trim trailing whitespace/CR
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        if (line.empty() || is_library_marker(line)) continue;
        // Skip past leading whitespace: a '+' continuation marker may be
        // indented (matching the main tokenize loop), and such a line is not a
        // standalone statement for title-detection purposes.
        size_t fnw = 0;
        while (fnw < line.size() &&
               std::isspace(static_cast<unsigned char>(line[fnw])))
            ++fnw;
        if (fnw >= line.size() || line[fnw] == '+') continue;
        count++;
        if (count > 1) return true;
    }
    return false;
}

// `.options reltol = 1e-4`: the blanks around '=' do not count, as in ngspice
// (inp_remove_ws). The readers of these cards take `name=value` as one token.
static void join_option_values(std::vector<std::string>& tokens) {
    if (tokens.size() < 3 || tokens[0].size() < 4 ||
        !std::equal(tokens[0].begin(), tokens[0].begin() + 4, ".opt",
                    [](unsigned char a, char b) { return std::tolower(a) == b; }))
        return;
    std::vector<std::string> out{tokens[0]};
    for (std::size_t i = 1; i < tokens.size(); ++i) {
        if (out.size() > 1 && (tokens[i].front() == '=' || out.back().back() == '='))
            out.back() += tokens[i];
        else
            out.push_back(std::move(tokens[i]));
    }
    tokens = std::move(out);
}

std::vector<TokenizedLine> tokenize(const std::string& netlist, const TokenizeOptions& options,
                                    std::vector<SourceFile>* source_files) {
    std::vector<TokenizedLine> result;
    std::istringstream stream(netlist);
    std::string raw_line;
    int line_num = 0;
    bool first_line = true;
    bool skip_title = should_skip_title(netlist);

    TokenizedLine current;
    current.line_number = 0;
    // The card being joined begins with ';' or another character that makes
    // it a comment card (comment_card_lead): it takes its '+' lines and is
    // then dropped.
    bool current_is_comment = false;
    auto starts_with_ci = [](const std::string& line, size_t pos, const char* word) {
        for (; *word; ++word, ++pos)
            if (pos >= line.size() ||
                std::tolower(static_cast<unsigned char>(line[pos])) != *word)
                return false;
        return true;
    };
    auto flush = [&] {
        if (!current_is_comment && !current.tokens.empty()) {
            join_option_values(current.tokens);
            if (!options.defer_card_rewrites) {
                change_quotes(current.tokens);
                regroup_param_parens(current.tokens);
            }
            result.push_back(std::move(current));
        }
        current = TokenizedLine{};
        current_is_comment = false;
    };

    // The file table and the inclusions open around the current line; the
    // netlist text itself is entry 0.
    std::vector<SourceFile> files{SourceFile{}};
    std::vector<int> open_files{0};

    while (std::getline(stream, raw_line)) {
        if (!raw_line.empty() && raw_line[0] == '\x01') {
            std::string marker = raw_line;
            while (!marker.empty() && (marker.back() == '\r' || marker.back() == ' ' ||
                                       marker.back() == '\t'))
                marker.pop_back();
            if (is_library_begin(marker)) {
                const std::size_t n = std::char_traits<char>::length(kLibraryTextBegin);
                files.push_back(SourceFile{marker.size() > n ? marker.substr(n + 1) : std::string(),
                                           open_files.back()});
                open_files.push_back(static_cast<int>(files.size()) - 1);
                continue;
            }
            if (marker == kLibraryTextEnd) {
                if (open_files.size() > 1) open_files.pop_back();
                continue;
            }
        }
        line_num++;

        if (first_line && skip_title) {
            first_line = false;
            continue;
        }
        first_line = false;

        ngspice_case_fold(raw_line);

        // Trim trailing whitespace and carriage returns
        while (!raw_line.empty() && (raw_line.back() == '\r' || raw_line.back() == ' ' || raw_line.back() == '\t')) {
            raw_line.pop_back();
        }

        if (raw_line.empty()) continue;

        // Find the first non-whitespace character. SPICE allows leading
        // whitespace before the significant token, including before a '+'
        // continuation marker or a '*' comment — ngspice 47 readline()
        // drops it (inpcom.c:2318-2319). Vendor libraries frequently indent
        // continuation lines (e.g. "        +Rmax={...}"), so the comment /
        // .end / continuation checks below look past that leading
        // whitespace, not at raw_line[0].
        size_t fnw = 0;
        while (fnw < raw_line.size() &&
               std::isspace(static_cast<unsigned char>(raw_line[fnw])))
            ++fnw;
        char first_ch = raw_line[fnw];

        if (first_ch == '*') continue;

        // ngspice 47 runs the commands of a .control block in batch mode
        // (they may alter the circuit, run analyses and choose the output).
        // neospice has no control-script interpreter, so it refuses the deck.
        if (starts_with_ci(raw_line, fnw, ".control") &&
            (raw_line.size() == fnw + 8 ||
             std::isspace(static_cast<unsigned char>(raw_line[fnw + 8]))))
            throw UnsupportedInputError(
                "Line " + std::to_string(line_num) +
                ": .control blocks (ngspice control scripts) are not supported");

        // Check for .end directive (case-insensitive) without lowercasing the
        // whole line: only lines starting with '.' can be ".end". ngspice 47
        // tests the line before it strips comments (inpcom.c:1879-1883).
        if (first_ch == '.' && raw_line.size() >= fnw + 4) {
            char c1 = raw_line[fnw + 1], c2 = raw_line[fnw + 2], c3 = raw_line[fnw + 3];
            auto lc = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
            if (lc(c1) == 'e' && lc(c2) == 'n' && lc(c3) == 'd' &&
                (raw_line.size() == fnw + 4 ||
                 std::isspace(static_cast<unsigned char>(raw_line[fnw + 4])))) {
                continue;
            }
        }

        // End-of-line comments of this physical line (inp_stripcomments_deck,
        // inpcom.c:1952, before the lines are joined at inpcom.c:1958).
        if (fnw > 0) raw_line.erase(0, fnw);
        std::string& line = raw_line;
        std::size_t keep = 0;
        if (!strip_eol_comment(line, options.ps_mode, keep)) continue;
        line.resize(keep);

        // inp_stitch_continuation_lines (inpcom.c:674-753) skips a line that
        // begins with '#', '$' or '*': it does not end the card being joined.
        if (line[0] == '$') continue;

        // Line continuation: append tokens to current line
        if (line[0] == '+') {
            auto toks = split_tokens(line, 1, false);
            current.tokens.insert(current.tokens.end(),
                                  std::make_move_iterator(toks.begin()),
                                  std::make_move_iterator(toks.end()));
            continue;
        }

        // New statement line: flush previous if any
        flush();

        current.line_number = line_num;
        current.library_text = open_files.size() > 1;
        current.source_file = open_files.back();
        current_is_comment = comment_card_lead(line[0]);
        if (!current_is_comment) current.tokens = split_tokens(line, 0, false);
    }

    flush();
    if (source_files) *source_files = std::move(files);
    return result;
}

void finish_card_tokens(std::vector<TokenizedLine>& lines) {
    for (auto& line : lines) {
        if (line.tokens.empty()) continue;
        change_quotes(line.tokens);
        regroup_param_parens(line.tokens);
    }
}

// isspace_c and isprint_c (include/ngspice/ngspice.h:352-354) in the C
// locale, which ngspice 47 never changes.
static bool c_isspace(unsigned char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static bool c_isprint(unsigned char c) { return c >= 0x20 && c <= 0x7e; }

// inp_casefix (inpcom.c:3476-3535), statement for statement. The end of the
// string stands for 47's '\0'.
void inp_casefix(std::string& s, bool blank_quotes) {
    const std::size_t n = s.size();
    auto at = [&](std::size_t i) -> unsigned char {
        return i < n ? static_cast<unsigned char>(s[i]) : 0;
    };
    // inpcom.c:3480-3484: a single non-printable character.
    if (n > 0 && !c_isspace(at(0)) && !c_isprint(at(0)) && (at(1) == 0 || c_isspace(at(1)))) {
        s[0] = '*';
        return;
    }
    // inpcom.c:3488-3497: the XSPICE code-model file input.
    std::size_t tmpstr = std::string::npos;
    if (line_ciprefix(".model", s)) tmpstr = s.find("file=\"");
    // inpcom.c:3499-3504.
    bool keepquotes = line_ciprefix(".param", s);
    keepquotes = keepquotes || (line_ciprefix(".subckt", s) && s.find("=\"") != std::string::npos);
    keepquotes = keepquotes || (at(0) == 'x' && s.find('"') != std::string::npos);
    std::size_t i = 0;
    while (i < n) {
        // inpcom.c:3507-3518.
        if (i == tmpstr) {
            i += 6;
            while (i < n && s[i] != '"') ++i;
            if (i < n) ++i;
            if (i >= n) break;
        }
        // inpcom.c:3520-3529.
        if (s[i] == '"') {
            if (!keepquotes) {
                if (blank_quotes) s[i] = ' ';
                ++i;
            }
            while (i < n && s[i] != '"') ++i;
            if (i >= n) continue;
            if (s[i] == '"' && !keepquotes && blank_quotes) s[i] = ' ';
        }
        // inpcom.c:3530-3533.
        if (!c_isspace(at(i)) && !c_isprint(at(i))) s[i] = '_';
        s[i] = lower_c(s[i]);
        ++i;
    }
}

// True when inp_casefix leaves the text as it is: printable or white space,
// no capital letter and no double quote. Without a quote, none of its rules
// depends on the kind of card.
static bool casefix_keeps(const std::string& s) {
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || (c >= 'A' && c <= 'Z') || !(c_isprint(c) || c_isspace(c))) return false;
    }
    return true;
}

void casefix_cards(std::vector<TokenizedLine>& lines) {
    std::size_t out = 0;
    for (std::size_t k = 0; k < lines.size(); ++k) {
        auto& tokens = lines[k].tokens;
        bool comment = false;
        // inp.c:814-817: the first token, then the card unless it is .plot or
        // .print.
        if (!std::all_of(tokens.begin(), tokens.end(), casefix_keeps)) {
            std::string first = tokens[0];
            inp_casefix(first);
            if (first != ".plot" && first != ".print") {
                std::string text;
                for (std::size_t t = 0; t < tokens.size(); ++t) {
                    if (t > 0) text += ' ';
                    text += tokens[t];
                }
                inp_casefix(text, false);
                if (tokens[0].size() == 1 && text[0] == '*' && tokens[0][0] != '*') {
                    comment = true;
                } else {
                    std::size_t pos = 0;
                    for (auto& token : tokens) {
                        token.assign(text, pos, token.size());
                        pos += token.size() + 1;
                    }
                }
            }
        }
        if (comment) continue;
        if (out != k) lines[out] = std::move(lines[k]);
        ++out;
    }
    lines.resize(out);
}

// utf8_check (inpcom.c:9686-9747), statement for statement; `to` stands for
// 47's '\0'.
std::size_t utf8_check(std::string& s, std::size_t from, std::size_t& to) {
    auto at = [&](std::size_t i) -> unsigned char {
        return i < to ? static_cast<unsigned char>(s[i]) : 0;
    };
    std::size_t i = from;
    while (at(i) != 0) {
        const unsigned char c = at(i);
        if (c < 0x80) {
            ++i;
        } else if (c == 0xb5) {
            s[i] = 'u';  // ANSI micro
            ++i;
        } else if (c == 0xc2 && at(i + 1) == 0xb5) {
            s[i] = 'u';  // UTF-8 micro: remove the second byte
            s.erase(i + 1, 1);
            --to;
            ++i;
        } else if ((c & 0xe0) == 0xc0) {
            if ((at(i + 1) & 0xc0) != 0x80 || (c & 0xfe) == 0xc0) return i;
            i += 2;
        } else if ((c & 0xf0) == 0xe0) {
            if ((at(i + 1) & 0xc0) != 0x80 || (at(i + 2) & 0xc0) != 0x80 ||
                (c == 0xe0 && (at(i + 1) & 0xe0) == 0x80) ||
                (c == 0xed && (at(i + 1) & 0xe0) == 0xa0) ||
                (c == 0xef && at(i + 1) == 0xbf && (at(i + 2) & 0xfe) == 0xbe))
                return i;
            i += 3;
        } else if ((c & 0xf8) == 0xf0) {
            if ((at(i + 1) & 0xc0) != 0x80 || (at(i + 2) & 0xc0) != 0x80 ||
                (at(i + 3) & 0xc0) != 0x80 || (c == 0xf0 && (at(i + 1) & 0xf0) == 0x80) ||
                (c == 0xf4 && at(i + 1) > 0x8f) || c > 0xf4)
                return i;
            i += 4;
        } else {
            return i;
        }
    }
    return std::string::npos;
}

void Utf8SyntaxCheck::line(std::string& raw, int number, const std::string& source) {
    if (failed_) return;
    // readline (inpcom.c:2304-2341): leading blanks and tabs away, every '\r'
    // away (the caller already split off the '\n').
    std::size_t lead = 0;
    while (lead < raw.size() && (raw[lead] == ' ' || raw[lead] == '\t')) ++lead;
    std::string text;
    text.reserve(raw.size() - lead);
    for (std::size_t i = lead; i < raw.size(); ++i)
        if (raw[i] != '\r') text += raw[i];
    if (text.empty()) return;  // an empty card: nothing to check
    // inp_read lowercases the line (inpcom.c:1685-1825) and turns .end and
    // .title lines into comments (inpcom.c:1440-1456, 1879-1883).
    ngspice_case_fold(text);
    if (line_ciprefix(".end", text) && (text.size() == 4 || c_isspace(static_cast<unsigned char>(text[4]))))
        return;
    if (line_ciprefix(".title", text)) return;
    if (text[0] == '*') return;  // utf8_syntax_check skips comments
    // inp_stripcomments_deck.
    std::size_t keep = 0;
    if (!strip_eol_comment(text, ps_mode_, keep)) return;
    text.resize(keep);
    // utf8_check translates the micro signs of the card in place.
    {
        std::size_t end = lead;
        for (std::size_t got = 0; got < keep && end < raw.size(); ++end)
            if (raw[end] != '\r') ++got;
        (void)utf8_check(raw, lead, end);
    }
    // inp_stitch_continuation_lines (inpcom.c:681-748) reads the first
    // character above ' ' (a plain char: bytes from 0x80 count as below).
    std::size_t f = 0;
    while (f < text.size() && static_cast<signed char>(text[f]) <= ' ') ++f;
    const char c = f < text.size() ? text[f] : '\0';
    if (c == '+' && has_pending_) {
        // The '+' becomes a blank and the line is appended (inpcom.c:725-730).
        pending_.text += ' ';
        pending_.text.append(text, f + 1, std::string::npos);
        return;
    }
    if (c == '+' || c == '#' || c == '$' || c == '*' || c == '\0') {
        // A card the stitching skips (or an illegal continuation line): it
        // stays a card of its own, after the card being joined.
        solo_.push_back(Card{std::move(text), number, source});
        return;
    }
    flush();
    pending_ = Card{std::move(text), number, source};
    has_pending_ = true;
}

void Utf8SyntaxCheck::flush() {
    if (has_pending_) check(pending_);
    has_pending_ = false;
    for (auto& card : solo_) check(card);
    solo_.clear();
}

// utf8_syntax_check (inpcom.c:9758-9769).
void Utf8SyntaxCheck::check(Card& card) {
    if (failed_) return;
    std::size_t to = card.text.size();
    const std::size_t bad = utf8_check(card.text, 0, to);
    if (bad == std::string::npos) return;
    failed_ = true;
    message_ = "Error: UTF-8 syntax error in input deck,\n    line " + std::to_string(card.number) +
               " at token/word " + card.text.substr(bad, to - bad) + "\n    input file " +
               card.source + "\n";
}

std::vector<std::string> split_card_tokens(const std::string& text) {
    return split_tokens(text);
}

double parse_spice_number(const std::string& str) {
    // Match ngspice's INPevaluate arithmetic, including its observable
    // roundoff. INPevaluate accumulates a decimal mantissa and applies the
    // exponent with pow(10, exponent); strtod can produce an adjacent double.
    const char* p = str.c_str();
    int sign = 1;
    if (*p == '+') {
        ++p;
    } else if (*p == '-') {
        sign = -1;
        ++p;
    }
    if (*p == '\0' || (!std::isdigit(static_cast<unsigned char>(*p)) && *p != '.')) {
        throw ParseError("Invalid number: " + str);
    }

    double mantissa = 0.0;
    int decimal_exponent = 0;
    while (std::isdigit(static_cast<unsigned char>(*p))) {
        mantissa = 10.0 * mantissa + static_cast<double>(*p - '0');
        ++p;
    }
    if (*p == '.') {
        ++p;
        while (std::isdigit(static_cast<unsigned char>(*p))) {
            mantissa = 10.0 * mantissa + static_cast<double>(*p - '0');
            --decimal_exponent;
            ++p;
        }
    }

    int explicit_exponent = 0;
    int exponent_sign = 1;
    if (*p == 'e' || *p == 'E' || *p == 'd' || *p == 'D') {
        ++p;
        if (*p == '+') {
            ++p;
        } else if (*p == '-') {
            exponent_sign = -1;
            ++p;
        }
        while (std::isdigit(static_cast<unsigned char>(*p))) {
            // Saturate: any exponent this large already gives inf or 0, and
            // ngspice's unchecked int accumulation would overflow.
            if (explicit_exponent < 100000)
                explicit_exponent = 10 * explicit_exponent + (*p - '0');
            ++p;
        }
    }

    switch (std::tolower(static_cast<unsigned char>(*p))) {
    case 't': decimal_exponent += 12; break;
    case 'g': decimal_exponent += 9; break;
    case 'k': decimal_exponent += 3; break;
    case 'u': decimal_exponent -= 6; break;
    case 'n': decimal_exponent -= 9; break;
    case 'p': decimal_exponent -= 12; break;
    case 'f': decimal_exponent -= 15; break;
    case 'a': decimal_exponent -= 18; break;
    case 'm':
        if (std::tolower(static_cast<unsigned char>(p[1])) == 'e' &&
            std::tolower(static_cast<unsigned char>(p[2])) == 'g') {
            decimal_exponent += 6;
        } else if (std::tolower(static_cast<unsigned char>(p[1])) == 'i' &&
                   std::tolower(static_cast<unsigned char>(p[2])) == 'l') {
            decimal_exponent -= 6;
            mantissa *= 25.4;
        } else {
            decimal_exponent -= 3;
        }
        break;
    default: break;
    }

    return static_cast<double>(sign) * mantissa *
           std::pow(10.0, static_cast<double>(decimal_exponent + exponent_sign * explicit_exponent));
}

int parse_spice_int(const std::string& str) {
    double value = parse_spice_number(str);
    if (!(value > -2147483649.0 && value < 2147483648.0))
        throw ParseError("Integer out of range: " + str);
    return static_cast<int>(value);
}

} // namespace neospice
