#pragma once

// State and data types of the PSpice U-device translator. See udevices.hpp
// for the module overview.

#include "parser/tokenizer.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace neospice::udevices {

// ---------------------------------------------------------------------------
// Typed front-end variables (the `set` variables that cp_getvar reads).
// ---------------------------------------------------------------------------

// One front-end variable with its ngspice type (CP_BOOL, CP_NUM, CP_REAL,
// CP_STRING). `set x=2` in .spiceinit gives a number; `-D x=2` on the command
// line gives a string.
struct Variable {
    // List is CP_LIST: `set x = ( a "b c" 1 )`, elements in `list`.
    enum class Type { Bool, Num, Real, String, List };
    Type type = Type::Bool;
    int num = 0;
    double real = 0.0;
    std::string str;
    std::vector<Variable> list;

    static Variable boolean() { return Variable{}; }
    static Variable number(int v) {
        Variable x;
        x.type = Type::Num;
        x.num = v;
        return x;
    }
    static Variable real_number(double v) {
        Variable x;
        x.type = Type::Real;
        x.real = v;
        return x;
    }
    static Variable string(std::string v) {
        Variable x;
        x.type = Type::String;
        x.str = std::move(v);
        return x;
    }
};

using VariableTable = std::map<std::string, Variable>;

// cp_getvar(name, CP_NUM, ...) (frontend/variable.c:682-773): a CP_NUM
// variable gives its value, a CP_REAL one is truncated to int, and any other
// type (a -D string, a bare boolean `set`) is not a number: returns false and
// leaves `out` unchanged.
bool get_numeric_variable(const VariableTable& vars, const std::string& name, int& out);

// ---------------------------------------------------------------------------
// Messages, outcomes and the I/O metadata record.
// ---------------------------------------------------------------------------

enum class Stream { Stdout, Stderr };

// Text exactly as udevices.c / inpcompat.c print it with printf or
// fprintf(stderr, ...): one entry per print call, newlines included. Text that
// ngspice copies from a card (a .subckt line, an instance line) is the card
// rebuilt from its tokens, so its inner white space is single spaces.
struct Message {
    Stream stream = Stream::Stdout;
    std::string text;
};

// struct udevices_info (include/ngspice/udevices.h).
struct UdevicesInfo {
    int mntymx = 0;
    bool shorter_delays = false;
};

enum class InstanceStatus {
    Translated,
    // Translated, but no timing model of the instance's name was found: the
    // generated A card names a .model that is not emitted (design 4.6
    // "Outcomes", case 3).
    TranslatedWithoutTimingModel,
    // The subcircuit was not rewritten; the card goes on unchanged.
    Untranslated,
};

struct InstanceOutcome {
    std::string subckt;     // name of the enclosing .subckt
    std::string instance;   // U instance name as written (lowercase)
    std::string type;       // instance type without its (n,m) part
    int line_number = 0;
    InstanceStatus status = InstanceStatus::Untranslated;
};

enum class SubcktStatus {
    Translated,
    Untranslated,
    // Holds no U or X card: not a translation candidate.
    NotCandidate,
};

enum class UntranslatedReason {
    None,
    // First pass: a U card of an unsupported type, or a card that is not a
    // U card, an X card, a comment or a .model (inpcompat.c:614-617).
    CardNotAccepted,
    // First pass: a .model card that u_process_model_line rejects.
    ModelNotAccepted,
    // Second pass: u_process_instance failed (inpcompat.c:592-601).
    SecondPassFailed,
    // replacement_udevice_cards found a name collision (udevices.c:819-822).
    NameCollision,
    // A LOGICEXP or PINDLY instance whose translator is not available yet
    // (BehavioralTranslator returned NotTranslated).
    BehavioralNotTranslated,
    // ps_udevice_exit ended the run inside this subcircuit.
    Fatal,
};

struct SubcktOutcome {
    std::string name;
    int line_number = 0;
    SubcktStatus status = SubcktStatus::NotCandidate;
    UntranslatedReason reason = UntranslatedReason::None;
    // For a translated subcircuit: the new .subckt line (optional: removed)
    // and the replacement cards, as text (the TRANS_OUT lines).
    std::string header_text;
    std::vector<std::string> body_text;
    // Index range in DeckTranslation::instances.
    std::size_t first_instance = 0;
    std::size_t instance_count = 0;
};

// The data the reference translation discards, kept for the later I/O
// models (design 4.6 "Data for later I/O models"). A passive record: nothing
// reads it on this branch.
struct SubcktIoRecord {
    std::string name;
    int line_number = 0;
    std::vector<std::string> ports;
    // The optional: section, e.g. dpwr=$g_dpwr: the hierarchical supply
    // bindings of the power and ground pins.
    std::vector<std::pair<std::string, std::string>> optional_bindings;
    // The params: section tokens (the hierarchical parameter context, e.g.
    // mntymxdly=0 io_level=0).
    std::vector<std::string> params;
};

struct UInstanceIoRecord {
    std::string subckt;
    std::string instance;
    std::string type;       // without (n,m)
    int num1 = -1;
    int num2 = -1;
    std::string power_node;
    std::string ground_node;
    std::string timing_model;   // empty when the type has none or it is missing
    std::string io_model;       // the uio model name, empty when absent
    // Tokens after the I/O model, e.g. mntymxdly={mntymxdly} io_level={io_level}.
    std::vector<std::string> params;
    std::optional<std::string> mntymxdly;
    std::optional<std::string> io_level;
    std::vector<std::string> tokens;  // the whole card
    int line_number = 0;
};

struct UioModelRecord {
    std::string subckt;  // empty at top level
    std::string name;
    std::vector<std::string> tokens;
    int line_number = 0;
};

struct IoMetadata {
    std::vector<SubcktIoRecord> subckts;
    std::vector<UInstanceIoRecord> instances;
    std::vector<UioModelRecord> uio_models;
};

// ---------------------------------------------------------------------------
// Hook for LOGICEXP and PINDLY (frontend/logicexp.c, ported separately).
// ---------------------------------------------------------------------------

class TranslationContext;

enum class BehavioralResult {
    Translated,     // f_logicexp / f_pindly returned TRUE
    Failed,         // returned FALSE (ngspice's error path follows)
    NotTranslated,  // no translator yet: leave the subcircuit untranslated
};

// u_process_instance hands a LOGICEXP or PINDLY card to this interface
// (udevices.c:4504-4533). An implementation adds its output through
// TranslationContext::u_add_instance, u_add_logicexp_model and
// u_remember_pin and prints through out()/err(), as logicexp.c does.
class BehavioralTranslator {
public:
    virtual ~BehavioralTranslator() = default;
    virtual BehavioralResult logicexp(TranslationContext& ctx, const std::string& line,
                                      int optimize) = 0;
    virtual BehavioralResult pindly(TranslationContext& ctx, const std::string& line) = 0;
};

// A translator that answers "not translated": the subcircuit is left
// untranslated (UntranslatedReason::BehavioralNotTranslated). Not ngspice
// behaviour; the production translator is LogicexpTranslator (logicexp.hpp),
// which a TranslationContext creates when it is given none.
class PendingBehavioralTranslator final : public BehavioralTranslator {
public:
    BehavioralResult logicexp(TranslationContext&, const std::string&, int) override {
        return BehavioralResult::NotTranslated;
    }
    BehavioralResult pindly(TranslationContext&, const std::string&) override {
        return BehavioralResult::NotTranslated;
    }
};

// ---------------------------------------------------------------------------
// Internal data of the port (udevices.c:117-236).
// ---------------------------------------------------------------------------

namespace detail {

// struct s_xlate (udevices.c:198-207). Unused fields are "".
struct XlateData {
    std::string translated;  // the translated instance line
    std::string delays;      // the delays from the pspice timing model
    std::string utype;       // ugate, utgate, ueff, ugff, udly
    std::string xspice;      // xspice device type such as d_and, d_dff
    std::string tmodel;      // timing model name of pspice instance or model
    std::string mname;       // name of the xspice timing model of the instance
};

// struct s_xlator (udevices.c:209-214): an ordered list.
struct Xlator {
    std::vector<XlateData> items;
};

// NAME_ENTRY lists (udevices.c:231-296): insertion order, no duplicates.
class NameList {
public:
    void add(const std::string& name) {
        if (set_.insert(name).second) order_.push_back(name);
    }
    bool contains(const std::string& name) const { return set_.count(name) != 0; }
    const std::vector<std::string>& names() const { return order_; }
    bool empty() const { return order_.empty(); }
    void clear() {
        order_.clear();
        set_.clear();
    }

private:
    std::vector<std::string> order_;
    std::unordered_set<std::string> set_;
};

struct InstanceHdr;
struct GateInstance;
struct CompoundInstance;
struct DffInstance;
struct JkffInstance;
struct SrffInstance;
struct DltchInstance;
struct TimingData;

// ps_udevice_exit: controlled_exit(EXIT_FAILURE) from u_process_instance.
struct UdeviceExit {};

}  // namespace detail

// ---------------------------------------------------------------------------
// The translation context: every static of udevices.c as a member.
// ---------------------------------------------------------------------------

// One context belongs to one parse (one u_instances run in ngspice terms).
// The ps_* members start at the initial values of the C statics
// (udevices.c:302-316) and are refreshed from the typed variables where
// initialize_udevice reads them, so a value is used before it is first read
// exactly as in a fresh ngspice process.
class TranslationContext {
public:
    // `behavioral` translates LOGICEXP and PINDLY cards; null makes the
    // context own a LogicexpTranslator (logicexp.hpp) for its lifetime.
    explicit TranslationContext(VariableTable variables,
                                BehavioralTranslator* behavioral = nullptr);

    // --- The udevices.h interface ------------------------------------------
    void initialize_udevice(const std::string* subckt_line);
    void cleanup_udevice(bool global);
    bool u_process_instance(const std::string& nline);
    bool u_process_model_line(const std::string& line, bool global);
    bool u_check_instance(const std::string& line);
    // Returns the replacement cards, or nullopt for ngspice's NULL.
    std::optional<std::vector<std::string>> replacement_udevice_cards();
    void u_add_instance(const std::string& str);
    void u_add_logicexp_model(const std::string& tmodel, const std::string& xspice_gate,
                              const std::string& model_name);
    void u_remember_pin(const std::string& name, int type);
    UdevicesInfo u_get_udevices_info() const { return mntymx_shorter_; }
    void u_subckt_line(const std::string& subckt_line);

    // --- Output ------------------------------------------------------------
    void out(const std::string& text);  // printf
    void err(const std::string& text);  // fprintf(stderr, ...)
    const std::vector<Message>& messages() const { return messages_; }

    // --- Per-instance bookkeeping for the driver ----------------------------
    // Cleared before each u_process_instance call; set when a timing model
    // was not found for the instance (gen_timing_model returned FALSE).
    bool instance_missing_timing_model() const { return missing_tmodel_; }
    void clear_instance_missing_timing_model() { missing_tmodel_ = false; }
    // Set when the behavioral hook answered NotTranslated for a card of the
    // current subcircuit; cleared by initialize_udevice.
    bool behavioral_not_translated() const { return behavioral_pending_; }
    // num_name_collisions of the current subcircuit.
    unsigned int name_collisions() const { return num_name_collisions_; }

    // Option values as the C statics currently hold them.
    int ps_global_tmodels() const { return ps_global_tmodels_; }
    int ps_global_hash_table() const { return ps_global_hash_table_; }
    int ps_ports_and_pins() const { return ps_ports_and_pins_; }
    int ps_udevice_msgs() const { return ps_udevice_msgs_; }
    int ps_udevice_exit() const { return ps_udevice_exit_; }
    int ps_scan_gates_optimize() const { return ps_scan_gates_optimize_; }
    int ps_tpz_delays() const { return ps_tpz_delays_; }
    int ps_with_inverters() const { return ps_with_inverters_; }
    int ps_with_tri_inverters() const { return ps_with_tri_inverters_; }
    int ps_use_mntymx() const { return ps_use_mntymx_; }

    const VariableTable& variables() const { return variables_; }
    bool get_num(const char* name, int& out) const;

private:
    using Xlator = detail::Xlator;
    using XlateData = detail::XlateData;

    // udevices.c:331-469
    void set_u_devices_info(int mntymx_duration);
    void check_name_unused(const std::string& name);
    void find_collision(const std::string& name, const detail::NameList& list);
    bool there_are_name_collisions();
    void add_pin_name(const std::string& name, detail::NameList& list);
    void add_input_pin(const std::string& name);
    void add_output_pin(const std::string& name);
    void add_tristate_pin(const std::string& name);
    void add_port_name(const std::string& name);
    void add_xsubckt_name(const std::string& name);
    void add_all_port_names(const std::string& subckt_line);
    void determine_port_type();

    // udevices.c:1128-1254
    const XlateData* find_global_model_from_table(const XlateData& x) const;
    void insert_global_model_in_table(std::size_t index);
    const XlateData* find_in_model_xlator(const XlateData& x, bool global) const;
    void add_delays_to_model_xlator(const std::string& delays, const std::string& utype,
                                    const std::string& xspice, const std::string& tmodel,
                                    bool global);

    // udevices.c:1805-2820
    std::string new_inverter(const std::string& iname, const std::string& node, Xlator& xlp);
    bool gen_timing_model(const std::string& tmodel, const std::string& utype,
                          const std::string& xspice, const std::string& newname, Xlator& xlp);
    std::optional<Xlator> gen_dff_instance(const detail::DffInstance* ip, int withinv);
    std::optional<Xlator> gen_jkff_instance(const detail::JkffInstance* ip, int withinv);
    std::optional<Xlator> gen_dltch_instance(const detail::DltchInstance* ip, int withinv);
    std::optional<Xlator> gen_srff_instance(const detail::SrffInstance* ip, int withinv);
    std::optional<Xlator> gen_compound_instance(const detail::CompoundInstance* compi);
    std::optional<Xlator> gen_gate_instance(const detail::GateInstance* gip);

    // udevices.c:2822-3470
    void estimate_typ(detail::TimingData& tdp);
    void estimate_delay(detail::TimingData& tdp);
    const std::string* select_delay(const std::string* delay1, const std::string* delay2);
    std::string get_delays_ugate(const std::string& rem);
    std::string get_delays_udly(const std::string& rem);
    std::string get_delays_utgate(const std::string& rem);
    std::string get_delays_ueff(const std::string& rem);
    std::optional<std::string> get_delays_ugff(const std::string& rem, const std::string& d_name);
    void set_current_tmodel(const std::string* tmodel);
    const std::string* get_current_tmodel() const;
    bool u_process_model(const std::string& nline, const std::string& original, bool global);
    std::string get_name_hilo(const std::string& tok_str);

    // udevices.c:3491-4117
    std::optional<detail::DffInstance> add_dff_inout_timing_model(const detail::InstanceHdr& hdr,
                                                                  const std::string& start);
    std::optional<detail::DltchInstance> add_dltch_inout_timing_model(
        const detail::InstanceHdr& hdr, const std::string& start);
    std::optional<detail::JkffInstance> add_jkff_inout_timing_model(
        const detail::InstanceHdr& hdr, const std::string& start);
    std::optional<detail::SrffInstance> add_srff_inout_timing_model(
        const detail::InstanceHdr& hdr, const std::string& start);
    std::optional<detail::CompoundInstance> add_compound_inout_timing_model(
        const detail::InstanceHdr& hdr, const std::string& start);
    std::optional<detail::GateInstance> add_array_inout_timing_model(
        const detail::InstanceHdr& hdr, const std::string& start);
    std::optional<detail::GateInstance> add_gate_inout_timing_model(
        const detail::InstanceHdr& hdr, const std::string& start);

    // udevices.c:4134-4314, 4389-4459
    std::optional<Xlator> translate_pull(const detail::InstanceHdr& hdr, const std::string& start);
    std::optional<Xlator> translate_dlyline(const detail::InstanceHdr& hdr,
                                            const std::string& start);
    std::optional<Xlator> translate_ff_latch(const detail::InstanceHdr& hdr,
                                             const std::string& start);
    std::optional<Xlator> translate_gate(const detail::InstanceHdr& hdr, const std::string& start);
    bool subcircuit_has_no_optional(const std::string& str) const;
    int remove_optional(std::string& dstr, const std::string& line) const;

    VariableTable variables_;
    BehavioralTranslator* behavioral_;
    // The LogicexpTranslator made when the constructor is given none.
    std::unique_ptr<BehavioralTranslator> owned_behavioral_;

    // udevices.c:302-316, initial values of the statics.
    int ps_global_tmodels_ = 0;
    int ps_global_hash_table_ = 1;
    int ps_ports_and_pins_ = 0;
    int ps_udevice_msgs_ = 0;
    int ps_udevice_exit_ = 0;
    int ps_scan_gates_optimize_ = 1;
    int ps_tpz_delays_ = 0;
    int ps_with_inverters_ = 0;
    int ps_with_tri_inverters_ = 0;
    int ps_use_mntymx_ = 0;
    UdevicesInfo mntymx_shorter_{0, false};

    // udevices.c:318-329
    detail::NameList new_names_list_;
    detail::NameList input_names_list_;
    detail::NameList output_names_list_;
    detail::NameList tristate_names_list_;
    detail::NameList port_names_list_;
    detail::NameList xsubckt_names_list_;
    unsigned int num_name_collisions_ = 0;
    bool add_zero_delay_inverter_model_ = false;
    bool add_drive_hilo_ = false;
    std::optional<std::string> current_subckt_;
    unsigned int subckt_msg_count_ = 0;

    // udevices.c:782-794 (nullopt stands for a NULL Xlatorp)
    std::optional<Xlator> model_xlatorp_;
    std::optional<Xlator> global_model_xlatorp_;
    // nghash table of global models: key -> index in global_model_xlatorp_
    std::optional<std::unordered_map<std::string, std::size_t>> global_model_hash_table_;
    std::optional<Xlator> default_models_;
    std::optional<Xlator> translated_p_;

    // udevices.c:3385
    std::optional<std::string> current_tmodel_;

    std::vector<Message> messages_;
    bool missing_tmodel_ = false;
    bool behavioral_pending_ = false;
};

}  // namespace neospice::udevices
