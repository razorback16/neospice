// d_to_real: translation of ngspice 47 src/xspice/icm/xtraevt/d_to_real/cfunc.mod
// (ucm_d_to_real, cfunc.mod:2-38). Port and parameter indices are the
// positions in ifspec.ifs.
#include "event/model.hpp"

#include <memory>

namespace neospice::event::models::digital {
namespace {

constexpr int kIn = 0;      // in: d
constexpr int kEnable = 1;  // enable: d, may be null
constexpr int kOut = 2;     // out: real
constexpr int kZero = 0;
constexpr int kOne = 1;
constexpr int kDelay = 2;

class DToReal final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        DigitalState in;
        double* out;
        double delay, zero, one, ena;

        in = ctx.input_state(kIn);  // cfunc.mod:14-21
        if (ctx.port_null(kEnable))
            ena = 1.0;
        else if (ctx.input_state(kEnable) == DigitalState::One)
            ena = 1.0;
        else
            ena = 0.0;
        out = &ctx.output_real(kOut);  // cfunc.mod:21

        zero = ctx.param_real(kZero);
        one = ctx.param_real(kOne);
        delay = ctx.param_real(kDelay);

        if (in == DigitalState::Zero)  // cfunc.mod:28-33
            *out = zero * ena;
        else if (in == DigitalState::Unknown)
            *out = (zero + one) / 2.0 * ena;
        else
            *out = one * ena;

        if (ctx.time() > 0.0)  // cfunc.mod:35-36
            ctx.output_delay(kOut) = delay;
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_to_real() { return std::make_unique<DToReal>(); }

}  // namespace neospice::event::models::digital
