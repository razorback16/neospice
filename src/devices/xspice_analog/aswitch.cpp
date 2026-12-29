// Translated from ngspice 47 src/xspice/icm/xtradev/aswitch/cfunc.mod
// (cm_aswitch) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `cntl_in`, inout conductance `out`. No state, no static
// variables.
//
// Deviation from the C code: its AC branch negates both gains, while MIFload
// stamps AC_GAIN and PARTIAL with the same sign, so 47 sees a negative
// resistor. The AC gains are the derivatives of the output current here: the
// partials of the DC branch, without the control gain where the resistance is
// clamped.
//
// The PSpice current-controlled switch uses its own device (devices/switch.hpp).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kCntlIn = 0;
constexpr int kOut = 1;
constexpr int kCntlOff = 0;
constexpr int kCntlOn = 1;
constexpr int kLog = 2;
constexpr int kROff = 3;
constexpr int kROn = 4;
constexpr int kLimit = 5;

constexpr const char* kCntlError =
    "\n*****ERROR*****\nASWITCH: CONTROL voltage delta less than 1.0e-12\n";

class Aswitch final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double cntl_on = ctx.param_real(kCntlOn);
        const double cntl_off = ctx.param_real(kCntlOff);
        double r_on = ctx.param_real(kROn);
        const double r_off = ctx.param_real(kROff);

        if (r_on < 1.0e-3) r_on = 1.0e-3;

        if (std::fabs(cntl_on - cntl_off) < 1.0e-12) {
            ctx.message_send(kCntlError);
            return;
        }

        const double cntl_in = ctx.input(kCntlIn);
        const double vout = ctx.input(kOut);
        double r, pi_pvout, pi_pcntl;
        bool clamped = false;
        const auto clamp = [&] {
            const double r_free = r;
            if (ctx.param_bool(kLimit)) {
                if (r < r_on) r = r_on;
                if (r > r_off) r = r_off;
            } else {
                if (r <= 1.0e-9) r = 1.0e-9;
            }
            clamped = r != r_free;
        };

        if (ctx.param_bool(kLog)) {
            const double intermediate = std::log(r_off / r_on) / (cntl_on - cntl_off);
            r = r_on * std::exp(intermediate * (cntl_on - cntl_in));
            clamp();
            pi_pvout = 1.0 / r;
            pi_pcntl = intermediate * vout / r;
        } else {
            const double intermediate = (r_on - r_off) / (cntl_on - cntl_off);
            r = cntl_in * intermediate +
                ((r_off * cntl_on - r_on * cntl_off) / (cntl_on - cntl_off));
            clamp();
            pi_pvout = 1.0 / r;
            pi_pcntl = -intermediate * vout / (r * r);
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = vout / r;
            ctx.partial(kOut, 0, kOut, 0) = pi_pvout;
            ctx.partial(kOut, 0, kCntlIn, 0) = pi_pcntl;
        } else {
            ctx.ac_gain(kOut, 0, kOut, 0) = {pi_pvout, 0.0};
            ctx.ac_gain(kOut, 0, kCntlIn, 0) = {clamped ? 0.0 : pi_pcntl, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_aswitch() { return std::make_unique<Aswitch>(); }

}  // namespace neospice::xspice_analog
