#include "parser/temper_params.hpp"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <map>
#include <string>
#include <utility>

namespace neospice {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool ci_prefix(const std::string& text, const char* prefix) {
    const std::size_t n = std::strlen(prefix);
    if (text.size() < n) return false;
    for (std::size_t i = 0; i < n; ++i)
        if (std::tolower(static_cast<unsigned char>(text[i])) != prefix[i]) return false;
    return true;
}

bool is_param_card(const std::string& token) {
    const std::string l = lower(token);
    return l == ".param" || l == ".params";
}

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

// is_arith_char (misc/string.c).
bool is_arith_char(char c) {
    return c != '\0' && std::strchr("+-*/()<>?:|&^!%\\", c) != nullptr;
}

// The delimiters search_identifier (inpcom.c) accepts around an identifier.
// '\0' stands for the start or end of the line. ngspice has turned quotes
// into braces by then (inp_change_quotes), so a quote counts as a brace.
bool delimits_before(char c) {
    return c == '\0' || is_arith_char(c) || is_space(c) || c == '=' || c == ',' ||
           c == '{' || c == '\'';
}
bool delimits_after(char c) {
    return c == '\0' || is_arith_char(c) || is_space(c) || c == ',' || c == '}' ||
           c == '\'';
}

// search_identifier on `text` from `from`, matching case-insensitively since
// ngspice has lowered the deck. `before_text`/`after_text` are the characters
// just outside `text` on its line.
std::size_t search_identifier(const std::string& text, std::size_t from,
                              const std::string& name, char before_text, char after_text) {
    const std::size_t len = name.size();
    for (std::size_t p = from; p + len <= text.size(); ++p) {
        bool match = true;
        for (std::size_t i = 0; i < len && match; ++i)
            match = std::tolower(static_cast<unsigned char>(text[p + i])) == name[i];
        if (!match) continue;
        const char before = p > 0 ? text[p - 1] : before_text;
        const char after = p + len < text.size() ? text[p + len] : after_text;
        if (delimits_before(before) && delimits_after(after)) return p;
    }
    return std::string::npos;
}

// inp_functionalise_identifier followed by the macro expansion of the call:
// every `name` from `from` on that is not already a call becomes (body).
bool functionalise(std::string& text, std::size_t from, const std::string& name,
                   const std::string& replacement, char before_text, char after_text) {
    bool changed = false;
    for (std::size_t p = from;
         (p = search_identifier(text, p, name, before_text, after_text)) != std::string::npos;) {
        const char after = p + name.size() < text.size() ? text[p + name.size()] : after_text;
        if (after == '(') {
            ++p;
            continue;
        }
        text.replace(p, name.size(), replacement);
        p += replacement.size();
        changed = true;
    }
    return changed;
}

// find_assignment (inpcom.c): an '=' that is not part of ==, !=, <= or >=.
std::size_t find_assignment(const std::string& s, std::size_t from) {
    for (std::size_t p = s.find('=', from); p != std::string::npos; p = s.find('=', p)) {
        if (p + 1 < s.size() && s[p + 1] == '=') {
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

struct Assignment {
    std::string key;
    std::string value;
};

// The assignments of a .param line, split as inp_split_multi_param_lines
// splits them: a value runs to white space outside braces and parentheses,
// or to a comma outside parentheses. The value of a line with one assignment
// runs to the end of the line.
std::vector<Assignment> parse_assignments(const std::string& text) {
    std::vector<Assignment> out;
    // inp_split_multi_param_lines leaves a line with one assignment whole.
    const std::size_t only = find_assignment(text, 0);
    const bool single = only != std::string::npos &&
                        find_assignment(text, only + 1) == std::string::npos;
    std::size_t pos = 0;
    for (std::size_t eq; (eq = find_assignment(text, pos)) != std::string::npos;) {
        std::size_t key_end = eq;
        while (key_end > pos && is_space(text[key_end - 1])) --key_end;
        std::size_t key_begin = key_end;
        if (key_begin > pos && text[key_begin - 1] == ')') {
            while (key_begin > pos && text[key_begin - 1] != '(') --key_begin;
            if (key_begin > pos) --key_begin;
        }
        while (key_begin > pos && !is_space(text[key_begin - 1]) && text[key_begin - 1] != ',')
            --key_begin;
        std::size_t begin = eq + 1;
        while (begin < text.size() && is_space(text[begin])) ++begin;
        std::size_t end = begin;
        int braces = 0, parens = 0;
        while (end < text.size()) {
            const char c = text[end];
            if (!single && c == ',' && parens == 0) break;
            if (!single && is_space(c) && braces == 0 && parens == 0) break;
            if (c == '\'' || c == '"') {
                const std::size_t close = text.find(c, end + 1);
                end = close == std::string::npos ? text.size() : close + 1;
                continue;
            }
            if (c == '{') ++braces;
            else if (c == '}' && braces > 0) --braces;
            else if (c == '(') ++parens;
            else if (c == ')' && parens > 0) --parens;
            ++end;
        }
        out.push_back({text.substr(key_begin, key_end - key_begin),
                       text.substr(begin, end - begin)});
        pos = std::max(end, eq + 1);
    }
    return out;
}

// The body of the .func a .param value becomes: the value without the braces
// or quotes around it.
std::string func_body(const std::string& value) {
    if (value.size() >= 2 && value.front() == '\'' && value.back() == '\'')
        return value.substr(1, value.size() - 2);
    if (value.size() >= 2 && value.front() == '{') {
        int depth = 0;
        for (std::size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '{') ++depth;
            else if (value[i] == '}' && --depth == 0)
                return i + 1 == value.size() ? value.substr(1, value.size() - 2) : value;
        }
    }
    return value;
}

bool defines_function(const std::string& key) {
    return key.find_first_of("(,)") != std::string::npos;
}

std::string joined(const std::vector<std::string>& tokens) {
    std::string text;
    for (std::size_t i = 1; i < tokens.size(); ++i) {
        if (i > 1) text += ' ';
        text += tokens[i];
    }
    return text;
}

void set_assignments(TokenizedLine& line, const std::vector<Assignment>& assignments) {
    std::vector<std::string> tokens{line.tokens[0]};
    for (const auto& a : assignments) tokens.push_back(a.key + "=" + a.value);
    line.tokens = std::move(tokens);
}

// Visit the lines outside .control blocks with the subcircuit nesting depth
// and the count of subcircuits opened at that depth so far, as
// inp_fix_temper_in_param tracks them. .subckt and .ends lines are not
// visited.
template <class Visit>
void for_each_scoped_line(std::vector<TokenizedLine>& lines, Visit&& visit) {
    std::size_t depth = 0;
    int control = 0;
    std::vector<int> count(1, 0);
    for (auto& line : lines) {
        if (line.tokens.empty()) continue;
        const std::string& first = line.tokens[0];
        if (ci_prefix(first, ".subckt")) {
            ++depth;
            if (count.size() <= depth) count.resize(depth + 1, 0);
            ++count[depth];
            continue;
        }
        if (ci_prefix(first, ".ends")) {
            if (depth > 0) --depth;
            continue;
        }
        if (ci_prefix(first, ".control")) {
            ++control;
            continue;
        }
        if (ci_prefix(first, ".endc")) {
            --control;
            continue;
        }
        if (control > 0) continue;
        visit(line, depth, count[depth]);
    }
}

// The lines and the functions of one scope of for_each_scoped_line().
struct Scope {
    std::vector<TokenizedLine*> lines;
    std::vector<std::size_t> funcs;
};

struct TemperFunc {
    std::string name;
    std::string body;
    Scope* scope;
};

TokenizedLine param_line(const std::string& assignment, int line_number) {
    TokenizedLine line;
    line.tokens = {".param", assignment};
    line.line_number = line_number;
    return line;
}

} // namespace

void add_pspice_predefined_params(std::vector<TokenizedLine>& lines) {
    static const char* const temp = "temp={temper}";
    static const char* const vt = "vt={(temper+273.15)*8.6173303e-5}";
    std::vector<TokenizedLine> out;
    out.reserve(lines.size() + 3);
    out.push_back(param_line(temp, 0));
    out.push_back(param_line(vt, 0));
    out.push_back(param_line("gmin=1e-12", 0));
    for (auto& line : lines) {
        const bool subckt = !line.tokens.empty() && ci_prefix(line.tokens[0], ".subckt");
        const int number = line.line_number;
        out.push_back(std::move(line));
        if (subckt) {
            out.push_back(param_line(temp, number));
            out.push_back(param_line(vt, number));
        }
    }
    lines = std::move(out);
}

void fix_temper_in_param(std::vector<TokenizedLine>& lines) {
    std::vector<TemperFunc> funcs;
    // PSpice mode defines functions in every subcircuit, so a function looks
    // only at the lines of its own scope, not at the whole library.
    std::map<std::pair<std::size_t, int>, Scope> scopes;
    const auto add_function = [&](const Assignment& a, Scope& scope) {
        scope.funcs.push_back(funcs.size());
        funcs.push_back({lower(a.key), func_body(a.value), &scope});
    };

    // First pass: every .param whose value names TEMPER becomes a function.
    for_each_scoped_line(lines, [&](TokenizedLine& line, std::size_t depth, int count) {
        Scope& scope = scopes[{depth, count}];
        scope.lines.push_back(&line);
        if (!is_param_card(line.tokens[0])) return;
        auto assignments = parse_assignments(joined(line.tokens));
        std::vector<Assignment> kept;
        for (auto& a : assignments) {
            if (!a.key.empty() && !defines_function(a.key) &&
                search_identifier(a.value, 0, "temper", '=', '\0') != std::string::npos) {
                add_function(a, scope);
                continue;
            }
            kept.push_back(std::move(a));
        }
        if (kept.size() != assignments.size()) set_assignments(line, kept);
    });

    // Second pass: replace each use of a function by its body on the lines
    // of the scope that defines it. A .param that receives one becomes a
    // function in turn and is appended to the list.
    for (std::size_t f = 0; f < funcs.size(); ++f) {
        const std::string name = funcs[f].name;
        const std::string replacement = "(" + funcs[f].body + ")";
        Scope& scope = *funcs[f].scope;
        for (TokenizedLine* line : scope.lines) {
            auto& tokens = line->tokens;
            if (tokens.size() < 2) continue;
            if (is_param_card(tokens[0])) {
                auto assignments = parse_assignments(joined(tokens));
                std::vector<Assignment> kept;
                bool changed = false;
                for (auto& a : assignments) {
                    if (functionalise(a.value, 0, name, replacement, '=', '\0')) {
                        changed = true;
                        if (!a.key.empty() && !defines_function(a.key)) {
                            add_function(a, scope);
                            continue;
                        }
                    }
                    kept.push_back(std::move(a));
                }
                if (changed) set_assignments(*line, kept);
                continue;
            }
            // Replacement starts at the first '=' or '{' after the first token.
            bool active = false;
            for (std::size_t k = 1; k < tokens.size(); ++k) {
                std::size_t from = 0;
                if (!active) {
                    from = tokens[k].find_first_of("={'");
                    if (from == std::string::npos) continue;
                    active = true;
                }
                // ngspice has removed the white space around '='.
                const char after =
                    k + 1 < tokens.size() && !tokens[k + 1].empty() && tokens[k + 1][0] == '='
                        ? '='
                        : ' ';
                functionalise(tokens[k], from, name, replacement, ' ', after);
            }
        }
        // The .func lines of the other functions in this scope are scanned
        // as well, so a body may call a function processed earlier.
        for (const std::size_t g : scope.funcs) {
            if (g == f) continue;
            functionalise(funcs[g].body, 0, name, replacement, '(', ')');
        }
    }

    lines.erase(std::remove_if(lines.begin(), lines.end(),
                               [](const TokenizedLine& line) {
                                   return line.tokens.size() == 1 && is_param_card(line.tokens[0]);
                               }),
                lines.end());
}

} // namespace neospice
