#pragma once

#include "devices/device.hpp"   // GROUND_INTERNAL

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace neospice {

/// Convert a neospice node index (GROUND_INTERNAL = -1 for ground,
/// non-negative for real nodes) to the UCB convention (0 = ground, >= 1).
inline int neo_to_ucb(int32_t neo) {
    return (neo < 0) ? 0 : (neo + 1);
}

/// Inverse of neo_to_ucb: convert a UCB node index back to neospice convention.
inline int32_t ucb_to_neo(int ucb_node) {
    return (ucb_node <= 0) ? GROUND_INTERNAL : (ucb_node - 1);
}

/// Return a lowercased copy of @p s.
inline std::string str_tolower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

/// Fourth-order central difference in temperature: calls
/// `sample(offset, weight)` for four offsets (degrees); the weighted sum of
/// a smooth function over them is its derivative at offset 0.
template <typename Sample>
void central_difference(Sample&& sample) {
    constexpr double h = 0.01;
    sample(-2.0 * h, 1.0 / (12.0 * h));
    sample(-h, -8.0 / (12.0 * h));
    sample(h, 8.0 / (12.0 * h));
    sample(2.0 * h, -1.0 / (12.0 * h));
}

/// Set a translated UCB instance parameter by keyword through the device's
/// own DEVparam function, as ngspice's INPdevParse does. Only entries marked
/// IF_SET in the instance table are settable. Real values go to rValue and
/// integer/flag values to iValue. Returns false for an unknown or read-only
/// keyword, for a vector parameter, or when the setter rejects the value.
template <typename IfParm, typename IfValue, typename Inst, typename Select>
bool set_ucb_instance_param(const IfParm* ptable, int ptable_size,
                            int (*param_fn)(int, IfValue*, Inst*, Select*),
                            Inst* inst, std::string_view key, double value) {
    constexpr int kIfSet = 0x200;
    constexpr int kReal = 0x01, kInteger = 0x02, kFlag = 0x08;
    for (int i = 0; i < ptable_size; ++i) {
        if (key != ptable[i].keyword) continue;
        if (!(ptable[i].dataType & kIfSet)) return false;
        IfValue v{};
        const int dtype = ptable[i].dataType & 0x1F;
        if (dtype & kReal) {
            v.rValue = value;
        } else if (dtype & (kInteger | kFlag)) {
            v.iValue = static_cast<int>(value);
        } else {
            return false;
        }
        return param_fn(ptable[i].id, &v, inst, nullptr) == 0;
    }
    return false;
}

} // namespace neospice
