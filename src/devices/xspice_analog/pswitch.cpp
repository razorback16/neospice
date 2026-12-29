// Translated from ngspice 47 src/xspice/icm/xtradev/pswitch/cfunc.mod
// (cm_pswitch) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: inout conductances `cntl_in` and `out`. No state. The static
// variable holds constants the INIT call computes. In .op, .dc and transient
// the partials come from cm_analog_auto_partial.
//
// Deviations from the C code, in its AC branch:
//  - It negates both gains, while MIFload stamps AC_GAIN and PARTIAL with the
//    same sign, so 47 sees a negative resistor.
//  - The control gain of the logarithmic switch has no factor
//    1/(cntl_on - cntl_off), the derivative of its normalized control.
//  - The control port has no gain, so r_cntl_in carries no AC current.
// The AC gains are the derivatives of the output currents here.
//
// The PSpice voltage-controlled switch uses its own device (devices/switch.hpp).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kCntlIn = 0;
constexpr int kOut = 1;
constexpr int kCntlOff = 0;
constexpr int kCntlOn = 1;
constexpr int kLog = 2;
constexpr int kROff = 3;
constexpr int kROn = 4;
constexpr int kRCntlIn = 5;
constexpr int kLocdata = 0;

// Local_Data_t
struct LocalData {
    double logmean = 0.0;
    double logratio = 0.0;
    double cntl_mean = 0.0;
    double cntl_diff = 0.0;
    double intermediate = 0.0;
    double cntl_on = 0.0;
    double cntl_off = 0.0;
    double c1 = 0.0;
    double c2 = 0.0;
    double c3 = 0.0;
};

class Pswitch final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double r_on = ctx.param_real(kROn);
        double r_off = ctx.param_real(kROff);
        const double r_cntl_in = ctx.param_real(kRCntlIn);
        r_on = (r_on < 1.0e-3) ? 1.0e-3 : r_on;
        r_off = (r_off > 1.0e12) ? 1.0e12 : r_off;
        const bool log_law = ctx.param_bool(kLog);

        if (ctx.init()) {
            double cntl_on = ctx.param_real(kCntlOn);
            double cntl_off = ctx.param_real(kCntlOff);
            if (std::fabs(cntl_on - cntl_off) < 1.0e-12) {
                cntl_on += 0.001;
                cntl_off -= 0.001;
            }
            auto loc = std::make_shared<LocalData>();
            loc->cntl_on = cntl_on;
            loc->cntl_off = cntl_off;
            if (log_law) {
                if (cntl_on > cntl_off) {
                    cntl_on = 1;
                    cntl_off = 0;
                } else {
                    cntl_on = 0;
                    cntl_off = 1;
                }
                loc->logmean = std::log(std::sqrt(r_on * r_off));
                loc->logratio = std::log(r_on / r_off);
                loc->cntl_mean = 0.5;
                loc->cntl_diff = cntl_on - cntl_off;
                loc->intermediate = loc->logratio / loc->cntl_diff;
                loc->c1 = 1.5 * loc->logratio / loc->cntl_diff;
                loc->c3 = 2. * loc->logratio / (loc->cntl_diff * loc->cntl_diff * loc->cntl_diff);
                loc->c2 = 3 * loc->c3;
            } else {
                loc->cntl_diff = cntl_on - cntl_off;
                loc->intermediate = (r_on - r_off) / (cntl_on - cntl_off);
            }
            ctx.static_var_inst(kLocdata).storage = std::move(loc);
        }
        const LocalData& loc =
            *static_cast<const LocalData*>(ctx.static_var_inst(kLocdata).storage.get());

        const double cntl_on = loc.cntl_on;
        const double cntl_off = loc.cntl_off;
        const double cntl_in = ctx.input(kCntlIn);
        const double vout = ctx.input(kOut);

        double r;
        double pi_pcntl = 0.0;
        if (log_law) {
            const bool rising = cntl_on > cntl_off;
            const double inmean = (rising ? (cntl_in - cntl_off) / (cntl_on - cntl_off)
                                          : (cntl_on - cntl_in) / (cntl_on - cntl_off)) -
                                  loc.cntl_mean;
            if (rising ? cntl_in > cntl_on : cntl_in < cntl_on) {
                r = r_on;
            } else if (rising ? cntl_in < cntl_off : cntl_in > cntl_off) {
                r = r_off;
            } else {
                r = std::exp(loc.logmean + loc.c1 * inmean - loc.c3 * inmean * inmean * inmean);
                if (r < r_on) {
                    r = r_on;
                } else {
                    const double dinmean =
                        rising ? 1.0 / (cntl_on - cntl_off) : -1.0 / (cntl_on - cntl_off);
                    pi_pcntl = vout / r * (loc.c2 * inmean * inmean - loc.c1) * dinmean;
                }
            }
        } else {
            const bool rising = loc.cntl_diff >= 0;
            if (rising ? cntl_in < cntl_off : cntl_in > cntl_off) {
                r = r_off;
            } else if (rising ? cntl_in > cntl_on : cntl_in < cntl_on) {
                r = r_on;
            } else {
                r = cntl_in * loc.intermediate +
                    ((r_off * cntl_on - r_on * cntl_off) / loc.cntl_diff);
                pi_pcntl = -loc.intermediate * vout / (r * r);
            }
            if (r <= 1.0e-9) {
                r = 1.0e-9;
                pi_pcntl = 0.0;
            }
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = vout / r;
            ctx.output(kCntlIn) = cntl_in / r_cntl_in;
            ctx.analog_auto_partial();
        } else {
            ctx.ac_gain(kOut, 0, kOut, 0) = {1.0 / r, 0.0};
            ctx.ac_gain(kOut, 0, kCntlIn, 0) = {pi_pcntl, 0.0};
            ctx.ac_gain(kCntlIn, 0, kCntlIn, 0) = {1.0 / r_cntl_in, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_pswitch() { return std::make_unique<Pswitch>(); }

}  // namespace neospice::xspice_analog
