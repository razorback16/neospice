// Translated from ngspice 47 src/xspice/icm/analog/mult/cfunc.mod
// (cm_mult) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input vector `in`, output `out`. No state, no static variables.
//
// Deviation from the C code: its AC branch divides the product of the inputs
// by each input without the test for zero that the DC branch has, so an input
// that is zero at the operating point gives NaN. The AC gain is then the
// product of the other inputs here.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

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

class Mult final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const int size = ctx.port_size(kIn);
        const double final_gain = ctx.param_real(kOutGain);

        double accumulate_gain = 1.0;
        double accumulate_in = 1.0;
        for (int i = 0; i < size; i++) {
            accumulate_gain = accumulate_gain * ctx.param_real(kInGain, i);
            accumulate_in = accumulate_in * (ctx.input(kIn, i) + ctx.param_real(kInOffset, i));
        }

        if (ctx.analysis() != Analysis::Ac) {
            for (int i = 0; i < size; i++) {
                if (0.0 != accumulate_in) {
                    ctx.partial(kOut, 0, kIn, i) =
                        (accumulate_in / (ctx.input(kIn, i) + ctx.param_real(kInOffset, i))) *
                        accumulate_gain * final_gain;
                } else {
                    ctx.partial(kOut, 0, kIn, i) = 0.0;
                }
            }
            ctx.output(kOut) =
                accumulate_in * accumulate_gain * final_gain + ctx.param_real(kOutOffset);
        } else {
            for (int i = 0; i < size; i++) {
                double others;
                if (0.0 != accumulate_in) {
                    others = accumulate_in / (ctx.input(kIn, i) + ctx.param_real(kInOffset, i));
                } else {
                    others = 1.0;
                    for (int k = 0; k < size; k++)
                        if (k != i)
                            others = others * (ctx.input(kIn, k) + ctx.param_real(kInOffset, k));
                }
                ctx.ac_gain(kOut, 0, kIn, i) = {others * accumulate_gain * final_gain, 0.0};
            }
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_mult() { return std::make_unique<Mult>(); }

}  // namespace neospice::xspice_analog
