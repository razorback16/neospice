#pragma once

// Test helpers for the U-device translator tests.
//
// psa_cards() reads netlist text into the cards ngspice 47 hands to its
// translator in ngbehavior=psa: lowercased (inp_read, inpcom.c:1777-1825),
// end-of-line comments removed with '$' kept (inp_stripcomments_line,
// inpcom.c:3581-3678, PS mode), continuation lines stitched with the '+'
// replaced by a space (inp_stitch_continuation_lines, inpcom.c:674-760), and
// comment cards dropped as the neospice tokenizer drops them. The production
// tokenizer gets the same '$' rule in task 1.2; these tests read decks
// themselves so the translator is checked on its own.

#include "parser/tokenizer.hpp"
#include "parser/udevices/udevices.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace udevices_test {

namespace ud = neospice::udevices;

inline std::string read_text_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

inline std::vector<std::string> ws_split(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string t;
    while (in >> t) out.push_back(t);
    return out;
}

inline bool ci_starts(const std::string& s, const char* p) {
    std::size_t i = 0;
    for (; *p; ++p, ++i)
        if (i >= s.size() || std::tolower(static_cast<unsigned char>(s[i])) != *p) return false;
    return true;
}

// inp_stripcomments_line(s, cs = FALSE, inc = FALSE) in PS mode.
inline std::string strip_comments_ps(std::string s) {
    if (s.empty() || s[0] == '*') return s;
    if (s[0] == '#') {
        s[0] = '*';
        return s;
    }
    const long n = static_cast<long>(s.size());
    long d = 0;
    while (d < n) {
        const char c = s[d];
        d++;
        if (c == '"') {
            while (d < n && (s[d] != '"' || s[d - 1] == '\\')) ++d;
            if (d < n) ++d;
            continue;
        }
        if (c == '\'') {
            while (d < n && (s[d] != '\'' || s[d - 1] == '\\')) ++d;
            if (d < n) ++d;
            continue;
        }
        if (d < n && s[d] == ';') break;
        if (c == '/' && d < n && s[d] == '/') {
            d--;
            break;
        }
    }
    if (d == 0) {
        s[0] = '*';
        return s;
    }
    d--;
    while (d >= 0 && (s[d] == ' ' || s[d] == '\t')) d--;
    d++;
    if (d <= 0) {
        s[0] = '*';
        return s;
    }
    s.resize(static_cast<std::size_t>(d));
    return s;
}

// The cards of `text` (title line skipped when `has_title`).
inline std::vector<neospice::TokenizedLine> psa_cards(const std::string& text, bool has_title) {
    struct Phys {
        std::string line;
        int number;
    };
    std::vector<Phys> lines;
    {
        std::istringstream in(text);
        std::string l;
        int number = 0;
        while (std::getline(in, l)) {
            ++number;
            if (number == 1 && l.compare(0, 3, "\xEF\xBB\xBF") == 0) l.erase(0, 3);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (has_title && number == 1) continue;
            if (l.empty()) continue;
            if (!(ci_starts(l, ".lib") || ci_starts(l, ".inc")))
                for (char& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ci_starts(l, ".end") && (l.size() == 4 || std::isspace(static_cast<unsigned char>(l[4]))))
                l[0] = '*';
            lines.push_back({strip_comments_ps(l), number});
        }
    }
    // Stitch continuation lines.
    std::vector<neospice::TokenizedLine> cards;
    std::string current;
    int current_number = 0;
    bool have = false;
    auto flush = [&]() {
        if (!have) return;
        neospice::TokenizedLine t;
        t.tokens = ws_split(current);
        t.line_number = current_number;
        if (!t.tokens.empty()) cards.push_back(std::move(t));
        have = false;
    };
    for (const auto& p : lines) {
        std::size_t i = 0;
        while (i < p.line.size() && static_cast<unsigned char>(p.line[i]) <= ' ') ++i;
        const char c = i < p.line.size() ? p.line[i] : '\0';
        if (c == '#' || c == '$' || c == '*' || c == '\0') continue;
        if (c == '+') {
            if (!have) continue;  // "Illegal continuation line: ignored."
            current += ' ';
            current += p.line.substr(i + 1);
            continue;
        }
        flush();
        current = p.line;
        current_number = p.number;
        have = true;
    }
    flush();
    return cards;
}

// One .expected file (written by the generator described in
// tests/circuits/mixed_signal/udevices/README.md).
struct Expected {
    ud::VariableTable variables;
    std::vector<std::string> out;  // stdout lines
    std::vector<std::string> err;  // stderr lines
    int exit_status = 0;
};

inline ud::Variable parse_set_value(const std::string& v) {
    char* end = nullptr;
    const long n = std::strtol(v.c_str(), &end, 10);
    if (!v.empty() && *end == '\0') return ud::Variable::number(static_cast<int>(n));
    const double r = std::strtod(v.c_str(), &end);
    if (!v.empty() && *end == '\0') return ud::Variable::real_number(r);
    return ud::Variable::string(v);
}

inline Expected read_expected(const std::string& path) {
    Expected e;
    std::istringstream in(read_text_file(path));
    std::string l;
    while (std::getline(in, l)) {
        if (l.compare(0, 4, "SET ") == 0) {
            const std::string kv = l.substr(4);
            const std::size_t eq = kv.find('=');
            if (eq == std::string::npos)
                e.variables[kv] = ud::Variable::boolean();
            else
                e.variables[kv.substr(0, eq)] = parse_set_value(kv.substr(eq + 1));
        } else if (l.compare(0, 6, "DASHD ") == 0) {
            const std::string kv = l.substr(6);
            const std::size_t eq = kv.find('=');
            // -D name=value sets a string variable (and -D name a boolean).
            if (eq == std::string::npos)
                e.variables[kv] = ud::Variable::boolean();
            else
                e.variables[kv.substr(0, eq)] = ud::Variable::string(kv.substr(eq + 1));
        } else if (l.compare(0, 4, "OUT ") == 0) {
            e.out.push_back(l.substr(4));
        } else if (l.compare(0, 4, "ERR ") == 0) {
            e.err.push_back(l.substr(4));
        } else if (l.compare(0, 5, "EXIT ") == 0) {
            e.exit_status = std::atoi(l.c_str() + 5);
        }
    }
    return e;
}

// The translator lines of `messages`, filtered as the generator filters
// ngspice's output.
inline void filtered_messages(const std::vector<ud::Message>& messages, std::vector<std::string>& out,
                              std::vector<std::string>& err) {
    static const char* const kOut[] = {"TRANS_OUT", "TRANS_IN",       "WARNING", "NOTE using",
                                       "* port:",   ".subckt",        "u",       "ERROR",
                                       "expect = ", "bstmt_postfix:", "amatch:"};
    std::istringstream so(ud::stream_text(messages, ud::Stream::Stdout));
    std::string l;
    while (std::getline(so, l)) {
        for (const char* p : kOut) {
            if (l.compare(0, std::char_traits<char>::length(p), p) == 0) {
                out.push_back(l);
                break;
            }
        }
    }
    std::istringstream se(ud::stream_text(messages, ud::Stream::Stderr));
    while (std::getline(se, l))
        if (l.compare(0, 5, "ERROR") == 0) err.push_back(l);
}

// Lines of a TRANS_OUT listing grouped by translated subcircuit.
struct Block {
    std::string name;
    std::vector<std::string> lines;  // without the TRANS_OUT prefix
};

inline std::vector<Block> split_blocks(const std::vector<std::string>& trans_out) {
    std::vector<Block> blocks;
    Block* cur = nullptr;
    for (const auto& line : trans_out) {
        const auto t = ws_split(line);
        if (!cur) {
            if (t.size() >= 2 && t[0] == ".subckt") {
                blocks.push_back(Block{t[1], {}});
                cur = &blocks.back();
            } else {
                continue;
            }
        }
        cur->lines.push_back(line);
        if (t.size() >= 2 && t[0] == ".ends" && t[1] == cur->name) cur = nullptr;
    }
    return blocks;
}

inline bool same_tokens(const std::string& a, const std::string& b) {
    return neospice::split_card_tokens(a) == neospice::split_card_tokens(b);
}

}  // namespace udevices_test
