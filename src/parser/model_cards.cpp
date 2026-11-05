#include "parser/model_cards.hpp"
#include "parser/expression.hpp"
#include <cmath>
#include "core/types.hpp"
#include "devices/switch.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <cctype>

namespace neospice {

static std::string to_lower(const std::string& s) {
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}

ModelCard parse_model_card(const std::vector<std::string>& tokens,
                          const std::unordered_map<std::string, double>& params,
                          bool pspice_temperature_alias) {
    // tokens[0] = ".model", tokens[1] = name, tokens[2..] = TYPE(key=val ...)
    if (tokens.size() < 3) {
        throw ParseError(".model: insufficient tokens");
    }

    ModelCard card;
    card.name = tokens[1];

    // Join remaining tokens to handle TYPE(k=v k=v) or TYPE ( k=v )
    std::string rest;
    for (size_t i = 2; i < tokens.size(); ++i) {
        if (!rest.empty()) rest += ' ';
        rest += tokens[i];
    }

    // PSpice AKO: (A Kind Of) model inheritance.
    // Format: .MODEL FASTD AKO: BASED D(IS=2n RS=0.1)
    // After joining tokens[2..], rest may start with "AKO: BASED ..."
    {
        std::string rest_lower = to_lower(rest);
        // Check for "ako:" prefix (possibly with leading whitespace already trimmed)
        size_t ako_pos = rest_lower.find("ako:");
        if (ako_pos == 0) {
            // Skip past "AKO:" and any whitespace
            size_t pos = 4; // length of "ako:"
            while (pos < rest.size() && std::isspace(static_cast<unsigned char>(rest[pos])))
                ++pos;
            // Next token is the base model name
            size_t name_start = pos;
            while (pos < rest.size() && !std::isspace(static_cast<unsigned char>(rest[pos])))
                ++pos;
            if (name_start == pos) {
                throw ParseError(".model AKO: missing base model name");
            }
            card.ako_base = rest.substr(name_start, pos - name_start);
            // Skip whitespace after base name
            while (pos < rest.size() && std::isspace(static_cast<unsigned char>(rest[pos])))
                ++pos;
            // Remainder is TYPE(params...) or empty
            rest = rest.substr(pos);
        }
    }

    // INPgetTok reads the model type as one token; optional parentheses
    // delimit parameters, not the end of the type-and-prefix field. Keep
    // parameters on either side of the group (e.g. NPN LEVEL=4(IS=...) TD=1n).
    const size_t type_end = rest.find_first_of(" \t\r\n(),=");
    const std::string type_str = rest.substr(0, type_end);
    const std::string params_str = type_end == std::string::npos ?
        std::string{} : rest.substr(type_end);
    card.type = to_lower(type_str);

    // Normalize PSpice model type aliases
    if (card.type == "res") card.type = "r";
    else if (card.type == "cap") card.type = "c";
    else if (card.type == "ind") card.type = "l";
    else if (card.type == "vswitch") card.type = "sw";
    else if (card.type == "iswitch") card.type = "csw";

    // Parse parameters across optional parenthesized groups and bare fields.
    if (!params_str.empty()) {

        // Split only outside balanced expressions. Parentheses and commas
        // inside braces or quotes belong to the expression, not the card.
        std::vector<std::string> ptokens;
        std::string token;
        int braces = 0;
        char quote = 0;
        auto flush = [&] {
            if (!token.empty()) { ptokens.push_back(std::move(token)); token.clear(); }
        };
        for (char c : params_str) {
            if (quote) {
                token += c;
                if (c == quote) quote = 0;
            } else if (c == '\'' || c == '"') {
                quote = c; token += c;
            } else if (c == '{') {
                ++braces; token += c;
            } else if (c == '}') {
                if (braces == 0) throw ParseError("Model '" + card.name + "': unmatched '}'");
                --braces; token += c;
            } else if (braces) {
                token += c;
            } else if (c == '=') {
                flush(); ptokens.emplace_back("=");
            } else if (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '(' || c == ')') {
                flush();
            } else {
                token += c;
            }
        }
        if (braces || quote) throw ParseError("Model '" + card.name + "': unterminated expression");
        flush();

        // ngspice 47 create_model (inpgmod.c) reads each parameter name with
        // INPgetTok, which skips '=' as a separator, and then reads the value
        // with INPgetValue/INPevaluate, which skips a leading '=' as well. The
        // '=' is therefore optional: "IS=1e-14", "IS 1e-14" and "IS(1e-14)"
        // are the same assignment. A name that parses as a number is not a
        // parameter and is dropped without a warning.
        //
        // A name with no value after it is kept as a flag (value 1.0, e.g.
        // LTRA nocontrol, VDMOS pchan) and recorded in valueless_params. For a
        // real or integer parameter ngspice's INPevaluate fails on the next
        // token, leaves it unread and stores 0; convert_model_card_params
        // applies that rule because only the device table knows the type.
        // After each value, check for PSpice DEV/LOT tolerance annotations.
        auto is_value_token = [&](const std::string& tok) {
            if (tok.empty()) return false;
            const char c0 = tok[0];
            if (c0 == '{' || c0 == '\'' || c0 == '"') return true;
            // INPevaluate: optional sign, then a digit or '.'.
            size_t p = (c0 == '+' || c0 == '-') ? 1 : 0;
            if (p < tok.size() &&
                (std::isdigit(static_cast<unsigned char>(tok[p])) || tok[p] == '.'))
                return true;
            // A bare .param name is an expression in either form.
            return params.contains(to_lower(tok));
        };
        auto is_numeric_name = [](const std::string& tok) {
            // create_model: strtod(parm) consumed something -> no message.
            // Only digit-led numbers: no model keyword starts with one, while
            // strtod would also take the "inf"/"nan" prefix of a name.
            size_t p = (!tok.empty() && (tok[0] == '+' || tok[0] == '-')) ? 1 : 0;
            if (p >= tok.size() ||
                !(std::isdigit(static_cast<unsigned char>(tok[p])) || tok[p] == '.'))
                return false;
            char* end = nullptr;
            std::strtod(tok.c_str(), &end);
            return end != tok.c_str();
        };
        for (size_t i = 0; i < ptokens.size(); ) {
            if (ptokens[i] == "=") { ++i; continue; }
            std::string key = to_lower(ptokens[i]);
            size_t vi = i + 1;
            bool had_equals = false;
            while (vi < ptokens.size() && ptokens[vi] == "=") { ++vi; had_equals = true; }
            const bool has_value = vi < ptokens.size() &&
                (had_equals || is_value_token(ptokens[vi]));
            // The number is not a parameter name, and the token after it is
            // read as the next name, as create_model does.
            if (is_numeric_name(ptokens[i])) {
                i += 1;
                continue;
            }
            if (has_value) {
                const auto& value_token = ptokens[vi];
                std::string expression = value_token;
                const bool quoted = expression.size() >= 2 &&
                    ((expression.front() == '\'' && expression.back() == '\'') ||
                     (expression.front() == '"' && expression.back() == '"'));
                if (quoted) expression = expression.substr(1, expression.size() - 2);
                const bool is_expression = quoted || expression.find('{') != std::string::npos ||
                    params.contains(to_lower(expression));
                double val;
                if (is_expression) {
                    if (pspice_temperature_alias)
                        expression = canonical_temperature_expression(expression);
                    expression = subst_param_names(expression, params);
                    if (has_temperature_identifier(expression)) {
                        if (key == "level" || key == "t_measured" || key == "t_abs" ||
                            key == "t_rel_global" || key == "t_rel_local")
                            throw ParseError("Model '" + card.name + "': temperature-dependent '" + key + "' is not supported");
                        card.temperature_expressions.emplace_back(key, std::move(expression));
                        i = vi + 1;
                        continue;
                    }
                    val = eval_expression(expression, {}, true);
                } else {
                    try {
                        val = parse_spice_number(value_token);
                    } catch (const ParseError&) {
                        // Non-numeric metadata such as mfg=USSR is not an expression.
                        i = vi + 1;
                        continue;
                    }
                }
                if (!std::isfinite(val))
                    throw ParseError("Model '" + card.name + "': non-finite parameter '" + key + "'");
                // PSpice temperature metadata goes to dedicated fields only,
                // not the generic param map — the per-device parameter tables
                // don't know t_abs/t_measured/etc. and would warn "unknown".
                bool is_temp_meta = (key == "t_measured" || key == "t_abs" ||
                                     key == "t_rel_global" || key == "t_rel_local");
                if (!is_temp_meta) {
                    card.params[key] = val;
                    card.valueless_params.erase(key);
                }
                i = vi + 1;

                if (key == "t_measured")        card.t_measured = val;
                else if (key == "t_abs")        card.t_abs = val;
                else if (key == "t_rel_global") card.t_rel_global = val;
                else if (key == "t_rel_local")  card.t_rel_local = val;

                // Check for PSpice DEV/LOT tolerance annotations after value.
                // Format: DEV[/dist] value[%]  or  LOT[/dist] value[%]
                // A parameter can have both DEV and LOT in sequence.
                while (i < ptokens.size()) {
                    std::string maybe_tol = to_lower(ptokens[i]);
                    std::string tol_kind;
                    std::string tol_dist;
                    if (maybe_tol.size() >= 3 && maybe_tol.substr(0, 3) == "dev") {
                        tol_kind = "dev";
                        if (maybe_tol.size() > 3 && maybe_tol[3] == '/') {
                            tol_dist = maybe_tol.substr(4);
                        }
                    } else if (maybe_tol.size() >= 3 && maybe_tol.substr(0, 3) == "lot") {
                        tol_kind = "lot";
                        if (maybe_tol.size() > 3 && maybe_tol[3] == '/') {
                            tol_dist = maybe_tol.substr(4);
                        }
                    } else {
                        break; // not a tolerance token
                    }
                    ++i; // consume the DEV/LOT token

                    if (i >= ptokens.size()) break; // malformed, stop

                    // Next token is the tolerance value, possibly with '%'
                    std::string val_tok = ptokens[i];
                    bool is_pct = false;
                    if (!val_tok.empty() && val_tok.back() == '%') {
                        is_pct = true;
                        val_tok.pop_back();
                    }
                    double tol_val;
                    try {
                        tol_val = parse_spice_number(val_tok);
                    } catch (const ParseError&) {
                        break; // non-numeric tolerance value, stop parsing tolerances
                    }
                    ++i; // consume the value token

                    ToleranceAnnotation ta;
                    ta.param_name = key;
                    ta.kind = tol_kind;
                    ta.distribution = tol_dist;
                    ta.value = tol_val;
                    ta.is_percent = is_pct;
                    card.tolerances.push_back(std::move(ta));
                }
            } else {
                // Bare token — flag parameter (e.g., nocontrol, steplimit)
                card.params[key] = 1.0;
                card.valueless_params.insert(key);
                i += 1;
            }
        }
    }

    return card;
}

// ---------------------------------------------------------------------------
// detect_mosfet_level — return the LEVEL from a NMOS/PMOS .model card.
// ---------------------------------------------------------------------------
int model_level_value(double value) {
    if (!(value > -2147483649.0 && value < 2147483648.0)) return -1;
    return static_cast<int>(value);
}

int detect_mosfet_level(const ModelCard& card) {
    auto it = card.params.find("level");
    if (it == card.params.end()) return 1;  // default MOS1 (matches ngspice)
    return model_level_value(it->second);
}

// ---------------------------------------------------------------------------
// to_switch_model — parse a .model SW or CSW card into a SwitchModel.
// ---------------------------------------------------------------------------
SwitchModel to_switch_model(const ModelCard& card) {
    if (!card.temperature_expressions.empty())
        throw ParseError("Model '" + card.name + "': temperature expressions for this model type are not implemented");
    SwitchModel model;
    model.name = card.name;

    if (card.type == "sw") {
        model.is_voltage_controlled = true;
    } else if (card.type == "csw") {
        model.is_voltage_controlled = false;
    } else {
        throw ParseError(
            "Model '" + card.name + "': unsupported switch type '" + card.type +
            "' (only SW/CSW supported)");
    }

    bool has_vt = false, has_vh = false;
    double von = 0.0, voff = 0.0;
    bool has_von = false, has_voff = false;

    for (const auto& [key, val] : card.params) {
        if (model.is_voltage_controlled) {
            if      (key == "vt")   { model.Vt = val; has_vt = true; }
            else if (key == "vh")   { model.Vh = val; has_vh = true; }
            else if (key == "von")  { von = val; has_von = true; }
            else if (key == "voff") { voff = val; has_voff = true; }
            else if (key == "ron")  model.Ron  = val;
            else if (key == "roff") model.Roff = val;
        } else {
            if      (key == "it")   { model.Vt = val; has_vt = true; }
            else if (key == "ih")   { model.Vh = val; has_vh = true; }
            else if (key == "ion")  { von = val; has_von = true; }
            else if (key == "ioff") { voff = val; has_voff = true; }
            else if (key == "ron")  model.Ron  = val;
            else if (key == "roff") model.Roff = val;
        }
    }

    // PSpice uses Von/Voff with smooth transition; ngspice uses Vt/Vh with
    // abrupt 4-state hysteresis.  When Von/Voff are specified, enable smooth
    // mode and also compute Vt/Vh for backwards compatibility.
    if (has_von && has_voff) {
        model.smooth = true;
        model.Von  = von;
        model.Voff = voff;
        model.control_input_resistance = 1e12;
        // cm_pswitch clamps these limits before evaluating its log-linear
        // transfer (xtradev/pswitch/cfunc.mod).
        model.Ron = std::max(model.Ron, 1e-3);
        model.Roff = std::min(model.Roff, 1e12);
        if (!has_vt) model.Vt = (von + voff) / 2.0;
        if (!has_vh) model.Vh = (von - voff) / 2.0;
    }

    return model;
}

// ---------------------------------------------------------------------------
// to_resistor_model — parse a .model R card into a ResistorModel.
// ---------------------------------------------------------------------------
ResistorModel to_resistor_model(const ModelCard& card) {
    if (!card.temperature_expressions.empty())
        throw ParseError("Model '" + card.name + "': temperature expressions for this model type are not implemented");
    ResistorModel m;
    for (const auto& [key, val] : card.params) {
        if (key == "tc1") m.tc1 = val;
        else if (key == "tc2") m.tc2 = val;
        else if (key == "rac") m.rac = val;
        else if (key == "kf") m.kf = val;
        else if (key == "af") m.af = val;
        else if (key == "tnom") m.tnom = val + 273.15;
    }
    return m;
}

// ---------------------------------------------------------------------------
// to_capacitor_model — parse a .model C card into a CapacitorModel.
// ---------------------------------------------------------------------------
CapacitorModel to_capacitor_model(const ModelCard& card) {
    if (!card.temperature_expressions.empty())
        throw ParseError("Model '" + card.name + "': temperature expressions for this model type are not implemented");
    CapacitorModel m;
    for (const auto& [key, val] : card.params) {
        if (key == "tc1") m.tc1 = val;
        else if (key == "tc2") m.tc2 = val;
        else if (key == "vc1") m.vc1 = val;
        else if (key == "vc2") m.vc2 = val;
        else if (key == "tnom") m.tnom = val + 273.15;
    }
    return m;
}

// ---------------------------------------------------------------------------
// to_inductor_model — parse a .model L card into an InductorModel.
// ---------------------------------------------------------------------------
InductorModel to_inductor_model(const ModelCard& card) {
    if (!card.temperature_expressions.empty())
        throw ParseError("Model '" + card.name + "': temperature expressions for this model type are not implemented");
    InductorModel m;
    for (const auto& [key, val] : card.params) {
        if (key == "tc1") m.tc1 = val;
        else if (key == "tc2") m.tc2 = val;
        else if (key == "tnom") m.tnom = val + 273.15;
    }
    return m;
}

} // namespace neospice
