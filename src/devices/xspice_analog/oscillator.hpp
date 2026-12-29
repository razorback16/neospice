#pragma once
// The part the ngspice 47 oscillator models sine, square and triangle share
// word for word (xspice/icm/analog/{sine,square,triangle}/cfunc.mod): the
// frequency at the control input, interpolated in the control and frequency
// arrays.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
#include "event/model.hpp"

namespace neospice::xspice_analog {

// `clamp_message` is sent when the frequency extrapolated below the control
// array is not positive; the frequency is then 1e-16 Hz.
inline double oscillator_frequency(event::CallContext& ctx, int cntl_in, int cntl_array,
                                   int freq_array, const char* clamp_message) {
    const int cntl_size = ctx.param_size(cntl_array);
    const double cntl_input = ctx.input(cntl_in);
    const auto x = [&](int i) { return ctx.param_real(cntl_array, i); };
    const auto y = [&](int i) { return ctx.param_real(freq_array, i); };
    double freq = 0.0;

    if (cntl_input <= x(0)) {
        const double dout_din = (y(1) - y(0)) / (x(1) - x(0));
        freq = y(0) + (cntl_input - x(0)) * dout_din;

        if (freq <= 0) {
            ctx.message_send(clamp_message);
            freq = 1e-16;
        }
    } else if (cntl_input >= x(cntl_size - 1)) {
        const double dout_din =
            (y(cntl_size - 1) - y(cntl_size - 2)) / (x(cntl_size - 1) - x(cntl_size - 2));
        freq = y(cntl_size - 1) + (cntl_input - x(cntl_size - 1)) * dout_din;
    } else {
        for (int i = 0; i < cntl_size - 1; i++)
            if ((cntl_input < x(i + 1)) && (cntl_input >= x(i)))
                freq = ((cntl_input - x(i)) / (x(i + 1) - x(i))) * (y(i + 1) - y(i)) + y(i);
    }
    return freq;
}

}  // namespace neospice::xspice_analog
