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

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// string.c is_arith_char
bool is_arith_char(char c) { return c != '\0' && std::strchr("+-*/()<>?:|&^!%\\", c) != nullptr; }

char at(const std::string& s, size_t i) { return i < s.size() ? s[i] : '\0'; }

bool starts_with(const std::string& s, size_t p, const char* prefix) {
    return s.compare(p, std::strlen(prefix), prefix) == 0;
}

// inpcom.c inp_remove_ws: drop the white space before and after '=', and,
// inside {...}, before and after an arithmetic character or ','. Other runs
// of white space become one blank.
std::string remove_ws(const std::string& s) {
    std::string d;
    d.reserve(s.size());
    size_t i = 0;
    int brace_level = 0;
    if (i < s.size() && is_ws(s[i])) d += s[i++];
    while (i < s.size()) {
        if (s[i] == '{') ++brace_level;
        if (s[i] == '}') --brace_level;
        if (is_ws(s[i])) {
            i = skip_ws(s, i);
            const char c = at(s, i);
            if (!(c == '\0' || c == '=' || (brace_level > 0 && (is_arith_char(c) || c == ','))))
                d += ' ';
            continue;
        }
        if (s[i] == '=' || (brace_level > 0 && (is_arith_char(s[i]) || s[i] == ','))) {
            d += s[i++];
            i = skip_ws(s, i);
            continue;
        }
        d += s[i++];
    }
    return d;
}

// inpcom.c find_assignment: the first '=' at or after `from` that is not
// part of '==', '!=', '<=' or '>='.
size_t find_assignment(const std::string& s, size_t from) {
    size_t p = from;
    while ((p = s.find('=', p)) != std::string::npos) {
        if (at(s, p + 1) == '=') {
            p += 2;
            continue;
        }
        if (p > from && (s[p - 1] == '!' || s[p - 1] == '<' || s[p - 1] == '>')) {
            p += 1;
            continue;
        }
        return p;
    }
    return std::string::npos;
}

// string.c gettok: the next token, ended by white space or by a ',' outside
// parentheses; the white space and commas after it are skipped.
bool gettok(const std::string& s, size_t& p, std::string& token) {
    p = skip_ws(s, p);
    if (p >= s.size()) return false;
    const size_t begin = p;
    int paren = 0;
    while (p < s.size() && !is_ws(s[p])) {
        if (s[p] == '(') ++paren;
        else if (s[p] == ')') --paren;
        else if (s[p] == ',' && paren < 1) break;
        ++p;
    }
    token = s.substr(begin, p - begin);
    while (p < s.size() && (is_ws(s[p]) || s[p] == ',')) ++p;
    return true;
}

// The value of an assignment that inp_fix_param_values leaves as written.
bool plain_value(const std::string& s, size_t p) {
    const char c0 = at(s, p), c1 = at(s, p + 1), c2 = at(s, p + 2);
    return is_digit(c0) || c0 == '{' || c0 == '.' || c0 == '"' ||
           ((c0 == '-' || c0 == '+') && is_digit(c1)) ||
           ((c0 == '-' || c0 == '+') && c1 == '.' && is_digit(c2)) ||
           starts_with(s, p, "true") || starts_with(s, p, "false");
}

// The elements of a '[' vector or '<' complex value, each braced unless
// inp_fix_param_values leaves it as written.
std::string brace_elements(const std::string& inner, bool vector) {
    std::string out;
    size_t p = 0;
    std::string tok;
    while (gettok(inner, p, tok)) {
        const char c0 = tok[0];
        std::string piece;
        if (is_digit(c0) || c0 == '{' || c0 == '.' || c0 == '"' ||
            (c0 == '-' && is_digit(at(tok, 1))) || starts_with(tok, 0, "true") ||
            starts_with(tok, 0, "false") || (vector && (tok == "<" || tok == ">"))) {
            piece = tok;
        } else if (vector && tok[0] == '<') {
            if (is_digit(at(tok, 1)) || (at(tok, 1) == '-' && is_digit(at(tok, 2))))
                piece = tok;
            else
                piece = "<{" + tok.substr(1) + "}";
        } else if (vector && tok.find('>') != std::string::npos) {
            if (is_digit(tok[0]) || (tok[0] == '-' && is_digit(at(tok, 1)))) {
                piece = tok;
            } else {
                const size_t gt = tok.find('>');
                piece = "{" + tok.substr(0, gt) + "}" + tok.substr(gt + 1) + ">";
            }
        } else {
            piece = "{" + tok + "}";
        }
        if (!out.empty()) out += ' ';
        out += piece;
    }
    return out;
}

// inpcom.c inp_fix_param_values, for one element card: the right-hand side
// of each assignment gets braces so numparam evaluates it, unless it reads as
// a number, a brace expression, a string or a boolean. The value runs to the
// next white space outside parentheses, so "{v(a)}=( 0, 13, 0) ( 1k, ..."
// becomes "{v(a)}={( 0, 13, 0)} ( 1k, ...". A '[' vector or '<' complex value
// has its elements braced one by one.
std::string fix_param_values(std::string line) {
    size_t from = 0;
    size_t eq;
    while ((eq = find_assignment(line, from)) != std::string::npos) {
        const size_t beg = skip_ws(line, eq + 1);
        const char c0 = at(line, beg);
        if (plain_value(line, beg)) {
            from = eq + 1;
        } else if (c0 == '[' || c0 == '<') {
            const char close = c0 == '[' ? ']' : '>';
            size_t end = beg;
            while (end < line.size() && line[end] != close) ++end;
            const std::string inner = line.substr(beg + 1, end - beg - 1);
            const std::string rest = end < line.size() ? line.substr(end + 1) : std::string();
            const std::string head = line.substr(0, eq);
            line = head + "=" + c0 + brace_elements(inner, c0 == '[') + close + " " + rest;
            from = head.size() + 1;
        } else {
            size_t end = beg;
            int parens = 0;
            while (end < line.size() && (!is_ws(line[end]) || parens > 0)) {
                if (line[end] == '(') ++parens;
                if (line[end] == ')') --parens;
                ++end;
            }
            const std::string head = line.substr(0, eq);
            const std::string value = line.substr(beg, end - beg);
            line = end >= line.size()
                       ? head + "={" + value + "}"
                       : head + "={" + value + "} " + line.substr(end + 1);
            from = head.size() + 1;
        }
    }
    return line;
}

} // namespace

std::optional<FreqCard> parse_freq_card(const std::string& original) {
    std::string line = original;
    for (char& c : line)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (line.empty() || (line[0] != 'e' && line[0] != 'g')) return std::nullopt;
    // The card as replace_freq reads it: inp_remove_ws and then
    // inp_fix_param_values have run on it (inp_readall, inpcom.c).
    line = fix_param_values(remove_ws(line));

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
