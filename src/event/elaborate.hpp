// Elaboration of parsed XSPICE A instances into the event engine of one run:
// the MIF_INP2A registration of every event port (EVTtermInsert), the
// automatic bridges between event and analog nodes (Evtcheck_nodes,
// ngspice 47 xspice/evt/evtcheck_nodes.c), EVTinit, MIFsetup's parameter
// defaulting, and the analog side of every hybrid instance
// (XspiceHybridDevice).
//
// The parser drives it (parser/netlist_parser.cpp):
//   pass 2, each A card         add_instance()   MIF_INP2A (mif_inp2.c:166-500)
//   after pass 2                generate_auto_bridges() then the second parse
//                               of the generated deck (spiceif.c:183-188)
//   after pass 3 (.ic/.nodeset) finish()          EVTinit (spiceif.c:200-207),
//                               MIFsetup defaults, hybrids, options
// Nothing here runs for a deck without an event A card: the parser creates
// the Elaboration at the first one.
//
// Node classes. An event node lives only in the kernel's node list, named as
// its A cards name it; an analog node lives only in the Circuit. The event
// node "0" is an ordinary event node, distinct from analog ground, which
// neospice does not hold as a named node; auto-bridging treats analog ground
// as the analog node named "0", as ngspice's CKTnodes list does (its first
// entry is the ground node "0"), so a bridge can join the two.
//
// Order rules (each from ngspice 47):
//   - EVT registration order (kernel instance, node, port and output lists)
//     is the A-card order of the expanded deck, then the generated bridge
//     cards (INPpas2 of the main deck, then of the bridge deck,
//     evtcheck_nodes.c:798-799); within a card, connection then port order
//     (mif_inp2.c:940-951).
//   - Analog nodes of an A card are created at the card, pos then neg node,
//     in connection/port order (mif_inp2.c:913-1000, INPtermInsert).
//   - Hybrid load order: the DEVices slot of the code model, then models in
//     reverse creation order, then instances in reverse card order (CKTmodCrt
//     and the instance lists are head-inserted). A MIF model is created by
//     its first A card (MIFgetMod), so `model_order` is the order of first
//     use; Circuit::rebuild_device_load_order applies the reversal.
#pragma once

#include "event/kernel.hpp"
#include "event/mif_analog_load.hpp"
#include "event/model.hpp"
#include "event/types.hpp"
#include "parser/front_end_variables.hpp"
#include "parser/xspice_a_card.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace neospice {
class Circuit;
struct SimOptions;
}  // namespace neospice

namespace neospice::event {

// cp_getvar (frontend/variable.c:680-768) over the two places a deck's
// front-end variables come from: the `set` variables (searched first) and
// the words of the deck's .options cards (ft_curckt->ci_vars), typed as
// cp_setparse types them. A request for another type coerces as cp_getvar
// does: a real gives a number (truncated), a number a real, a number or a
// real a string ("%d" / "%f"); a boolean is found only as a boolean.
class FrontEndLookup {
public:
    FrontEndLookup() = default;
    FrontEndLookup(FrontEndVariables set_vars, FrontEndVariables options_vars)
        : set_(std::move(set_vars)), options_(std::move(options_vars)) {}

    const FrontEndVariable* find(const std::string& name) const;
    bool get_bool(const std::string& name) const;
    std::optional<int> get_num(const std::string& name) const;
    std::optional<double> get_real(const std::string& name) const;
    std::optional<std::string> get_string(const std::string& name) const;
    // CP_LIST: the elements, or null when the variable is not a list.
    const std::vector<FrontEndVariable>* get_list(const std::string& name) const;

private:
    FrontEndVariables set_;
    FrontEndVariables options_;
};

// The variables of the deck's .options cards (inp.c:1374-1400: each card's
// words through cp_setparse, cards in deck order). Within a card the last
// word of a name wins (cp_setparse builds its list by prepending); across
// cards the first card wins (cp_getvar takes the first match). `cards` are
// the token vectors of the .options/.option/.opt cards, card name first.
FrontEndVariables options_card_variables(const std::vector<std::vector<std::string>>& cards);

// One A instance as the elaboration keeps it.
struct ElaboratedInstance {
    MifInstance* mif = nullptr;
    std::string device_name;  // the card's first token ("x1.adc1")
    std::string model_key;    // lowercase model name, key of ParseState::a_models
    const event::models::CodeModelSpec* spec = nullptr;
    std::size_t a_index = 0;  // index in ParseState::a_instances
    int model_order = 0;      // creation order of its MIF model
    int instance_order = 0;   // card order over all A cards
    // Analog equations per connection and port (-1: ground or not analog).
    std::vector<std::vector<int32_t>> pos_node;
    std::vector<std::vector<int32_t>> neg_node;
};

// The generated bridge deck of Evtcheck_nodes.
struct AutoBridgeDeck {
    // The cards in order, the title card first; empty when no node needs a
    // bridge.
    std::vector<std::string> cards;
    // The lines ngspice prints for auto_bridge >= 2 (evtcheck_nodes.c:745-750):
    // "<BIG + ln>: <card>".
    std::vector<std::string> listing;
    // Set when the circuit cannot be bridged: errMsg of Evtcheck_nodes
    // without its trailing newline.
    std::string error;
};

// The inputs of Evtcheck_nodes that live outside the kernel.
struct AutoBridgeContext {
    const FrontEndLookup* vars = nullptr;
    // An analog node of that name exists (CKTnodes, ground "0" included).
    std::function<bool(const std::string&)> analog_node_exists;
    // nupa_get_param for a real parameter, or nothing.
    std::function<std::optional<double>(const std::string&)> real_param;
    // nupa_get_string_param, or nothing.
    std::function<std::optional<std::string>(const std::string&)> string_param;
    // inp_pathresolve found the file.
    std::function<bool(const std::string&)> file_exists;
    // The .model of an instance (parameters given on the card only).
    std::function<const xspice::AModel*(const MifInstance&)> model_of;
};

// Evtcheck_nodes (evtcheck_nodes.c:681-817) up to the generated deck: the
// direction of each mixed node, its vcc and family, the bridge cards and
// their names and order. The second parse is the caller's.
AutoBridgeDeck generate_auto_bridges(const EventKernel& kernel, const AutoBridgeContext& ctx);

// The event side of one run. Owned by the Circuit (Circuit::set_event_elaboration);
// the kernel and the instances outlive every hybrid device, which keeps a
// reference to this object.
class Elaboration : public std::enable_shared_from_this<Elaboration> {
public:
    Elaboration();
    ~Elaboration() { kernel.release_instances(); }
    Elaboration(const Elaboration&) = delete;
    Elaboration& operator=(const Elaboration&) = delete;

    NodeTypeRegistry types;
    EventKernel kernel;
    EnhConvLimit conv_limit;

    // MIF_INP2A for one parsed A card bound to `model`: builds the
    // MifInstance, creates the analog nodes through `analog_node` (the
    // parser's node_raw; called for "0" too) and registers every event port
    // (EVTtermInsert). Returns the EVTtermInsert error, or "".
    std::string add_instance(const xspice::AInstance& a, std::size_t a_index,
                             const xspice::AModel& model, const std::string& model_key,
                             std::string mif_name, std::string device_name,
                             const std::function<int32_t(const std::string&)>& analog_node);

    // MIFsetup's parameter defaulting for every model (mifsetup.c:138-218),
    // the instances' parameter and static-variable data, EVTinit, the kernel
    // options, and one XspiceHybridDevice per instance with analog
    // connections, added to `ckt`. Sets ckt's event kernel when the kernel
    // has instances.
    void finish(Circuit& ckt, std::unordered_map<std::string, xspice::AModel>& models,
                const std::vector<xspice::AInstance>& a_instances, const FrontEndLookup& vars);

    const std::vector<ElaboratedInstance>& instances() const { return records_; }
    const ElaboratedInstance* record_of(const MifInstance& inst) const;

    // The generated bridge deck (empty when no bridge was needed).
    AutoBridgeDeck auto_bridge;

private:
    std::deque<MifInstance> mif_;
    std::vector<ElaboratedInstance> records_;
    std::unordered_map<const MifInstance*, std::size_t> record_index_;
    std::unordered_map<std::string, int> model_order_;
    std::unordered_map<std::string, std::unique_ptr<EventModel>> models_;
};

// NIiter's warning when SMPreorder finds the matrix singular
// (maths/ni/niiter.c:127-140): "singular matrix:  check node <name>", or
// "check nodes <a> and <b>", for the row and column spWhereSingular names,
// at most 6 times per run (msgcount). The equation names are ngspice's
// (CKTnodes: node names, and "<instance>#branch..." for current equations).
// Added to the kernel's diagnostics, so circuits with event instances only.
void report_singular_matrix(Circuit& ckt, const std::pair<int32_t, int32_t>& where);

// The MIF name ngspice 47 gives an expanded A card: translate_inst_name
// (frontend/subckt.c:1131-1143) puts "a." before each name group
// (TokenizedLine::name_groups, the start of the second and later groups in
// `token`). The card "x1.xb.a1" with designator at `designator_pos` 6 is
// "a.x1.xb.a1" when x1 and xb call top-level definitions (one group) and
// "a.x1.a.xb.a1" when xb calls a definition nested in x1's (groups {3}). A
// top-level card keeps its name.
std::string mif_instance_name(const std::string& token, std::size_t designator_pos,
                              const std::vector<std::uint32_t>& name_groups = {});

}  // namespace neospice::event
