// Translated from ngspice 47 src/xspice/icm/xtradev/zener/cfunc.mod
// (cm_zener) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// One %gd port: voltage in, current out. The static variable
// `previous_voltage` holds the last (limited) input for `limit_switch`.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kZ = 0;
constexpr int kVBreakdown = 0;
constexpr int kIBreakdown = 1;
constexpr int kRBreakdown = 2;
constexpr int kIRev = 3;
constexpr int kISat = 4;
constexpr int kNForward = 5;
constexpr int kLimitSwitch = 6;
constexpr int kPreviousVoltage = 0;

class Zener final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double i0, i_zener, deriv, temp, diff;

        // The C code mallocs the double; its callback is the end of `storage`.
        if (ctx.init())
            ctx.static_var_inst(kPreviousVoltage).storage = std::make_shared<double>(0.0);
        double* previous_voltage =
            static_cast<double*>(ctx.static_var_inst(kPreviousVoltage).storage.get());

        const double v_breakdown = ctx.param_real(kVBreakdown);
        const double i_breakdown = ctx.param_real(kIBreakdown);
        const double r_breakdown = ctx.param_real(kRBreakdown);
        const double i_rev = ctx.param_real(kIRev);
        const double i_sat = ctx.param_real(kISat);
        const double n_forward = ctx.param_real(kNForward);
        double v_zener = ctx.input(kZ);

        // limit_switch: test the input against the previous value.
        if (ctx.param_bool(kLimitSwitch)) {
            double increment;
            if (std::fabs(*previous_voltage) >= 1.0) {
                increment = 0.1 * *previous_voltage;
            } else {
                if (v_zener < 0.0)
                    increment = -0.1;
                else
                    increment = 0.1;
            }
            if (std::fabs(v_zener) > (std::fabs(*previous_voltage + increment))) {
                *previous_voltage = v_zener = *previous_voltage + increment;
                ctx.analog_not_converged();
            } else {
                *previous_voltage = v_zener;
            }
        }

        // Voltage at the boundary of regions 1 (forward) and 2 (linear).
        const double vt = 0.026;
        const double v_1_2 = n_forward * vt * std::log(n_forward * vt / 10.0);

        // Voltage at the boundary of regions 2 and 3 (breakdown).
        const double k = 1.0 / i_breakdown / r_breakdown;
        const double v_2_3 = -v_breakdown + std::log(10.0 / i_sat / r_breakdown) / k;

        if (v_2_3 < v_1_2) {  // a 3 segment model
            i0 = 1.e-6;
            const double v0 = -v_breakdown + 1.0 / k * std::log(i_breakdown / i0);

            // Ordinate at the boundary of regions 1 and 2.
            const double ord_1_2 = i_sat * (std::exp(v_1_2 / n_forward / vt) - 1.0);

            // The linear section of region 2.
            const double a = i_sat / 10.0;
            const double b = ord_1_2 - a * v_1_2;

            // Matches the ordinates at the region 2/3 boundary.
            const double c = a * v_2_3 + b + i0 * std::exp(-k * (v_2_3 - v0));

            if (v_zener >= v_1_2) {
                temp = std::exp(v_zener / n_forward / vt);
                i_zener = i_sat * (temp - 1.0);
                deriv = i_sat / n_forward / vt * temp;
            } else {
                if (v_zener >= v_2_3) {
                    i_zener = a * v_zener + b;
                    deriv = i_sat / 10.0;
                } else {
                    temp = std::exp(-k * (v_zener - v0));
                    i_zener = -i0 * temp + c;
                    deriv = k * i0 * temp;
                }
            }
        } else {  // a 2 segment model
            i0 = i_breakdown / (std::exp(k * v_breakdown) - 1.0);

            const double slope1 = i_sat / n_forward / vt;
            const double slope2 = i0 * k;

            // A linear conductance in one region matches the slopes at the
            // boundary.
            if (v_zener >= 0.0) {
                temp = std::exp(v_zener / n_forward / vt);
                i_zener = i_sat * (temp - 1.0);
                deriv = i_sat / n_forward / vt * temp;
                diff = slope2 - slope1;
                if (diff > 0.0) {
                    i_zener = i_zener + diff * v_zener;
                    deriv = deriv + diff;
                }
            } else {
                temp = std::exp(-k * v_zener);
                i_zener = -i0 * (temp - 1.0);
                deriv = k * i0 * temp;
                diff = slope1 - slope2;
                if (diff > 0.0) {
                    i_zener = i_zener + diff * v_zener;
                    deriv = deriv + diff;
                }
            }
        }

        // A resistor in parallel for the reverse leakage.
        const double g = i_rev / v_breakdown;
        i_zener = i_zener + g * v_zener;
        deriv = deriv + g;

        if (ctx.analysis() != Analysis::Ac) {
            ctx.output(kZ) = i_zener;
            ctx.partial(kZ, 0, kZ, 0) = deriv;
        } else {
            ctx.ac_gain(kZ, 0, kZ, 0) = {deriv, 0.0};
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_zener() { return std::make_unique<Zener>(); }

}  // namespace neospice::xspice_analog
