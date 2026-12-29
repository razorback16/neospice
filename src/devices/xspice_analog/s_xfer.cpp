// Translated from ngspice 47 src/xspice/icm/analog/s_xfer/cfunc.mod
// (cm_s_xfer, cm_complex_div) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`. The state blocks, one double each:
// den_size integrators, den_size denominator and num_size numerator
// coefficients, the output, the input and the gain.
//
// As in ngspice 47, .op and .dc do not move the integrators: they hold int_ic
// (0 without it), so the operating point is not the zero-frequency gain of
// the AC analysis. The partial derivative is the value of integrator 1; it
// only steers the Newton iteration.
//
// Two defects of 47 are not copied:
//   - With one denominator coefficient there is no integrator 1, and 47 reads
//     a null pointer and stops with a segmentation fault. The output is
//     linear in the input there, and the partial derivative is its slope.
//   - With fewer int_ic values than integrators 47 reads past the end of the
//     parameter array. That ends the run here with a message.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <complex>
#include <memory>
#include <string>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kInOffset = 0;
constexpr int kGain = 1;
constexpr int kNumCoeff = 2;
constexpr int kDenCoeff = 3;
constexpr int kIntIc = 4;
constexpr int kDenormalizedFreq = 5;

std::complex<double> cm_complex_div(std::complex<double> x, std::complex<double> y) {
    double mag_x = std::hypot(x.real(), x.imag());
    double phase_x = std::atan2(x.imag(), x.real());

    const double mag_y = std::hypot(y.real(), y.imag());
    const double phase_y = std::atan2(y.imag(), y.real());

    mag_x = mag_x / mag_y;
    phase_x = phase_x - phase_y;

    return {mag_x * std::cos(phase_x), mag_x * std::sin(phase_x)};
}

class SXfer final : public event::EventModel {
public:
    std::vector<event::AnalogStateBlock> analog_state_layout(
        const event::MifInstance& inst) const override {
        const int num_size = inst.param[kNumCoeff].size;
        const int den_size = inst.param[kDenCoeff].size;
        if (num_size > den_size) return {};
        std::vector<event::AnalogStateBlock> blocks;
        for (int i = 0; i < (2 * den_size + num_size + 3); i++)
            blocks.push_back({i, static_cast<int>(sizeof(double)), {}});
        return blocks;
    }

    void call(CallContext& ctx) const override {
        const double in_offset = ctx.param_real(kInOffset);
        const int num_size = ctx.param_size(kNumCoeff);
        const int den_size = ctx.param_size(kDenCoeff);
        const double denormalized_freq =
            ctx.param_null(kDenormalizedFreq) ? 1.0 : ctx.param_real(kDenormalizedFreq);

        if (num_size > den_size) {
            ctx.message_send(
                "\n***ERROR***\nS_XFER: Numerator coefficient array size greater than\n"
                "denominator coefficiant array size.\n");
            return;
        }

        if (ctx.init())
            for (int i = 0; i < (2 * den_size + num_size + 3); i++)
                ctx.analog_alloc(i, sizeof(double));

        // On the INIT call 47 takes both pointers at time point 0; the TIME ==
        // 0 branch then writes the same value through both.
        const int old = ctx.init() ? 0 : 1;
        const auto pointers = [&](int first, int count, int timepoint) {
            std::vector<double*> p;
            for (int i = first; i < first + count; i++)
                p.push_back(static_cast<double*>(ctx.analog_get_ptr(i, timepoint)));
            return p;
        };
        const std::vector<double*> integrator = pointers(0, den_size, 0);
        const std::vector<double*> old_integrator = pointers(0, den_size, old);
        const std::vector<double*> den_coefficient = pointers(den_size, den_size, 0);
        const std::vector<double*> old_den_coefficient = pointers(den_size, den_size, old);
        const std::vector<double*> num_coefficient = pointers(2 * den_size, num_size, 0);
        const std::vector<double*> old_num_coefficient = pointers(2 * den_size, num_size, old);
        double* out = static_cast<double*>(ctx.analog_get_ptr(2 * den_size + num_size, 0));
        double* in = static_cast<double*>(ctx.analog_get_ptr(2 * den_size + num_size + 1, 0));
        double* gain = static_cast<double*>(ctx.analog_get_ptr(2 * den_size + num_size + 2, 0));

        const auto at = [](const std::vector<double*>& p, int i) -> double& {
            return *p[static_cast<std::size_t>(i)];
        };

        if (!ctx.init()) {
            for (int i = 0; i < den_size; i++) at(den_coefficient, i) = at(old_den_coefficient, i);
            for (int i = 0; i < num_size; i++) at(num_coefficient, i) = at(old_num_coefficient, i);
            *gain = *static_cast<double*>(ctx.analog_get_ptr(2 * den_size + num_size + 2, 1));
        }

        if (ctx.time() == 0.0) {
            // The highest integrator is the calculated input of the chain, not
            // a state variable.
            if (!ctx.param_null(kIntIc) && ctx.param_size(kIntIc) < den_size - 1) {
                ctx.message_send("\n***ERROR***\nS_XFER: int_ic has " +
                                 std::to_string(ctx.param_size(kIntIc)) + " value(s) for " +
                                 std::to_string(den_size - 1) + " integrators.\n");
                ctx.cm_cexit(1);
            }
            for (int i = 0; i < den_size - 1; i++) {
                const double ic =
                    ctx.param_null(kIntIc) ? 0.0 : ctx.param_real(kIntIc, den_size - 2 - i);
                at(integrator, i) = at(old_integrator, i) = ic;
            }

            for (int i = 0; i < num_size; i++) {
                at(num_coefficient, i) = ctx.param_real(kNumCoeff, num_size - 1 - i);
                if (denormalized_freq != 1.0)
                    at(num_coefficient, i) = at(num_coefficient, i) /
                                             std::pow(denormalized_freq, static_cast<double>(i));
            }
            for (int i = 0; i < den_size; i++) {
                at(den_coefficient, i) = ctx.param_real(kDenCoeff, den_size - 1 - i);
                if (denormalized_freq != 1.0)
                    at(den_coefficient, i) = at(den_coefficient, i) /
                                             std::pow(denormalized_freq, static_cast<double>(i));
            }

            const double factor = at(den_coefficient, den_size - 1);
            if (factor != 1.0) {
                for (int i = 0; i < den_size; i++)
                    at(den_coefficient, i) = at(den_coefficient, i) / factor;
                *gain = ctx.param_real(kGain) / factor;
            } else {
                *gain = ctx.param_real(kGain);
            }
        }

        if (ctx.analysis() != Analysis::Ac) {
            double null = 0.0;

            *in = *gain * (ctx.input(kIn) + in_offset);

            at(integrator, den_size - 1) = *in;
            for (int i = 0; i < den_size - 1; i++)
                at(integrator, den_size - 1) =
                    at(integrator, den_size - 1) - at(old_integrator, i) * at(den_coefficient, i);

            for (int i = den_size - 1; i > 0; i--)
                ctx.analog_integrate(at(integrator, i),
                                     integrator[static_cast<std::size_t>(i - 1)], &null);

            *out = 0.0;
            for (int i = 0; i < num_size; i++)
                *out = *out + (at(integrator, i) * at(num_coefficient, i));

            ctx.output(kOut) = *out;
            ctx.partial(kOut, 0, kIn, 0) =
                den_size > 1 ? at(integrator, 1) : *gain * at(num_coefficient, 0);
        } else {
            // The polynomials in s = j RAD_FREQ.
            const auto polynomial = [&](const std::vector<double*>& coefficient, int size,
                                        double factor, bool scale) {
                double real = 0.0;
                double imag = 0.0;
                for (int i = 0; i < size; i++) {
                    double term = at(coefficient, i) * std::pow(ctx.rad_freq(), static_cast<double>(i));
                    if (scale) term = term * factor;
                    const bool negative = (i / 2) % 2 != 0;
                    double& part = i % 2 != 0 ? imag : real;
                    part = negative ? part - term : part + term;
                }
                return std::complex<double>(real, imag);
            };
            const std::complex<double> acc_num = polynomial(num_coefficient, num_size, *gain, true);
            const std::complex<double> acc_den = polynomial(den_coefficient, den_size, 1.0, false);
            ctx.ac_gain(kOut, 0, kIn, 0) = cm_complex_div(acc_num, acc_den);
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_s_xfer() { return std::make_unique<SXfer>(); }

}  // namespace neospice::xspice_analog
