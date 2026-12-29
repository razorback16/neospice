#include "parser/mos_binning.hpp"

#include "devices/model_card_utils.hpp"
#include "parser/tokenizer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <initializer_list>

namespace neospice {

namespace {

// inpgmod.c is_equal and in_range.
bool is_equal(double result, double expected) { return std::fabs(result - expected) < 1e-9; }

bool in_range(double value, double min, double max) {
    return is_equal(value, min) || is_equal(value, max) || (min < value && value < max);
}

// The INPmodType test of INPgetModBin: all BSIM3 and BSIM4 versions, HiSIM2
// and HiSIM_HV. INPdomodel (inpdomod.c) gives no type to a VERSION it does not
// know, and such a card is skipped.
bool binnable_type(const ModelCard& card) {
    const auto known_version = [&](std::initializer_list<const char*> prefixes) {
        const std::string version = ngspice_model_version(card);
        return version.find("default") != std::string::npos ||
               std::any_of(prefixes.begin(), prefixes.end(),
                           [&](const char* p) { return version.rfind(p, 0) == 0; });
    };
    switch (detect_mosfet_level(card)) {
    case 8: case 49:  // BSIM3
        return known_version({"3.0", "3.1", "3.2", "3.3"});
    case 14: case 54:  // BSIM4
        return known_version({"4.0", "4.1", "4.2", "4.3", "4.4", "4.5", "4.6", "4.7", "4.8"});
    case 68:  // HiSIM2
        return true;
    case 73:  // HiSIM_HV
        return known_version({"1.1", "1.2", "2.0", "2.1", "2.2"});
    default:
        return false;
    }
}

} // namespace

bool MosModelBin::holds(double l, double w) const {
    return in_range(l, lmin, lmax) && in_range(w, wmin, wmax);
}

std::size_t mos_bin_base_length(std::string_view name, std::size_t start) {
    std::size_t p = name.size();
    while (p > start && std::isdigit(static_cast<unsigned char>(name[p - 1]))) --p;
    if (p == name.size() || p <= start + 1 || name[p - 1] != '.') return 0;
    return p - 1;
}

std::optional<MosModelBin> mos_model_bin(const ModelCard& card) {
    if ((card.type != "nmos" && card.type != "pmos") || !binnable_type(card))
        return std::nullopt;
    // parse_line: a limit's value is the token after its name, 0 when it is
    // not a number, and the last assignment counts.
    static constexpr std::array<std::string_view, 4> names = {"lmin", "lmax", "wmin", "wmax"};
    std::array<std::optional<double>, 4> values;
    std::optional<double>* pending = nullptr;
    for (const auto& token : card.tokens) {
        if (pending) {
            *pending = token.number.value_or(0.0);
            pending = nullptr;
            continue;
        }
        const auto it = std::find(names.begin(), names.end(), token.text);
        if (it != names.end()) pending = &values[static_cast<std::size_t>(it - names.begin())];
    }
    for (const auto& v : values)
        if (!v) return std::nullopt;
    return MosModelBin{*values[0], *values[1], *values[2], *values[3]};
}

std::optional<Circuit::ModelCardHolder::MosBin> mos_bin_of_card(const ModelCard& card) {
    if (mos_bin_base_length(card.name) == 0) return std::nullopt;
    const auto bin = mos_model_bin(card);
    if (!bin) return std::nullopt;
    return Circuit::ModelCardHolder::MosBin{{bin->lmin, bin->lmax, bin->wmin, bin->wmax},
                                            card.source_order};
}

std::optional<MosBinSize> mos_bin_size(const std::vector<std::string>& tokens,
                                       std::size_t first, int wnflag) {
    static constexpr std::array<std::string_view, 4> names = {"l", "w", "nf", "wnflag"};
    std::array<std::optional<double>, 4> values;
    std::optional<double>* pending = nullptr;
    for (std::size_t i = first; i < tokens.size(); ++i) {
        const std::string& token = tokens[i];
        // INPgetNetTok: '=', '(', ')' and ',' separate names.
        for (std::size_t b = 0; b < token.size();) {
            b = token.find_first_not_of("=(),", b);
            if (b == std::string::npos) break;
            const std::size_t e = std::min(token.find_first_of("=(),", b), token.size());
            std::string word = token.substr(b, e - b);
            b = e;
            if (pending) {
                try {
                    *pending = parse_spice_number(word);
                } catch (const ParseError&) {
                    *pending = 0.0;  // INPevaluate on no number
                }
                pending = nullptr;
                continue;
            }
            std::transform(word.begin(), word.end(), word.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto it = std::find(names.begin(), names.end(), word);
            if (it != names.end())
                pending = &values[static_cast<std::size_t>(it - names.begin())];
        }
    }
    const auto& [l, w, nf, flag] = values;
    if (!l || !w) return std::nullopt;
    const double divisor = nf && (flag ? *flag != 0.0 : wnflag != 0) ? *nf : 1.0;
    return MosBinSize{*l, *w / divisor};
}

} // namespace neospice
