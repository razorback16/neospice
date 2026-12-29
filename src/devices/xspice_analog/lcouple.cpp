// Translated from ngspice 47 src/xspice/icm/xtradev/lcouple/cfunc.mod
// (cm_lcouple) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Port `l` (%h or %hd): winding current in, winding voltage out. Port
// `mmf_out` (%hd): flux in (as a current), magnetomotive force out. Three
// state blocks of one double: 1 the flux, 2 and 3 the "fake" values that 47
// allocates for a truncation-error check it does not make.
//
// Deviation: the winding voltage is num_turns * d(-INPUT(mmf_out))/dt, so its
// AC gain is -j w num_turns, the small-signal form of the transient partial
// -num_turns/delta. The C code sets +j w num_turns, which makes the winding a
// negative inductance in AC.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kL = 0;
constexpr int kMmfOut = 1;
constexpr int kNumTurns = 0;

class Lcouple final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance&) const override {
        return {{1, sizeof(double), {}}, {2, sizeof(double), {}}, {3, sizeof(double), {}}};
    }

    void call(CallContext& ctx) const override {
        const double num_turns = ctx.param_real(kNumTurns);

        if (ctx.analysis() != Analysis::Ac) {
            if (ctx.init()) {
                ctx.analog_alloc(1, sizeof(double));
                ctx.analog_alloc(2, sizeof(double));
                ctx.analog_alloc(3, sizeof(double));
            }

            double* in_flux = static_cast<double*>(ctx.analog_get_ptr(1, 0));
            double* in_flux_old = static_cast<double*>(ctx.analog_get_ptr(1, 1));
            double* output_voltage_fake = static_cast<double*>(ctx.analog_get_ptr(3, 0));

            const double input_current = ctx.input(kL);
            // Current into the positive node would give a negative output
            // voltage; the minus sign corrects this.
            *in_flux = -ctx.input(kMmfOut);

            const double output_mmf = num_turns * input_current;
            ctx.output(kMmfOut) = output_mmf;
            ctx.partial(kMmfOut, 0, kL, 0) = num_turns;

            if (0.0 == ctx.time()) {
                // The first time point: a zero d/dt.
                *in_flux_old = *in_flux;
                *output_voltage_fake = 0.0;
                ctx.output(kL) = 0.0;
                ctx.partial(kL, 0, kMmfOut, 0) = 0.0;
            } else {
                const double delta = ctx.time() - ctx.t(1);
                const double output_voltage = *output_voltage_fake =
                    num_turns * (*in_flux - *in_flux_old) / delta;
                ctx.output(kL) = output_voltage;
                ctx.partial(kL, 0, kMmfOut, 0) = -num_turns / delta;
            }
        } else {
            // 47: {0.0, num_turns * RAD_FREQ} (see the file header).
            ctx.ac_gain(kL, 0, kMmfOut, 0) = {0.0, -num_turns * ctx.rad_freq()};
            ctx.ac_gain(kMmfOut, 0, kL, 0) = {num_turns, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_lcouple() { return std::make_unique<Lcouple>(); }

}  // namespace neospice::xspice_analog
