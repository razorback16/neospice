// Elaboration of parsed XSPICE A instances into the event engine. See
// elaborate.hpp. The auto-bridge part translates ngspice 47
// xspice/evt/evtcheck_nodes.c function by function.
#include "event/elaborate.hpp"

#include "core/circuit.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/models/digital/factory.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace neospice::event {

namespace {

using models::DataType;
using models::Direction;
using models::PortType;
using xspice::AInstance;
using xspice::AModel;

// ------------------------------------------------------------ variables

// cp_unquote (frontend/quote.c): one pair of surrounding double quotes.
std::string cp_unquote(const std::string& s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') return s.substr(1, s.size() - 2);
    return s;
}

}  // namespace

const FrontEndVariable* FrontEndLookup::find(const std::string& name) const {
    // cp_getvar (variable.c:690-711): `variables` (set), then the circuit's
    // ci_vars (.options).
    if (auto it = set_.find(name); it != set_.end()) return &it->second;
    if (auto it = options_.find(name); it != options_.end()) return &it->second;
    return nullptr;
}

// variable.c:713-724: CP_BOOL matches a boolean only.
bool FrontEndLookup::get_bool(const std::string& name) const {
    const FrontEndVariable* v = find(name);
    return v && v->type == FrontEndVariable::Type::Bool;
}

// variable.c:722-756: CP_NUM, or a CP_REAL truncated.
std::optional<int> FrontEndLookup::get_num(const std::string& name) const {
    const FrontEndVariable* v = find(name);
    if (!v) return std::nullopt;
    if (v->type == FrontEndVariable::Type::Num) return v->num;
    if (v->type == FrontEndVariable::Type::Real) return static_cast<int>(v->real);
    return std::nullopt;
}

std::optional<double> FrontEndLookup::get_real(const std::string& name) const {
    const FrontEndVariable* v = find(name);
    if (!v) return std::nullopt;
    if (v->type == FrontEndVariable::Type::Real) return v->real;
    if (v->type == FrontEndVariable::Type::Num) return static_cast<double>(v->num);
    return std::nullopt;
}

// variable.c:731-742, 755-758: a string (unquoted), or a number printed with
// "%d" / a real with "%f".
std::optional<std::string> FrontEndLookup::get_string(const std::string& name) const {
    const FrontEndVariable* v = find(name);
    if (!v) return std::nullopt;
    char buf[64];
    switch (v->type) {
    case FrontEndVariable::Type::String: return cp_unquote(v->str);
    case FrontEndVariable::Type::Num:
        std::snprintf(buf, sizeof buf, "%d", v->num);
        return std::string(buf);
    case FrontEndVariable::Type::Real:
        std::snprintf(buf, sizeof buf, "%f", v->real);
        return std::string(buf);
    default: return std::nullopt;
    }
}

const std::vector<FrontEndVariable>* FrontEndLookup::get_list(const std::string& name) const {
    const FrontEndVariable* v = find(name);
    if (!v || v->type != FrontEndVariable::Type::List) return nullptr;
    return &v->list;
}

// inp.c:1374-1400 with cp_setparse (variable.c:387-555) per card. The token
// forms are those the tokenizer leaves on an .options card: `name`,
// `name=value`, `name = value`, `name =value`, `name= value`.
FrontEndVariables options_card_variables(const std::vector<std::vector<std::string>>& cards) {
    FrontEndVariables out;
    for (const auto& tk : cards) {
        // One card: cp_setparse prepends, so the last word of a name is
        // the one cp_getvar finds within the card.
        FrontEndVariables card;
        std::size_t i = 1;
        while (i < tk.size()) {
            std::string name = tk[i++];
            const bool has_eq = name.find('=') != std::string::npos;
            if ((i >= tk.size() || tk[i].empty() || tk[i][0] != '=') && !has_eq) {
                card[name] = FrontEndVariable::boolean();
                continue;
            }
            std::string val;
            if (i < tk.size() && tk[i] == "=") {
                ++i;
                if (i >= tk.size()) break;  // "bad set form"
                val = tk[i++];
            } else if (i < tk.size() && !tk[i].empty() && tk[i][0] == '=' && !has_eq) {
                val = tk[i++].substr(1);
            } else {
                const auto eq = name.find('=');
                val = name.substr(eq + 1);
                name = name.substr(0, eq);
                if (val.empty()) {
                    if (i >= tk.size()) break;  // "equals what?"
                    val = tk[i++];
                }
            }
            card[name] = set_command_value(val);
        }
        // Across cards the first card wins.
        for (auto& [name, v] : card) out.emplace(name, std::move(v));
    }
    return out;
}

std::string mif_instance_name(const std::string& t, std::size_t designator_pos,
                              const std::vector<std::uint32_t>& name_groups) {
    if (designator_pos == 0 || designator_pos >= t.size()) return t;
    // translate_inst_name (subckt.c:1131-1143): "<letter>." before each group
    // of instance names, then the card's own name.
    const char letter = t[designator_pos];
    const bool x = letter == 'x' || letter == 'X';
    std::string out;
    std::size_t from = 0;
    for (std::size_t g = 0; g <= name_groups.size(); ++g) {
        const std::size_t to = g < name_groups.size() ? name_groups[g] : designator_pos;
        if (to < from || to > designator_pos) break;
        if (!x) {
            out += letter;
            out += '.';
        }
        out.append(t, from, to - from);
        from = to;
    }
    return out + t.substr(from);
}

// ============================================================ auto-bridges

namespace {

// Mif_Dir_t (miftypes.h): MIF_IN, MIF_OUT, MIF_INOUT.
enum MifDir { kMifIn = 0, kMifOut = 1, kMifInout = 2 };

constexpr int kAbOff = 0;      // AB_OFF
constexpr int kAbSilent = 1;   // AB_SILENT
constexpr int kBig = 999990000;  // BIG
constexpr std::size_t kHeldSize = 256;  // sizeof bridge->held

// struct bridge (evtcheck_nodes.c:187-198). `family` is NULL when unset.
struct Bridge {
    int udn_index = 0;
    int direction = kMifIn;
    double vcc = 0.0;
    std::optional<std::string> family;
    int max = 0;
    int count = 0;
    std::optional<std::string> setup;
    std::string format;
    std::string held;  // the buffer up to end_index
};

// The printf conversions of a card format, checked before formatting: the
// format comes from a variable, and ngspice passes it to snprintf as is.
// `conv` receives each conversion letter in order.
bool conversions(const std::string& f, std::string& conv) {
    for (std::size_t i = 0; i < f.size(); ++i) {
        if (f[i] != '%') continue;
        ++i;
        if (i < f.size() && f[i] == '%') continue;
        while (i < f.size() && std::strchr("-+ #0", f[i])) ++i;
        while (i < f.size() && (std::isdigit(static_cast<unsigned char>(f[i])) || f[i] == '.')) ++i;
        if (i >= f.size()) return false;
        conv += f[i];
    }
    return true;
}

bool is_real_conv(char c) { return std::strchr("eEfFgGaA", c) != nullptr; }

// The setup card format takes up to five doubles (evtcheck_nodes.c:651-655).
bool setup_format_ok(const std::string& f) {
    std::string conv;
    if (!conversions(f, conv) || conv.size() > 5) return false;
    for (char c : conv)
        if (!is_real_conv(c)) return false;
    return true;
}

// The device card format: %d, %s, %s and an optional double
// (evtcheck_nodes.c:253-258).
bool device_format_ok(const std::string& f) {
    std::string conv;
    if (!conversions(f, conv)) return false;
    if (conv.size() < 3 || conv.size() > 4) return false;
    if ((conv[0] != 'd' && conv[0] != 'i') || conv[1] != 's' || conv[2] != 's') return false;
    return conv.size() == 3 || is_real_conv(conv[3]);
}

// scan_ports (evtcheck_nodes.c:295-342): all connected ports are outputs;
// one of them may be an INOUT connection.
int scan_ports(const EventKernel& k, int index) {
    const EventKernel::NodeInfo& node = k.node_info(index);
    for (int inst_index : node.inst_list) {
        const MifInstance& inst = k.instance(inst_index);
        for (int i = 0; i < inst.num_conn(); ++i) {
            const MifConnData& conn = inst.conn[static_cast<std::size_t>(i)];
            if (conn.is_null || !conn.is_input || !conn.is_output) continue;
            for (int j = 0; j < conn.size; ++j) {
                const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
                if (port.type != MifPortType::Digital && port.type != MifPortType::UserDefined)
                    continue;  // Analogue, ignore.
                if (port.evt_data.node_index == index) return kMifInout;
            }
        }
    }
    return kMifOut;
}

// examine_device (evtcheck_nodes.c:348-380): the nesting depth (the number
// of dots of the MIF name) and, while *family is unset, the value of a
// "family" string parameter given on the instance's .model card. The C
// code's empty-string test assigns its local pointer, so an empty value is
// kept.
int examine_device(const MifInstance& inst, const AutoBridgeContext& ctx,
                   std::optional<std::string>& family) {
    if (!family) {
        if (const AModel* m = ctx.model_of(inst)) {
            for (int i = 0; i < m->spec->num_params; ++i) {
                const xspice::AParam& p = m->params[static_cast<std::size_t>(i)];
                if (!p.is_null && m->spec->params[i].type == DataType::String &&
                    std::strcmp(m->spec->params[i].name, "family") == 0) {
                    if (!p.element.empty()) family = p.element[0].svalue;
                    break;
                }
            }
        }
    }
    int i = 0;
    for (char c : inst.name)
        if (c == '.') ++i;
    return i;
}

// scan_devices (evtcheck_nodes.c:386-444): the deepest attached instance
// (inputs first, then outputs in output-list order) and the first family.
// Returns the MIF name without its first two characters ("a."), or nothing
// when no instance is attached.
std::optional<std::string> scan_devices(const EventKernel& k, int my_index,
                                        const AutoBridgeContext& ctx,
                                        std::optional<std::string>& family) {
    const EventKernel::NodeInfo& node = k.node_info(my_index);
    const MifInstance* best = nullptr;
    int best_depth = -1;
    for (int inst_index : node.inst_list) {
        const MifInstance& inst = k.instance(inst_index);
        const int depth = examine_device(inst, ctx, family);
        if (depth > best_depth) {
            best_depth = depth;
            best = &inst;
        }
    }
    int left = node.num_outputs;
    if (left) {
        for (int i = 0; i < k.counts().num_outputs; ++i) {
            const EventKernel::OutputInfo& oip = k.output_info(i);
            if (oip.node_index != my_index) continue;
            const MifInstance& inst = k.instance(oip.inst_index);
            const int depth = examine_device(inst, ctx, family);
            if (depth > best_depth) {
                best_depth = depth;
                best = &inst;
            }
            if (--left == 0) break;
        }
    }
    if (!best) return std::nullopt;
    // best_inst->MIFname + 2
    return best->name.size() >= 2 ? best->name.substr(2) : std::string();
}

std::string format_setup(const std::string& setup, double vcc) {
    char buff[256];
    std::snprintf(buff, sizeof buff, setup.c_str(), vcc, vcc, vcc, vcc, vcc);
    return buff;
}

// find_bridge (evtcheck_nodes.c:448-678). `bridges` is the bridge list in
// creation order; the C list is head-inserted, so it is searched from the
// back. Returns the index of the bridge, or -1 (NULL). Throws
// UnsupportedInputError for a card format neospice cannot format safely.
int find_bridge(const EventKernel& k, int node_index, const AutoBridgeContext& ctx,
                std::vector<Bridge>& bridges) {
    static const char* const dirs[] = {"in", "out", "inout"};
    const EventKernel::NodeInfo& node = k.node_info(node_index);
    const FrontEndLookup& vars = *ctx.vars;

    // Find the direction for this node.
    int direction;
    if (node.num_outputs == 0)
        direction = kMifIn;
    else if (node.num_outputs < node.num_ports)
        direction = kMifInout;
    else
        direction = scan_ports(k, node_index);  // Ugly

    // Find the vcc parameter for this node.
    const std::string type_name(k.types().type(node.udn_index).name());
    std::optional<std::string> vcc_parm = vars.get_string("auto_bridge_parm_" + type_name);
    if (!vcc_parm && node.udn_index == 0) vcc_parm = "vcc";

    // Scan attached XSPICE devices for the deepest nested one and a device
    // with a "family" parameter.
    std::optional<std::string> family;
    const std::optional<std::string> deep = scan_devices(k, node_index, ctx, family);

    // A real (.param) parameter and perhaps a string-valued "family" in the
    // device's subcircuit and those enclosing it. snprintf("%s", NULL)
    // prints "(null)" in glibc.
    double vcc = 0.0;
    bool ok = false;
    std::string buff = deep ? *deep : std::string("(null)");
    std::size_t dot = buff.rfind('.');
    while (dot != std::string::npos) {
        const std::string scope = buff.substr(0, dot + 1);
        if (!ok) {
            if (auto v = ctx.real_param(scope + (vcc_parm ? *vcc_parm : std::string("(null)")))) {
                vcc = *v;
                ok = true;
            }
        }
        if (!family) family = ctx.string_param(scope + "family");
        if (ok && family) break;
        buff.resize(dot);
        dot = buff.rfind('.');
    }
    if (!ok) {
        if (vcc_parm) {
            if (auto v = ctx.real_param(*vcc_parm)) {
                vcc = *v;
                ok = true;
            }
        }
        if (!ok) vcc = node.udn_index == 0 ? 3.3 : 0;  // Fallback default for digital.
    }
    if (!family) family = ctx.string_param("family");
    if (family && vars.get_bool("no_auto_bridge_family")) family.reset();

    std::optional<std::string> s_family;
    if (family) {
        if (!family->empty() && (*family)[0] == '*') {
            s_family = family->substr(1);  // Use variable look-up.
        } else {
            const std::string file =
                "bridge_" + *family + "_" + type_name + "_" + dirs[direction] + ".subcir";
            if (!ctx.file_exists(file)) s_family = *family;
        }
    }

    // Look for an existing entry.
    for (std::size_t n = bridges.size(); n-- > 0;) {
        Bridge& b = bridges[n];
        if (b.udn_index != node.udn_index || b.direction != direction) continue;
        if (family) {
            // strcmp(family, bridge->family): a bridge made without a family
            // would crash ngspice here; it does not match.
            if (b.family && *family == *b.family) {
                if (!s_family && b.max == 1) {
                    b.vcc = vcc;  // Set bridge vcc for formatting.
                    return static_cast<int>(n);
                }
                if (b.vcc == vcc) return static_cast<int>(n);
            }
        } else if (b.vcc == vcc) {
            return static_cast<int>(n);
        }
    }

    // Determine if a bridging element exists, starting with the node type.
    std::optional<std::string> setup;
    std::optional<std::string> format;
    int max = 0;
    const std::vector<FrontEndVariable>* cvar = nullptr;
    if (s_family) {
        cvar = vars.get_list("auto_bridge_" + *s_family + "_" + type_name + "_" + dirs[direction]);
    } else if (family) {
        // Standard pattern for a known parts family.
        const std::string base = "bridge_" + *family + "_" + type_name + "_" + dirs[direction];
        setup = ".include " + base + ".subcir";
        format = "Xauto_bridge%d %s %s " + base + " vcc=%g";
        max = 1;
    }
    if (!format && !cvar)
        cvar = vars.get_list(std::string("auto_bridge_") + type_name + "_" + dirs[direction]);
    if (!format && cvar) {
        const auto is_str = [](const FrontEndVariable& v) {
            return v.type == FrontEndVariable::Type::String && !v.str.empty();
        };
        if (!cvar->empty() && is_str((*cvar)[0]) && cvar->size() >= 2 && is_str((*cvar)[1])) {
            format = (*cvar)[1].str;
            setup = (*cvar)[0].str;
            if (cvar->size() >= 3 && (*cvar)[2].type == FrontEndVariable::Type::Num)
                max = (*cvar)[2].num;
        } else {
            cvar = nullptr;
        }
    }

    // Last and probably most common case, default digital bridges.
    if (!format && node.udn_index == 0) {
        if (direction == kMifIn) {
            setup = ".model auto_adc adc_bridge(in_low = '%g/2' in_high = '%g/2')";
            format = "auto_adc%d [ %s ] [ %s ] auto_adc";
        } else if (direction == kMifOut) {
            setup = ".model auto_dac dac_bridge(out_low = 0 out_high = %g)";
            format = "auto_dac%d [ %s ] [ %s ] auto_dac";
        } else {
            setup = ".model auto_bidi bidi_bridge(out_high = %g in_low = '%g/2' in_high = '%g/2')";
            format = "auto_bidi%d [ %s ] [ %s ] null auto_bidi";
        }
    }
    if (!format) return -1;

    if (!device_format_ok(*format))
        throw UnsupportedInputError("auto-bridge device card format '" + *format +
                                    "' is not supported: neospice formats a card with %d, %s, "
                                    "%s and an optional real conversion");
    // If the setup is not a .include card, format it with vcc.
    if (setup->compare(0, 4, ".inc") != 0) {
        if (!setup_format_ok(*setup))
            throw UnsupportedInputError("auto-bridge setup card format '" + *setup +
                                        "' is not supported: neospice formats it with real "
                                        "conversions only");
        setup = format_setup(*setup, vcc);
    }

    Bridge b;
    b.udn_index = node.udn_index;
    b.direction = direction;
    b.vcc = vcc;
    b.family = family;
    b.max = max;
    b.setup = setup;
    b.format = *format;
    bridges.push_back(std::move(b));
    return static_cast<int>(bridges.size() - 1);
}

// flush_card (evtcheck_nodes.c:246-258).
std::string flush_card(Bridge& b, int ln) {
    char buff[2 * kHeldSize + 128];
    std::snprintf(buff, sizeof buff, b.format.c_str(), ln, b.held.c_str(), b.held.c_str(), b.vcc);
    b.count = 0;
    b.held.clear();
    return buff;
}

}  // namespace

// Evtcheck_nodes (evtcheck_nodes.c:681-817) up to the generated deck.
AutoBridgeDeck generate_auto_bridges(const EventKernel& k, const AutoBridgeContext& ctx) {
    AutoBridgeDeck deck;
    std::vector<Bridge> bridges;
    int ln = 0;

    // Is auto-bridge enabled?
    const int show = ctx.vars->get_num("auto_bridge").value_or(kAbSilent);

    auto add = [&](std::string card, int linenum) {
        deck.listing.push_back(std::to_string(kBig + linenum) + ": " + card);
        deck.cards.push_back(std::move(card));
    };

    for (int n = 0; n < k.counts().num_nodes; ++n) {
        const std::string& name = k.node_info(n).name;
        if (!ctx.analog_node_exists(name)) continue;
        if (show == kAbOff) {
            deck = {};
            deck.error = "Auto bridging is switched off but node " + name + " is mixed-type.";
            return deck;
        }
        const int bi = find_bridge(k, n, ctx, bridges);
        if (bi < 0) {
            deck = {};
            deck.error = "Can not insert bridge for mixed-type node " + name;
            return deck;
        }
        Bridge& b = bridges[static_cast<std::size_t>(bi)];
        if (deck.cards.empty()) {
            // Add a title card, so it can be skipped over.
            add("* Auto-bridge sub-deck.", ln);
            ++ln;
        }
        if (b.setup) {
            add(*b.setup, ln);
            ++ln;
            b.setup.reset();  // Output just once.
        }
        // Card buffer full?
        const std::size_t nl = name.size();
        if ((b.max && b.count >= b.max) || b.held.size() + nl + 2 > kHeldSize) {
            add(flush_card(b, ln), ln);
            ++ln;
        }
        b.count++;
        if (!b.held.empty()) b.held += ' ';
        b.held += name;
    }

    // Flush cards, in list order (newest bridge first).
    for (std::size_t n = bridges.size(); n-- > 0;) {
        Bridge& b = bridges[n];
        if (!b.held.empty()) {
            add(flush_card(b, ln), ln);
            ++ln;
        }
    }
    return deck;
}

// ============================================================ singular matrix

namespace {

// NODENAME (cktdefs.h) of a 0-based equation: the node name, or the vector
// name of the current equation ("va#branch", "auto_dac3#branch_1_0").
std::string equation_name(const Circuit& ckt, int32_t eq) {
    if (eq < 0) return "0";
    if (eq < ckt.num_nodes()) return ckt.node_name(eq);
    for (const auto& dev : ckt.devices()) {
        if (const auto* hybrid = dynamic_cast<const XspiceHybridDevice*>(dev.get())) {
            const std::vector<std::string> names = hybrid->branch_vector_names();
            const std::vector<int32_t>& brs = hybrid->adapter().branches();
            for (std::size_t k = 0; k < brs.size() && k < names.size(); ++k)
                if (brs[k] == eq) return names[k];
            continue;
        }
        if (dev->branch_index() == eq) {
            const std::string key = dev->branch_current_key();  // "i(va)"
            return key.substr(2, key.size() - 3) + "#branch";
        }
    }
    return std::to_string(eq + 1);
}

}  // namespace

void report_singular_matrix(Circuit& ckt, const std::pair<int32_t, int32_t>& where) {
    EventKernel* k = ckt.event_kernel();
    if (!k || !ckt.has_event_instances() || where.first <= 0) return;
    int count = 0;
    for (const auto& d : k->diagnostics())
        if (d.text.rfind("Warning: singular matrix:", 0) == 0) ++count;
    if (count >= 6) return;  // msgcount < 6
    const std::string a = equation_name(ckt, where.first - 1);
    const std::string b = equation_name(ckt, where.second - 1);
    k->add_diagnostic(true, a == b ? "Warning: singular matrix:  check node " + a
                                   : "Warning: singular matrix:  check nodes " + a + " and " + b);
}

// ============================================================ elaboration

Elaboration::Elaboration() : kernel(types) {}

const ElaboratedInstance* Elaboration::record_of(const MifInstance& inst) const {
    auto it = record_index_.find(&inst);
    return it == record_index_.end() ? nullptr : &records_[it->second];
}

namespace {

MifPortType mif_port_type(PortType t) {
    switch (t) {
    case PortType::Voltage: return MifPortType::Voltage;
    case PortType::DiffVoltage: return MifPortType::DiffVoltage;
    case PortType::VsourceCurrent: return MifPortType::VsourceCurrent;
    case PortType::Current: return MifPortType::Current;
    case PortType::DiffCurrent: return MifPortType::DiffCurrent;
    case PortType::Conductance: return MifPortType::Conductance;
    case PortType::DiffConductance: return MifPortType::DiffConductance;
    case PortType::Resistance: return MifPortType::Resistance;
    case PortType::DiffResistance: return MifPortType::DiffResistance;
    case PortType::Digital: return MifPortType::Digital;
    case PortType::UserDefined: return MifPortType::UserDefined;
    }
    return MifPortType::Voltage;
}

bool is_analog_node_type(PortType t) {
    return t != PortType::Digital && t != PortType::UserDefined && t != PortType::VsourceCurrent;
}

}  // namespace

// MIF_INP2A after the card is read (mif_inp2.c:249-500) with MIFinit_inst
// (mif_inp2.c:577-690): the instance data, then per connection and port the
// analog nodes (INPtermInsert, mif_inp2.c:913-1000) or the event
// registration (EVTtermInsert, mif_inp2.c:940-951).
std::string Elaboration::add_instance(const AInstance& a, std::size_t a_index, const AModel& model,
                                      const std::string& model_key, std::string mif_name,
                                      std::string device_name,
                                      const std::function<int32_t(const std::string&)>& analog_node) {
    const models::CodeModelSpec& spec = *model.spec;
    mif_.emplace_back();
    MifInstance& inst = mif_.back();
    inst.name = std::move(mif_name);
    auto& em = models_[spec.spice_model_name];
    if (!em) em = models::digital::make_model(spec.spice_model_name);
    if (!em)
        throw std::logic_error(std::string("no translation of code model ") + spec.spice_model_name);
    inst.model = em.get();

    // MIFinit_inst: connections, static variables (mif_inp2.c:632-674).
    for (int c = 0; c < spec.num_ports; ++c) {
        const models::PortSpec& ps = spec.ports[c];
        const xspice::AConn& ac = a.conn[static_cast<std::size_t>(c)];
        MifConnData conn;
        conn.name = ps.name;
        conn.description = ps.description;
        conn.is_null = ac.is_null;
        conn.is_input = ps.direction != Direction::Out;
        conn.is_output = ps.direction != Direction::In;
        conn.size = ac.size;
        for (int p = 0; p < ac.size; ++p) {
            const xspice::APort& ap = ac.port[static_cast<std::size_t>(p)];
            MifPortData port;
            port.type = mif_port_type(ap.type);
            port.type_str = ap.type_str;
            port.is_null = ap.is_null;
            port.invert = ap.invert;
            if (!ap.is_null) {
                port.pos_node_str = ap.pos_node;
                port.neg_node_str = ap.neg_node;
                port.vsource_str = ap.vsource;
            }
            conn.port.push_back(std::move(port));
        }
        inst.conn.push_back(std::move(conn));
    }
    for (int s = 0; s < spec.num_static_vars; ++s) {
        MifInstVarData iv;
        if (!spec.static_vars[s].is_array) {
            iv.size = 1;
            iv.element.resize(1);
        }
        inst.inst_var.push_back(std::move(iv));
    }
    inst.analog = a.analog;
    inst.event_driven = a.event_driven;

    ElaboratedInstance rec;
    rec.mif = &inst;
    rec.device_name = std::move(device_name);
    rec.model_key = model_key;
    rec.spec = &spec;
    rec.a_index = a_index;
    // MIFgetMod creates the model at its first A card.
    auto mo = model_order_.emplace(model_key, static_cast<int>(model_order_.size()));
    rec.model_order = mo.first->second;
    rec.instance_order = static_cast<int>(records_.size());
    rec.pos_node.resize(static_cast<std::size_t>(spec.num_ports));
    rec.neg_node.resize(static_cast<std::size_t>(spec.num_ports));

    std::string error;
    for (int c = 0; c < spec.num_ports && error.empty(); ++c) {
        const xspice::AConn& ac = a.conn[static_cast<std::size_t>(c)];
        auto& pos = rec.pos_node[static_cast<std::size_t>(c)];
        auto& neg = rec.neg_node[static_cast<std::size_t>(c)];
        pos.assign(static_cast<std::size_t>(ac.size), -1);
        neg.assign(static_cast<std::size_t>(ac.size), -1);
        for (int p = 0; p < ac.size; ++p) {
            const xspice::APort& ap = ac.port[static_cast<std::size_t>(p)];
            if (ap.is_null) continue;
            if (is_analog_node_type(ap.type)) {
                pos[static_cast<std::size_t>(p)] = analog_node(ap.pos_node);
                neg[static_cast<std::size_t>(p)] = analog_node(ap.neg_node);
            } else if (ap.type == PortType::Digital || ap.type == PortType::UserDefined) {
                error = kernel.register_terminal(inst, ap.pos_node, ap.type_str, c, p);
                if (!error.empty()) break;
            }
        }
    }
    record_index_.emplace(&inst, records_.size());
    records_.push_back(std::move(rec));
    return error;
}

void Elaboration::finish(Circuit& ckt, std::unordered_map<std::string, AModel>& a_models,
                         const std::vector<AInstance>& a_instances, const FrontEndLookup& vars) {
    // MIFsetup's defaulting (mifsetup.c:138-218): per model, over its
    // instances.
    std::unordered_map<std::string, std::vector<const AInstance*>> by_model;
    std::vector<std::string> model_keys;
    for (const ElaboratedInstance& rec : records_) {
        auto [it, fresh] = by_model.try_emplace(rec.model_key);
        if (fresh) model_keys.push_back(rec.model_key);
        it->second.push_back(&a_instances[rec.a_index]);
    }
    for (const std::string& key : model_keys) xspice::apply_param_defaults(a_models.at(key), by_model[key]);

    // fast->param = mdfast->param (mif_inp2.c:681-682): the instances share
    // the model's values.
    for (ElaboratedInstance& rec : records_) {
        const AModel& m = a_models.at(rec.model_key);
        rec.mif->param.clear();
        for (const xspice::AParam& ap : m.params) {
            MifParamData pd;
            pd.is_null = ap.is_null;
            pd.size = ap.size;
            for (const xspice::AValue& av : ap.element) {
                MifValue v;
                v.bvalue = av.bvalue;
                v.ivalue = av.ivalue;
                v.rvalue = av.rvalue;
                v.cvalue = {av.rvalue, av.imag};
                v.svalue = av.svalue;
                pd.element.push_back(std::move(v));
            }
            rec.mif->param.push_back(std::move(pd));
        }
    }

    // EVTinit (spiceif.c:200-207, evtinit.c:82-121).
    kernel.init();
    // The analog code models of a circuit without event instances read the
    // same options and run on the same kernel.
    const bool has_mif_device =
        kernel.counts().num_insts != 0 ||
        std::any_of(ckt.devices().begin(), ckt.devices().end(),
                    [](const auto& dev) { return dev->is_code_model_device(); });
    if (!has_mif_device) return;

    // Front-end variables the event code reads with cp_getvar: the gate
    // models' digital_delay_type (icm/dlmain.c:597-614, cm_getvar CP_NUM),
    // noisyxspice (evtload.c:252-257, CP_BOOL).
    if (auto ddt = vars.get_num("digital_delay_type")) {
        kernel.options().has_digital_delay_type = true;
        kernel.options().digital_delay_type = *ddt;
    }
    kernel.options().noisy_xspice = vars.get_bool("noisyxspice");

    SimOptions& opts = ckt.options;
    opts.event_options_active = true;
    // xtrtol (cktdojob.c:81-90, cp_getvar CP_NUM).
    opts.xtrtol = vars.get_num("xtrtol");
    // ckt->enh->conv_limit (cktinit.c:119-121, cktsopt.c:226-238).
    conv_limit.enabled = opts.convlimit;
    conv_limit.step = opts.convstep;
    conv_limit.abs_step = opts.convabsstep;

    // The analog side of every instance with analog connections.
    std::shared_ptr<const void> owner = shared_from_this();
    for (const ElaboratedInstance& rec : records_) {
        MifInstance& inst = *rec.mif;
        if (!inst.analog) continue;
        const NgspiceDeviceType type =
            XspiceHybridDevice::device_type_for(rec.spec->spice_model_name);
        if (type == NgspiceDeviceType::unknown)
            throw UnsupportedInputError("XSPICE A device '" + rec.device_name + "' (code model '" +
                                        rec.spec->spice_model_name +
                                        "') is not supported: neospice has no analog adapter "
                                        "for it. See docs/capabilities.md.");
        std::vector<std::vector<MifAnalogPort>> ports(inst.conn.size());
        for (std::size_t c = 0; c < inst.conn.size(); ++c) {
            for (std::size_t p = 0; p < inst.conn[c].port.size(); ++p) {
                const MifPortData& port = inst.conn[c].port[p];
                MifAnalogPort ap;
                if (!port.is_null && !is_event_port_type(port.type)) {
                    ap.pos_node = rec.pos_node[c][p];
                    ap.neg_node = rec.neg_node[c][p];
                    if (port.type == MifPortType::VsourceCurrent) {
                        // CKTfndBranch (mifsetup.c:368-377) once the
                        // branches are numbered; the device outlives a
                        // move of the Circuit.
                        const Device* d = ckt.find_device_ptr(port.vsource_str);
                        ap.vsource_branch = [d]() -> int32_t {
                            return d ? d->branch_index() : -1;
                        };
                    }
                }
                ports[c].push_back(std::move(ap));
            }
        }
        auto dev = std::make_unique<XspiceHybridDevice>(rec.device_name, kernel, inst,
                                                        std::move(ports), type, &conv_limit);
        dev->set_ngspice_setup_order(rec.model_order, rec.instance_order);
        dev->set_keep_alive(owner);
        ckt.add_device(std::move(dev));
    }
    ckt.set_event_kernel(&kernel);
}

}  // namespace neospice::event
