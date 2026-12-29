#include "core/circuit.hpp"
#include "core/circuit_defs.hpp"   // DefinitionStore complete type
#include "parser/netlist_parser.hpp"
#include "parser/parse_state.hpp"
#include <algorithm>
#include <stdexcept>

namespace neospice {

void Circuit::include(const std::string& filepath) {
    if (finalized_)
        throw std::logic_error("Cannot include after circuit is finalized");
    if (!def_store_)
        def_store_ = std::make_unique<DefinitionStore>();

    NetlistParser parser;
    auto loaded = parser.load_definitions(filepath);

    // Merge into stored defs
    for (auto& [k, v] : loaded.subcircuit_defs)
        def_store_->defs.subcircuit_defs[k] = std::move(v);
    const int first_order = next_model_order_;
    for (auto& [k, v] : loaded.models) {
        // The cards of a later include file or model() call come later.
        v.source_order += first_order;
        next_model_order_ = std::max(next_model_order_, v.source_order + 1);
        def_store_->defs.models[k] = std::move(v);
    }
    for (auto& [k, v] : loaded.func_defs)
        def_store_->defs.func_defs[k] = std::move(v);
    for (auto& [k, v] : loaded.params)
        def_store_->defs.params[k] = v;
}

void Circuit::X(const std::string& instance_name,
                const std::string& subckt_name,
                const std::vector<std::string>& port_nodes,
                const std::unordered_map<std::string, std::string>& params) {
    if (finalized_)
        throw std::logic_error("Cannot add subcircuit instance after circuit is finalized");
    if (!def_store_)
        throw std::invalid_argument("Circuit::X: no definitions loaded (call include() first)");

    NetlistParser parser;
    parser.expand_subcircuit_into(*this, instance_name, subckt_name,
                                  port_nodes, def_store_->defs, params);
}

} // namespace neospice
