// TranslationContext state, options, name lists and timing-model caches.
// Port of ngspice 47 frontend/udevices.c:242-1255.

#include "parser/udevices/internal.hpp"
#include "parser/udevices/logicexp.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace neospice::udevices {

using namespace detail;

// variable.c:682-773, CP_NUM only.
bool get_numeric_variable(const VariableTable& vars, const std::string& name, int& out) {
    auto it = vars.find(name);
    if (it == vars.end()) return false;
    const Variable& v = it->second;
    if (v.type == Variable::Type::Num) {
        out = v.num;
        return true;
    }
    // "Try to coerce it.." (variable.c:757-769): only CP_REAL becomes CP_NUM.
    if (v.type == Variable::Type::Real) {
        out = static_cast<int>(v.real);
        return true;
    }
    return false;
}

namespace detail {

std::string tprintf(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = std::vsnprintf(nullptr, 0, fmt, ap);
    va_end(ap);
    std::string s;
    if (n > 0) {
        s.resize(static_cast<std::size_t>(n) + 1);
        std::vsnprintf(s.data(), s.size(), fmt, ap2);
        s.resize(static_cast<std::size_t>(n));
    }
    va_end(ap2);
    return s;
}

bool ciprefix(const char* prefix, const std::string& s) {
    std::size_t i = 0;
    for (; *prefix; ++prefix, ++i) {
        if (i >= s.size()) return false;
        if (std::tolower(static_cast<unsigned char>(*prefix)) !=
            std::tolower(static_cast<unsigned char>(s[i])))
            return false;
    }
    return true;
}

bool isspace_c(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

std::size_t skip_ws(const std::string& s, std::size_t p) {
    while (p < s.size() && isspace_c(s[p])) ++p;
    return p;
}

std::size_t skip_non_ws(const std::string& s, std::size_t p) {
    while (p < s.size() && !isspace_c(s[p])) ++p;
    return p;
}

std::optional<std::string> StrTok::next(const char* delims) {
    auto is_delim = [&](char c) { return std::strchr(delims, c) != nullptr && c != '\0'; };
    while (pos_ < s_.size() && is_delim(s_[pos_])) ++pos_;
    if (pos_ >= s_.size()) return std::nullopt;
    std::size_t b = pos_;
    while (pos_ < s_.size() && !is_delim(s_[pos_])) ++pos_;
    std::string tok = s_.substr(b, pos_ - b);
    if (pos_ < s_.size()) ++pos_;  // strtok overwrites the delimiter
    return tok;
}

// udevices.c:514-535
static const char* const xspice_tab[] = {
    "d_and",       // D_AND
    "d_or",        // D_AO
    "d nor",       // D_AOI
    "d_buffer",    // D_BUF
    "d_inverter",  // D_INV
    "d_nand",      // D_NAND
    "d_nor",       // D_NOR
    "d_xnor",      // D_NXOR
    "d_and",       // D_OA
    "d_nand",      // D_OAI
    "d_or",        // D_OR
    "d_xor",       // D_XOR
    "d_dff",       // D_DFF
    "d_jkff",      // D_JKFF
    "d_dlatch",    // D_DLTCH
    "d_srlatch",   // D_SRFF
    "d_pullup",    // D_UP
    "d_pulldown",  // D_DOWN
    "d_tristate",  // D_TRI
    "d_buffer",    // D_DLYLINE uses buffer with transport delay
};
enum {
    D_AND, D_AO, D_AOI, D_BUF, D_INV, D_NAND, D_NOR, D_NXOR, D_OA, D_OAI, D_OR, D_XOR,
    D_DFF, D_JKFF, D_DLTCH, D_SRFF, D_UP, D_DOWN, D_TRI, D_DLYLINE
};

// udevices.c:537-632
const char* find_xspice_for_delay(const std::string& itype) {
    const char c = itype.empty() ? '\0' : itype[0];
    switch (c) {
    case 'a': {
        if (eq(itype, "and")) return xspice_tab[D_AND];
        if (eq(itype, "anda")) return xspice_tab[D_AND];
        if (eq(itype, "and3")) return xspice_tab[D_AND];
        if (eq(itype, "and3a")) return xspice_tab[D_AND];

        if (eq(itype, "ao")) return xspice_tab[D_AO];
        if (eq(itype, "aoi")) return xspice_tab[D_AOI];
        break;
    }
    case 'b': {
        if (eq(itype, "buf3a")) return xspice_tab[D_TRI];
        if (eq(itype, "buf")) return xspice_tab[D_BUF];
        if (eq(itype, "bufa")) return xspice_tab[D_BUF];
        if (eq(itype, "buf3")) return xspice_tab[D_TRI];
        break;
    }
    case 'd': {
        if (eq(itype, "dff")) return xspice_tab[D_DFF];
        if (eq(itype, "dltch")) return xspice_tab[D_DLTCH];
        if (eq(itype, "dlyline")) return xspice_tab[D_DLYLINE];
        break;
    }
    case 'i': {
        if (eq(itype, "inv")) return xspice_tab[D_INV];
        if (eq(itype, "inv3a")) return xspice_tab[D_INV];
        if (eq(itype, "inva")) return xspice_tab[D_INV];
        if (eq(itype, "inv3")) return xspice_tab[D_INV];
        break;
    }
    case 'j': {
        if (eq(itype, "jkff")) return xspice_tab[D_JKFF];
        break;
    }
    case 'n': {
        if (eq(itype, "nand")) return xspice_tab[D_NAND];
        if (eq(itype, "nanda")) return xspice_tab[D_NAND];
        if (eq(itype, "nand3")) return xspice_tab[D_NAND];
        if (eq(itype, "nand3a")) return xspice_tab[D_NAND];

        if (eq(itype, "nor")) return xspice_tab[D_NOR];
        if (eq(itype, "nora")) return xspice_tab[D_NOR];
        if (eq(itype, "nor3")) return xspice_tab[D_NOR];
        if (eq(itype, "nor3a")) return xspice_tab[D_NOR];

        if (eq(itype, "nxor")) return xspice_tab[D_NXOR];
        if (eq(itype, "nxora")) return xspice_tab[D_NXOR];
        if (eq(itype, "nxor3")) return xspice_tab[D_NXOR];
        if (eq(itype, "nxor3a")) return xspice_tab[D_NXOR];
        break;
    }
    case 'o': {
        if (eq(itype, "or")) return xspice_tab[D_OR];
        if (eq(itype, "ora")) return xspice_tab[D_OR];
        if (eq(itype, "or3")) return xspice_tab[D_OR];
        if (eq(itype, "or3a")) return xspice_tab[D_OR];

        if (eq(itype, "oa")) return xspice_tab[D_OA];
        if (eq(itype, "oai")) return xspice_tab[D_OAI];
        break;
    }
    case 'p': {
        if (eq(itype, "pulldn")) return xspice_tab[D_DOWN];
        if (eq(itype, "pullup")) return xspice_tab[D_UP];
        break;
    }
    case 's': {
        if (eq(itype, "srff")) return xspice_tab[D_SRFF];
        break;
    }
    case 'x': {
        if (eq(itype, "xor")) return xspice_tab[D_XOR];
        if (eq(itype, "xora")) return xspice_tab[D_XOR];
        if (eq(itype, "xor3")) return xspice_tab[D_XOR];
        if (eq(itype, "xor3a")) return xspice_tab[D_XOR];
        break;
    }
    default:
        break;
    }
    return nullptr;
}

// udevices.c:853-877 and inpcompat.c:524-545 (the same code).
std::string remove_optional_section(const std::string& tmp) {
    const std::size_t pos = tmp.find("optional:");
    const std::size_t posp = tmp.find("params:");
    /* If there is an optional: and a param: then posp > pos */
    if (pos != std::string::npos) {
        /* Remove the optional: section if present */
        std::string head = tmp.substr(0, pos);  // *pos = '\0'
        if (posp != std::string::npos) {
            // Both strstr calls ran before the cut: a params: that comes
            // before optional: now ends at the cut.
            if (posp < pos) return head + tmp.substr(posp, pos - posp);
            return head + tmp.substr(posp);
        }
        return head;
    }
    return tmp;
}

// udevices.c:657-678
XlateData create_xlate(const std::string& translated, const std::string& delays,
                       const std::string& utype, const std::string& xspice,
                       const std::string& tmodel, const std::string& mname) {
    return XlateData{translated, delays, utype, xspice, tmodel, mname};
}

// udevices.c:1134-1149
const XlateData* find_tmodel_in_xlator(const XlateData& x, const Xlator& xlp) {
    for (const auto& x1 : xlp.items) {
        if (x1.tmodel == x.tmodel && x1.utype == x.utype) {
            if (x1.xspice == x.xspice) return &x1;
        }
    }
    return nullptr;
}

}  // namespace detail

TranslationContext::TranslationContext(VariableTable variables, BehavioralTranslator* behavioral)
    : variables_(std::move(variables)), behavioral_(behavioral) {
    if (!behavioral_) {
        owned_behavioral_ = make_default_behavioral_translator();
        behavioral_ = owned_behavioral_.get();
    }
}

bool TranslationContext::get_num(const char* name, int& out) const {
    return get_numeric_variable(variables_, name, out);
}

void TranslationContext::out(const std::string& text) {
    messages_.push_back(Message{Stream::Stdout, text});
}

void TranslationContext::err(const std::string& text) {
    messages_.push_back(Message{Stream::Stderr, text});
}

// udevices.c:331-364
void TranslationContext::set_u_devices_info(int mntymx_duration) {
    switch (mntymx_duration) {
    case 0:  // typ + longer delays
        mntymx_shorter_.mntymx = 0;
        mntymx_shorter_.shorter_delays = false;
        break;
    case 1:  // min + longer delays
        mntymx_shorter_.mntymx = 1;
        mntymx_shorter_.shorter_delays = false;
        break;
    case 2:  // max + longer delays
        mntymx_shorter_.mntymx = 2;
        mntymx_shorter_.shorter_delays = false;
        break;
    case 4:  // typ + shorter delays
        mntymx_shorter_.mntymx = 0;
        mntymx_shorter_.shorter_delays = true;
        break;
    case 5:  // min + shorter delays
        mntymx_shorter_.mntymx = 1;
        mntymx_shorter_.shorter_delays = true;
        break;
    case 6:  // max + shorter delays
        mntymx_shorter_.mntymx = 2;
        mntymx_shorter_.shorter_delays = true;
        break;
    default:
        mntymx_shorter_.mntymx = 0;
        mntymx_shorter_.shorter_delays = false;
        break;
    }
}

// udevices.c:371-383
void TranslationContext::check_name_unused(const std::string& name) {
    if (new_names_list_.contains(name)) {
        err(tprintf("ERROR udevice name %s already used\n", name.c_str()));
        num_name_collisions_++;
    } else {
        new_names_list_.add(name);
    }
}

// udevices.c:385-393
void TranslationContext::find_collision(const std::string& name, const NameList& list) {
    if (list.empty()) return;
    if (list.contains(name)) {
        err(tprintf("ERROR name collision: internal node %s "
                    "collides with a pin or port\n",
                    name.c_str()));
        num_name_collisions_++;
    }
}

// udevices.c:395-412 (IGNORE_COLLISIONS is not defined)
bool TranslationContext::there_are_name_collisions() {
    if (!new_names_list_.empty()) {
        for (const auto& x : new_names_list_.names()) {
            find_collision(x, input_names_list_);
            find_collision(x, output_names_list_);
            find_collision(x, tristate_names_list_);
            find_collision(x, port_names_list_);
        }
    }
    return num_name_collisions_ > 0;
}

// udevices.c:415-424
void TranslationContext::add_pin_name(const std::string& name, NameList& list) {
    if (name.compare(0, 3, "$d_") != 0) list.add(name);
}

// udevices.c:426-444
void TranslationContext::add_input_pin(const std::string& name) {
    add_pin_name(name, input_names_list_);
}
void TranslationContext::add_output_pin(const std::string& name) {
    add_pin_name(name, output_names_list_);
}
void TranslationContext::add_tristate_pin(const std::string& name) {
    add_pin_name(name, tristate_names_list_);
}
void TranslationContext::add_port_name(const std::string& name) {
    add_pin_name(name, port_names_list_);
}

// udevices.c:446-453
void TranslationContext::add_xsubckt_name(const std::string& name) {
    xsubckt_names_list_.add(name);
}

// udevices.c:455-469
void TranslationContext::u_remember_pin(const std::string& name, int type) {
    switch (type) {
    case 1: add_input_pin(name); break;
    case 2: add_output_pin(name); break;
    case 3: add_tristate_pin(name); break;
    case 4: add_port_name(name); break;
    default: break;
    }
}

// udevices.c:471-509
void TranslationContext::add_all_port_names(const std::string& subckt_line) {
    if (ps_ports_and_pins_ & 4) {
        out(tprintf("TRANS_IN  %s\n", subckt_line.c_str()));
    } else if (ps_ports_and_pins_ & 1) {
        out(tprintf("%s\n", subckt_line.c_str()));
    }
    std::string copy_line = subckt_line;
    std::size_t pos = copy_line.find("optional:");
    if (pos != std::string::npos) {
        copy_line.resize(pos);
    } else {
        pos = copy_line.find("params:");
        if (pos != std::string::npos) {
            copy_line.resize(pos);
        } else {
            pos = copy_line.find("text:");
            if (pos != std::string::npos) copy_line.resize(pos);
        }
    }
    /* skip past .subckt and its name */
    StrTok st(copy_line);
    auto tok = st.next();
    if (tok) {
        tok = st.next();
        if (tok) {
            while ((tok = st.next())) add_port_name(*tok);
        }
    }
}

// udevices.c:812-907
std::optional<std::vector<std::string>> TranslationContext::replacement_udevice_cards() {
    if (!translated_p_) return std::nullopt;
    if (there_are_name_collisions()) return std::nullopt;
    if (add_zero_delay_inverter_model_) {
        add_xlator(*translated_p_,
                   create_xlate_translated(".model d_zero_inv99 d_inverter(inertial_delay=true "
                                           "rise_delay=1.0e-12 fall_delay=1.0e-12)"));
    }
    if (add_drive_hilo_) {
        Xlator& t = *translated_p_;
        add_xlator(t, create_xlate_translated(".subckt hilo_dollar___lo drive___0"));
        add_xlator(t, create_xlate_translated("a1 0 drive___0 dbuf1"));
        add_xlator(t, create_xlate_translated(
                          ".model dbuf1 d_buffer(inertial_delay=true rise_delay=1.0e-12 "
                          "fall_delay=1.0e-12)"));
        add_xlator(t, create_xlate_translated(".ends hilo_dollar___lo"));
        add_xlator(t, create_xlate_translated(".subckt hilo_dollar___hi drive___1"));
        add_xlator(t, create_xlate_translated("a2 0 drive___1 dinv1"));
        add_xlator(t, create_xlate_translated(
                          ".model dinv1 d_inverter(inertial_delay=true rise_delay=1.0e-12 "
                          "fall_delay=1.0e-12)"));
        add_xlator(t, create_xlate_translated(".ends hilo_dollar___hi"));
        add_xlator(t, create_xlate_translated("x8100000 hilo_drive___1 hilo_dollar___hi"));
        add_xlator(t, create_xlate_translated("x8100001 hilo_drive___0 hilo_dollar___lo"));
    }
    if (current_subckt_ && (ps_ports_and_pins_ & 2)) {
        out(tprintf("\nTRANS_OUT  %s\n", remove_optional_section(*current_subckt_).c_str()));
    }
    std::vector<std::string> newcards;
    for (const auto& x : translated_p_->items) {
        if (ps_ports_and_pins_ & 2) out(tprintf("TRANS_OUT  %s\n", x.translated.c_str()));
        newcards.push_back(x.translated);
    }
    if (current_subckt_ && (ps_ports_and_pins_ & 2)) {
        const std::string& cs = *current_subckt_;
        std::size_t p1 = cs.find(".subckt");
        p1 += std::strlen(".subckt");
        p1 = skip_ws(cs, p1);
        std::size_t p2 = skip_non_ws(cs, p1);
        out(tprintf("TRANS_OUT  .ends %s\n\n", cs.substr(p1, p2 - p1).c_str()));
    }
    if (newcards.empty()) return std::nullopt;  // newcard stays NULL
    return newcards;
}

// udevices.c:909-917
void TranslationContext::u_add_instance(const std::string& str) {
    if (!str.empty()) {
        if (translated_p_) add_xlator(*translated_p_, create_xlate_translated(str));
    }
}

// udevices.c:922-930
void TranslationContext::u_add_logicexp_model(const std::string& tmodel,
                                              const std::string& xspice_gate,
                                              const std::string& model_name) {
    Xlator xlp;
    if (gen_timing_model(tmodel, "ugate", xspice_gate, model_name, xlp)) {
        if (translated_p_) append_xlator(*translated_p_, xlp);
    }
}

// udevices.c:932-1054
void TranslationContext::initialize_udevice(const std::string* subckt_line) {
    if (!get_num("ps_global_tmodels", ps_global_tmodels_)) ps_global_tmodels_ = 0;
    if (!get_num("ps_global_hash_table", ps_global_hash_table_)) ps_global_hash_table_ = 1;
    /*
      Use tpzh.., tpzl.., tphz.., tplz.. for tristates
      if they are the only delays.
    */
    if (!get_num("ps_tpz_delays", ps_tpz_delays_)) {
        ps_tpz_delays_ = 1;  // default: use tpz... delays if necessary
    }
    if (!get_num("ps_use_mntymx", ps_use_mntymx_)) {
        ps_use_mntymx_ = 4;  // default: typ + shorter delays
    }
    set_u_devices_info(ps_use_mntymx_);

    /* if subckt_line is NULL only create the global model xlator */
    if (!subckt_line) {
        global_model_xlatorp_.reset();
        global_model_hash_table_.reset();
        if (!ps_global_tmodels_) return;

        global_model_xlatorp_.emplace();
        if (ps_global_hash_table_) global_model_hash_table_.emplace();
        if (ps_global_hash_table_) {
            out("NOTE using global models hash table search\n");
        } else {
            out("NOTE using global models linear list search\n");
        }
        xsubckt_names_list_.clear();
        return;
    }
    new_names_list_.clear();
    input_names_list_.clear();
    output_names_list_.clear();
    tristate_names_list_.clear();
    port_names_list_.clear();
    num_name_collisions_ = 0;
    if (!get_num("ps_ports_and_pins", ps_ports_and_pins_)) ps_ports_and_pins_ = 0;
    if (!get_num("ps_udevice_msgs", ps_udevice_msgs_)) ps_udevice_msgs_ = 0;
    /*
      If ps_udevice_exit is non-zero then exit when u_process_instance fails
    */
    if (!get_num("ps_udevice_exit", ps_udevice_exit_)) ps_udevice_exit_ = 0;
    if (!get_num("ps_scan_gates_optimize", ps_scan_gates_optimize_)) ps_scan_gates_optimize_ = 1;
    /* If non-zero use inverters with ff/latch control inputs */
    if (!get_num("ps_with_inverters", ps_with_inverters_)) ps_with_inverters_ = 0;
    /* If non-zero use inverters for inv3/inv3a, instead use ~ */
    if (!get_num("ps_with_tri_inverters", ps_with_tri_inverters_)) ps_with_tri_inverters_ = 0;

    if (subckt_line->compare(0, 7, ".subckt") == 0) {
        add_all_port_names(*subckt_line);
        current_subckt_ = *subckt_line;
    }

    translated_p_.emplace();
    model_xlatorp_.emplace();
    default_models_.emplace();
    /*  .model d0_gate ugate ()  */
    add_xlator(*default_models_,
               create_xlate("", "(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)",
                            "ugate", "", "d0_gate", ""));
    /*  .model d0_gff ugff ()  */
    add_xlator(*default_models_,
               create_xlate("",
                            "(data_delay=1.0e-12 enable_delay=1.0e-12 set_delay=1.0e-12 "
                            "reset_delay=1.0e-12 rise_delay=1.0e-12 fall_delay=1.0e-12)",
                            "ugff", "d_dlatch", "d0_gff", ""));
    add_xlator(*default_models_,
               create_xlate("",
                            "(sr_delay=1.0e-12 enable_delay=1.0e-12 set_delay=1.0e-12 "
                            "reset_delay=1.0e-12 rise_delay=1.0e-12 fall_delay=1.0e-12)",
                            "ugff", "d_srlatch", "d0_gff", ""));
    /*  .model d0_eff ueff ()  */
    add_xlator(*default_models_,
               create_xlate("",
                            "(clk_delay=1.0e-12 set_delay=1.0e-12 reset_delay=1.0e-12 "
                            "rise_delay=1.0e-12 fall_delay=1.0e-12)",
                            "ueff", "", "d0_eff", ""));
    /*  .model d0_tgate utgate ()  */
    add_xlator(*default_models_, create_xlate("", "(inertial_delay=true delay=1.0e-12)", "utgate",
                                              "", "d0_tgate", ""));
    /* reset for the new subckt */
    add_zero_delay_inverter_model_ = false;
    add_drive_hilo_ = false;
    behavioral_pending_ = false;  // neospice: see u_process_instance
}

// udevices.c:1056-1084
void TranslationContext::determine_port_type() {
    for (const auto& name : port_names_list_.names()) {
        const bool inp = input_names_list_.contains(name);
        const bool outp = output_names_list_.contains(name);
        const bool tri = tristate_names_list_.contains(name);
        const char* port_type = "UNKNOWN";
        if (tri) {
            if (outp && inp) {
                port_type = "INOUT";
            } else if (outp) {
                port_type = "OUT";
            }
        } else {
            if (outp && inp) {
                port_type = "OUT";
            } else if (outp) {
                port_type = "OUT";
            } else if (inp) {
                port_type = "IN";
            }
        }
        out(tprintf("* port: %s %s\n", name.c_str(), port_type));
    }
}

// udevices.c:1086-1126
void TranslationContext::cleanup_udevice(bool global) {
    if (global) {
        global_model_xlatorp_.reset();
        global_model_hash_table_.reset();
        xsubckt_names_list_.clear();
        return;
    }

    if (ps_ports_and_pins_ & 1) determine_port_type();

    translated_p_.reset();
    model_xlatorp_.reset();
    default_models_.reset();
    add_zero_delay_inverter_model_ = false;
    add_drive_hilo_ = false;
    input_names_list_.clear();
    output_names_list_.clear();
    tristate_names_list_.clear();
    port_names_list_.clear();
    new_names_list_.clear();
    current_subckt_.reset();
    subckt_msg_count_ = 0;
}

// The key of the global model hash table (udevices.c:1156-1161).
static std::string global_model_key(const XlateData& x) {
    std::string key = x.tmodel;
    if (!x.xspice.empty()) key += "___" + x.xspice;
    return key;
}

// udevices.c:1151-1167
const XlateData* TranslationContext::find_global_model_from_table(const XlateData& x) const {
    if (global_model_hash_table_ && global_model_xlatorp_) {
        auto it = global_model_hash_table_->find(global_model_key(x));
        if (it != global_model_hash_table_->end()) return &global_model_xlatorp_->items[it->second];
    }
    return nullptr;
}

// udevices.c:1169-1193
void TranslationContext::insert_global_model_in_table(std::size_t index) {
    if (global_model_hash_table_) {
        const XlateData& x = global_model_xlatorp_->items[index];
        // nghash_insert keeps the first entry of a key.
        global_model_hash_table_->emplace(global_model_key(x), index);
    }
}

// udevices.c:1195-1226
const XlateData* TranslationContext::find_in_model_xlator(const XlateData& x, bool global) const {
    /* for global timing models do not search the default models */
    if (global) {
        if (!ps_global_tmodels_) return nullptr;

        if (ps_global_hash_table_) {
            if (global_model_hash_table_) return find_global_model_from_table(x);
        } else {
            if (global_model_xlatorp_) return find_tmodel_in_xlator(x, *global_model_xlatorp_);
        }
        return nullptr;
    } else {
        if (model_xlatorp_) {
            const XlateData* x1 = find_tmodel_in_xlator(x, *model_xlatorp_);
            if (x1) return x1;
        }
    }
    /* If the timing model is not found local to the subckt,
     * search for a default model
     */
    if (!default_models_) return nullptr;
    return find_tmodel_in_xlator(x, *default_models_);
}

// udevices.c:1228-1254
void TranslationContext::add_delays_to_model_xlator(const std::string& delays,
                                                    const std::string& utype,
                                                    const std::string& xspice,
                                                    const std::string& tmodel, bool global) {
    /*
      Specify xspice as "d_dlatch" or "d_srlatch" for ugff
      otherwise xspice == ""
    */
    std::optional<Xlator>& xlp = global ? global_model_xlatorp_ : model_xlatorp_;
    if (!xlp) return;
    XlateData x = create_xlate_model(delays, utype, xspice, tmodel);
    if (find_in_model_xlator(x, global)) return;
    add_xlator(*xlp, std::move(x));
    if (global && ps_global_hash_table_) insert_global_model_in_table(xlp->items.size() - 1);
}

}  // namespace neospice::udevices
