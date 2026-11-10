// Translated from ngspice 47 src/xspice/icm/analog/pwl/cfunc.mod (cm_pwl,
// limit_x_value), src/xspice/cm/cmutil.c (cm_smooth_corner) and the analog
// port handling of src/xspice/mif/mifload.c.
// Public Domain - Georgia Tech Research Corporation (XSPICE).

#include "devices/xspice_pwl.hpp"
#include "core/circuit.hpp"   // tls_integrator_ctx
#include "devices/xspice_input_limiter.hpp"
#include <cmath>
#include <stdexcept>

namespace neospice {

namespace {

// cfunc.mod
constexpr double FRACTION = 0.30;
constexpr double EPSILON = 1.0e-9;

// limit_x_value (cfunc.mod): limit the change of the input to FRACTION of
// the segment (x_lower, x_upper).
double limit_x_value(double x_lower, double x_upper, double x_input,
                     double fraction, double* last_x_value,
                     bool& not_converged) {
    const double max_x_delta = fraction * (x_upper - x_lower);
    if (max_x_delta < std::fabs(x_input - *last_x_value)) {
        if (0.0 <= (x_input - *last_x_value))
            x_input = *last_x_value = *last_x_value + max_x_delta;
        else
            x_input = *last_x_value = *last_x_value - max_x_delta;
        not_converged = true;   // cm_analog_not_converged()
    } else {
        *last_x_value = x_input;
    }
    return x_input;
}

// cm_smooth_corner (cmutil.c)
void cm_smooth_corner(double x_input, double x_center, double y_center,
                      double domain, double lower_slope, double upper_slope,
                      double* y_output, double* dy_dx) {
    const double x_upper = x_center + domain;
    const double y_upper = y_center + (upper_slope * domain);
    const double a = ((upper_slope - lower_slope) / 4.0) * (1 / domain);
    const double b = upper_slope - (2.0 * a * x_upper);
    const double c = y_upper - (a * x_upper * x_upper) - (b * x_upper);
    const double dy_dx_temp = 2.0 * a * x_input + b;
    *y_output = a * x_input * x_input + b * x_input + c;
    *dy_dx = dy_dx_temp;
}

} // namespace

XspicePwl::XspicePwl(std::string name,
                     int32_t in_pos, int32_t in_neg,
                     int32_t out_pos, int32_t out_neg,
                     std::vector<double> x_array, std::vector<double> y_array,
                     double input_domain, bool fraction, bool limit)
    : Device(std::move(name))
    , in_pos_(in_pos)
    , in_neg_(in_neg)
    , out_pos_(out_pos)
    , out_neg_(out_neg)
    , input_domain_(input_domain)
    , fraction_(fraction)
{
    if (x_array.size() < 2 || x_array.size() != y_array.size())
        throw std::invalid_argument("pwl: x_array and y_array need at least 2 equal-size entries");

    // cm_pwl INIT: size including space for two additional x,y pairs.
    const std::size_t size = x_array.size() + 2;
    x_.assign(size, 0.0);
    y_.assign(size, 0.0);
    for (std::size_t i = 1; i < size - 1; ++i) {
        x_[i] = x_array[i - 1];
        y_[i] = y_array[i - 1];
    }
    x_[0] = 2. * x_[1] - x_[2];
    x_[size - 1] = 2. * x_[size - 2] - x_[size - 3];
    if (limit) {
        y_[0] = y_[1];
        y_[size - 1] = y_[size - 2];
    } else {
        y_[0] = 2. * y_[1] - y_[2];
        y_[size - 1] = 2. * y_[size - 2] - y_[size - 3];
    }
}

double XspicePwl::cm_pwl(double& x_input_io, double& dout_din) {
    const int size = static_cast<int>(x_.size());
    const double* x = x_.data();
    const double* y = y_.data();
    double input_domain = input_domain_;
    double x_input = x_input_io;
    double* last_x_value = &last_x_value_;
    double test;

    // If this is the first call, set *last_x_value to x_input.
    if (!initialized_)
        *last_x_value = x_input;

    /**** Add internal limiting to input value ****/
    if (*last_x_value < x[0]) {
        if ((x[0] - x_input) > (x[1] - x[0]))
            test = limit_x_value(x_input, x[0], x_input, FRACTION, last_x_value,
                                 not_converged_);
        else
            test = limit_x_value(x[0], x[1], x_input, FRACTION, last_x_value,
                                 not_converged_);
        if (test >= x[0]) {
            x_input = *last_x_value = x[0];
            not_converged_ = true;
        } else {
            x_input = *last_x_value = test;
        }
    } else if (*last_x_value >= x[size - 1]) {
        if ((x_input - x[size - 1]) > (x[size - 1] - x[size - 2]))
            test = limit_x_value(x[size - 1], x_input, x_input, FRACTION,
                                 last_x_value, not_converged_);
        else
            test = limit_x_value(x[size - 2], x[size - 1], x_input, FRACTION,
                                 last_x_value, not_converged_);
        if (test < x[size - 1]) {
            x_input = *last_x_value = x[size - 1] - EPSILON;
            not_converged_ = true;
        } else {
            x_input = *last_x_value = test;
        }
    } else {
        for (int i = 1; i < size; i++) {
            if (*last_x_value < x[i]) {
                test = limit_x_value(x[i - 1], x[i], x_input, FRACTION,
                                     last_x_value, not_converged_);
                if (test > x[i]) {
                    x_input = *last_x_value = x[i];
                    not_converged_ = true;
                    break;
                } else if (test < x[i - 1]) {
                    x_input = *last_x_value = x[i - 1] - EPSILON;
                    not_converged_ = true;
                    break;
                } else {
                    x_input = *last_x_value = test;
                    break;
                }
            }
        }
    }

    // Assign new limited value back to the input.
    x_input_io = x_input;

    double out = 0.0;
    dout_din = 0.0;
    if (x_input <= (x[0] + x[1]) / 2.0) {
        dout_din = (y[1] - y[0]) / (x[1] - x[0]);
        out = y[0] + (x_input - x[0]) * dout_din;
    } else if (x_input >= (x[size - 2] + x[size - 1]) / 2.0) {
        dout_din = (y[size - 1] - y[size - 2]) / (x[size - 1] - x[size - 2]);
        out = y[size - 1] + (x_input - x[size - 1]) * dout_din;
    } else {
        for (int i = 1; i < size; i++) {
            if (x_input < (x[i] + x[i + 1]) / 2.0) {
                const double lower_seg = (x[i] - x[i - 1]);
                const double upper_seg = (x[i + 1] - x[i]);
                if (fraction_) {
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
                    cm_smooth_corner(x_input, x[i], y[i], input_domain,
                                     lower_slope, upper_slope, &out, &dout_din);
                } else {
                    dout_din = (y[i + 1] - y[i]) / upper_seg;
                    out = y[i] + (x_input - x[i]) * dout_din;
                }
                break;
            }
        }
    }
    return out;
}

void XspicePwl::stamp_pattern(SparsityBuilder& builder) const {
    if (branch_idx_ < 0)
        throw std::logic_error("XspicePwl::stamp_pattern called before branch assignment");
    // MIFsetup TSTALLOC order for a voltage output, then the VCVS control
    // entries of the input port.
    stamp_if_not_ground(builder, out_pos_, branch_idx_);
    stamp_if_not_ground(builder, out_neg_, branch_idx_);
    stamp_if_not_ground(builder, branch_idx_, out_pos_);
    stamp_if_not_ground(builder, branch_idx_, out_neg_);
    stamp_if_not_ground(builder, branch_idx_, in_pos_);
    stamp_if_not_ground(builder, branch_idx_, in_neg_);
}

void XspicePwl::assign_offsets(const SparsityPattern& pattern) {
    off_pos_branch_ = offset_if_not_ground(pattern, out_pos_, branch_idx_);
    off_neg_branch_ = offset_if_not_ground(pattern, out_neg_, branch_idx_);
    off_branch_pos_ = offset_if_not_ground(pattern, branch_idx_, out_pos_);
    off_branch_neg_ = offset_if_not_ground(pattern, branch_idx_, out_neg_);
    off_branch_poscntl_ = offset_if_not_ground(pattern, branch_idx_, in_pos_);
    off_branch_negcntl_ = offset_if_not_ground(pattern, branch_idx_, in_neg_);
}

void XspicePwl::evaluate(const std::vector<double>& voltages,
                         NumericMatrix& mat, std::span<double> rhs) {
    not_converged_ = false;

    // MIFload: fetch the input for this iteration (mode-dependent source,
    // conv_limit clipping) and save it to state 0 as old_input.
    const double vp = (in_pos_ >= 0) ? voltages[in_pos_] : 0.0;
    const double vn = (in_neg_ >= 0) ? voltages[in_neg_] : 0.0;
    std::vector<double> inputs{vp - vn};
    if (xspice_limit_analog_inputs(inputs, last_inputs_, input_state0_,
                                   input_state1_))
        not_converged_ = true;
    double x_input = inputs[0];

    double dout_din = 0.0;
    double out = cm_pwl(x_input, dout_din);
    initialized_ = true;
    // The code model wrote the limited input back to the port; MIFload uses
    // it for the rhs below and as last_input on the next iteration.
    input_ = x_input;
    if (!last_inputs_.empty()) last_inputs_[0] = x_input;

    // Gain-stepping aid shared with the other XSPICE-lowered sources.
    if (tls_integrator_ctx && tls_integrator_ctx->options) {
        const double dsf = tls_integrator_ctx->options->dep_src_fact;
        out *= dsf;
        dout_din *= dsf;
    }

    // Voltage source output.
    add_if_valid(mat, off_pos_branch_, 1.0);
    add_if_valid(mat, off_neg_branch_, -1.0);
    add_if_valid(mat, off_branch_pos_, 1.0);
    add_if_valid(mat, off_branch_neg_, -1.0);
    add_rhs_if_valid(rhs, branch_idx_, out);

    // MIF_VCVS partial.
    add_if_valid(mat, off_branch_poscntl_, -dout_din);
    add_if_valid(mat, off_branch_negcntl_, dout_din);
    add_rhs_if_valid(rhs, branch_idx_, -dout_din * x_input);
}

void XspicePwl::ac_stamp(const std::vector<double>& /*voltages*/,
                         NumericMatrix& G, NumericMatrix& /*C*/) {
    // MIFload in AC keeps the input of the last operating-point iteration
    // and calls the model for its gain.
    double x_input = input_;
    double ac_gain = 0.0;
    cm_pwl(x_input, ac_gain);
    input_ = x_input;

    add_if_valid(G, off_pos_branch_, 1.0);
    add_if_valid(G, off_neg_branch_, -1.0);
    add_if_valid(G, off_branch_pos_, 1.0);
    add_if_valid(G, off_branch_neg_, -1.0);
    add_if_valid(G, off_branch_poscntl_, -ac_gain);
    add_if_valid(G, off_branch_negcntl_, ac_gain);
}

} // namespace neospice
