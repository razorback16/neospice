// Translated from ngspice 47 src/xspice/icm/xtradev/core/cfunc.mod (cm_core)
// and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// One %g or %gd port: magnetomotive force in (as a voltage), flux out (as a
// current). mode 1 is a B(H) table, mode 2 the hysteresis block; only mode 2
// has state, one Boolean_t.
//
// Deviation: 47 reads past the end of b_array when it is shorter than
// h_array. neospice refuses the model.
#include "core/types.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kMc = 0;
constexpr int kHArray = 0;
constexpr int kBArray = 1;
constexpr int kArea = 2;
constexpr int kLength = 3;
constexpr int kInputDomain = 4;
constexpr int kFraction = 5;
constexpr int kMode = 6;
constexpr int kInLow = 7;
constexpr int kInHigh = 8;
constexpr int kHyst = 9;
constexpr int kOutLowerLimit = 10;
constexpr int kOutUpperLimit = 11;

constexpr int kHysteresisMode = 2;  // HYSTERESIS

constexpr int kStateTag = 1;     // the C code uses TRUE as the tag
using Boolean = int;             // Boolean_t
constexpr Boolean kRising = 1;   // X_RISING: on the lower leg of the curve
constexpr Boolean kFalling = 0;  // X_FALLING: on the upper leg

class Core final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance& inst) const override {
        if (inst.param[kMode].element[0].ivalue != kHysteresisMode) {
            // Refused here, at setup: see the file header.
            if (inst.param[kBArray].element.size() < inst.param[kHArray].element.size())
                throw UnsupportedInputError(inst.name +
                                            ": core: b_array has fewer values than h_array");
            return {};
        }
        return {{kStateTag, sizeof(Boolean), {0}}};
    }

    void call(CallContext& ctx) const override {
        if (ctx.param_int(kMode) != kHysteresisMode)
            pwl(ctx);
        else
            hysteresis(ctx);
    }

private:
    static void pwl(CallContext& ctx) {
        double input_domain = ctx.param_real(kInputDomain);
        const double area = ctx.param_real(kArea);
        const double length = ctx.param_real(kLength);

        const int size = ctx.param_size(kHArray);
        const auto h = [&](int i) { return ctx.param_real(kHArray, i); };
        const auto b = [&](int i) { return ctx.param_real(kBArray, i); };

        // An absolute input_domain is tested against the breakpoint segments.
        if (!ctx.param_bool(kFraction))
            for (int i = 0; i < size - 1; i++)
                if ((h(i + 1) - h(i)) < 2.0 * input_domain) {
                    ctx.message_send(
                        "\n***ERROR***\nCORE: Violation of 50% rule in breakpoints!\n");
                    return;
                }

        const double mmf_input = ctx.input(kMc);
        const double h_input = mmf_input / length;

        double dout_din;
        double b_out;
        if (h_input <= (h(1) + h(0)) / 2.0) {  // below the lowest midpoint
            dout_din = (b(1) - b(0)) / (h(1) - h(0));
            b_out = b(0) + (h_input - h(0)) * dout_din;
        } else if (h_input >= (h(size - 2) + h(size - 1)) / 2.0) {  // above the highest midpoint
            dout_din = (b(size - 1) - b(size - 2)) / (h(size - 1) - h(size - 2));
            b_out = b(size - 1) + (h_input - h(size - 1)) * dout_din;
        } else {
            dout_din = NAN;
            b_out = NAN;
            // The C loop runs to size - 1, where h[i + 1] is outside the
            // array; it always leaves earlier unless h_input is not a number.
            for (int i = 1; i < size - 1; i++)
                if (h_input < (h(i) + h(i + 1)) / 2.0) {
                    const double lower_seg = (h(i) - h(i - 1));
                    const double upper_seg = (h(i + 1) - h(i));

                    // input_domain as a fraction of the shorter segment.
                    if (ctx.param_bool(kFraction)) {
                        if (lower_seg <= upper_seg)
                            input_domain = input_domain * lower_seg;
                        else
                            input_domain = input_domain * upper_seg;
                    }

                    const double threshold_lower = h(i) - input_domain;
                    const double threshold_upper = h(i) + input_domain;

                    if (h_input < threshold_lower) {  // lower linear region
                        dout_din = (b(i) - b(i - 1)) / lower_seg;
                        b_out = b(i) + (h_input - h(i)) * dout_din;
                    } else if (h_input < threshold_upper) {  // parabolic region
                        const double lower_slope = (b(i) - b(i - 1)) / lower_seg;
                        const double upper_slope = (b(i + 1) - b(i)) / upper_seg;
                        CallContext::smooth_corner(h_input, h(i), b(i), input_domain, lower_slope,
                                                   upper_slope, &b_out, &dout_din);
                    } else {  // upper linear region
                        dout_din = (b(i + 1) - b(i)) / upper_seg;
                        b_out = b(i) + (h_input - h(i)) * dout_din;
                    }
                    break;
                }
        }

        const double flux_out = b_out * area;
        dout_din = dout_din * area / length;

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kMc) = flux_out;
            ctx.partial(kMc, 0, kMc, 0) = dout_din;
        } else {
            ctx.ac_gain(kMc, 0, kMc, 0) = {dout_din, 0.0};
        }
    }

    static void hysteresis(CallContext& ctx) {
        double out, pout_pin;

        const double in_low = ctx.param_real(kInLow);
        const double in_high = ctx.param_real(kInHigh);
        const double hyst = ctx.param_real(kHyst);
        const double out_lower_limit = ctx.param_real(kOutLowerLimit);
        const double out_upper_limit = ctx.param_real(kOutUpperLimit);
        double input_domain = ctx.param_real(kInputDomain);

        // Slope of the rise and fall lines, and their four corners.
        const double slope = (out_upper_limit - out_lower_limit) / (in_high - in_low);
        const double x_rise_linear = in_low + hyst;
        const double x_rise_zero = in_high + hyst;
        const double x_fall_linear = in_high - hyst;
        const double x_fall_zero = in_low - hyst;

        if (ctx.param_bool(kFraction)) input_domain = input_domain * (in_high - in_low);

        const double in = ctx.input(kMc);

        Boolean* hyst_state;
        Boolean* old_hyst_state;
        if (ctx.init()) {
            ctx.analog_alloc(kStateTag, sizeof(Boolean));
            hyst_state = static_cast<Boolean*>(ctx.analog_get_ptr(kStateTag, 0));
            old_hyst_state = static_cast<Boolean*>(ctx.analog_get_ptr(kStateTag, 1));

            if (in < x_rise_zero + input_domain)
                *old_hyst_state = kRising;
            else
                *old_hyst_state = kFalling;
        } else {
            hyst_state = static_cast<Boolean*>(ctx.analog_get_ptr(kStateTag, 0));
            old_hyst_state = static_cast<Boolean*>(ctx.analog_get_ptr(kStateTag, 1));
        }

        // The last iteration's value of *hyst_state is not used.
        *hyst_state = *old_hyst_state;

        if (*old_hyst_state == kRising) {              // the lower leg
            if (in <= x_rise_linear - input_domain) {  // at the lower limit
                out = out_lower_limit;
                pout_pin = 0.0;
            } else if (in <= x_rise_linear + input_domain) {  // lower smoothing region
                CallContext::smooth_corner(in, x_rise_linear, out_lower_limit, input_domain, 0.0,
                                           slope, &out, &pout_pin);
            } else if (in <= x_rise_zero - input_domain) {  // rising linear region
                out = (in - x_rise_linear) * slope + out_lower_limit;
                pout_pin = slope;
            } else if (in <= x_rise_zero + input_domain) {  // upper smoothing region
                CallContext::smooth_corner(in, x_rise_zero, out_upper_limit, input_domain, slope,
                                           0.0, &out, &pout_pin);
            } else {
                out = out_upper_limit;
                pout_pin = 0.0;
                *hyst_state = kFalling;
            }
        } else {                                       // the upper leg
            if (in >= x_fall_linear + input_domain) {  // at the upper limit
                out = out_upper_limit;
                pout_pin = 0.0;
            } else if (in >= x_fall_linear - input_domain) {  // upper smoothing region
                CallContext::smooth_corner(in, x_fall_linear, out_upper_limit, input_domain, slope,
                                           0.0, &out, &pout_pin);
            } else if (in >= x_fall_zero + input_domain) {  // falling linear region
                out = (in - x_fall_zero) * slope + out_lower_limit;
                pout_pin = slope;
            } else if (in >= x_fall_zero - input_domain) {  // lower smoothing region
                CallContext::smooth_corner(in, x_fall_zero, out_lower_limit, input_domain, 0.0,
                                           slope, &out, &pout_pin);
            } else {
                out = out_lower_limit;
                pout_pin = 0.0;
                *hyst_state = kRising;
            }
        }

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kMc) = out;
            ctx.partial(kMc, 0, kMc, 0) = pout_pin;
        } else {
            ctx.ac_gain(kMc, 0, kMc, 0) = {pout_pin, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_core() { return std::make_unique<Core>(); }

}  // namespace neospice::xspice_analog
