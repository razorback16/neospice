#include "parser/conditionals.hpp"
#include "core/types.hpp"
#include "parser/expression.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace neospice {

namespace {

std::string lower(const std::string& s) {
    std::string r = s;
    std::transform(r.begin(), r.end(), r.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return r;
}

bool starts_with(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}

std::string joined(const TokenizedLine& line) {
    std::string text;
    for (const auto& token : line.tokens) {
        if (!text.empty()) text += ' ';
        text += token;
    }
    return text;
}

// recifeval tests atoi() of the number numparam wrote ("%.15e"-style): it is
// the leading mantissa digit, nonzero for every finite nonzero value, and 0
// for zero, "nan" and "inf".
bool condition_true(double value) {
    return std::isfinite(value) && value != 0.0;
}

} // namespace

DotIfKind dot_if_kind(const std::vector<std::string>& tokens) {
    if (tokens.empty() || tokens[0].empty() || tokens[0][0] != '.') return DotIfKind::None;
    const std::string first = lower(tokens[0]);
    // recifeval tests these with ciprefix in this order; ".else" also
    // matches ".elseif", which is tested first.
    if (starts_with(first, ".if") &&
        (first.size() == 3 || first[3] == '(' || first[3] == '{'))
        return DotIfKind::If;
    if (starts_with(first, ".elseif")) return DotIfKind::ElseIf;
    if (starts_with(first, ".else")) return DotIfKind::Else;
    if (starts_with(first, ".endif")) return DotIfKind::EndIf;
    return DotIfKind::None;
}

std::string dot_if_condition(const TokenizedLine& line) {
    const std::string text = joined(line);
    const auto open = text.find('(');
    const auto close = text.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close < open)
        throw ParseError("Line " + std::to_string(line.line_number) +
                         ": Bad syntax in netlist line " + text);
    return text.substr(open + 1, close - open - 1);
}

TokenizedLine substitute_dot_if(const TokenizedLine& line,
                                const std::unordered_map<std::string, double>& params) {
    const std::string condition = dot_if_condition(line);
    double value;
    try {
        value = eval_expression_unchecked(condition, params);
    } catch (const ParseError& e) {
        throw ParseError("Line " + std::to_string(line.line_number) +
                         ": cannot evaluate condition '" + condition + "': " + e.what());
    }
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.17g", value);
    TokenizedLine out;
    out.line_number = line.line_number;
    out.tokens.push_back(dot_if_kind(line.tokens) == DotIfKind::If ? ".if" : ".elseif");
    out.tokens.push_back("(" + std::string(buffer) + ")");
    return out;
}

int dot_if_balance(const std::vector<TokenizedLine>& lines) {
    int balance = 0;
    for (const auto& line : lines) {
        if (line.tokens.empty() || line.tokens[0].empty()) continue;
        const std::string first = lower(line.tokens[0]);
        if (starts_with(first, ".if")) ++balance;
        else if (starts_with(first, ".endif")) --balance;
    }
    return balance;
}

std::vector<TokenizedLine> apply_dot_if(std::vector<TokenizedLine> lines,
                                        const std::unordered_map<std::string, double>& params) {
    bool any = false;
    for (const auto& line : lines)
        if (dot_if_kind(line.tokens) != DotIfKind::None) { any = true; break; }
    if (!any) return lines;

    const size_t n = lines.size();
    std::vector<bool> removed(n, false);
    bool unterminated = false;

    auto truth = [&](size_t index) {
        const std::string condition = dot_if_condition(lines[index]);
        try {
            return condition_true(eval_expression_unchecked(condition, params));
        } catch (const ParseError& e) {
            throw ParseError("Line " + std::to_string(lines[index].line_number) +
                             ": cannot evaluate condition '" + condition + "': " + e.what());
        }
    };
    // ngspice consumes these before dotifeval; they are never conditional.
    auto unconditional = [&](size_t index) {
        if (lines[index].tokens.empty()) return true;
        const std::string first = lower(lines[index].tokens[0]);
        return first == ".param" || first == ".params" || first == ".func" ||
               first == ".global";
    };
    auto drop = [&](size_t index) {
        if (!unconditional(index)) removed[index] = true;
    };
    auto control = [&](size_t index) {
        return removed[index] ? DotIfKind::None : dot_if_kind(lines[index].tokens);
    };

    // recifeval (inp.c), line by line. A nested .if is evaluated where it
    // stands; afterwards its own control lines are comments, and the outer
    // block applies its state to the lines the inner block kept.
    auto recifeval = [&](auto& self, size_t start) -> void {
        bool iftrue = truth(start);
        bool elseiftrue = false, elsetrue = false;
        bool iffound = true, elseiffound = false, elsefound = false;
        removed[start] = true;
        for (size_t i = start + 1; i < n; ++i) {
            const DotIfKind kind = control(i);
            if (kind == DotIfKind::If) {
                self(self, i);
            } else if (kind == DotIfKind::ElseIf && !elseiftrue) {
                elsefound = false;
                elseiffound = true;
                iffound = false;
                removed[i] = true;
                if (!iftrue) elseiftrue = truth(i);
            } else if (kind == DotIfKind::ElseIf || kind == DotIfKind::Else) {
                // ciprefix(".else") also takes an .elseif after a true one.
                elsefound = true;
                elseiffound = false;
                iffound = false;
                if (!iftrue && !elseiftrue) elsetrue = true;
                removed[i] = true;
            } else if (kind == DotIfKind::EndIf) {
                removed[i] = true;
                return;
            } else if ((iffound && !iftrue) || (elseiffound && !elseiftrue) ||
                       (elsefound && !elsetrue)) {
                drop(i);
            }
        }
        unterminated = true;
    };

    for (size_t i = 0; i < n; ++i)
        if (control(i) == DotIfKind::If) recifeval(recifeval, i);

    // A missing .endif comments out the rest of the deck, as recifeval does.
    // The mismatch message is count-based; see dot_if_count_mismatch.
    (void)unterminated;

    std::vector<TokenizedLine> kept;
    kept.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (removed[i]) continue;
        const DotIfKind kind = dot_if_kind(lines[i].tokens);
        if (kind != DotIfKind::None)
            // A control line outside any .if block stays in ngspice's deck and
            // is then fatal there.
            throw ParseError("Line " + std::to_string(lines[i].line_number) +
                             ": unimplemented dot command '" + lower(lines[i].tokens[0]) + "'");
        kept.push_back(std::move(lines[i]));
    }
    return kept;
}

} // namespace neospice
