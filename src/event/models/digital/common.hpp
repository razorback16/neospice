// Definitions shared by the translated digital code models.
#pragma once

#include "event/types.hpp"

namespace neospice::event::models::digital {

// struct idata (include/ngspice/inertial.h:19-22): extra state data for
// inertial delays, one structure per output. Same layout as the C struct
// (double, then a 4-byte enum, padded to 16 bytes).
struct IData {
    double when;
    DigitalState prev;
};

// The C models use the Digital_State_t enumerators as ints in a few places
// (the "UNKNOWN + 1" initial output, switch on 0 and 1).
constexpr int to_int(DigitalState s) { return static_cast<int>(s); }
constexpr DigitalState state_from_int(int v) { return static_cast<DigitalState>(v); }

// cm_toggle_bit (d_dff/cfunc.mod:126-142 and the identical static copies in
// d_xor, d_xnor, d_jkff, d_dlatch and d_srlatch): ONE <-> ZERO, UNKNOWN
// unchanged.
inline void toggle_bit(DigitalState& bit) {
    if (DigitalState::Unknown != bit) {
        if (DigitalState::One == bit) {
            bit = DigitalState::Zero;
        } else {
            bit = DigitalState::One;
        }
    }
}

}  // namespace neospice::event::models::digital
