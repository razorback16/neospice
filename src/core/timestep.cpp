/**********
Translated from ngspice 47 maths/misc/equality.c (AlmostEqualUlps),
spicelib/analysis/cktsetbk.c (CKTsetBreak) and cktclrbk.c (CKTclrBreak).
Copyright 1990 Regents of the University of California. All rights reserved.
Author: 1985 Thomas L. Quarles
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/timestep.hpp"
#include <bit>
#include <cstdint>
#include <limits>

namespace neospice {

bool almost_equal_ulps(double a, double b, int max_ulps) {
    if (a == b) return true;
    // Map each double onto a lexicographically ordered two's-complement
    // integer, so values on both sides of zero compare by ULP distance.
    auto ordered = [](double x) {
        auto i = std::bit_cast<std::int64_t>(x);
        if (i < 0) i = std::numeric_limits<std::int64_t>::min() - i;
        return i;
    };
    const std::int64_t ai = ordered(a);
    const std::int64_t bi = ordered(b);
    // equality.c takes llabs(aInt - bInt); the unsigned difference is the
    // same value without overflow for NaN payloads.
    const std::uint64_t diff = ai > bi
        ? static_cast<std::uint64_t>(ai) - static_cast<std::uint64_t>(bi)
        : static_cast<std::uint64_t>(bi) - static_cast<std::uint64_t>(ai);
    return diff <= static_cast<std::uint64_t>(max_ulps);
}

void BreakpointTable::init(double final_time, double min_break) {
    final_time_ = final_time;
    min_break_ = min_break;
    breaks_.assign({0.0, final_time});
}

void BreakpointTable::set_break(double time, double now) {
    // cktsetbk.c:31-37: the current time, up to rounding.
    if (almost_equal_ulps(time, now, 3)) return;
    if (now > time) return;  // cktsetbk.c:38-41 "breakpoint in the past"
    for (std::size_t i = 0; i < breaks_.size(); ++i) {
        if (breaks_[i] > time) {
            if (breaks_[i] - time <= min_break_) {
                // Very close together: take the earlier point.
                breaks_[i] = time;
                return;
            }
            if (i > 0 && time - breaks_[i - 1] <= min_break_) {
                // Very close together, but after: skip.
                return;
            }
            breaks_.insert(breaks_.begin() + static_cast<std::ptrdiff_t>(i), time);
            return;
        }
    }
    // Beyond the end: keep the earlier point if the two are very close.
    if (!breaks_.empty() && time - breaks_.back() <= min_break_) return;
    breaks_.push_back(time);
}

void BreakpointTable::clr_break() {
    if (breaks_.size() > 2) {
        breaks_.erase(breaks_.begin());
    } else {
        breaks_[0] = breaks_[1];
        breaks_[1] = final_time_;
    }
}

} // namespace neospice
