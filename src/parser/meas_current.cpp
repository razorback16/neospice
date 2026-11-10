#include "parser/meas_current.hpp"
#include <cctype>
#include <cstring>
#include <iterator>
#include <list>
#include <optional>
#include <string>

namespace neospice {

namespace {

constexpr std::size_t kNpos = std::string::npos;

bool is_ws(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

// string.c is_arith_char
bool is_arith_char(char c) { return c != '\0' && std::strchr("+-*/()<>?:|&^!%\\", c) != nullptr; }

// ngspice lowercases the deck before this step; neospice keeps the case, so
// every comparison ignores it.
bool ciprefix(const std::string& prefix, const std::string& s) {
    if (s.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (lower(prefix[i]) != lower(s[i])) return false;
    return true;
}

bool iequals(const std::string& a, const std::string& b) {
    return a.size() == b.size() && ciprefix(a, b);
}

std::size_t ci_find(const std::string& s, const std::string& what, std::size_t from) {
    if (what.size() > s.size()) return kNpos;
    for (std::size_t i = from; i + what.size() <= s.size(); ++i) {
        std::size_t k = 0;
        while (k < what.size() && lower(s[i + k]) == lower(what[k])) ++k;
        if (k == what.size()) return i;
    }
    return kNpos;
}

// string.c stripWhiteSpacesInsideParens: drop leading white space, and the
// white space from each '(' to the next ')'. A nested '(' does not count.
std::string strip_ws_inside_parens(const std::string& in) {
    std::size_t i = 0;
    while (i < in.size() && is_ws(in[i])) ++i;
    std::string out;
    out.reserve(in.size());
    while (i < in.size()) {
        char ch = in[i++];
        out += ch;
        if (ch != '(') continue;
        while (i < in.size()) {
            ch = in[i++];
            if (is_ws(ch)) continue;
            out += ch;
            if (ch == ')') break;
        }
    }
    return out;
}

// string.c gettok: a token ends at white space, or at a ',' outside
// parentheses; the white space and commas after it are skipped.
std::optional<std::string> gettok(const std::string& s, std::size_t& p) {
    while (p < s.size() && is_ws(s[p])) ++p;
    if (p >= s.size()) return std::nullopt;
    const std::size_t begin = p;
    int paren = 0;
    for (; p < s.size() && !is_ws(s[p]); ++p) {
        if (s[p] == '(') ++paren;
        else if (s[p] == ')') --paren;
        else if (s[p] == ',' && paren < 1) break;
    }
    const std::size_t end = p;
    while (p < s.size() && (is_ws(s[p]) || s[p] == ',')) ++p;
    return s.substr(begin, end - begin);
}

// string.c nexttok: gettok without the copy. kNpos stands for NULL.
std::size_t nexttok(const std::string& s, std::size_t p) {
    if (p == kNpos) return kNpos;
    std::optional<std::string> tok = gettok(s, p);
    return tok ? p : kNpos;
}

// inpcom.c is_poly_source: the fourth token starts with POLY.
bool is_poly_source(const std::string& line) {
    std::size_t p = nexttok(line, 0);
    p = nexttok(line, p);
    p = nexttok(line, p);
    return p != kNpos && ciprefix("poly", line.substr(p));
}

struct Card {
    TokenizedLine line;
    std::string text;      // the card as 47 holds it
    bool changed = false;  // text differs from line.tokens
};

using CardIt = std::list<Card>::iterator;

struct Probe {
    CardIt subckt;  // .subckt card of the probing body, or end()
    CardIt card;    // card holding the probe
    std::string device;
};

std::string join(const std::vector<std::string>& tokens) {
    std::string text;
    for (const auto& token : tokens) {
        if (!text.empty()) text += ' ';
        text += token;
    }
    return text;
}

// 47 inp_change_quotes has turned an opening single quote into '{' by now.
bool opens_quote(const std::string& v, std::size_t pos) {
    if (v[pos] != '\'') return false;
    std::size_t quotes = 0;
    for (std::size_t i = 0; i <= pos; ++i)
        if (v[i] == '\'') ++quotes;
    return quotes % 2 == 1;
}

} // namespace

void meas_current(std::vector<TokenizedLine>& lines) {
    // Nothing to do without an i( anywhere: leave the tokens untouched.
    bool any = false;
    for (const auto& line : lines) {
        for (const auto& token : line.tokens)
            if (ci_find(token, "i(", 0) != kNpos) { any = true; break; }
        if (any) break;
    }
    if (!any) return;

    std::list<Card> cards;
    for (auto& line : lines) {
        Card card;
        card.text = join(line.tokens);
        card.line = std::move(line);
        cards.push_back(std::move(card));
    }
    const CardIt none = cards.end();

    // Find all i(xyz) and rewrite them to i(v_xyz) (inpcom.c:8807-8920).
    std::vector<Probe> probes;
    int skip_control = 0, subs = 0;
    CardIt subc_start = none, subc_prev = none;
    for (CardIt card = cards.begin(); card != none; ++card) {
        const std::string& line = card->text;
        if (ciprefix(".control", line)) {
            ++skip_control;
            continue;
        } else if (ciprefix(".endc", line)) {
            --skip_control;
            continue;
        } else if (skip_control > 0) {
            continue;
        }
        if (line.empty() || line[0] == '*') continue;
        if (line[0] == '.') {
            if (ciprefix(".subckt", line)) {
                ++subs;
                subc_prev = subc_start;
                subc_start = card;
            } else if (ciprefix(".ends", line)) {
                --subs;
                subc_start = subc_prev;
                // 47: "FIXME: just a hack, needs proper levelling"
                if (subs == 0) subc_start = none;
            } else {
                continue;
            }
        }
        if (ci_find(line, "i(", 0) == kNpos) continue;

        std::string v = strip_ws_inside_parens(line);
        bool changed = false;
        std::size_t s = 0;
        for (;;) {
            s = ci_find(v, "i(", s);
            if (s == kNpos) break;
            // 47 never advances past an i( at the start of the card; no
            // device name can start that way, so step over it.
            if (s == 0) {
                ++s;
                continue;
            }
            // %i( may be part of the node definition of an XSPICE instance.
            if (lower(v[0]) == 'a' && v[s - 1] == '%') {
                ++s;
                continue;
            }
            const char before = v[s - 1];
            if (!(is_arith_char(before) || before == '{' || before == '=' || is_ws(before) ||
                  opens_quote(v, s - 1))) {
                ++s;
                continue;
            }
            const std::size_t name = s + 2;
            if (name < v.size() && lower(v[name]) == 'v') {
                s = name;  // i(v...) is not converted
                continue;
            }
            // get_r_paren, then copy_substring(s, --u): the name ends at the
            // next ')', or one character before the end of the card.
            const std::size_t paren = v.find(')', s);
            const std::size_t end = paren == kNpos ? v.size() - 1 : paren;
            probes.push_back({subc_start, card, end > name ? v.substr(name, end - name) : ""});
            v = v.substr(0, name) + "v_" + v.substr(name);
            changed = true;
            s = 1;  // 47 restarts one character into the new card
        }
        if (changed) {
            card->text = std::move(v);
            card->changed = true;
        }
    }
    if (probes.empty()) {
        for (std::size_t i = 0; auto& card : cards) lines[i++] = std::move(card.line);
        return;
    }

    // Add a zero-volt v_xyz in front of node 1 of each probed device, on the
    // level of the probe (inpcom.c:8927-9013).
    int sn = 0;
    for (const auto& probe : probes) {
        CardIt card = probe.subckt != none ? std::next(probe.subckt) : cards.begin();
        subs = 0;
        for (; card != none; ++card) {
            const std::string line = card->text;
            if (ciprefix(".control", line)) {
                ++skip_control;
                continue;
            } else if (ciprefix(".endc", line)) {
                --skip_control;
                continue;
            } else if (skip_control > 0) {
                continue;
            }
            if (line.empty() || line[0] == '*') continue;
            if (line[0] == '.') {
                if (ciprefix(".subckt", line))
                    ++subs;
                else if (ciprefix(".ends", line))
                    --subs;
                else
                    continue;
            }
            if (subs > 0) continue;
            std::size_t p = 0;
            const std::optional<std::string> tok = gettok(line, p);
            if (!tok) continue;
            // Done when the end of the subcircuit is reached.
            if (iequals(*tok, ".ends") && probe.subckt != none) break;
            if (!iequals(probe.device, *tok)) continue;

            // A simple linear E or H owns its branch: undo the rewrite.
            const char type = lower((*tok)[0]);
            if ((type == 'e' || type == 'h') && line.find('=', p) == kNpos &&
                !is_poly_source(line)) {
                const std::string search = "i(v_" + *tok + ")";
                std::string& probing = probe.card->text;
                for (std::size_t f = ci_find(probing, search, 0); f != kNpos;
                     f = ci_find(probing, search, 0))
                    probing.replace(f, 4, "  i(");
                continue;
            }
            std::size_t rest = p;
            const std::optional<std::string> node1 = gettok(line, rest);
            if (!node1) continue;
            const std::string sense_node = *node1 + "_vmeas_" + std::to_string(sn);
            // Add _vmeas only once to the first device node.
            if (ci_find(*node1, "_vmeas", 0) == kNpos) {
                card->text = *tok + " " + sense_node + " " + line.substr(rest);
                card->changed = true;
            }
            const std::string new_tok = "v_" + *tok;
            const CardIt next = std::next(card);
            if (next == none || !ciprefix(new_tok, next->text)) {
                Card sense;
                sense.line.line_number = card->line.line_number;
                sense.text = new_tok + " " + *node1 + " " + sense_node + " 0";
                sense.changed = true;
                cards.insert(next, std::move(sense));
            }
            ++sn;
        }
    }

    lines.clear();
    lines.reserve(cards.size());
    for (auto& card : cards) {
        if (card.changed) card.line.tokens = split_card_tokens(card.text);
        lines.push_back(std::move(card.line));
    }
}

} // namespace neospice
