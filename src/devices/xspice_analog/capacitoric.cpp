// Translated from ngspice 47 src/xspice/icm/xtradev/capacitor/cfunc.mod
// (cm_capacitor) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// One %hd port: the current is the input, the voltage the output. One state
// block of one double, the capacitor voltage.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kCap = 0;
constexpr int kC = 0;
constexpr int kIc = 1;

constexpr int kVc = 0;  // VC, the state tag

class CapacitorIc final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{kVc, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        double partial;
        double* vc;

        const double ramp_factor = ctx.analog_ramp_factor();

        if (ctx.init()) {
            ctx.analog_alloc(kVc, sizeof(double));
            vc = static_cast<double*>(ctx.analog_get_ptr(kVc, 0));
            *vc = ctx.param_real(kIc) * ctx.analog_ramp_factor();
        } else {
            vc = static_cast<double*>(ctx.analog_get_ptr(kVc, 0));
        }

        if (ctx.analysis() == Analysis::Dc) {
            ctx.output(kCap) = ctx.param_real(kIc) * ramp_factor;
            ctx.partial(kCap, 0, kCap, 0) = 0.0;
        } else if (ctx.analysis() == Analysis::Ac) {
            ctx.ac_gain(kCap, 0, kCap, 0) = {0.0, -1.0 / ctx.rad_freq() / ctx.param_real(kC)};
        } else if (ctx.analysis() == Analysis::Tran) {
            if (ramp_factor < 1.0) {
                *vc = ctx.param_real(kIc) * ramp_factor;
                ctx.output(kCap) = *vc;
                ctx.partial(kCap, 0, kCap, 0) = 0.0;
            } else {
                ctx.analog_integrate(ctx.input(kCap) / ctx.param_real(kC), vc, &partial);
                partial /= ctx.param_real(kC);
                ctx.output(kCap) = *vc;
                ctx.partial(kCap, 0, kCap, 0) = partial;
            }
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_capacitor() { return std::make_unique<CapacitorIc>(); }

}  // namespace neospice::xspice_analog
