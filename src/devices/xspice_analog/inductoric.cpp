// Translated from ngspice 47 src/xspice/icm/xtradev/inductor/cfunc.mod
// (cm_inductor) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// One %gd port: the voltage is the input, the current the output. One state
// block of one double, the inductor current.
//
// Deviation: the AC gain of the port is dI/dV, which for an inductance is
// 1/(j w L) = -j/(w L), as the transient branch integrates V/L. The C code
// sets +j w L, the impedance, so 47 runs AC with a capacitance of L farad.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kInd = 0;
constexpr int kL = 0;
constexpr int kIc = 1;

constexpr int kLi = 0;  // LI, the state tag

class InductorIc final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kLi, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        double partial;
        double* li;

        const double ramp_factor = ctx.analog_ramp_factor();

        if (ctx.init()) {
            ctx.analog_alloc(kLi, sizeof(double));
            li = static_cast<double*>(ctx.analog_get_ptr(kLi, 0));
            *li = ctx.param_real(kIc) * ramp_factor;
        } else {
            li = static_cast<double*>(ctx.analog_get_ptr(kLi, 0));
        }

        if (ctx.analysis() == Analysis::Dc) {
            ctx.output(kInd) = ctx.param_real(kIc) * ramp_factor;
            ctx.partial(kInd, 0, kInd, 0) = 0.0;
        } else if (ctx.analysis() == Analysis::Ac) {
            // 47: {0.0, 1.0 * RAD_FREQ * PARAM(l)} (see the file header).
            ctx.ac_gain(kInd, 0, kInd, 0) = {0.0, -1.0 / ctx.rad_freq() / ctx.param_real(kL)};
        } else if (ctx.analysis() == Analysis::Tran) {
            if (ramp_factor < 1.0) {
                *li = ctx.param_real(kIc) * ramp_factor;
                ctx.output(kInd) = *li;
                ctx.partial(kInd, 0, kInd, 0) = 0.0;
            } else {
                ctx.analog_integrate(ctx.input(kInd) / ctx.param_real(kL), li, &partial);
                partial /= ctx.param_real(kL);
                ctx.output(kInd) = *li;
                ctx.partial(kInd, 0, kInd, 0) = partial;
            }
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_inductor() { return std::make_unique<InductorIc>(); }

}  // namespace neospice::xspice_analog
