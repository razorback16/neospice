#include "event/models/registry.hpp"

#include <array>
#include <cctype>

namespace neospice::event::models {

namespace {

// Models with a translation (event/models/digital/factory.cpp), which the
// elaboration (event/elaborate.hpp) builds.
constexpr std::array<std::string_view, 23> kImplemented{
    "adc_bridge", "dac_bridge", "bidi_bridge", "d_buffer",   "d_inverter",
    "d_and",      "d_nand",     "d_or",        "d_nor",      "d_xor",
    "d_xnor",     "d_tristate", "d_pullup",    "d_pulldown", "d_open_c",
    "d_open_e",   "d_dff",      "d_jkff",      "d_dlatch",   "d_srlatch",
    "d_tff",      "d_srff",     "d_osc"};

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    }
    return true;
}

}  // namespace

CodeModelLookup find_code_model(std::string_view name) {
    for (std::size_t i = 0; i < kCodeModelSpecCount; ++i) {
        const CodeModelSpec* s = kCodeModelSpecs[i];
        if (!iequals(name, s->spice_model_name)) continue;
        CodeModelLookup r;
        r.spec = s;
        for (std::string_view impl : kImplemented)
            if (iequals(name, impl)) r.implemented = true;
        return r;
    }
    return {};
}

}  // namespace neospice::event::models
