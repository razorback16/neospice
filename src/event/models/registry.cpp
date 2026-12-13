#include "event/models/registry.hpp"

#include "event/models/digital/factory.hpp"

#include <cctype>

namespace neospice::event::models {

namespace {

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
        // Implemented once the constructor yields a model (factory.cpp).
        r.implemented = digital::make_model(name) != nullptr;
        return r;
    }
    return {};
}

}  // namespace neospice::event::models
