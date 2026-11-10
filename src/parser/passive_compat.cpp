#include "parser/passive_compat.hpp"
#include "core/types.hpp"
#include "parser/subcircuit_expand.hpp"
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
    // The B card parser removes the white space around '=' as 47's
    // inp_bsource_compat does; doing it here as well lets the R card of the
    // noise network read "tc1= 1.0e-03" as one assignment, as INPdevParse
    // does.
    line.tokens = split_card_tokens(remove_ws(text));
    return line;
}

} // namespace

void behavioral_passive_compat(std::vector<TokenizedLine>& lines) {
    std::vector<TokenizedLine> out;
    out.reserve(lines.size());
    for (auto& line : lines) {
        const auto& tokens = line.tokens;
        const char type = tokens.empty() || tokens[0].empty() ? '\0' : lower(tokens[0][0]);
        if (type != 'r' && type != 'c') {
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
