#include "parser/passive_compat.hpp"
#include "core/types.hpp"
#include "parser/subcircuit_expand.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>

namespace neospice {

namespace {

constexpr std::size_t kNpos = std::string::npos;

bool is_ws(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

// string.c is_arith_char
bool is_arith_char(char c) { return c != '\0' && std::strchr("+-*/()<>?:|&^!%\\", c) != nullptr; }

// inpcom.c identifier_char
bool identifier_char(char c) { return c == '_' || std::isalnum(static_cast<unsigned char>(c)); }

std::string to_lower(std::string s) {
    for (char& c : s) c = lower(c);
    return s;
}

char at(const std::string& s, std::size_t i) { return i < s.size() ? s[i] : '\0'; }

// inpcom.c inp_remove_ws: drop the white space before and after '=', and,
// inside {...}, before and after an arithmetic character or ','.
std::string remove_ws(const std::string& s) {
    std::string d;
    d.reserve(s.size());
    std::size_t i = 0;
    int brace_level = 0;
    if (i < s.size() && is_ws(s[i])) d += s[i++];
    while (i < s.size()) {
        if (s[i] == '{') ++brace_level;
        if (s[i] == '}') --brace_level;
        if (is_ws(s[i])) {
            while (i < s.size() && is_ws(s[i])) ++i;
            const char c = at(s, i);
            if (!(c == '\0' || c == '=' || (brace_level > 0 && (is_arith_char(c) || c == ','))))
                d += ' ';
            continue;
        }
        if (s[i] == '=' || (brace_level > 0 && (is_arith_char(s[i]) || s[i] == ','))) {
            d += s[i++];
            while (i < s.size() && is_ws(s[i])) ++i;
            continue;
        }
        d += s[i++];
    }
    return d;
}

// string.c gettok: the next token, ended by white space or by a ',' outside
// parentheses; the white space and commas after it are skipped.
std::string gettok(const std::string& s, std::size_t& p) {
    while (p < s.size() && is_ws(s[p])) ++p;
    const std::size_t begin = p;
    int paren = 0;
    while (p < s.size() && !is_ws(s[p])) {
        if (s[p] == '(') ++paren;
        else if (s[p] == ')') --paren;
        else if (s[p] == ',' && paren < 1) break;
        ++p;
    }
    const std::size_t end = p;
    while (p < s.size() && (is_ws(s[p]) || s[p] == ',')) ++p;
    return s.substr(begin, end - begin);
}

// inpcom.c b_transformation_wanted (inpcom.c:5850).
bool b_transformation_wanted(const std::string& s) {
    for (std::size_t p = s.find_first_of("vith"); p != kNpos; p = s.find_first_of("vith", p + 1)) {
        if (p > 0 && identifier_char(s[p - 1])) continue;
        if (s.compare(p, 2, "v(") == 0 || s.compare(p, 2, "i(") == 0) return true;
        if (s.compare(p, 6, "temper") == 0 && !identifier_char(at(s, p + 6))) return true;
        if (s.compare(p, 5, "hertz") == 0 && !identifier_char(at(s, p + 5))) return true;
        if (s.compare(p, 4, "time") == 0 && !identifier_char(at(s, p + 4))) return true;
    }
    return false;
}

// string.c gettok_char(&s, '}', TRUE, TRUE) from position p: the text from
// the next '{' through its matching '}', or nothing when the group does not
// close (47 then prints the NULL token as "(null)").
std::optional<std::string> brace_group(const std::string& s, std::size_t p) {
    while (p < s.size() && is_ws(s[p])) ++p;
    if (p >= s.size()) return std::nullopt;
    const std::size_t begin = p;
    while (p < s.size() && s[p] != '{') ++p;
    int count = 0;
    while (p < s.size()) {
        if (s[p] == '{') ++count;
        else if (s[p] == '}') --count;
        if (count == 0) break;
        ++p;
    }
    if (p >= s.size()) return std::nullopt;
    return s.substr(begin, p + 1 - begin);
}

// INPevaluate(&p, &error, 1) (inpeval.c): the INPgetUTok token at p read as
// a number, or nothing (error 1) when it does not start with a digit or '.'
// after an optional sign.
std::optional<double> inp_evaluate(const std::string& s, std::size_t p) {
    while (p < s.size() && std::strchr(" \t=(),", s[p]) != nullptr) ++p;
    std::size_t end = p;
    while (end < s.size() && std::strchr(" \t=(),*/^", s[end]) == nullptr) ++end;
    const std::string token = s.substr(p, end - p);
    const std::size_t digit = (!token.empty() && (token[0] == '+' || token[0] == '-')) ? 1 : 0;
    if (digit >= token.size() ||
        !(std::isdigit(static_cast<unsigned char>(token[digit])) || token[digit] == '.'))
        return std::nullopt;
    try {
        return parse_spice_number(token);
    } catch (const ParseError&) {
        return std::nullopt;
    }
}

std::string format_e(double value) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%15.8e", value);
    return buf;
}

void cannot_copy(const char* what, const std::string& line) {
    std::fprintf(stderr, "Warning: Cannot copy %s in line\n   %s\n   ignored\n", what,
                 line.c_str());
}

// The value copy shared by eval_tc, eval_m and eval_mvalue: the text after
// key at `p` as a %15.8e number or a {...} group, or " " with a warning.
// `prefix` is put in front of a copied value. `brace_needs_end` adds eval_m's
// extra check that the '{' is not the last character.
std::string copy_value(const std::string& rest, std::size_t p, const std::string& prefix,
                       const char* what, const std::string& line, bool brace_needs_end) {
    if (const auto value = inp_evaluate(rest, p)) return prefix + format_e(*value);
    if (at(rest, p) == '{' && (!brace_needs_end || at(rest, p + 1) != '\0') &&
        at(rest, p + 1) != '}') {
        if (const auto group = brace_group(rest, p)) return prefix + *group;
    }
    cannot_copy(what, line);
    return " ";
}

// inpcom.c eval_tc (inpcom.c:5951). A key at the very end of the line
// leaves 47's string NULL, which tprintf prints as "(null)".
std::string eval_tc(const std::string& rest, const std::string& line) {
    std::string out[2];
    const char* keys[2] = {"tc1=", "tc2="};
    for (int k = 0; k < 2; ++k) {
        const std::size_t p = rest.find(keys[k]);
        if (p == kNpos)
            out[k] = " ";
        else if (p + 4 >= rest.size())
            out[k] = "(null)";
        else
            out[k] = copy_value(rest, p + 4, std::string(keys[k], 4),
                                k == 0 ? "tc1" : "tc2", line, false);
    }
    return out[0] + " " + out[1];
}

// inpcom.c eval_m (value_only false, inpcom.c:6028) and eval_mvalue
// (value_only true, inpcom.c:6070).
std::string eval_m(const std::string& rest, const std::string& line, bool value_only) {
    const std::size_t p = rest.find(" m=");
    if (p == kNpos) return value_only ? "1" : " ";
    if (p + 3 >= rest.size()) return "(null)";
    return copy_value(rest, p + 3, value_only ? "" : "m=", "m", line, true);
}

std::string trim(const std::string& s) {
    const std::size_t b = s.find_first_not_of(" \t");
    if (b == kNpos) return {};
    return s.substr(b, s.find_last_not_of(" \t") - b + 1);
}

// The G gain of the capacitance form: m*1e9 (47 prints "%se9", see the
// header).
std::string capacitance_gain(const std::string& mstr) {
    const std::string m = trim(mstr);
    if (m == "1") return "1e9";
    if (m.size() >= 2 && m.front() == '{' && m.back() == '}')
        return "{(" + m.substr(1, m.size() - 2) + ")*1e9}";
    if (const auto value = inp_evaluate(m, 0)) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.17g", *value * 1e9);
        return buf;
    }
    return mstr + "e9";
}

TokenizedLine card(const std::string& text, const TokenizedLine& from) {
    TokenizedLine line;
    line.line_number = from.line_number;
    line.designator_pos = 0;
    line.library_text = from.library_text;
    line.source_file = from.source_file;
    // The B card parser removes the white space around '=' as 47's
    // inp_bsource_compat does; doing it here as well lets the R card of the
    // noise network read "tc1= 1.0e-03" as one assignment, as INPdevParse
    // does.
    line.tokens = split_card_tokens(remove_ws(text));
    return line;
}

// inpcom.c search_plain_identifier: the first "tc" in s[from..) that is not
// part of a longer identifier.
std::size_t search_plain_tc(const std::string& s, std::size_t from) {
    for (std::size_t p = s.find("tc", from); p != kNpos; p = s.find("tc", p + 2)) {
        const char before = p > 0 ? s[p - 1] : '\0';
        if ((before == '\0' || !identifier_char(before)) && !identifier_char(at(s, p + 2)))
            return p;
    }
    return kNpos;
}

// string.c gettok_node: skip white space, '(' ')' and ','; take the token up
// to the next of those; skip them again.
std::optional<std::string> gettok_node(const std::string& s, std::size_t& p) {
    auto skip = [](char c) { return is_ws(c) || c == '(' || c == ')' || c == ','; };
    while (p < s.size() && skip(s[p])) ++p;
    if (p >= s.size()) return std::nullopt;
    const std::size_t begin = p;
    while (p < s.size() && !skip(s[p])) ++p;
    const std::size_t end = p;
    while (p < s.size() && skip(s[p])) ++p;
    return s.substr(begin, end - begin);
}

// The value after tc= (tc1, then tc2): a {...} group, or a node-style token.
std::optional<std::string> tc_value(const std::string& s, std::size_t& p) {
    if (at(s, p) == '{') {
        auto group = brace_group(s, p);
        p = group ? p + group->size() : s.size();
        return group;
    }
    return gettok_node(s, p);
}

} // namespace

std::string inp_remove_ws(const std::string& text) { return remove_ws(text); }

std::string inp_fix_param_values_text(const std::string& text) {
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    // find_assignment (inpcom.c:874): an '=' not part of '==' '!=' '<=' '>='.
    const auto assignment = [](const std::string& t, std::size_t from) {
        for (std::size_t p = t.find('=', from); p != std::string::npos; p = t.find('=', p + 1)) {
            if (p + 1 < t.size() && t[p + 1] == '=') { ++p; continue; }
            if (p > 0 && (t[p - 1] == '!' || t[p - 1] == '<' || t[p - 1] == '>')) continue;
            return p;
        }
        return std::string::npos;
    };
    std::string t = text;
    for (std::size_t from = 0;;) {
        const std::size_t eq = assignment(t, from);
        if (eq == std::string::npos) break;
        from = eq + 1;
        std::size_t b = eq + 1;
        while (b < t.size() && space(t[b])) ++b;
        const char c0 = b < t.size() ? t[b] : '\0';
        const char c1 = b + 1 < t.size() ? t[b + 1] : '\0';
        const char c2 = b + 2 < t.size() ? t[b + 2] : '\0';
        std::string word = t.substr(b, 5);
        for (char& c : word) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (digit(c0) || c0 == '{' || c0 == '.' || c0 == '"' || c0 == '[' || c0 == '<' ||
            ((c0 == '-' || c0 == '+') && digit(c1)) ||
            ((c0 == '-' || c0 == '+') && c1 == '.' && digit(c2)) ||
            word.rfind("true", 0) == 0 || word.rfind("false", 0) == 0)
            continue;
        std::size_t e = b;
        for (int parens = 0; e < t.size() && (!space(t[e]) || parens > 0); ++e) {
            if (t[e] == '(') ++parens;
            if (t[e] == ')') --parens;
        }
        t = t.substr(0, eq + 1) + "{" + t.substr(b, e - b) + "}" + t.substr(e);
    }
    return t;
}

// inpcompat.c pspice_compat, "in R instance, replace TC = xx1, xx2 by
// TC1=xx1 TC2=xx2" (inpcompat.c:910-980).
void pspice_tc_compat(std::vector<TokenizedLine>& lines) {
    int skip_control = 0;
    for (auto& line : lines) {
        const auto& tokens = line.tokens;
        if (tokens.empty() || tokens[0].empty()) continue;
        const std::string head = to_lower(tokens[0]);
        if (head.starts_with(".control")) { ++skip_control; continue; }
        if (head.starts_with(".endc")) { --skip_control; continue; }
        if (skip_control > 0) continue;
        if (head[0] != 'r' && head[0] != 'l' && head[0] != 'c') continue;
        std::string joined;
        for (const auto& token : tokens) {
            if (!joined.empty()) joined += ' ';
            joined += token;
        }
        const std::string text = remove_ws(joined);
        const std::string low = to_lower(text);
        // nexttok three times: past the name and both nodes.
        std::size_t ntok = 0;
        for (int k = 0; k < 3; ++k) {
            while (ntok < low.size() && !is_ws(low[ntok])) ++ntok;
            while (ntok < low.size() && is_ws(low[ntok])) ++ntok;
        }
        if (ntok >= low.size()) continue;
        const std::size_t tc = search_plain_tc(low, ntok);
        if (tc == kNpos) continue;
        std::size_t p = low.find('=', tc);
        p = p == kNpos ? tc + 2 : p + 1;
        const auto tc1 = tc_value(text, p);
        while (p < text.size() && (is_ws(text[p]) || text[p] == ',')) ++p;
        const auto tc2 = tc_value(text, p);
        // 47 ends the card just before "tc" whether or not it rewrites it.
        std::string cut = text.substr(0, tc - 1);
        if (tc1 && tc2)
            cut += " tc1=" + *tc1 + " tc2=" + *tc2;
        else if (tc1)
            cut += " tc1=" + *tc1;
        else
            std::fprintf(stderr,
                         "Warning: tc without parameters removed in line \n   %s\n", cut.c_str());
        line.tokens = split_card_tokens(cut);
    }
}

// Whether the card can have a behavioral value: 'q=' or what
// b_transformation_wanted looks for, 'v(', 'i(', "temper", "hertz" or "time".
// Each of them has one of these characters, so most cards need no text.
static bool may_be_behavioral(const std::vector<std::string>& tokens) {
    return std::any_of(tokens.begin(), tokens.end(), [](const std::string& token) {
        return token.find_first_of("=(tThH") != kNpos;
    });
}

void behavioral_passive_compat(std::vector<TokenizedLine>& lines) {
    std::vector<TokenizedLine> out;
    out.reserve(lines.size());
    for (auto& line : lines) {
        const auto& tokens = line.tokens;
        const char type = tokens.empty() || tokens[0].empty() ? '\0' : lower(tokens[0][0]);
        if ((type != 'r' && type != 'c') || !may_be_behavioral(tokens)) {
            out.push_back(std::move(line));
            continue;
        }
        // The card as 47 holds it at this point: lower case, with the white
        // space around '=' removed (inp_remove_excess_ws).
        std::string joined;
        for (const auto& token : tokens) {
            if (!joined.empty()) joined += ' ';
            joined += token;
        }
        const std::string text = to_lower(remove_ws(joined));
        std::size_t p = 0;
        const std::string title = gettok(text, p);
        const std::string node1 = gettok(text, p);
        const std::string node2 = gettok(text, p);
        // Checked only after the name and nodes, which may contain "time".
        const std::string rest = text.substr(p);
        const bool charge = type == 'c' && text.find("q=") != kNpos;
        if (!charge && !b_transformation_wanted(rest)) {
            out.push_back(std::move(line));
            continue;
        }
        const std::size_t brace = rest.find('{');
        if (brace == kNpos) {
            out.push_back(card_error_line(
                std::string("mal formed ") + (type == 'r' ? "resistor instance R: " : "capacitor instance C: ") +
                    text + " ({...} or '...' around equation's right hand side are missing!)",
                line));
            continue;
        }
        const std::string equation = brace_group(rest, brace).value_or("(null)");
        const std::string tcrstr = eval_tc(rest, text);
        const std::string& t = title;

        if (type == 'r') {
            const std::string mstr = eval_m(rest, text, false);
            // enable_noisy_r is not set by the reference spinit; the instance
            // parameter decides.
            bool rnoise = false;
            if (rest.find("noisy=1") != kNpos || rest.find("noise=1") != kNpos)
                rnoise = true;
            else if (rest.find("noisy=0") != kNpos || rest.find("noise=0") != kNpos)
                rnoise = false;
            out.push_back(card("b" + t + " " + node1 + " " + node2 + " i = v(" + node1 + ", " +
                                   node2 + ")/(" + equation + ") " + tcrstr + " " + mstr +
                                   " reciproctc=1 reciprocm=0",
                               line));
            if (rnoise) {
                out.push_back(card("b" + t + "_1 " + node1 + " " + node2 + " i = i(v" + t +
                                       "_3)/sqrt(" + equation + ")",
                                   line));
                out.push_back(card("r" + t + "_2 " + t + "_3 0 1.0 " + tcrstr, line));
                out.push_back(card("v" + t + "_3 " + t + "_3 0 0", line));
            }
            continue;
        }

        const std::string mstr = eval_m(rest, text, true);
        if (charge) {
            out.push_back(card("g" + t + " " + node1 + " " + node2 + " " + t + "_int1 0 " + mstr, line));
            out.push_back(card("l" + t + " " + t + "_int1 0 1", line));
            out.push_back(card("b" + t + " 0 " + t + "_int1 i = (" + equation + ") " + tcrstr +
                                   " reciproctc=1",
                               line));
        } else {
            out.push_back(card("g" + t + " " + t + "_int1 0 " + node2 + " " + node1 + " " +
                                   capacitance_gain(mstr),
                               line));
            out.push_back(card("r" + t + " " + t + "_int1 0 1e-9", line));
            out.push_back(card("c" + t + " " + t + "_int1 " + t + "_int2 1e-6", line));
            out.push_back(card("vcurrmeas" + t + " " + t + "_int2 0 0", line));
            out.push_back(card("r" + t + "par " + node2 + " " + node1 + " 1e15", line));
            out.push_back(card("b" + t + " " + node1 + " " + node2 + " i = 1e6 * i(vcurrmeas" + t +
                                   ") * (" + equation + ") " + tcrstr + " reciproctc=1",
                               line));
        }
    }
    lines = std::move(out);
}

} // namespace neospice
