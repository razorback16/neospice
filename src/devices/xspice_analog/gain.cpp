// Translated from ngspice 47 src/xspice/icm/analog/gain/cfunc.mod (cm_gain)
// and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. No state, no static variables. The
// noise parameters of ifspec.ifs are read by MIFnoise (event/mif_noise.cpp),
// not by cm_gain.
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
constexpr int kGain = 1;
constexpr int kOutOffset = 2;

class Gain final : public event::EventModel {
public:
    // cm_gain (cfunc.mod:114-129)
    void call(CallContext& ctx) const override {
        std::complex<double> ac_gain;

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = ctx.param_real(kOutOffset) +
                               ctx.param_real(kGain) * (ctx.input(kIn) + ctx.param_real(kInOffset));
            ctx.partial(kOut, 0, kIn, 0) = ctx.param_real(kGain);
        } else {
            ac_gain.real(ctx.param_real(kGain));
            ac_gain.imag(0.0);
            ctx.ac_gain(kOut, 0, kIn, 0) = ac_gain;
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_gain() { return std::make_unique<Gain>(); }

}  // namespace neospice::xspice_analog
