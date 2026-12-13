// Plain-gate `$d_hi` correction (see udevices_dhi_correction.hpp).

#include "parser/udevices_dhi_correction.hpp"

#include <algorithm>
#include <array>

namespace neospice {

namespace {

constexpr const char* kHighNode = "hilo_drive___1";  // get_name_hilo, udevices.c:3476-3479

// The helper cards of replacement_udevice_cards (udevices.c:828-849), in
// ngspice's order; both helpers are emitted together.
constexpr std::array<const char*, 10> kHiloHelpers = {
    ".subckt hilo_dollar___lo drive___0",
    "a1 0 drive___0 dbuf1",
    ".model dbuf1 d_buffer(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)",
    ".ends hilo_dollar___lo",
    ".subckt hilo_dollar___hi drive___1",
    "a2 0 drive___1 dinv1",
    ".model dinv1 d_inverter(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)",
    ".ends hilo_dollar___hi",
    "x8100000 hilo_drive___1 hilo_dollar___hi",
    "x8100001 hilo_drive___0 hilo_dollar___lo",
};

bool has_hilo_helpers(const std::vector<TokenizedLine>& body) {
    return std::any_of(body.begin(), body.end(), [](const TokenizedLine& l) {
        return l.tokens.size() >= 2 && l.tokens[0] == ".subckt" &&
               l.tokens[1] == "hilo_dollar___hi";
    });
}

// The instance whose translation produced A card `card`: gen_gate_instance
// names its cards a<name>, a<name>_<k>, a<name>_tri and a<name>_<k>_tri
// (udevices.c:2570-2810). The longest matching instance name wins.
const udevices::InstanceOutcome* owner_of(const std::string& card,
                                          const std::vector<udevices::InstanceOutcome>& instances) {
    const udevices::InstanceOutcome* best = nullptr;
    for (const auto& inst : instances) {
        const std::string base = "a" + inst.instance;
        const bool match = card == base || (card.size() > base.size() + 1 &&
                                            card.compare(0, base.size(), base) == 0 &&
                                            card[base.size()] == '_');
        if (match && (!best || inst.instance.size() > best->instance.size())) best = &inst;
    }
    return best;
}

}  // namespace

bool is_plain_gate_type(const std::string& t) {
    // is_gate, is_gate_array, is_tristate, is_tristate_array
    // (udevices.c:1257-1385).
    static const char* const kTypes[] = {
        "nand",  "and",   "nor",   "or",    "inv",   "buf",   "xor",    "nxor",
        "anda",  "nanda", "ora",   "nora",  "bufa",  "inva",  "xora",   "nxora",
        "buf3",  "inv3",  "xor3",  "nxor3", "and3",  "nand3", "or3",    "nor3",
        "buf3a", "inv3a", "xor3a", "nxor3a", "and3a", "nand3a", "or3a", "nor3a",
    };
    return std::any_of(std::begin(kTypes), std::end(kTypes),
                       [&](const char* k) { return t == k; });
}

std::vector<DhiCorrection> correct_plain_gate_dhi(
    const std::string& subckt, std::vector<TokenizedLine>& body,
    const std::vector<udevices::InstanceOutcome>& instances, const TokenizedLine& header) {
    std::vector<DhiCorrection> corrections;
    for (auto& line : body) {
        auto& t = line.tokens;
        if (t.size() < 3 || t[0].empty() || t[0][0] != 'a') continue;
        const udevices::InstanceOutcome* inst = owner_of(t[0], instances);
        if (!inst || inst->status == udevices::InstanceStatus::Untranslated ||
            !is_plain_gate_type(inst->type))
            continue;
        // The input section that gen_gate_instance writes after the name:
        // "[ in ... ]" for vector inputs, "~ in" for an inv3 written as buf3,
        // or a single input (udevices.c:2553-2583).
        std::size_t first = 1, last = 2;
        if (t[1] == "[") {
            last = std::find(t.begin() + 2, t.end(), "]") - t.begin();
            first = 2;
        } else if (t[1] == "~") {
            first = 2;
            last = 3;
        }
        int changed = 0;
        for (std::size_t i = first; i < last && i < t.size(); ++i) {
            if (t[i] == "$d_hi") {
                t[i] = kHighNode;
                ++changed;
            }
        }
        if (!changed) continue;
        auto it = std::find_if(corrections.begin(), corrections.end(), [&](const DhiCorrection& c) {
            return c.instance == inst->instance;
        });
        if (it == corrections.end()) {
            corrections.push_back(DhiCorrection{subckt, inst->instance, inst->type, {}, 0, false});
            it = corrections.end() - 1;
        }
        it->cards.push_back(t[0]);
        it->inputs += changed;
    }
    if (!corrections.empty() && !has_hilo_helpers(body)) {
        // replacement_udevice_cards appends the helpers after every
        // translated card and the zero-delay inverter model.
        for (const char* text : kHiloHelpers) {
            TokenizedLine h;
            h.tokens = split_card_tokens(text);
            h.line_number = header.line_number;
            h.library_text = header.library_text;
            h.source_file = header.source_file;
            body.push_back(std::move(h));
        }
        for (auto& c : corrections) c.helpers_added = true;
    }
    return corrections;
}

}  // namespace neospice
