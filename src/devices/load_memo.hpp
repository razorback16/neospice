#pragma once

#include <array>
#include <cstring>

namespace neospice {

// Results of a device load kept with the exact inputs they were computed from. A
// load with the same bits in every input gives the same results, so it can take
// them from here. Values that a load leaves in the instance are not repeated here.
//
// The temperature routine, which follows every parameter change, clears the memo.
template <std::size_t Inputs, std::size_t Results>
struct LoadMemo {
    bool valid = false;
    std::array<double, Inputs> input{};
    std::array<double, Results> result{};

    // Also distinguishes 0 from -0. A NaN input never matches.
    bool matches(const std::array<double, Inputs>& now) const {
        return valid && std::memcmp(now.data(), input.data(), sizeof input) == 0 && now == input;
    }
    void keep(const std::array<double, Inputs>& in, const std::array<double, Results>& out) {
        input = in;
        result = out;
        valid = true;
    }
};

}  // namespace neospice
