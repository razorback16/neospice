// Translated from ngspice 47 src/xspice/icm/analog/pwlts/cfunc.mod
// (cm_pwlts) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE); 9 Sep 2022
// Holger Vogt.
//
// Analog only: output `out`, a smoothed piecewise linear function of the
// simulation time. The permanent breakpoints are set at the first call of the
// job, so a .tran after another analysis of the same job runs without them,
// as in 47. Outside a transient the time is 0.
//
// One defect of 47 is not copied: with fewer y_array than x_array values it
// reads past the end of the parameter array. That ends the run here with a
// message.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::CallContext;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kOut = 0;
constexpr int kXArray = 0;
constexpr int kYArray = 1;
constexpr int kInputDomain = 2;
constexpr int kFraction = 3;
constexpr int kLimit = 4;
constexpr int kX = 1;

// The static variables x and y: the arrays with one more point at each end.
struct Table {
    std::vector<double> x;
    std::vector<double> y;
};

class Pwlts final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double input_domain = ctx.param_real(kInputDomain);
        const bool fraction = ctx.param_bool(kFraction);

        if (ctx.init()) setup(ctx, input_domain, fraction);
        const Table& table = *static_cast<const Table*>(ctx.static_var(kX).pvalue);
        const std::vector<double>& x = table.x;
        const std::vector<double>& y = table.y;
        const std::size_t size = x.size();

        const double x_input = ctx.time();
        double out = 0.0;
        double dout_din = 0.0;

        if (x_input <= (x[0] + x[1]) / 2.0) {
            dout_din = (y[1] - y[0]) / (x[1] - x[0]);
            out = y[0] + (x_input - x[0]) * dout_din;
        } else if (x_input >= (x[size - 2] + x[size - 1]) / 2.0) {
            dout_din = (y[size - 1] - y[size - 2]) / (x[size - 1] - x[size - 2]);
            out = y[size - 1] + (x_input - x[size - 1]) * dout_din;
        } else {
            for (std::size_t i = 1; i < size - 1; i++) {
                if (x_input < (x[i] + x[i + 1]) / 2.0) {
                    const double lower_seg = (x[i] - x[i - 1]);
                    const double upper_seg = (x[i + 1] - x[i]);

                    if (fraction)
                        input_domain =
                            input_domain * (lower_seg <= upper_seg ? lower_seg : upper_seg);

                    const double threshold_lower = x[i] - input_domain;
                    const double threshold_upper = x[i] + input_domain;

                    if (x_input < threshold_lower) {
                        dout_din = (y[i] - y[i - 1]) / lower_seg;
                        out = y[i] + (x_input - x[i]) * dout_din;
                    } else if (x_input < threshold_upper) {
                        const double lower_slope = (y[i] - y[i - 1]) / lower_seg;
                        const double upper_slope = (y[i + 1] - y[i]) / upper_seg;
                        CallContext::smooth_corner(x_input, x[i], y[i], input_domain, lower_slope,
                                                   upper_slope, &out, &dout_din);
                    } else {
                        dout_din = (y[i + 1] - y[i]) / upper_seg;
                        out = y[i] + (x_input - x[i]) * dout_din;
                    }
                    break;
                }
            }
        }
        ctx.output(kOut) = out;
    }

private:
    // The INIT section.
    static void setup(CallContext& ctx, double input_domain, bool fraction) {
        if (ctx.param_size(kYArray) < ctx.param_size(kXArray)) {
            ctx.message_send("\n***ERROR***\nPWLTS: y_array has " +
                             std::to_string(ctx.param_size(kYArray)) + " values for the " +
                             std::to_string(ctx.param_size(kXArray)) + " values of x_array.\n");
            ctx.cm_cexit(1);
        }
        const std::size_t size = static_cast<std::size_t>(ctx.param_size(kXArray)) + 2;
        auto owned = std::make_shared<Table>();
        ctx.static_var_inst(kX).storage = owned;
        ctx.static_var(kX).pvalue = owned.get();
        std::vector<double>& x = owned->x;
        std::vector<double>& y = owned->y;
        x.resize(size);
        y.resize(size);

        for (std::size_t i = 1; i < size - 1; i++) {
            x[i] = ctx.param_real(kXArray, static_cast<int>(i) - 1);
            y[i] = ctx.param_real(kYArray, static_cast<int>(i) - 1);
        }
        x[0] = 2. * x[1] - x[2];
        x[size - 1] = 2. * x[size - 2] - x[size - 3];
        if (ctx.param_bool(kLimit)) {
            y[0] = y[1];
            y[size - 1] = y[size - 2];
        } else {
            y[0] = 2. * y[1] - y[2];
            y[size - 1] = 2. * y[size - 2] - y[size - 3];
        }

        if (!fraction)
            for (std::size_t i = 1; i < (size - 2); i++)
                if ((x[i + 1] - x[i]) < (0.999999999 * (2.0 * input_domain)))
                    ctx.message_send("\n***ERROR***\nPWL: Violation of 50% rule in breakpoints!\n");

        for (std::size_t i = 1; i < size - 1; i++) {
            double dt = input_domain;
            if (fraction) {
                const double dtlo = x[i] - x[i - 1];
                const double dthi = x[i + 1] - x[i];
                dt = ((dtlo >= dthi) ? dthi : dtlo) * input_domain;
            }
            if (x[i] - dt <= 0) continue;
            ctx.analog_set_perm_bkpt(x[i] - dt);
            ctx.analog_set_perm_bkpt(x[i]);
            ctx.analog_set_perm_bkpt(x[i] + dt);
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_pwlts() { return std::make_unique<Pwlts>(); }

}  // namespace neospice::xspice_analog
