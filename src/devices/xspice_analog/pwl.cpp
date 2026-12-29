// Translated from ngspice 47 src/xspice/icm/analog/pwl/cfunc.mod (cm_pwl,
// limit_x_value) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. The static variables hold the table
// with one added point at each end, and the last limited input. The model
// limits its input and writes the limited value back to INPUT(in), which the
// load uses with the partial derivative.
//
// E and G TABLE cards use their own device (devices/xspice_pwl.hpp).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kXArray = 0;
constexpr int kYArray = 1;
constexpr int kInputDomain = 2;
constexpr int kFraction = 3;
constexpr int kLimit = 4;
constexpr int kLastXValue = 0;

constexpr double kFractionOfSegment = 0.30;
constexpr double kEpsilon = 1.0e-9;

constexpr const char* kLimitError =
    "\n***ERROR***\nPWL: Violation of 50% rule in breakpoints!\n";

struct Table {
    double last_x_value = 0.0;
    std::vector<double> x;
    std::vector<double> y;
};

double limit_x_value(CallContext& ctx, double x_lower, double x_upper, double x_input,
                     double* last_x_value) {
    const double max_x_delta = kFractionOfSegment * (x_upper - x_lower);
    if (max_x_delta < std::fabs(x_input - *last_x_value)) {
        if (0.0 <= (x_input - *last_x_value))
            x_input = *last_x_value = *last_x_value + max_x_delta;
        else
            x_input = *last_x_value = *last_x_value - max_x_delta;
        ctx.analog_not_converged();
    } else {
        *last_x_value = x_input;
    }
    return x_input;
}

class Pwl final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double out = 0.0;
        double dout_din = 0.0;
        double input_domain = ctx.param_real(kInputDomain);
        const int size = ctx.param_size(kXArray) + 2;
        const auto at = [](int i) { return static_cast<std::size_t>(i); };

        if (ctx.init()) {
            auto table = std::make_shared<Table>();
            table->x.resize(at(size));
            table->y.resize(at(size));
            std::vector<double>& x = table->x;
            std::vector<double>& y = table->y;
            for (int i = 1; i < size - 1; i++) {
                x[at(i)] = ctx.param_real(kXArray, i - 1);
                y[at(i)] = ctx.param_real(kYArray, i - 1);
            }
            x[0] = 2. * x[1] - x[2];
            x[at(size - 1)] = 2. * x[at(size - 2)] - x[at(size - 3)];
            if (ctx.param_bool(kLimit)) {
                y[0] = y[1];
                y[at(size - 1)] = y[at(size - 2)];
            } else {
                y[0] = 2. * y[1] - y[2];
                y[at(size - 1)] = 2. * y[at(size - 2)] - y[at(size - 3)];
            }
            ctx.static_var_inst(kLastXValue).storage = std::move(table);
        }
        Table& table = *static_cast<Table*>(ctx.static_var_inst(kLastXValue).storage.get());
        double* last_x_value = &table.last_x_value;
        const double* x = table.x.data();
        const double* y = table.y.data();

        if (!ctx.param_bool(kFraction)) {
            for (int i = 1; i < size - 2; i++)
                if (x[i + 1] - x[i] < 0.999999999 * (2.0 * input_domain))
                    ctx.message_send(kLimitError);
        }

        double x_input = ctx.input(kIn);
        if (ctx.init()) *last_x_value = x_input;

        // Limit the input.
        double test;
        if (*last_x_value < x[0]) {
            if ((x[0] - x_input) > (x[1] - x[0]))
                test = limit_x_value(ctx, x_input, x[0], x_input, last_x_value);
            else
                test = limit_x_value(ctx, x[0], x[1], x_input, last_x_value);
            if (test >= x[0]) {
                x_input = *last_x_value = x[0];
                ctx.analog_not_converged();
            } else {
                x_input = *last_x_value = test;
            }
        } else if (*last_x_value >= x[size - 1]) {
            if ((x_input - x[size - 1]) > (x[size - 1] - x[size - 2]))
                test = limit_x_value(ctx, x[size - 1], x_input, x_input, last_x_value);
            else
                test = limit_x_value(ctx, x[size - 2], x[size - 1], x_input, last_x_value);
            if (test < x[size - 1]) {
                x_input = *last_x_value = x[size - 1] - kEpsilon;
                ctx.analog_not_converged();
            } else {
                x_input = *last_x_value = test;
            }
        } else {
            for (int i = 1; i < size; i++) {
                if (*last_x_value < x[i]) {
                    test = limit_x_value(ctx, x[i - 1], x[i], x_input, last_x_value);
                    if (test > x[i]) {
                        x_input = *last_x_value = x[i];
                        ctx.analog_not_converged();
                    } else if (test < x[i - 1]) {
                        x_input = *last_x_value = x[i - 1] - kEpsilon;
                        ctx.analog_not_converged();
                    } else {
                        x_input = *last_x_value = test;
                    }
                    break;
                }
            }
        }
        ctx.port(kIn, 0).input_rvalue = x_input;

        if (x_input <= (x[0] + x[1]) / 2.0) {
            dout_din = (y[1] - y[0]) / (x[1] - x[0]);
            out = y[0] + (x_input - x[0]) * dout_din;
        } else if (x_input >= (x[size - 2] + x[size - 1]) / 2.0) {
            dout_din = (y[size - 1] - y[size - 2]) / (x[size - 1] - x[size - 2]);
            out = y[size - 1] + (x_input - x[size - 1]) * dout_din;
        } else {
            for (int i = 1; i < size - 1; i++) {
                if (x_input < (x[i] + x[i + 1]) / 2.0) {
                    const double lower_seg = (x[i] - x[i - 1]);
                    const double upper_seg = (x[i + 1] - x[i]);
                    if (ctx.param_bool(kFraction)) {
                        if (lower_seg <= upper_seg)
                            input_domain = input_domain * lower_seg;
                        else
                            input_domain = input_domain * upper_seg;
                    }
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

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kOut) = out;
            ctx.partial(kOut, 0, kIn, 0) = dout_din;
        } else {
            ctx.ac_gain(kOut, 0, kIn, 0) = {dout_din, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_pwl() { return std::make_unique<Pwl>(); }

}  // namespace neospice::xspice_analog
