#include "parser/xspice_a_card.hpp"

#include "parser/tokenizer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace neospice::xspice {

namespace {

bool mif_space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

// The separators MIFgettok skips before and after a token
// (mifutil.c:68-71): white space, '=', '(', ')' and ','.
bool mif_skip(char c) {
    return mif_space(c) || c == '=' || c == '(' || c == ')' || c == ',';
}

}  // namespace

void MifTokenReader::skip_separators() {
    while (pos_ < s_.size() && mif_skip(s_[pos_])) ++pos_;
}

// MIFgettok (mifutil.c:62-135).
std::optional<std::string> MifTokenReader::gettok() {
    skip_separators();
    if (pos_ >= s_.size()) return std::nullopt;
    const char c = s_[pos_];
    switch (c) {
    case '<': case '>': case '[': case ']': case '~': case '%': {
        ++pos_;
        skip_separators();
        return std::string(1, c);
    }
    default:
        break;
    }
    if (c == '"') {
        // gettok_char(s, '"', FALSE, FALSE) (misc/string.c:756-815): skip
        // white space, read up to the quote; no closing quote gives NULL.
        ++pos_;
        while (pos_ < s_.size() && mif_space(s_[pos_])) ++pos_;
        if (pos_ >= s_.size()) return std::nullopt;
        const std::size_t beg = pos_;
        while (pos_ < s_.size() && s_[pos_] != '"') ++pos_;
        if (pos_ >= s_.size()) return std::nullopt;
        std::string tok(s_.substr(beg, pos_ - beg));
        ++pos_;  // the closing quote
        skip_separators();
        return tok;
    }
    const std::size_t beg = pos_;
    while (pos_ < s_.size()) {
        const char d = s_[pos_];
        if (mif_space(d) || d == '=' || d == '%' || d == '(' || d == ')' || d == ',' ||
            d == '[' || d == ']' || d == '<' || d == '>' || d == '~')
            break;
        ++pos_;
    }
    std::string tok(s_.substr(beg, pos_ - beg));
    skip_separators();
    return tok;
}

// get_string (mifgetvalue.c:71-108): a string value of a .model card; only
// '"' and, in an array, ']' end it.
MifToken MifTokenReader::get_string(bool is_array) {
    MifToken t;
    while (pos_ < s_.size() && mif_space(s_[pos_])) ++pos_;
    if (pos_ < s_.size() && s_[pos_] == '"') {
        ++pos_;
        while (pos_ < s_.size() && mif_space(s_[pos_])) ++pos_;
        const std::size_t beg = pos_;
        while (pos_ < s_.size() && s_[pos_] != '"') ++pos_;
        if (pos_ < s_.size()) {
            t.text = std::string(s_.substr(beg, pos_ - beg));
            ++pos_;
        }
    } else if (is_array && pos_ < s_.size() && s_[pos_] == ']') {
        ++pos_;
        t.type = MifTokenType::RArray;
        return t;
    } else {
        // `if (!*s)` tests the pointer, not the character: at the end of the
        // card the value is an empty string.
        const std::size_t beg = pos_;
        while (pos_ < s_.size() && !(mif_space(s_[pos_]) || (is_array && s_[pos_] == ']')))
            ++pos_;
        t.text = std::string(s_.substr(beg, pos_ - beg));
    }
    t.type = MifTokenType::String;
    return t;
}

// MIFget_token (mifutil.c:150-200).
MifToken MifTokenReader::get_token() {
    MifToken t;
    auto tok = gettok();
    if (!tok) {
        t.type = MifTokenType::None;
        return t;
    }
    t.text = std::move(*tok);
    if (t.text.empty()) {
        t.type = MifTokenType::String;
        return t;
    }
    switch (t.text[0]) {
    case '[': t.type = MifTokenType::LArray; break;
    case ']': t.type = MifTokenType::RArray; break;
    case '<': t.type = MifTokenType::LComplex; break;
    case '>': t.type = MifTokenType::RComplex; break;
    case '%': t.type = MifTokenType::Percent; break;
    case '~': t.type = MifTokenType::Tilde; break;
    default:
        t.type = t.text == "null" ? MifTokenType::Null : MifTokenType::String;
        break;
    }
    return t;
}

std::vector<std::string> mif_tokens(std::string_view text) {
    std::vector<std::string> out;
    MifTokenReader r(text);
    while (auto t = r.gettok()) out.push_back(std::move(*t));
    return out;
}

AHead read_a_head(std::string_view card_text) {
    // mif_inp2.c:206-221: the name, then the last token of the card.
    MifTokenReader r(card_text);
    AHead h;
    if (auto n = r.gettok()) h.name = *n;
    while (!r.at_end()) {
        auto t = r.gettok();
        h.model = t ? *t : std::string();
    }
    return h;
}

namespace {

// ------------------------------------------------------------------------
// The .model card readers of MIFgetMod (spicelib/parser/inpgtok.c).

// INPgetTok (inpgtok.c:27-131) with gobble.
std::string inp_get_tok(std::string_view s, std::size_t& pos) {
    while (pos < s.size() && std::strchr(" \t\r=(),", s[pos]) != nullptr && s[pos] != '\0') ++pos;
    const std::size_t beg = pos;
    int signstate = 0;
    std::size_t p = pos;
    for (; p < s.size(); ++p) {
        const char c = s[p];
        if (c == ' ' || c == '\t' || c == '\r' || c == '=' || c == '(' || c == ')' || c == ',')
            break;
        if (c == '+' || c == '-') {
            if (signstate == 1 || signstate == 3) break;
            signstate += 1;
            continue;
        }
        if (c == '*' || c == '/' || c == '^') break;
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
            signstate = signstate > 1 ? 3 : 1;
        else if (std::tolower(static_cast<unsigned char>(c)) == 'e' && signstate == 1)
            signstate = 2;
        else
            signstate = 3;
    }
    if (p == beg && p < s.size()) ++p;  // "Weird items, 1 char"
    std::string tok(s.substr(beg, p - beg));
    pos = p;
    while (pos < s.size() && std::strchr(" \t\r=,", s[pos]) != nullptr) ++pos;
    return tok;
}

// INPgetNetTok (inpgtok.c:149-218) with gobble.
std::string inp_get_net_tok(std::string_view s, std::size_t& pos) {
    while (pos < s.size() && std::strchr(" \t=(),", s[pos]) != nullptr) ++pos;
    const std::size_t beg = pos;
    std::size_t p = pos;
    for (; p < s.size(); ++p) {
        const char c = s[p];
        if (c == ' ' || c == '\t' || c == '\r' || c == '=' || c == ',' || c == ')') break;
    }
    if (p == beg && p < s.size()) ++p;
    std::string tok(s.substr(beg, p - beg));
    pos = p;
    while (pos < s.size() && std::strchr(" \t\r=,", s[pos]) != nullptr) ++pos;
    return tok;
}

// INPevaluate(&token, &error, 1) (inpeval.c): a number with an optional
// sign and a scale suffix; nothing when the token does not start with a
// digit or '.' after the sign.
std::optional<double> inp_evaluate(const std::string& token) {
    // INPgetUTok ends the token at white space, '=', '(', ')' and ','.
    std::size_t end = 0;
    while (end < token.size() && std::strchr(" \t=(),", token[end]) == nullptr) ++end;
    const std::string t = token.substr(0, end);
    const std::size_t d = (!t.empty() && (t[0] == '+' || t[0] == '-')) ? 1 : 0;
    if (d >= t.size() || !(std::isdigit(static_cast<unsigned char>(t[d])) || t[d] == '.'))
        return std::nullopt;
    try {
        return parse_spice_number(t);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

// MIFget_integer (mifgetvalue.c:330-356).
int mif_get_integer(const std::string& token, const char** err) {
    *err = nullptr;
    errno = 0;
    char* endp = nullptr;
    const long l = std::strtol(token.c_str(), &endp, 0);
    if (!errno && *endp == '\0') return static_cast<int>(l);
    const auto v = inp_evaluate(token);
    if (!v) {
        *err = "Bad integer, octal, or hex value";
        return 0;
    }
    return static_cast<int>(std::floor(*v + 0.5));
}

// MIFget_boolean (mifgetvalue.c:308-325).
int mif_get_boolean(const std::string& token, const char** err) {
    *err = nullptr;
    if (token == "t" || token == "true") return 1;
    if (token == "f" || token == "false") return 0;
    const int i = mif_get_integer(token, err);
    if (!*err && (i == 1 || i == 0)) return i;
    *err = "Bad boolean value";
    return -1;
}

// MIFget_real (mifgetvalue.c:361-374).
double mif_get_real(const std::string& token, const char** err) {
    *err = nullptr;
    const auto v = inp_evaluate(token);
    if (!v) {
        *err = "Bad real value";
        return 0.0;
    }
    return *v;
}

// MIFget_complex (mifgetvalue.c:379-411).
AValue mif_get_complex(MifTokenType type, MifTokenReader& r, const char** err) {
    static const char* msg = "Bad complex value";
    *err = nullptr;
    AValue v;
    if (type != MifTokenType::LComplex) {
        *err = msg;
        return v;
    }
    MifToken t = r.get_token();
    if (t.type != MifTokenType::String) { *err = msg; return v; }
    auto re = inp_evaluate(t.text);
    if (!re) { *err = msg; return v; }
    v.rvalue = *re;
    t = r.get_token();
    if (t.type != MifTokenType::String) { *err = msg; return v; }
    auto im = inp_evaluate(t.text);
    if (!im) { *err = msg; return v; }
    v.imag = *im;
    t = r.get_token();
    if (t.type != MifTokenType::RComplex) { *err = msg; return v; }
    return v;
}

std::string fmt_g(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", v);
    return buf;
}

// check_int / check_double (mifmpara.c:54-93): a value outside the ifspec
// limits is clipped with a message on stderr.
int check_int(int v, const event::models::ParamSpec& p, const std::string& model,
              std::vector<std::string>& msgs) {
    if (p.has_lower_limit && v < p.lower_limit.ivalue) {
        msgs.push_back("Value " + std::to_string(v) + " below limit " +
                       std::to_string(p.lower_limit.ivalue) + " for parameter '" + p.name +
                       "' of model '" + model + "'.");
        v = p.lower_limit.ivalue;
    } else if (p.has_upper_limit && v > p.upper_limit.ivalue) {
        msgs.push_back("Value " + std::to_string(v) + " exceeds limit " +
                       std::to_string(p.upper_limit.ivalue) + " for parameter '" + p.name +
                       "' of model '" + model + "'.");
        v = p.upper_limit.ivalue;
    }
    return v;
}

// cmpp compiles a limit with printf("%e") (writ_ifs.c:1262-1290), so the
// value the check uses is rvalue_cmpp.
double check_double(double v, const event::models::ParamSpec& p, const std::string& model,
                    std::vector<std::string>& msgs) {
    if (p.has_lower_limit && v < p.lower_limit.rvalue_cmpp) {
        msgs.push_back("Value " + fmt_g(v) + " below limit " + fmt_g(p.lower_limit.rvalue_cmpp) +
                       " for parameter '" + p.name + "' of model '" + model + "'.");
        v = p.lower_limit.rvalue_cmpp;
    } else if (p.has_upper_limit && v > p.upper_limit.rvalue_cmpp) {
        msgs.push_back("Value " + fmt_g(v) + " exceeds limit " + fmt_g(p.upper_limit.rvalue_cmpp) +
                       " for parameter '" + p.name + "' of model '" + model + "'.");
        v = p.upper_limit.rvalue_cmpp;
    }
    return v;
}

}  // namespace

// MIFgetMod (mifgetmod.c:166-286), MIFgetValue (mifgetvalue.c:126-299) and
// MIFmParam (mifmpara.c:110-262).
AModel read_a_model(std::string_view text, const std::string& model_name,
                    const CodeModelSpec& spec) {
    AModel m;
    m.name = model_name;
    m.spec = &spec;
    m.type = spec.spice_model_name;
    m.params.resize(static_cast<std::size_t>(spec.num_params));

    std::size_t pos = 0;
    inp_get_tok(text, pos);      // ".model"
    inp_get_net_tok(text, pos);  // the model name
    inp_get_tok(text, pos);      // the model type
    while (pos < text.size()) {
        const std::string parm = inp_get_tok(text, pos);
        if (parm.empty()) break;  // may be the closing ')'
        int j = 0;
        for (; j < spec.num_params; ++j)
            if (parm == spec.params[j].name) break;
        if (j >= spec.num_params) {
            m.card_messages.push_back("MIF: unrecognized parameter (" + parm + ") - ignored");
            continue;
        }
        const auto& pi = spec.params[j];
        const bool is_array = pi.is_array;
        const auto fail = [&](const char* err) {
            throw ACardError("MIF-ERROR - model: " + model_name + " - " + err);
        };

        // MIFgetValue reads from the text after the keyword.
        const std::string_view sub = text.substr(pos);
        MifTokenReader r(sub);
        std::vector<AValue> values;
        if (is_array) {
            MifToken t = r.get_token();
            if (t.type != MifTokenType::LArray)
                fail("Array parameter expected - No array delimiter found");
        }
        for (;;) {
            MifToken t = pi.type == DataType::String ? r.get_string(is_array) : r.get_token();
            if (t.type == MifTokenType::None) fail("Unexpected end of model card");
            if (is_array && t.type == MifTokenType::RArray) {
                if (values.empty()) fail("Array parameter must have at least one value");
                break;
            }
            const char* err = nullptr;
            AValue v;
            switch (pi.type) {
            case DataType::Boolean: {
                const int b = mif_get_boolean(t.text, &err);
                v.bvalue = b != 0;
                v.ivalue = b;
                break;
            }
            case DataType::Integer:
                v.ivalue = mif_get_integer(t.text, &err);
                break;
            case DataType::Real:
                v.rvalue = mif_get_real(t.text, &err);
                break;
            case DataType::String:
            case DataType::Pointer:
                v.svalue = t.text;
                break;
            case DataType::Complex:
                v = mif_get_complex(t.type, r, &err);
                break;
            }
            if (err) fail(err);
            values.push_back(std::move(v));
            if (!is_array) break;
        }
        pos += sub.size() - r.rest().size();

        // MIFmParam.
        AParam& dst = m.params[static_cast<std::size_t>(j)];
        dst.is_null = false;
        int size = 1;
        if (is_array) {
            size = static_cast<int>(values.size());
            if (pi.has_lower_bound && size < pi.lower_bound) {
                m.limit_messages.push_back("Too few values for parameter '" + std::string(pi.name) +
                                           "' of model '" + model_name + "': " +
                                           (dst.element.empty() ? "fatal" : "overwriting") + ".");
                if (dst.element.empty())
                    // MIFmParam returns E_BADPARM, which MIFgetMod returns
                    // as INPerror(E_BADPARM) (spicelib/parser/sperror.c:44).
                    throw ACardError("no such parameter on this device or parameter is missing");
            } else if (pi.has_upper_bound && size > pi.upper_bound) {
                m.limit_messages.push_back("Too many values for parameter '" +
                                           std::string(pi.name) + "' of model '" + model_name +
                                           "': truncating.");
                size = pi.upper_bound;
            }
        }
        if (size > dst.size) {
            dst.size = size;
            dst.element.assign(static_cast<std::size_t>(size), AValue{});
        }
        for (int i = 0; i < size; ++i) {
            AValue v = values[static_cast<std::size_t>(i)];
            if (pi.type == DataType::Integer)
                v.ivalue = check_int(v.ivalue, pi, model_name, m.limit_messages);
            else if (pi.type == DataType::Real)
                v.rvalue = check_double(v.rvalue, pi, model_name, m.limit_messages);
            if (is_array && (pi.type == DataType::Integer || pi.type == DataType::Boolean))
                v.bvalue = v.ivalue != 0;  // the union members alias
            dst.element[static_cast<std::size_t>(i)] = std::move(v);
        }
    }

    // Consistency checks (mifgetmod.c:262-286).
    for (int i = 0; i < spec.num_params; ++i) {
        const auto& pi = spec.params[i];
        if (!m.params[static_cast<std::size_t>(i)].is_null) continue;
        if (!pi.null_allowed)
            throw ACardError("Null not allowed for parameter '" + std::string(pi.name) +
                             "' on model '" + model_name + "'.");
        if (pi.num_defaults == 0) {
            if (pi.type == DataType::String) continue;
            throw ACardError("Parameter '" + std::string(pi.name) + "' on model '" +
                             model_name + "' has no default.");
        }
    }
    return m;
}

namespace {

bool is_digital(PortType t) {
    return t == PortType::Digital || t == PortType::UserDefined;
}

// MIFget_port_type (mif_inp2.c:715-770). On entry `next` holds the port type
// identifier; on return it holds the token after it.
void get_port_type(MifTokenReader& r, MifToken& next, PortType& type, std::string& type_str,
                   const event::models::PortSpec& conn) {
    if (r.at_end()) throw ACardError("Missing connections on A device");
    if (next.type != MifTokenType::String) throw ACardError("Invalid port type specifier");
    const std::string temp = next.text;
    next = r.get_token();
    for (int i = 0; i < conn.num_allowed_types; ++i) {
        if (temp == conn.allowed_types[i].name) {
            type = conn.allowed_types[i].type;
            type_str = temp;
            return;
        }
    }
    // snprintf(mesg, 31, ...): at most 30 characters.
    std::string mesg = "Port type " + temp + " is invalid";
    if (mesg.size() > 30) mesg.resize(30);
    throw ACardError(mesg);
}

// MIFget_port (mif_inp2.c:790-966).
void get_port(MifTokenReader& r, MifToken& next, PortType type, const std::string& type_str,
              const event::models::PortSpec& conn, AConn& c, int port_num) {
    if (static_cast<int>(c.port.size()) <= port_num)
        c.port.resize(static_cast<std::size_t>(port_num) + 1);
    APort& p = c.port[static_cast<std::size_t>(port_num)];
    p.type = type;
    p.type_str = type_str;

    if (next.type == MifTokenType::Tilde) {
        if (!is_digital(type)) throw ACardError("ERROR - Tilde not allowed on analog nodes");
        p.invert = true;
        next = r.get_token();
        if (r.at_end()) throw ACardError("ERROR - Not enough ports");
    } else {
        p.invert = false;
    }

    if (next.type == MifTokenType::Null) {
        if (!conn.null_allowed) throw ACardError("NULL connection found where not allowed");
        p.is_null = true;
        next = r.get_token();
        return;
    }
    p.is_null = false;

    if (next.type != MifTokenType::String)
        throw ACardError("ERROR - Expected node/instance identifier");

    switch (type) {
    case PortType::Voltage: case PortType::DiffVoltage:
    case PortType::Current: case PortType::DiffCurrent:
    case PortType::Conductance: case PortType::DiffConductance:
    case PortType::Resistance: case PortType::DiffResistance:
        p.pos_node = next.text;
        break;
    case PortType::VsourceCurrent:
        p.vsource = next.text;
        break;
    case PortType::Digital:
    case PortType::UserDefined:
        // EVTtermInsert (xspice/evt/evttermi.c): the node of the event net.
        // Digital is the only node type of the in-scope models, and it can
        // be inverted, so EVTnode_insert finds no error here.
        p.pos_node = next.text;
        break;
    }

    next = r.get_token();

    switch (type) {
    case PortType::Voltage: case PortType::Current:
    case PortType::Conductance: case PortType::Resistance:
        p.neg_node = "0";
        break;
    case PortType::DiffVoltage: case PortType::DiffCurrent:
    case PortType::DiffConductance: case PortType::DiffResistance:
        if (r.at_end() || next.type != MifTokenType::String)
            throw ACardError("ERROR - Expected node identifier");
        p.neg_node = next.text;
        next = r.get_token();
        break;
    default:
        break;
    }
}

}  // namespace

// MIF_INP2A (mif_inp2.c:249-500).
AInstance read_a_instance(std::string_view card_text, const AModel& model) {
    const CodeModelSpec& spec = *model.spec;
    AInstance inst;
    const AHead head = read_a_head(card_text);
    inst.name = head.name;
    inst.model = head.model;
    if (head.model.empty()) throw ACardError("Missing model on A type device");

    // MIFinit_inst: every connection starts null with size 0.
    inst.conn.resize(static_cast<std::size_t>(spec.num_ports));

    MifTokenReader r(card_text);
    r.gettok();  // the instance name again
    MifToken next = r.get_token();

    PortType def_type = PortType::Voltage;
    std::string def_type_str;
    for (int i = 0; i < spec.num_ports; ++i) {
        const auto& ci = spec.ports[i];
        AConn& c = inst.conn[static_cast<std::size_t>(i)];
        if (r.at_end()) {
            if (i == 0 || !ci.null_allowed)
                throw ACardError("Encountered end of line before all required "
                                 "connections were found.");
            c.is_null = true;
            c.size = 0;
            continue;
        }
        if (next.type == MifTokenType::Percent) {
            next = r.get_token();
            get_port_type(r, next, def_type, def_type_str, ci);
        } else {
            def_type = ci.default_type;
            def_type_str = ci.default_type_name;
        }
        if (is_digital(def_type))
            inst.event_driven = true;
        else
            inst.analog = true;

        if (next.type == MifTokenType::Null) {
            if (!ci.null_allowed) throw ACardError("NULL connection found where not allowed");
            c.is_null = true;
            c.size = 0;
            next = r.get_token();
            continue;
        }
        c.is_null = false;

        if (!ci.is_array) {
            if (next.type == MifTokenType::LArray)
                throw ACardError("ERROR - Scalar connection expected, [ found");
            if (next.type == MifTokenType::RArray) throw ACardError("ERROR - Unexpected ]");
            get_port(r, next, def_type, def_type_str, ci, c, 0);
            c.size = 1;
        } else {
            if (next.type != MifTokenType::LArray)
                throw ACardError("Missing [, an array connection was expected");
            next = r.get_token();
            int j = 0;
            for (; next.type != MifTokenType::RArray && !r.at_end(); ++j) {
                if (next.type == MifTokenType::Percent) {
                    next = r.get_token();
                    get_port_type(r, next, def_type, def_type_str, ci);
                }
                if (next.type == MifTokenType::Null)
                    throw ACardError("NULL connection found where not allowed");
                if (next.type == MifTokenType::LArray)
                    throw ACardError("ERROR - Unexpected [ - Arrays of arrays not allowed");
                if (next.type == MifTokenType::RArray) throw ACardError("ERROR - Unexpected ]");
                get_port(r, next, def_type, def_type_str, ci, c, j);
            }
            if (r.at_end()) throw ACardError("Missing ] in array connection");
            if (j < 1) throw ACardError("Array connection must have at least one port");
            c.size = j;
            next = r.get_token();
        }
    }

    // Error checks (mif_inp2.c:445-500).
    if (next.text != head.model)
        throw ACardError("Too many connections -- expecting model name but encountered "
                         "other tokens.");
    for (int i = 0; i < spec.num_ports; ++i) {
        const auto& ci = spec.ports[i];
        const AConn& c = inst.conn[static_cast<std::size_t>(i)];
        if (c.is_null && !ci.null_allowed)
            throw ACardError("Null found for connection where not allowed");
        if (ci.has_lower_bound && c.size < ci.lower_bound)
            throw ACardError("Too few ports in connection");
        if (ci.has_upper_bound && c.size > ci.upper_bound)
            throw ACardError("Too many ports in connection");
    }
    for (int i = 0; i < spec.num_params; ++i) {
        const auto& pi = spec.params[i];
        const AParam& mp = model.params[static_cast<std::size_t>(i)];
        if (!mp.is_null && pi.is_array && pi.has_conn_ref &&
            inst.conn[static_cast<std::size_t>(pi.conn_ref)].size != mp.size)
            throw ACardError("Size of array parameter " + std::string(pi.name) + " on model " +
                             model.name + " does not match connection size");
    }
    return inst;
}

void apply_param_defaults(AModel& model, const std::vector<const AInstance*>& instances) {
    const CodeModelSpec& spec = *model.spec;
    for (int i = 0; i < spec.num_params; ++i) {
        AParam& p = model.params[static_cast<std::size_t>(i)];
        if (!p.is_null) continue;
        const auto& pi = spec.params[i];
        if (!pi.is_array) {
            p.size = 1;
        } else if (pi.has_conn_ref) {
            int max_size = 0;
            for (const AInstance* in : instances) {
                const int s = in->conn[static_cast<std::size_t>(pi.conn_ref)].size;
                if (s > max_size) max_size = s;
            }
            p.size = max_size;
        } else {
            int max_size = pi.num_defaults;
            if (pi.has_lower_bound && pi.lower_bound > max_size) max_size = pi.lower_bound;
            p.size = max_size;
        }
        p.element.assign(static_cast<std::size_t>(p.size), AValue{});
        if (pi.num_defaults == 0) continue;
        for (int j = 0; j < p.size; ++j) {
            const auto& dv = pi.defaults[j >= pi.num_defaults ? pi.num_defaults - 1 : j];
            AValue& v = p.element[static_cast<std::size_t>(j)];
            switch (pi.type) {
            case DataType::Boolean: v.bvalue = dv.bvalue; v.ivalue = dv.bvalue ? 1 : 0; break;
            case DataType::Integer: v.ivalue = dv.ivalue; break;
            case DataType::Real: v.rvalue = dv.rvalue_cmpp; break;
            case DataType::Complex: v.rvalue = dv.rvalue_cmpp; v.imag = dv.imag; break;
            case DataType::String:
            case DataType::Pointer: v.svalue = dv.svalue ? dv.svalue : ""; break;
            }
        }
    }
}

bool is_ngspice_code_model(std::string_view type) {
    // spice_model_name of every ifspec.ifs under ngspice 47 src/xspice/icm.
    static constexpr std::array<std::string_view, 85> kModels{
        "astate", "climit", "d_dt", "delay", "divide", "filesource", "gain", "hyst",
        "ilimit", "int", "limit", "mult", "multi_input_pwl", "oneshot", "ota", "pwl",
        "pwlts", "sine", "slew", "square", "summer", "s_xfer", "triangle", "xfer",
        "adc_bridge", "bidi_bridge", "dac_bridge", "d_and", "d_buffer", "d_cosim", "d_dff",
        "d_dlatch", "d_fdiv", "d_genlut", "d_inverter", "d_jkff", "d_lut", "d_nand",
        "d_nor", "d_open_c", "d_open_e", "d_or", "d_osc", "d_process", "d_pulldown",
        "d_pullup", "d_pwm", "d_ram", "d_source", "d_srff", "d_srlatch", "d_state",
        "d_tff", "d_tristate", "d_xnor", "d_xor", "spice2poly", "table2d", "table3d",
        "cpline", "cpmlin", "mlin", "msopen", "tline", "aswitch", "capacitoric", "cmeter",
        "core", "inductoric", "lcouple", "lmeter", "memristor", "potentiometer", "pswitch",
        "seegen", "sidiode", "zener", "d_to_real", "real_delay", "real_gain", "real_to_v",
        "", "", "", ""};
    if (type.empty()) return false;
    for (std::string_view m : kModels)
        if (!m.empty() && m == type) return true;
    return false;
}

const CodeModelSpec* find_lowered_code_model(std::string_view type) {
    for (std::size_t i = 0; i < kLoweredCodeModelSpecCount; ++i) {
        const std::string_view name = kLoweredCodeModelSpecs[i]->spice_model_name;
        if (name.size() != type.size()) continue;
        bool same = true;
        for (std::size_t k = 0; k < name.size() && same; ++k)
            same = std::tolower(static_cast<unsigned char>(name[k])) ==
                   std::tolower(static_cast<unsigned char>(type[k]));
        if (same) return kLoweredCodeModelSpecs[i];
    }
    return nullptr;
}

}  // namespace neospice::xspice
