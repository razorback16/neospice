#pragma once

#include "core/circuit.hpp"
#include "parser/front_end_variables.hpp"
#include "parser/expression.hpp"
#include "parser/model_cards.hpp"
#include "parser/mos_binning.hpp"
#include "parser/subcircuit.hpp"
#include "parser/tokenizer.hpp"
#include "parser/xspice_a_card.hpp"
#include "devices/asrc/asrc_device.hpp"
#include "devices/asrc/expression_ast.hpp"
#include "devices/device_registry.hpp"
#include "devices/cpl.hpp"
#include "devices/txl.hpp"
#include "devices/urc.hpp"
#include "devices/vcvs_nonlinear.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace neospice::event {
class Elaboration;
}

namespace neospice {

/// A self-contained set of definitions extracted from a SPICE file.
/// Used by Circuit::include() / Circuit::X() to load subcircuits,
/// models, functions, and parameters without building an entire circuit.
struct DefinitionSet {
    std::unordered_map<std::string, SubcircuitDef> subcircuit_defs;
    std::unordered_map<std::string, ModelCard> models;
    std::unordered_map<std::string, FuncDef> func_defs;
    std::unordered_map<std::string, double> params;
};

struct ParseState {
    // Output circuit (reference, not value -- caller owns it)
    Circuit& ckt;

    // Tokenized lines (mutated across passes)
    std::vector<TokenizedLine> lines;

    // Designator position and name groups of each hierarchical device name,
    // from expansion. Bound to the Device objects once the last device has
    // been created.
    struct ExpandedName {
        std::size_t designator_pos = 0;
        std::vector<std::uint32_t> name_groups;
    };
    std::unordered_map<std::string, ExpandedName> hierarchical_designators;

    // Subcircuit definitions, read-only after pass 0 (may be shared)
    const std::unordered_map<std::string, SubcircuitDef>& subcircuit_defs;

    std::map<std::string, double> parameter_overrides;

    double cshunt = 0.0;         // `.options cshunt`, 0 when not given
    bool bypass_warned = false;  // the warning for `.options bypass` is out

    // Whether d_process and d_cosim may start (event/external_code.hpp).
    bool allow_external_code = false;
    // The `set` variables of the parser, or null.
    const FrontEndVariables* variables = nullptr;
    // `.options seed=`, for the random sources.
    std::optional<std::uint32_t> random_seed;

    // Expression/param state
    std::unordered_map<std::string, FuncDef> func_defs;
    std::unordered_map<std::string, double> global_params;
    // Kept in decks with A cards.
    InstanceParams instance_params;
    // The top-level string parameters.
    std::map<std::string, std::string> string_params;
    std::unordered_map<std::string, double> params;
    std::unordered_set<std::string> global_nodes;

    // Model state
    // `models` is a *memoization cache*: a model card is fully parsed (via
    // parse_model_card + AKO resolution) only when it is first referenced by an
    // instance. See `model_raw` below and ensure_model() in netlist_parser.cpp.
    std::unordered_map<std::string, ModelCard> models;
    std::unordered_map<std::string, ResistorModel> res_models;
    std::unordered_map<std::string, CapacitorModel> cap_models;
    std::unordered_map<std::string, InductorModel> ind_models;
    std::unordered_map<std::string, UrcModel> urc_models;
    std::unordered_map<std::string, std::shared_ptr<const TxlModel>> txl_models;
    std::unordered_map<std::string, std::shared_ptr<const CplModel>> cpl_models;
    // The live models of hand-converted cards with TEMPER expressions, by
    // device kind and model name; the circuit owns them.
    std::unordered_map<std::string, const void*> temperature_models;
    int next_model_order = 0;
    int next_element_order = 0;
    int next_setup_model_order = 0;
    int next_setup_instance_order = 0;
    std::unordered_map<std::string, int> setup_model_order;

    // Lazy .model parsing support.
    //   raw_tokens : the original ".model ..." token vector for the card.
    //   key        : lowercased model name (matches the lowercased keys produced
    //                by subcircuit expansion and used everywhere for lookup).
    // Pass 1 populates this cheaply for every .model card; the expensive
    // parse_model_card work is deferred until ensure_model() is called for a
    // referenced model.
    struct RawModel {
        std::vector<std::string> tokens;
        int source_order = 0;
        bool parsed = false;       // memoized into `models` yet?
        bool resolving = false;    // cycle guard during AKO resolution
        std::string cache_key;     // key under which it lives in `models`
                                   // (original-case card name); valid iff parsed
        std::size_t local_start = 0;  // where the name on the card starts in the
                                      // instance-prefixed name
    };
    std::unordered_map<std::string, RawModel> model_raw;

    // Binned MOS models (parser/mos_binning.hpp): the keys of the models
    // "nch.<digits>" by lowercase "nch", in deck order; the limits of the
    // cards looked at so far; the `wnflag` front-end variable; and the M cards
    // that name bins none of which holds the device, with the reason.
    std::unordered_map<std::string, std::vector<std::string>> mos_bins;
    std::unordered_map<std::string, std::optional<MosModelBin>> mos_bin_limits;
    int wnflag = 0;
    std::unordered_map<const TokenizedLine*, std::string> mos_without_bin;

    // Deferred struct types (were anonymous structs inside parse())

    struct DeferredCCVS {
        std::string name;
        int32_t np, nn;
        std::string vsense_name;
        double rm;
        int line_number;
    };

    struct DeferredCCCS {
        std::string name;
        int32_t np, nn;
        std::string vsense_name;
        double gain;
        double m = 1.0;
        int line_number;
    };

    struct DeferredPolyCCVS {
        std::string name;
        int32_t np, nn;
        std::vector<std::string> vsense_names;
        std::vector<double> coeffs;
        int line_number;
        int setup_order;  // ParseState::next_setup_model_order at the card
    };

    struct DeferredPolyCCCS {
        std::string name;
        int32_t np, nn;
        std::vector<std::string> vsense_names;
        std::vector<double> coeffs;
        int line_number;
        int setup_order;  // ParseState::next_setup_model_order at the card
    };

    struct DeferredCoupledInductor {
        std::string name;
        std::string l1_name;
        std::string l2_name;
        double coupling;
        int line_number;
        bool library_text = false;  // top-level card of an included file
    };

    struct DeferredVSwitch {
        std::string name;
        int32_t np, nn, ncp, ncn;
        std::string model_name;
        bool initial_on = false;  // ON / OFF flags (swparam.c)
        int line_number;
        bool library_text = false;  // top-level card of an included file
    };

    struct DeferredCSwitch {
        std::string name;
        int32_t np, nn;
        std::string vsense_name;
        std::string model_name;
        bool initial_on = false;  // ON / OFF flags (cswparam.c)
        int line_number;
        bool library_text = false;  // top-level card of an included file
    };

    struct DeferredLTRA {
        std::string name;
        int32_t p1p, p1n, p2p, p2n;
        std::string model_name;
        int line_number;
        bool library_text = false;  // top-level card of an included file
        // Initial conditions
        double ic_v1 = 0.0, ic_i1 = 0.0, ic_v2 = 0.0, ic_i2 = 0.0;
        bool ic_v1_given = false, ic_i1_given = false;
        bool ic_v2_given = false, ic_i2_given = false;
    };

    // A U card with a URC model (INP2U). The elements of the line are built
    // after the whole deck is read, as URCsetup does.
    struct DeferredUrc {
        std::string name;
        int32_t pos, neg, gnd;
        double length = 0.0;
        int lumps = 0;
        bool lumps_given = false;
        std::string model_name;  // key in urc_models
        std::size_t designator_pos = 0;
        std::vector<std::uint32_t> name_groups;
    };

    // A Y card with a TXL model (INP2Y).
    struct DeferredTxl {
        std::string name;
        int32_t pos = -1, neg = -1;
        double length = 0.0;
        bool length_given = false;
        std::shared_ptr<const TxlModel> model;
        std::string model_name;
        std::size_t designator_pos = 0;
        std::vector<std::uint32_t> name_groups;
    };

    // A P card with a CPL model (INP2P).
    struct DeferredCpl {
        std::string name;
        std::vector<int32_t> pos, neg;
        double length = 0.0;
        bool length_given = false;
        std::shared_ptr<const CplModel> model;
        std::string model_name;
        std::size_t designator_pos = 0;
        std::vector<std::uint32_t> name_groups;
    };

    struct DeferredASRC {
        std::string name;
        int32_t np, nn;
        ASRCDevice::Mode mode;
        asrc::CompiledExpression expr;
        // Per-variable resolved data (filled at parse time for V() refs)
        std::vector<int32_t> node_indices;   // -1 = ground, -2 = TIME
        std::vector<int32_t> node_indices2;  // second node for V(n1,n2)
        // Names of vsources for I() refs (resolved later)
        std::vector<std::string> vsrc_names; // empty string if not I() ref
        int line_number;
        // Temperature coefficients
        double tc1 = 0.0;
        double tc2 = 0.0;
        double temp = -1.0;   // Kelvin, when temp_given
        bool temp_given = false;
        double dtemp = 0.0;   // Kelvin
        // ngspice 47 asrc.c M, RECIPROCTC and RECIPROCM
        double m = 1.0;
        int reciproctc = 0;
        int reciprocm = 0;
    };

    // Deferred element vectors
    std::vector<DeferredCCVS> deferred_ccvs;
    std::vector<DeferredCCCS> deferred_cccs;
    std::vector<DeferredPolyCCVS> deferred_poly_ccvs;
    std::vector<DeferredPolyCCCS> deferred_poly_cccs;
    std::vector<DeferredCoupledInductor> deferred_coupled_inductors;
    std::vector<DeferredVSwitch> deferred_vswitches;
    std::vector<DeferredCSwitch> deferred_cswitches;
    std::vector<DeferredLTRA> deferred_ltras;
    std::vector<DeferredUrc> deferred_urcs;
    std::vector<DeferredTxl> deferred_txls;
    std::vector<DeferredCpl> deferred_cpls;
    std::vector<DeferredASRC> deferred_asrcs;

    // XSPICE A cards (parser/xspice_a_card.hpp): the instances in card
    // order and the code-model .model cards they name, by lowercase model
    // name. The event kernel builds its MifInstance data from them.
    std::vector<xspice::AInstance> a_instances;
    std::unordered_map<std::string, xspice::AModel> a_models;
    // Set at the first A card whose code model neospice can parse but not
    // simulate yet: the run stops with it once every card is parsed.
    std::string a_refusal;
    // The event side of the run (event/elaborate.hpp), created at the first
    // A card of a code model neospice simulates.
    std::shared_ptr<event::Elaboration> elaboration;

    // The .nodeset and .ic cards, in card order. ngspice 47 reads them in
    // INPpas3 (spicelib/parser/inppas3.c), after every device card.
    std::vector<TokenizedLine> node_parm_cards;

    // DeviceRegistry parsed elements
    std::unordered_map<char, std::vector<std::unique_ptr<ParsedElement>>> parsed_elements;

    // Dialect
    SpiceDialect dialect = SpiceDialect::AUTO;
    // ngspice 47 newcompat.ps for this parse (NetlistParser::ps_mode).
    bool ps_mode = false;
    // ngspice 47 newcompat.xs for this parse (NetlistParser::xs_mode).
    bool xs_mode = false;

    // node_raw helper: the circuit node of a node token on a device card,
    // named as ngspice 47 INPgetNetTok reads it (inp_net_tok_name).
    std::function<int32_t(const std::string&)> node_raw;

    explicit ParseState(Circuit& c, const std::unordered_map<std::string, SubcircuitDef>& defs)
        : ckt(c), subcircuit_defs(defs) {
        node_raw = [this](const std::string& s) -> int32_t {
            return static_cast<int32_t>(ckt.node(inp_net_tok_name(s)));
        };
    }
};

} // namespace neospice
