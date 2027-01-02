#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace neospice {

/// The name ngspice 47 gives a card that subcircuit expansion copied:
/// translate_inst_name (frontend/subckt.c:1131-1143) puts "<letter>." before
/// each name group. `name_groups` holds the start of the second and later
/// groups in `token` (TokenizedLine::name_groups). The card "x1.xb.v1" with
/// its designator at `designator_pos` 6 is "v.x1.xb.v1" when x1 and xb call
/// top-level definitions (one group) and "v.x1.v.xb.v1" when xb calls a
/// definition nested in that of x1 (groups {3}). An X card gets no letter, and
/// a top-level card keeps its name.
inline std::string expanded_instance_name(const std::string& token, std::size_t designator_pos,
                                          const std::vector<std::uint32_t>& name_groups) {
    if (designator_pos == 0 || designator_pos >= token.size()) return token;
    const char letter = token[designator_pos];
    const bool x = letter == 'x' || letter == 'X';
    std::string out;
    std::size_t from = 0;
    for (std::size_t g = 0; g <= name_groups.size(); ++g) {
        const std::size_t to = g < name_groups.size() ? name_groups[g] : designator_pos;
        if (to < from || to > designator_pos) break;
        if (!x) {
            out += letter;
            out += '.';
        }
        out.append(token, from, to - from);
        from = to;
    }
    return out + token.substr(from);
}

}  // namespace neospice
