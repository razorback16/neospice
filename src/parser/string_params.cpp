#include "parser/string_params.hpp"

#include "parser/passive_compat.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace neospice {

namespace {

using Strings = std::map<std::string, std::string>;
using Defs = std::unordered_map<std::string, SubcircuitDef>;
using Assignments = std::vector<std::pair<std::string, std::string>>;

constexpr int kMaxDepth = 100;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_param(const TokenizedLine& line) {
    if (line.tokens.empty()) return false;
    const std::string head = lower(line.tokens[0]);
    return head == ".param" || head == ".params" || head == ".parameter" || head == ".parameters";
}

bool is_subckt(const TokenizedLine& line) {
    return !line.tokens.empty() && lower(line.tokens[0]).starts_with(".subckt");
}

bool is_call(const TokenizedLine& line) {
    return !line.tokens.empty() && !line.tokens[0].empty() &&
           std::tolower(static_cast<unsigned char>(line.tokens[0][0])) == 'x';
}

bool has_quote(const std::string& s) { return s.find('"') != std::string::npos; }

bool holds_string(const std::vector<TokenizedLine>& lines) {
    return std::any_of(lines.begin(), lines.end(), [](const TokenizedLine& line) {
        return (is_param(line) || is_subckt(line) || is_call(line)) &&
               std::any_of(line.tokens.begin(), line.tokens.end(), has_quote);
    });
}

// numparam xpressn.c string_expr: a sequence of quoted texts, string
// parameters and string parameters in braces, without blanks between them.
std::optional<std::string> string_expr(const std::string& t, const Strings& strings) {
    const auto first = [](char c) {
        return c == '_' || std::isalpha(static_cast<unsigned char>(c)) != 0;
    };
    const auto next = [&](char c) {
        return first(c) || std::isdigit(static_cast<unsigned char>(c)) != 0;
    };
    std::size_t i = 0;
    while (i < t.size() && (t[i] == ' ' || t[i] == '\t')) ++i;
    std::optional<std::string> out;
    while (i < t.size()) {
        if (t[i] == '"') {
            const std::size_t end = std::min(t.find('"', i + 1), t.size());
            out = out.value_or("") + t.substr(i + 1, end - i - 1);
            i = end + 1;
            continue;
        }
        std::size_t begin = i;
        if (t[i] == '{') {
            begin = i + 1;
            i = std::min(t.find('}', begin), t.size());
        } else {
            if (!first(t[i])) return std::nullopt;
            while (i < t.size() && next(t[i])) ++i;
        }
        const auto it = strings.find(lower(t.substr(begin, i - begin)));
        if (it == strings.end()) return std::nullopt;
        out = out.value_or("") + it->second;
        if (i < t.size() && t[i] == '}') ++i;
    }
    return out;
}

// string_expr of an assigned value, which can be one brace group.
std::optional<std::string> string_value(const std::string& value, const Strings& strings) {
    if (const auto text = string_expr(value, strings)) return text;
    if (value.size() > 2 && value.front() == '{' && value.back() == '}')
        return string_expr(value.substr(1, value.size() - 2), strings);
    return std::nullopt;
}

// The assignments among tokens[from...]: "a=b", "a= b", "a =b" and "a = b".
// The other tokens go to `rest`.
Assignments assignments(const std::vector<std::string>& tokens, std::size_t from,
                        std::vector<std::string>* rest = nullptr) {
    Assignments out;
    for (std::size_t i = from; i < tokens.size(); ++i) {
        const auto eq = tokens[i].find('=');
        std::string key, value;
        if (eq != std::string::npos && eq > 0) {
            key = tokens[i].substr(0, eq);
            value = tokens[i].substr(eq + 1);
            if (value.empty() && i + 1 < tokens.size()) value = tokens[++i];
        } else if (eq == std::string::npos && i + 1 < tokens.size() && tokens[i + 1][0] == '=') {
            key = tokens[i++];
            value = tokens[i].substr(1);
            if (value.empty() && i + 1 < tokens.size()) value = tokens[++i];
        } else {
            if (rest) rest->push_back(tokens[i]);
            continue;
        }
        out.emplace_back(lower(key), value);
    }
    return out;
}

// Move the entries of `from` that are string expressions into `strings`, in
// dependency order. Of two definitions of a name the last counts.
void take_strings(Assignments& from, Strings& strings) {
    std::set<std::string> taken;
    for (bool found = true; found;) {
        found = false;
        for (auto it = from.rbegin(); it != from.rend(); ++it) {
            if (taken.count(it->first)) continue;
            if (auto text = string_value(it->second, strings)) {
                strings[it->first] = *std::move(text);
                taken.insert(it->first);
                found = true;
            }
        }
    }
    std::erase_if(from, [&](const auto& a) { return taken.count(a.first) != 0; });
}

// Take the string definitions out of the .param cards of `lines`.
void take_param_cards(std::vector<TokenizedLine>& lines, Strings& strings) {
    Assignments all;
    int nested = 0;
    const auto each = [&](auto&& body) {
        nested = 0;
        for (auto& line : lines) {
            if (is_subckt(line)) ++nested;
            else if (!line.tokens.empty() && lower(line.tokens[0]).starts_with(".ends")) --nested;
            else if (nested <= 0 && is_param(line)) body(line);
        }
    };
    each([&](TokenizedLine& line) {
        for (auto& a : assignments(line.tokens, 1)) all.push_back(std::move(a));
    });
    for (const auto& [name, value] : all) strings.erase(name);  // a local name hides an outer one
    Assignments numbers = all;
    take_strings(numbers, strings);
    if (numbers.size() == all.size()) return;
    each([&](TokenizedLine& line) {
        std::vector<std::string> tokens{line.tokens[0]};
        bool changed = false;
        for (const auto& [name, value] : assignments(line.tokens, 1, &tokens)) {
            if (strings.count(name)) changed = true;
            else tokens.push_back(name + "=" + value);
        }
        if (changed) line.tokens = std::move(tokens);
    });
    std::erase_if(lines, [](const TokenizedLine& l) { return is_param(l) && l.tokens.size() == 1; });
}

// nupa_substitute for the brace groups of a card that are string expressions.
// inp_fix_param_values has put braces around every value that is not a
// number. .param, .subckt and X cards keep the text as a quoted value.
void paste_card(TokenizedLine& line, const Strings& strings) {
    if (strings.empty() || line.tokens.empty()) return;
    std::string text;
    for (const auto& t : line.tokens) text += (text.empty() ? "" : " ") + t;
    text = inp_fix_param_values_text(inp_remove_ws(text));
    const bool quoted = is_param(line) || is_subckt(line) || is_call(line);
    const bool model = lower(line.tokens[0]) == ".model";
    bool changed = false;
    std::string out;
    for (std::size_t p = 0; p < text.size();) {
        if (text[p] != '{') {
            out += text[p++];
            continue;
        }
        std::size_t end = p;
        for (int depth = 0; end < text.size(); ++end) {
            if (text[end] == '{') ++depth;
            else if (text[end] == '}' && --depth == 0) break;
        }
        const std::string group = text.substr(p, end + 1 - p);
        const auto pasted = end < text.size() ? string_expr(text.substr(p + 1, end - p - 1), strings)
                                              : std::nullopt;
        if (pasted) {
            // A quoted value of a .model card is the same text to it, and it
            // is not read as an expression.
            const char c = pasted->empty() ? '"' : (*pasted)[0];
            const bool number = std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '+' ||
                                c == '-' || c == '.' || c == '[' || c == '<';
            const bool quote = quoted || (model && !number);
            out += quote ? '"' + *pasted + '"' : *pasted;
            changed = true;
        } else {
            out += group;
        }
        p = end + 1;
    }
    if (!changed) return;
    line.tokens = split_card_tokens(out);
    std::vector<TokenizedLine> one{std::move(line)};
    join_quoted_tokens(one);
    line = std::move(one[0]);
}

class Paster {
public:
    explicit Paster(Defs& defs) : defs_(defs) {}

    void cards(std::vector<TokenizedLine>& lines, const Strings& strings, int depth) {
        for (auto& line : lines) {
            paste_card(line, strings);
            if (is_call(line)) call(line, strings, depth);
        }
    }

private:
    void call(TokenizedLine& line, const Strings& outer, int depth) {
        if (depth > kMaxDepth) return;
        std::size_t end = 1;
        while (end < line.tokens.size() && lower(line.tokens[end]) != "params:" &&
               line.tokens[end].find('=') == std::string::npos)
            ++end;
        std::size_t at = end - 1;
        while (at > 0 && !defs_.count(lower(line.tokens[at]))) --at;
        if (at == 0) return;
        const std::string name = lower(line.tokens[at]);

        std::vector<std::string> kept(line.tokens.begin(),
                                      line.tokens.begin() + static_cast<std::ptrdiff_t>(at) + 1);
        Assignments values = assignments(line.tokens, at + 1, &kept);
        const auto strings_begin =
            std::stable_partition(values.begin(), values.end(), [](const auto& v) {
                return !string_value(v.second, {}).has_value();
            });
        const Assignments given(strings_begin, values.end());
        values.erase(strings_begin, values.end());

        const SubcircuitDef& def = defs_.at(name);
        Strings strings = outer;
        for (const auto& [key, value] : def.default_params) strings.erase(key);
        Assignments defaults = def.default_params;
        std::erase_if(defaults, [&](const auto& d) {
            const auto named = [&](const auto& v) { return v.first == d.first; };
            return std::any_of(given.begin(), given.end(), named) ||
                   std::any_of(values.begin(), values.end(), named);
        });
        for (const auto& [key, value] : given) strings[key] = *string_value(value, {});
        take_strings(defaults, strings);
        std::vector<TokenizedLine> body = def.body;
        take_param_cards(body, strings);
        if (strings.empty()) return;

        std::string id = name;
        for (const auto& [key, value] : strings) id += '\n' + key + '=' + value;
        auto [copy, inserted] = copies_.emplace(id, name + "@" + std::to_string(copies_.size()));
        const std::string copy_name = copy->second;
        if (inserted) {
            SubcircuitDef own = def;
            std::erase_if(own.default_params,
                          [&](const auto& d) { return strings.count(d.first) != 0; });
            cards(body, strings, depth + 1);
            own.body = std::move(body);
            own.string_params = strings;
            defs_.insert_or_assign(copy_name, std::move(own));
        }
        kept[at] = copy_name;
        for (const auto& [key, value] : values) kept.push_back(key + "=" + value);
        line.tokens = std::move(kept);
    }

    Defs& defs_;
    std::map<std::string, std::string> copies_;
};

}  // namespace

void join_quoted_tokens(std::vector<TokenizedLine>& lines) {
    for (auto& line : lines) {
        if (!(is_param(line) || is_subckt(line) || is_call(line))) continue;
        for (std::size_t i = 1; i + 1 < line.tokens.size(); ++i) {
            std::size_t end = i;
            const auto open = [&] {
                return std::count(line.tokens[i].begin(), line.tokens[i].end(), '"') % 2 != 0;
            };
            if (!open()) continue;
            // An unbalanced quote stays as it is.
            while (++end < line.tokens.size() && !has_quote(line.tokens[end])) {
            }
            if (end >= line.tokens.size()) break;
            for (std::size_t k = i + 1; k <= end; ++k) line.tokens[i] += ' ' + line.tokens[k];
            line.tokens.erase(line.tokens.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                              line.tokens.begin() + static_cast<std::ptrdiff_t>(end) + 1);
            if (open()) --i;
        }
    }
}

bool has_string_params(const std::vector<TokenizedLine>& lines) { return holds_string(lines); }

bool has_string_params(const Defs& defs) {
    return std::any_of(defs.begin(), defs.end(), [](const auto& entry) {
        const SubcircuitDef& def = entry.second;
        return std::any_of(def.default_params.begin(), def.default_params.end(),
                           [](const auto& p) { return has_quote(p.second); }) ||
               holds_string(def.body);
    });
}

std::map<std::string, std::string> paste_string_params(std::vector<TokenizedLine>& lines, Defs& defs) {
    Strings strings;
    take_param_cards(lines, strings);
    Paster(defs).cards(lines, strings, 0);
    return strings;
}

}  // namespace neospice
