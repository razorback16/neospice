#pragma once
#include "core/circuit.hpp"
#include "parser/parse_state.hpp"
#include "parser/subcircuit.hpp"
#include "parser/front_end_variables.hpp"
#include "parser/udevice_stage.hpp"
#include <optional>
#include <set>
#include <string>
#include <unordered_map>

namespace neospice {

/// What the back end of a parse needs to know about the text of all the
/// subcircuit definitions. It does not depend on parameter values, so it is
/// found once: a vendor library can hold thousands of lines.
struct DefinitionScan {
    bool string_params = false;  // has_string_params() of the definitions
    bool a_cards = false;        // a definition has an A card
    int dot_if_balance = 0;      // .if cards minus .endif cards
    // The .options cards of each definition that has some.
    std::vector<std::vector<TokenizedLine>> option_cards;
};
DefinitionScan scan_definitions(const std::unordered_map<std::string, SubcircuitDef>& defs);

/// Parameter-independent front end of a parse: include resolution,
/// tokenization and subcircuit extraction. It is immutable once built and may
/// be shared by concurrent parse_prepared() calls.
struct PreparedNetlist {
    std::string title;
    SpiceDialect dialect = SpiceDialect::AUTO;
    std::vector<TokenizedLine> lines;  // top-level lines after subcircuit extraction
    // The files the lines come from (TokenizedLine::source_file indexes it).
    std::vector<SourceFile> source_files;
    std::unordered_map<std::string, SubcircuitDef> subcircuit_defs;
    DefinitionScan definition_scan;  // of subcircuit_defs
    // The PSpice U-device translation stage (udevice_stage.hpp): outcomes,
    // messages, the translated subcircuits before the $d_hi correction, and
    // the corrections. Empty unless the deck is read in PSpice compatibility.
    UdeviceStageRecord udevice_stage;
    // Infile_Path of the run built from it (event/run_files.hpp): ngdirname
    // of the deck path as given to prepare_file(), or the directory given by
    // set_input_dir() for text; unset otherwise.
    std::optional<std::string> infile_path;
};

/// The file a text given to NetlistParser::resolve_includes comes from, for
/// the UTF-8 check that read_and_resolve_includes() runs (Utf8SyntaxCheck):
/// its path as opened, the number of the first line of the text in it, and
/// whether that line is the deck's title.
struct IncludeSource {
    std::string path;
    int first_line = 1;
    bool title = false;
};

class NetlistParser {
public:
    Circuit parse(const std::string& netlist);
    Circuit parse_file(const std::string& filepath);

    /// Split parse() into a reusable front end and a per-circuit back end.
    /// parse_prepared(prepare(text)) builds the same circuit as parse(text);
    /// parameter overrides apply only in parse_prepared().
    PreparedNetlist prepare(const std::string& netlist);
    PreparedNetlist prepare_file(const std::string& filepath);
    Circuit parse_prepared(const PreparedNetlist& prepared);

    /// The top-level cards after subcircuit expansion (the steps of
    /// parse_prepared() up to and including expansion), for the
    /// `--dump-stage expand` listing.
    std::vector<TokenizedLine> expand_prepared(const PreparedNetlist& prepared);

    void set_parameter_overrides(const std::map<std::string, double>& values) {
        parameter_overrides_ = values;
    }
    void set_dialect(SpiceDialect d) { dialect_ = d; }
    SpiceDialect dialect() const { return dialect_; }

    /// Force PSpice/LTspice compatibility mode (options.pspice_compat) instead
    /// of deriving it from the auto-detected dialect. Mirrors ngspice's
    /// `-D ngbehavior=ps/lt/psa` override, which the netlist-keyword heuristic
    /// cannot infer for keyword-free vendor libraries. std::nullopt = auto.
    void set_force_pspice_compat(std::optional<bool> v) { force_pspice_compat_ = v; }

    /// Force ngspice 47 newcompat.ps, the part of `ngbehavior` that contains
    /// "ps". It selects the gnd rule of inp_fix_gnd_name, which `lt` does not
    /// share. std::nullopt = follow the compatibility mode above.
    void set_force_ps_mode(std::optional<bool> v) { force_ps_mode_ = v; }

    /// The `a`, `lt` and `hs` parts of `ngbehavior` that numparam reads
    /// (newcompat.a, .lt, .hs). std::nullopt: `a` follows the forced
    /// compatibility mode (set_force_pspice_compat(true) is `psa`), `lt` and
    /// `hs` are off.
    void set_force_a_mode(std::optional<bool> v) { force_a_mode_ = v; }
    void set_force_lt_mode(std::optional<bool> v) { force_lt_mode_ = v; }
    void set_force_hs_mode(std::optional<bool> v) { force_hs_mode_ = v; }
    /// ngspice 47 newcompat.xs: PULSE reads its eighth value as a phase.
    void set_force_xs_mode(std::optional<bool> v) { force_xs_mode_ = v; }

    /// The typed front-end variables (`set` / `-D`, front_end_variables.hpp)
    /// that the front end reads, e.g. the ps_* options of the U-device
    /// translator.
    void set_variables(FrontEndVariables v) { variables_ = std::move(v); }
    const FrontEndVariables& variables() const { return variables_; }

    /// The directory that file-backed code models (d_source, d_state) of a
    /// circuit parsed from text resolve relative data files against: the
    /// run's Infile_Path (event/run_files.hpp, plan U4). Unset by default, as
    /// ngspice 47's API text path has none. parse_file() and prepare_file()
    /// replace it with ngdirname of the path they read.
    void set_input_dir(std::optional<std::string> dir) { infile_path_ = std::move(dir); }

    /// Whether the circuit may start the program of a d_process model and load
    /// the library of a d_cosim model (event/external_code.hpp).
    void set_allow_external_code(bool allow) { allow_external_code_ = allow; }

    const std::unordered_map<std::string, SubcircuitDef>& subcircuit_defs() const {
        return subcircuit_defs_;
    }

    /// Recursively resolve .include / .lib directives in a netlist string.
    /// base_dir: directory of the file containing this netlist (for relative paths)
    /// include_stack: set of canonical paths already being processed (for circular detection)
    /// source: the file `content` comes from (IncludeSource).
    std::string resolve_includes(const std::string& content,
                                 const std::string& base_dir,
                                 std::set<std::string>& include_stack,
                                 const IncludeSource& source = {});

    /// Load subcircuit, model, function, and parameter definitions from a file
    /// without building a full circuit.  Used by Circuit::include().
    DefinitionSet load_definitions(const std::string& filepath);

    /// Expand a subcircuit instance into an existing circuit.
    /// Looks up subckt_name in defs, synthesises an X-line, expands it,
    /// and runs pass1/pass2/pass3 to add the resulting devices to ckt.
    /// Does NOT call finalize — the caller is responsible for that.
    void expand_subcircuit_into(
        Circuit& ckt,
        const std::string& instance_name,
        const std::string& subckt_name,
        const std::vector<std::string>& port_nodes,
        const DefinitionSet& defs,
        const std::unordered_map<std::string, std::string>& instance_params = {});

private:
    std::map<std::string, double> parameter_overrides_;
    SpiceDialect dialect_ = SpiceDialect::AUTO;
    std::optional<bool> force_pspice_compat_;  // nullopt = derive from dialect_
    std::optional<bool> force_ps_mode_;        // nullopt = follow force_pspice_compat_
    std::optional<bool> force_a_mode_;
    std::optional<bool> force_lt_mode_;
    std::optional<bool> force_hs_mode_;
    std::optional<bool> force_xs_mode_;
    FrontEndVariables variables_;
    bool allow_external_code_ = false;
    // The UTF-8 check of the file being read (read_and_resolve_includes);
    // null otherwise.
    Utf8SyntaxCheck* utf8_check_ = nullptr;
    /// newcompat.a: the whole deck is processed by pspice_compat.
    bool a_mode() const {
        return force_a_mode_.value_or(force_pspice_compat_.value_or(false));
    }
    /// Set the per-thread numparam mode for the lines about to be parsed.
    void apply_numparam_mode(SpiceDialect dialect,
                             const std::vector<TokenizedLine>& lines) const;
    bool ps_mode(SpiceDialect dialect) const {
        return force_ps_mode_.value_or(force_pspice_compat_.value_or(dialect == SpiceDialect::PSPICE));
    }
    std::unordered_map<std::string, SubcircuitDef> subcircuit_defs_;

    SpiceDialect detect_dialect(const std::string& content) const;

    // Shared by parse_file() and prepare_file().
    std::string read_and_resolve_includes(const std::string& filepath);

    // Back end shared by parse() and parse_prepared(): passes 0.25 through 3.
    Circuit build_circuit(
        std::vector<TokenizedLine> lines,
        const std::unordered_map<std::string, SubcircuitDef>& subcircuit_defs,
        const DefinitionScan& definition_scan, const std::string& title, SpiceDialect dialect,
        const std::optional<std::string>& infile_path);

    // Parser pass functions (share state via ParseState struct). Pass 0 runs
    // before a ParseState exists, so prepared definitions remain read-only.
    // `root_is_circuit` is true when `lines` is a deck to simulate: its own
    // text is then used input, and a .subckt left open at its end is fatal.
    // For a definitions library it is false, and the open definition is
    // marked defective instead (fatal only if instantiated).
    static void pass0_extract_subcircuits(
        std::vector<TokenizedLine>& lines,
        std::unordered_map<std::string, SubcircuitDef>& subcircuit_defs,
        bool root_is_circuit = true);
    // The XSPICE event side (event/elaborate.hpp): Evtcheck_nodes after
    // pass 2 (the auto-bridges and their second parse), and the finish
    // (MIFsetup defaults, EVTinit, the hybrid devices) after pass 3.
    void bridge_event_nodes(ParseState& state);
    void finish_event_side(ParseState& state, const std::optional<std::string>& infile_path);
    // The directory of the file prepare_file() read ("" for text), where
    // inp_pathresolve looks for an auto-bridge .include file.
    std::string source_dir_;
    // Infile_Path for the next prepare(): ngdirname of the deck path as
    // given to read_and_resolve_includes() (main.c:1431-1434), or
    // set_input_dir()'s directory.
    std::optional<std::string> infile_path_;

    static void pass025_resolve_funcs_params(ParseState& state);
    static void pass04_collect_globals(ParseState& state);
    static void pass05_expand_subcircuits(ParseState& state, const DefinitionScan& scan);
    static void pass1_collect_models_params(ParseState& state);
    static void pass2_parse_elements(ParseState& state);
    static void pass3_resolve_deferred(ParseState& state);

    // Lazy .model support: parse + AKO-resolve + memoize a single model card on
    // first reference. Returns a pointer to the cached ModelCard, or nullptr if
    // no .model with that name exists. `name` may be any case (it is lowercased
    // internally). Transitively materializes the AKO base if present.
    static ModelCard* ensure_model(ParseState& state, const std::string& name);

    // Force every .model card in `model_raw` to be parsed/resolved now. Used by
    // the load_definitions() / Circuit::include() API path, which packages the
    // full model set into a DefinitionSet.
    static void materialize_all_models(ParseState& state);

    // ngspice 47 INP2M and INPgetModBin: replace the model name on each M card
    // that names a binned model by the name of the bin that holds its L and W.
    static void select_mos_bins(ParseState& state);
};

} // namespace neospice
