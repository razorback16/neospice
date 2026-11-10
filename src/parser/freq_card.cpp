// Translated from ngspice 47 src/frontend/inpcom.c replace_freq().

#include "parser/freq_card.hpp"
#include <cctype>
#include <cstring>

namespace neospice {

namespace {

bool is_ws(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

size_t skip_ws(const std::string& s, size_t p) {
    while (p < s.size() && is_ws(s[p])) ++p;
    return p;
}

size_t skip_non_ws(const std::string& s, size_t p) {
    while (p < s.size() && !is_ws(s[p])) ++p;
    return p;
}

} // namespace

std::optional<FreqCard> parse_freq_card(const std::string& original) {
    std::string line = original;
    for (char& c : line)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (line.empty() || (line[0] != 'e' && line[0] != 'g')) return std::nullopt;

    // First token is a node name.
    const size_t e = 1;
    const size_t e_e = skip_non_ws(line, e);
    const size_t n1 = skip_ws(line, e_e);
    const size_t n1_e = skip_non_ws(line, n1);
    const size_t freq = line.find("freq", n1_e);
    if (freq == std::string::npos) return std::nullopt;
    if (freq == 0 || !is_ws(line[freq - 1])) return std::nullopt;
    if (freq + 4 >= line.size() || !is_ws(line[freq + 4])) return std::nullopt;

    FreqCard card;
    const size_t n2 = skip_ws(line, n1_e);
    if (n2 != freq) {
        const size_t n2_e = skip_non_ws(line, n2);
        // Three nodes or another keyword.
        if (freq != skip_ws(line, n2_e)) return std::nullopt;
        card.n2 = line.substr(n2, n2_e - n2);
    }
    card.name_rest = line.substr(e, e_e - e);
    card.n1 = line.substr(n1, n1_e - n1);

    // Isolate the input expression.
    size_t expr = skip_ws(line, freq + 4);
    if (expr >= line.size() || line[expr] != '{') return std::nullopt;
    expr = skip_ws(line, expr + 1);
    const size_t expr_e = line.find('}', expr);
    if (expr_e == std::string::npos) return std::nullopt;
    card.expr = line.substr(expr, expr_e - expr);

    // Is the expression just a node name, or v(node) or v(node1, node2)?
    // (replace_freq discards the result of its skip_back_ws call, so the
    // expression keeps any trailing blanks.)
    bool have_in = false;
    size_t in = 0, in_e = 0;
    if (expr >= line.size() || line[expr] < '0' || line[expr] > '9') {
        for (in_e = expr; in_e < expr_e; ++in_e) {
            const char c = line[in_e];
            if ((c < '0' || c > '9') && (c < 'a' || c > 'z') && c != '_') break;
        }
        if (in_e == expr_e) {
            in = expr;  // a simple identifier
            have_in = true;
        }
    }
    if (line[expr] == 'v' && expr + 1 < line.size() && line[expr + 1] == '(' &&
        line[expr_e - 1] == ')') {
        in = expr + 2;
        in_e = expr_e - 1;
        const size_t cp = line.find(',', in);
        card.diff = cp != std::string::npos && cp < in_e;
        have_in = true;
    }
    if (have_in) card.in = line.substr(in, in_e > in ? in_e - in : 0);

    // Look for a keyword. Previous processing may put braces around it.
    size_t keywd = skip_ws(line, expr_e + 1);
    if (keywd < line.size() && line[keywd] == '=') keywd = skip_ws(line, keywd + 1);

    size_t list = keywd;
    bool got_key;
    do {
        if (keywd >= line.size()) return std::nullopt;
        list = keywd;  // perhaps not keyword
        if (line[keywd] == '{') ++keywd;
        std::string key;
        while (keywd < line.size() && !is_ws(line[keywd]) && line[keywd] != '}' &&
               key.size() < 3) {
            key += line[keywd++];
        }
        if (keywd < line.size() && line[keywd] == '}') ++keywd;
        if (keywd >= line.size() || !is_ws(line[keywd])) return std::nullopt;

        got_key = true;
        if (key == "mag") card.db = false;
        else if (key == "db") card.db = true;
        else if (key == "rad") card.rad = true;
        else if (key == "deg") card.rad = false;
        else if (key == "r_i") card.ri = true;
        else got_key = false;

        if (got_key) list = skip_ws(line, keywd);
        keywd = list;
    } while (got_key);

    // list_e points at the last character; the value list stops before it.
    if (list >= line.size()) return std::nullopt;
    const size_t list_e = line.size() - 1;
    if (list >= list_e) return std::nullopt;
    card.list = line.substr(list, list_e - list);
    return card;
}

} // namespace neospice
