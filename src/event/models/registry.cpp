#include "event/models/registry.hpp"

#include <array>
#include <cctype>

namespace neospice::event::models {

namespace {

// Models with a translation. Phase 2 adds names here.
constexpr std::array<std::string_view, 0> kImplemented{};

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
