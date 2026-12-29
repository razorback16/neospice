#pragma once
// Template-based model card parameter conversion, shared by all UCB device
// model card files.  Eliminates ~30 lines of identical boilerplate per device.

#include "core/types.hpp"        // ParseError
#include "parser/temperature_model_card.hpp"
#include "parser/model_cards.hpp" // ModelCard
#include "parser/expression.hpp"
#include "devices/model_card_runtime.hpp"
#include <cmath>
#include <limits>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <functional>
#include <optional>
#include <vector>
#include <string>
#include <string_view>

namespace neospice {

// The VERSION text that ngspice 47 INPfindVer (inpfindv.c) reads from a
// .model line: the token after the "version" keyword, or "default" when the
// keyword is absent or has no value. One pair of quotes is removed.
// INPdomodel (inpdomod.c) selects the BSIM3, BSIM4 and HiSIM_HV
// implementation by the prefix of this text.
inline std::string ngspice_model_version(const ModelCard& card) {
    for (size_t i = 0; i < card.tokens.size(); ++i) {
        if (card.tokens[i].text != "version") continue;
        if (i + 1 >= card.tokens.size()) return "default";
        const ModelCardToken& value = card.tokens[i + 1];
        if (!value.text.empty()) {
            std::string text = value.text;
            if (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') &&
                text.back() == text.front())
                text = text.substr(1, text.size() - 2);
            return text;
        }
        if (value.number) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%g", *value.number);
            return buf;
        }
        return "default";
    }
    if (card.tokens.empty()) {
        // A card built in code has no source tokens, only numeric params.
        if (auto it = card.params.find("version"); it != card.params.end()) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%g", it->second);
            return buf;
        }
    }
    return "default";
}

// ---------------------------------------------------------------------------
// UCB IF_* data-type bit masks (identical across all device Shim namespaces).
// ---------------------------------------------------------------------------
namespace ucb_if {
    constexpr int REAL    = 0x01;
    constexpr int INTEGER = 0x02;
    constexpr int STRING  = 0x04;
    constexpr int FLAG    = 0x08;
    constexpr int OK      = 0;
} // namespace ucb_if

// ---------------------------------------------------------------------------
// ModelCardTypeEntry — describes a single accepted SPICE type string.
// ---------------------------------------------------------------------------
struct ModelCardTypeEntry {
    const char* spice_name;  // e.g. "nmos", "pmos", "njf", "nhfet"
    int         value;       // e.g. 1 for N-type, -1 for P-type
};

// ngspice 47 accepts a TEMPER expression on any model parameter: inp.c
// evaluates it once at the end of parsing, before CKTsetup, and again with
// com_altermod before every analysis (cktdojob.c). neospice applies the value
// when it prepares a temperature, which is after device setup. That is the
// same only for a parameter that setup does not read. Runtime updates must
// reach a device's temperature preprocessing without changing its allocated
// nodes or leaving setup-derived coefficients stale. A parameter outside this
// scope fails explicitly.
//
// Diode: DIOsetup (diosetup.c) reads only the parameters below beyond filling
// defaults. They size internal nodes and states (RS, RSW, RTH0, VP with TT),
// copy area-scaled values into instances (CJO, CJSW, IKF, IKR, IKP, AREA, PJ,
// the LEVEL=3 geometry), clamp or derive defaults (N for NBV, TLEV for EG),
// or select the model (LEVEL). Every other diode model parameter is read only
// by DIOtemp and the load and noise functions, so a deferred value is exact.
inline bool dio_setup_reads_model_parameter(std::string_view parameter) {
    static constexpr std::string_view setup_read[] = {
        "level", "rs", "rsw", "n", "ikf", "ik", "ikr", "ikp", "cjo", "cj0", "cj",
        "cjp", "cjsw", "area", "pj", "tlev", "tnom", "tref", "tt", "vp", "rth0",
        "lm", "lp", "wm", "wp", "xom", "xoi", "xm", "xp", "xw", "cond", "d"};
    for (auto name : setup_read)
        if (parameter == name) return true;
    return false;
}

inline bool supports_model_temperature_expression(std::string_view device,
                                                  std::string_view parameter) {
    if (device == "VDMOS")
        return parameter == "vto" || parameter == "kp" || parameter == "bv";
    if (device == "MOS1" || device == "MOS3")
        return parameter == "vto" || parameter == "kp";
    if (device == "BJT") return parameter == "bf";
    // IS is clamped to EPSMIN in setup; a deferred IS skips that clamp, which
    // only matters for IS below 1e-28 (the existing, tested IS path).
    if (device == "DIO")
        return parameter == "is" || !dio_setup_reads_model_parameter(parameter);
    return false;
}

// Validate the card.type string against an array of accepted type entries.
// Returns the matching entry's value on success; throws ParseError on failure.
template <std::size_t N>
int validate_model_type(const ModelCard& card,
                        const ModelCardTypeEntry (&entries)[N])
{
    for (const auto& e : entries) {
        if (card.type == e.spice_name) return e.value;
    }
    // Build expected-types string for the error message.
    std::string expected;
    for (std::size_t i = 0; i < N; ++i) {
        if (i > 0) expected += '/';
        for (const char* p = entries[i].spice_name; *p; ++p)
            expected += static_cast<char>(
                std::toupper(static_cast<unsigned char>(*p)));
    }
    throw ParseError("Model '" + card.name + "': unsupported type '" +
                     card.type + "' (expected " + expected + ")");
}

// ---------------------------------------------------------------------------
// INPgetValue integer conversion: (int)floor(0.5 + x) (inpgval.c).
// ---------------------------------------------------------------------------
inline int model_card_integer(const ModelCard& card, const std::string& key, double value) {
    const double rounded = std::floor(0.5 + value);
    if (!(rounded >= std::numeric_limits<int>::min() && rounded <= std::numeric_limits<int>::max()))
        throw ParseError("Model '" + card.name + "': integer parameter out of range for '" +
                         key + "'");
    return static_cast<int>(rounded);
}

// ---------------------------------------------------------------------------
// convert_model_card_params — ngspice 47 create_model (inpgmod.c).
//
// Walks the card's tokens in source order. Each name is looked up in the
// model table first, and the parameter's type decides which tokens it
// consumes (INPgetValue, inpgval.c):
//   real     the next token if it reads as a number, else 0 with the token
//            left to be read as the next name (INPevaluate restores it);
//   integer  as real, then (int)floor(0.5 + x);
//   flag     1, no token consumed;
//   string   the next token.
// "level" and "m" that are not model parameters take a number and are
// otherwise discarded. A name found in the instance table takes the next
// token whatever it is, and becomes an instance default when the parameter is
// settable. Any other name that is not a number is reported as
// "unrecognized parameter (name) - ignored" and the next token is read as a
// new name.
//
// Template parameters:
//   IfParm    — parameter-table entry type   (e.g. ns::Shim::IfParm)
//   IfValue   — parameter-value union type    (e.g. ns::Shim::IfValue)
//   UCBModel  — UCB model struct type
//   MParamFn  — callable: int(int, IfValue*, UCBModel*)
//
// string_value, when given, keeps the text of a string parameter (INPgetStr
// strips one pair of quotes) and returns a pointer that stays valid for the
// model's life; the parameter is then passed to mparam_fn as sValue. Without
// it a string parameter is skipped with a warning.
// ---------------------------------------------------------------------------
template <typename IfParm, typename IfValue, typename UCBModel, typename MParamFn>
void convert_model_card_params(
    const ModelCard& card,
    UCBModel& ucb,
    const IfParm* ptable,
    int ptable_size,
    MParamFn mparam_fn,
    const char* device_label,
    ModelCardRuntime* runtime = nullptr,
    const IfParm* itable = nullptr,
    int itable_size = 0,
    const std::function<const char*(std::string)>& string_value = {})
{
    constexpr int kIfSet = 0x200;
    constexpr int kRealVector = 0x10;
    std::vector<ModelCardToken> synthesized;
    if (card.tokens.empty() && !card.params.empty())
        synthesized = model_card_tokens_from_params(card);
    const std::vector<ModelCardToken>& tokens =
        card.tokens.empty() ? synthesized : card.tokens;

    auto find = [](const IfParm* table, int size, const std::string& name) -> const IfParm* {
        for (int i = 0; i < size; ++i)
            if (std::strcmp(table[i].keyword, name.c_str()) == 0) return &table[i];
        return nullptr;
    };
    auto is_number_text = [](const std::string& text) {
        // create_model: strtod(parm) consumed something -> no message.
        size_t p = (!text.empty() && (text[0] == '+' || text[0] == '-')) ? 1 : 0;
        return p < text.size() &&
            (std::isdigit(static_cast<unsigned char>(text[p])) || text[p] == '.');
    };

    std::string unrecognized;
    std::vector<std::pair<std::string, double>> defaults;
    size_t i = 0;
    // INPevaluate on the next token: a number (or a deferred TEMPER
    // expression, applied later) is consumed; anything else is left unread.
    auto take_number = [&](double& value) -> bool {
        if (i < tokens.size() && (tokens[i].number || tokens[i].deferred)) {
            value = tokens[i].number.value_or(0.0);
            ++i;
            return true;
        }
        value = 0.0;
        return false;
    };
    while (i < tokens.size()) {
        const ModelCardToken& token = tokens[i++];
        const std::string& name = token.text;
        if (name.empty()) continue;

        if (const IfParm* entry = find(ptable, ptable_size, name)) {
            const int dtype = entry->dataType & 0x1F;
            const bool deferred = i < tokens.size() && tokens[i].deferred;
            IfValue v{};
            if (dtype & ucb_if::FLAG) {
                v.iValue = 1;
            } else if (dtype & ucb_if::REAL) {
                take_number(v.rValue);
            } else if (dtype & ucb_if::INTEGER) {
                double value = 0.0;
                take_number(value);
                v.iValue = model_card_integer(card, name, value);
            } else if ((dtype & ucb_if::STRING) && string_value) {
                // INPgetValue IF_STRING: INPgetStr takes the next token,
                // without a surrounding pair of quotes.
                std::string text;
                if (i < tokens.size()) {
                    const ModelCardToken& value_token = tokens[i++];
                    if (!value_token.text.empty()) {
                        text = value_token.text;
                    } else if (value_token.number) {
                        char buf[32];
                        std::snprintf(buf, sizeof buf, "%g", *value_token.number);
                        text = buf;
                    }
                }
                if (!text.empty() && (text.front() == '"' || text.front() == '\'')) {
                    const char separator = text.front();
                    text.erase(0, 1);
                    const auto end = text.find(separator);
                    if (end != std::string::npos) text.erase(end);
                }
                v.sValue = string_value(std::move(text));
            } else if (dtype & ucb_if::STRING) {
                if (i < tokens.size()) ++i;
                std::fprintf(stderr,
                    "Warning: model '%s': string parameter '%s' not supported; "
                    "using default\n",
                    card.name.c_str(), name.c_str());
                continue;
            } else {
                // A vector reads numbers until one fails.
                if (dtype & kRealVector)
                    while (i < tokens.size() && tokens[i].number) ++i;
                continue;
            }
            // The temperature pass sets a TEMPER expression.
            if (deferred) continue;
            int rc = mparam_fn(entry->id, &v, &ucb);
            if (rc != ucb_if::OK) {
                throw ParseError("Model '" + card.name + "': " + device_label +
                                 "mParam failed for '" + name + "'");
            }
        } else if (name == "level" || name == "m") {
            // No instance default for level and multiplier: the number is
            // read and discarded (pass 1 already used LEVEL).
            double discarded = 0.0;
            take_number(discarded);
        } else if (const IfParm* entry = find(itable, itable_size, name)) {
            // INPgetTok takes the next token whatever it is; INPdevParse
            // converts it with INPgetValue for each instance.
            const ModelCardToken* value_token = i < tokens.size() ? &tokens[i] : nullptr;
            if (value_token) ++i;
            if (!(entry->dataType & kIfSet)) {
                std::fprintf(stderr,
                    "Ignoring attempt to set a default for read-only instance "
                    "parameter %s in model %s\n", entry->keyword, card.name.c_str());
                continue;
            }
            if (value_token && value_token->deferred)
                throw ParseError("Model '" + card.name + "': temperature-dependent instance "
                                 "default '" + name + "' is not implemented");
            const double number = value_token && value_token->number ? *value_token->number : 0.0;
            const int dtype = entry->dataType & 0x1F;
            double value;
            if (dtype & ucb_if::FLAG) value = 1.0;
            else if (dtype & ucb_if::REAL) value = number;
            else if (dtype & ucb_if::INTEGER) value = model_card_integer(card, name, number);
            else {
                std::fprintf(stderr,
                    "Warning: model '%s': instance default '%s' of this type is not "
                    "supported (ignored)\n", card.name.c_str(), name.c_str());
                continue;
            }
            defaults.emplace_back(name, value);
        } else if (!is_number_text(name)) {
            unrecognized += "unrecognized parameter (" + name + ") - ignored\n";
        }
    }
    if (!unrecognized.empty())
        std::fprintf(stderr, "Warning: Model issue in model %s (%s):\n%s",
                     card.name.c_str(), device_label, unrecognized.c_str());
    if (!defaults.empty()) {
        if (!runtime)
            throw ParseError("Model '" + card.name + "': instance defaults require a model runtime");
        // create_model prepends each default, and INPdevParse applies the
        // list from its head: the last default in the source is applied first.
        runtime->instance_defaults.assign(defaults.rbegin(), defaults.rend());
    }

    if (!card.temperature_expressions.empty()) {
        if (!runtime)
            throw ParseError("Model '" + card.name + "': temperature expressions require a model runtime");
        struct Update {
            const IfParm* entry;
            std::string key;
            std::string expression;
        };
        std::vector<Update> updates;
        for (auto it = card.temperature_expressions.rbegin();
             it != card.temperature_expressions.rend(); ++it) {
            const auto& [key, expression] = *it;
            const IfParm* entry = nullptr;
            for (int i = 0; i < ptable_size; ++i)
                if (key == ptable[i].keyword) { entry = &ptable[i]; break; }
            if (!entry) {
                std::fprintf(stderr, "Warning: model '%s': unknown %s parameter '%s' (ignored)\n",
                             card.name.c_str(), device_label, key.c_str());
                continue;
            }
            if (!supports_model_temperature_expression(device_label, key))
                throw ParseError("Model '" + card.name + "': temperature-dependent " +
                                 device_label + " parameter '" + key + "' is not implemented");
            const int dtype = entry->dataType & 0x1F;
            if (!(dtype & (ucb_if::REAL | ucb_if::INTEGER | ucb_if::FLAG)))
                throw ParseError("Model '" + card.name + "': non-numeric temperature expression for '" + key + "'");
            updates.push_back({entry, key, expression});
        }
        runtime->update_model_temperature =
            [model = &ucb, mparam_fn, updates = std::move(updates), name = card.name](double temperature) {
                const std::unordered_map<std::string, double> parameters{{"temper", temperature}};
                for (const auto& update : updates) {
                    const double val = temper_altermod_value(
                        eval_temperature_expression(update.expression, parameters));
                    if (!std::isfinite(val))
                        throw ParseError("Model '" + name + "': non-finite temperature expression for '" + update.key + "'");
                    IfValue value{};
                    const int dtype = update.entry->dataType & 0x1F;
                    if (dtype & ucb_if::REAL) value.rValue = val;
                    else if (dtype & ucb_if::INTEGER) {
                        // INPgetValue: (int)floor(0.5 + x).
                        const double rounded = std::floor(0.5 + val);
                        if (rounded < std::numeric_limits<int>::min() || rounded > std::numeric_limits<int>::max())
                            throw ParseError("Model '" + name + "': integer temperature expression out of range for '" + update.key + "'");
                        value.iValue = static_cast<int>(rounded);
                    }
                    else value.iValue = val != 0.0;
                    if (mparam_fn(update.entry->id, &value, model) != ucb_if::OK)
                        throw ParseError("Model '" + name + "': temperature update failed for '" + update.key + "'");
                }
            };
    }
}

} // namespace neospice
