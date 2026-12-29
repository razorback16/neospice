// Translated from ngspice 47 src/xspice/icm/analog/ilimit/cfunc.mod
// (cm_ilimit) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, inout conductance ports `pos_pwr`, `neg_pwr` (both
// may be null) and `out`. No state, no static variables.
//
// Deviations from the C code:
//  - The smoothing at the sourcing limit uses i_source_range. The C code
//    passes i_sink_range to cm_smooth_corner there, while it takes the bounds
//    of the region from i_source_range, so the current jumps when the two
//    ranges differ.
//  - The derivatives of i_out = (veq - vout)/r_out with respect to r_out use
//    (veq - vout). The C code uses veq in one and vout in the other. It
//    matters only while |veq - vout| < r_out_domain with r_out_source not
//    equal to r_out_sink.
//  - A null power port has no derivatives. The C code writes those AC gains
//    through the null connection.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kPosPwr = 1;
constexpr int kNegPwr = 2;
constexpr int kOut = 3;
constexpr int kInOffset = 0;
constexpr int kGain = 1;
constexpr int kROutSource = 2;
constexpr int kROutSink = 3;
constexpr int kILimitSource = 4;
constexpr int kILimitSink = 5;
constexpr int kVPwrRange = 6;
constexpr int kISourceRange = 7;
constexpr int kISinkRange = 8;
constexpr int kROutDomain = 9;

// A current and its derivatives with respect to the four ports.
struct Current {
    double i = 0.0;
    double pin = 0.0;
    double pneg = 0.0;
    double ppos = 0.0;
    double pout = 0.0;

    void scale_partials(double k) {
        pin = pin * k;
        pout = pout * k;
        ppos = ppos * k;
        pneg = pneg * k;
    }
    void clear_partials() { pin = pout = ppos = pneg = 0.0; }
};

class Ilimit final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double in_offset = ctx.param_real(kInOffset);
        const double gain = ctx.param_real(kGain);
        const double r_out_source = ctx.param_real(kROutSource);
        const double r_out_sink = ctx.param_real(kROutSink);
        const double i_limit_source = ctx.param_real(kILimitSource);
        const double i_limit_sink = ctx.param_real(kILimitSink);
        const double v_pwr_range = ctx.param_real(kVPwrRange);
        const double i_source_range = ctx.param_real(kISourceRange);
        const double i_sink_range = ctx.param_real(kISinkRange);
        const double r_out_domain = ctx.param_real(kROutDomain);

        const bool has_pos = !ctx.port_null(kPosPwr);
        const bool has_neg = !ctx.port_null(kNegPwr);

        const double vout = ctx.input(kOut);
        const double pos_pwr_in = has_pos ? ctx.input(kPosPwr) : 1.0e6;
        const double neg_pwr_in = has_neg ? ctx.input(kNegPwr) : -1.0e6;

        // The equivalent source voltage.
        double veq, pveq_pvin, pveq_pvneg, pveq_pvpos;
        if (!ctx.init()) {
            ctx.climit_fcn(ctx.input(kIn), in_offset, pos_pwr_in, neg_pwr_in, 0.0, 0.0,
                           v_pwr_range, gain, false, &veq, &pveq_pvin, &pveq_pvneg, &pveq_pvpos);
        } else {
            veq = (pos_pwr_in - neg_pwr_in) / 2.0;
            pveq_pvin = 0.0;
            pveq_pvpos = 0.0;
            pveq_pvneg = 0.0;
        }

        double r_out, pr_out_px;
        if (r_out_source == r_out_sink) {
            r_out = r_out_source;
            pr_out_px = 0.0;
        } else {
            CallContext::smooth_discontinuity(veq - vout, -r_out_domain, r_out_sink, r_out_domain,
                                              r_out_source, &r_out, &pr_out_px);
        }

        const double i_threshold_lower = -i_limit_sink + i_sink_range;
        const double i_threshold_upper = i_limit_source - i_source_range;

        // The output current, positive when it leaves the model.
        Current out;
        out.i = (veq - vout) / r_out;
        const double x = veq - vout;
        out.pin = pveq_pvin / r_out - x * pr_out_px * pveq_pvin / (r_out * r_out);
        out.pout = -1.0 / r_out + x * pr_out_px / (r_out * r_out);
        out.ppos = pveq_pvpos / r_out - x * pr_out_px * pveq_pvpos / (r_out * r_out);
        out.pneg = pveq_pvneg / r_out - x * pr_out_px * pveq_pvneg / (r_out * r_out);

        Current pos, neg;
        double plimit;
        const auto mirror = [&out](Current& c, double k) {
            c.pin = -out.pin * k;
            c.pneg = -out.pneg * k;
            c.ppos = -out.ppos * k;
            c.pout = -out.pout * k;
        };

        if (out.i < 0.0) {  // sinking
            if (out.i < i_threshold_lower) {
                if (out.i < (-i_limit_sink - i_sink_range)) {
                    out.i = -i_limit_sink;
                    neg.i = -out.i;
                    out.clear_partials();
                } else {
                    CallContext::smooth_corner(out.i, -i_limit_sink, -i_limit_sink, i_sink_range,
                                               0.0, 1.0, &out.i, &plimit);
                    out.scale_partials(plimit);
                    neg.i = -out.i;
                    mirror(neg, 1.0);
                }
            } else {
                if (out.i > -2.0 * i_sink_range) {
                    CallContext::smooth_corner(out.i, -i_sink_range, 0.0, i_sink_range, 1.0, 0.0,
                                               &neg.i, &plimit);
                    neg.i = -neg.i;
                    mirror(neg, plimit);
                } else {
                    neg.i = -out.i;
                    mirror(neg, 1.0);
                }
            }
        } else {  // sourcing
            if (out.i > i_threshold_upper) {
                if (out.i > (i_limit_source + i_source_range)) {
                    out.i = i_limit_source;
                    pos.i = -out.i;
                    out.clear_partials();
                } else {
                    CallContext::smooth_corner(out.i, i_limit_source, i_limit_source,
                                               i_source_range, 1.0, 0.0, &out.i, &plimit);
                    out.scale_partials(plimit);
                    pos.i = -out.i;
                    mirror(pos, 1.0);
                }
            } else {
                if (out.i < 2.0 * i_source_range) {
                    CallContext::smooth_corner(out.i, i_source_range, 0.0, i_source_range, 0.0,
                                               1.0, &pos.i, &plimit);
                    pos.i = -pos.i;
                    mirror(pos, plimit);
                } else {
                    pos.i = -out.i;
                    mirror(pos, 1.0);
                }
            }
        }

        // SPICE counts a current as positive when it enters the model.
        const bool ac = ctx.analysis() == Analysis::Ac;
        const auto store = [&](int port, const Current& c) {
            if (!ac) ctx.output(port) = -c.i;
            const auto partial = [&](int with, double value) {
                if (ac)
                    ctx.ac_gain(port, 0, with, 0) = {-value, 0.0};
                else
                    ctx.partial(port, 0, with, 0) = -value;
            };
            partial(kIn, c.pin);
            partial(kOut, c.pout);
            if (has_pos) partial(kPosPwr, c.ppos);
            if (has_neg) partial(kNegPwr, c.pneg);
        };
        store(kOut, out);
        if (has_neg) store(kNegPwr, neg);
        if (has_pos) store(kPosPwr, pos);
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_ilimit() { return std::make_unique<Ilimit>(); }

}  // namespace neospice::xspice_analog
