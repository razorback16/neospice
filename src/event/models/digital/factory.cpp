#include "event/models/digital/factory.hpp"

#include <cctype>
#include <string_view>

namespace neospice::event::models::digital {

// One X(name) line per translated model. Each model's source file defines
// `std::unique_ptr<EventModel> make_<name>()` in this namespace.
#define NEOSPICE_EVENT_MODELS(X) \
    X(adc_bridge) \
    X(dac_bridge) \
    X(bidi_bridge) \
    X(d_buffer) \
    X(d_inverter) \
    X(d_and) \
    X(d_nand) \
    X(d_or) \
    X(d_nor) \
    X(d_xor) \
    X(d_xnor) \
    X(d_tristate) \
    X(d_pullup) \
    X(d_pulldown) \
    X(d_open_c) \
    X(d_open_e) \
    X(d_dff) \
    X(d_jkff) \
    X(d_dlatch) \
    X(d_srlatch) \
    X(d_tff) \
    X(d_srff) \
    X(d_osc) \
    X(d_source) \
    X(d_state) \
    X(d_ram) \
    X(d_fdiv) \
    X(d_lut) \
    X(d_genlut) \
    X(d_pwm) \
    X(d_process) \
    X(d_cosim) \
    X(d_to_real) \
    X(real_delay) \
    X(real_gain) \
    X(real_to_v)

#define X(name) std::unique_ptr<EventModel> make_##name();
NEOSPICE_EVENT_MODELS(X)
#undef X

namespace {

struct Entry {
    std::string_view name;
    ModelConstructor make;
};

const Entry kEntries[] = {
#define X(name) {#name, &make_##name},
    NEOSPICE_EVENT_MODELS(X)
#undef X
    {{}, nullptr},
};

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

}  // namespace

ModelConstructor find_model_constructor(std::string_view spice_model_name) {
    for (const Entry& e : kEntries)
        if (e.make && iequals(spice_model_name, e.name)) return e.make;
    return nullptr;
}

std::unique_ptr<EventModel> make_model(std::string_view spice_model_name) {
    ModelConstructor make = find_model_constructor(spice_model_name);
    return make ? make() : nullptr;
}

}  // namespace neospice::event::models::digital
