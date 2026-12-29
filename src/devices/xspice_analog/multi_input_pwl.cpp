// Translated from ngspice 47 src/xspice/icm/analog/multi_input_pwl/cfunc.mod
// (cm_multi_input_pwl) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input vector `in`, output `out`. The static variable `type` is
// the gate. The model sets no partial derivatives and no AC gain, so its AC
// output is zero, as in 47.
//
// Deviation from the C code: get_reverse_output, for nand and nor, declares
// the slope of the segment as 0 and never computes it, so the output is a
// staircase. The reversed table is interpolated here: nand(x, y) is
// and(x, reversed y), nor(x, y) is or(x, reversed y).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"

#include <algorithm>
#include <memory>
#include <string>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kX = 0;
constexpr int kY = 1;
constexpr int kModel = 2;
constexpr int kType = 0;

double smallest_input(CallContext& ctx) {
    double smallest = ctx.input(kIn, 0);
    for (int i = 1; i < ctx.port_size(kIn); i++)
        if (ctx.input(kIn, i) < smallest) smallest = ctx.input(kIn, i);
    return smallest;
}

double largest_input(CallContext& ctx) {
    double largest = ctx.input(kIn, 0);
    for (int i = 1; i < ctx.port_size(kIn); i++)
        if (ctx.input(kIn, i) > largest) largest = ctx.input(kIn, i);
    return largest;
}

double table_output(CallContext& ctx, double x, bool reverse) {
    const int size = std::min(ctx.param_size(kX), ctx.param_size(kY));
    const auto px = [&](int i) { return ctx.param_real(kX, i); };
    const auto py = [&](int i) { return ctx.param_real(kY, reverse ? size - 1 - i : i); };

    if (x <= px(0)) return py(0);
    if (x >= px(size - 1)) return py(size - 1);
    for (int i = 1; i < size; i++) {
        if (x > px(i - 1) && x <= px(i)) {
            const double slope = (py(i) - py(i - 1)) / (px(i) - px(i - 1));
            return slope * x + (py(i) - slope * px(i));
        }
    }
    return 0;
}

class MultiInputPwl final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        if (ctx.init()) {
            const std::string& model = ctx.param_string(kModel);
            int type;
            if (model == "and") {
                type = 0;
            } else if (model == "nand") {
                type = 1;
            } else if (model == "or") {
                type = 2;
            } else if (model == "nor") {
                type = 3;
            } else {
                ctx.kernel().add_diagnostic(
                    true, "ERROR(cm_multi_input_pwl): unknown gate model type '" + model +
                              "'; expecting 'and|or|nand|nor'.");
                ctx.cm_cexit(255);
            }
            ctx.static_var(kType).ivalue = type;
            if (ctx.param_size(kX) != ctx.param_size(kY))
                ctx.kernel().add_diagnostic(true,
                                            "ERROR(cm_multi_input_pwl): 'x' and 'y' input "
                                            "vectors are not the same size!");
        }

        if (ctx.analysis() == Analysis::Tran || ctx.analysis() == Analysis::Dc) {
            const int type = ctx.static_var(kType).ivalue;
            const double x = type < 2 ? smallest_input(ctx) : largest_input(ctx);
            ctx.output(kOut) = table_output(ctx, x, type == 1 || type == 3);
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_multi_input_pwl() { return std::make_unique<MultiInputPwl>(); }

}  // namespace neospice::xspice_analog
