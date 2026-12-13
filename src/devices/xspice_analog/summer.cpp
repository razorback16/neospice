// Translated from ngspice 47 src/xspice/icm/analog/summer/cfunc.mod
// (cm_summer) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input vector `in` (at least two ports), output `out`. No
// state, no static variables.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <complex>
#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kInOffset = 0;
constexpr int kInGain = 1;
constexpr int kOutGain = 2;
constexpr int kOutOffset = 3;

class Summer final : public event::EventModel {
public:
    // cm_summer (cfunc.mod:113-149)
    void call(CallContext& ctx) const override {
        int i;              /* generic loop counter index */
        int size;           /* number of inputs */

        double accumulate;  /* sum of all the (inputs times their
                               respective gains plus their offset). */
        double final_gain;  /* output gain stage */
        double in_gain_temp;

        std::complex<double> ac_gain;

        size = ctx.port_size(kIn);
        final_gain = ctx.param_real(kOutGain);
        if (ctx.analysis() != Analysis::Ac) { /* DC & Transient */
            accumulate = 0.0;
            for (i = 0; i < size; i++) {
                in_gain_temp = ctx.param_real(kInGain, i);
                accumulate = accumulate +
                             in_gain_temp * (ctx.input(kIn, i) + ctx.param_real(kInOffset, i));
                ctx.partial(kOut, 0, kIn, i) = in_gain_temp * final_gain;
            }
            ctx.output(kOut) = accumulate * final_gain + ctx.param_real(kOutOffset);
        } else { /* AC Analysis */
            for (i = 0; i < size; i++) {
                ac_gain.real(ctx.param_real(kInGain, i) * final_gain);
                ac_gain.imag(0.0);
                ctx.ac_gain(kOut, 0, kIn, i) = ac_gain;
            }
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_summer() { return std::make_unique<Summer>(); }

}  // namespace neospice::xspice_analog
