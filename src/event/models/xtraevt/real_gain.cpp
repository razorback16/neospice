// real_gain: translation of ngspice 47 src/xspice/icm/xtraevt/real_gain/cfunc.mod
// (ucm_real_gain, cfunc.mod:2-36).
#include "event/model.hpp"

#include <memory>

namespace neospice::event::models::digital {
namespace {

constexpr int kIn = 0;   // in: real
constexpr int kOut = 1;  // out: real
constexpr int kInOffset = 0;
constexpr int kGain = 1;
constexpr int kOutOffset = 2;
constexpr int kDelay = 3;
constexpr int kIc = 4;

class RealGain final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        const double* in;
        double* out;
        double in_offset, gain, out_offset, delay, ic;

        /* Get the input and output pointers (cfunc.mod:14-15) */
        in = &ctx.input_real(kIn);
        out = &ctx.output_real(kOut);

        /* Get the parameters (cfunc.mod:18-22) */
        in_offset = ctx.param_real(kInOffset);
        gain = ctx.param_real(kGain);
        out_offset = ctx.param_real(kOutOffset);
        delay = ctx.param_real(kDelay);
        ic = ctx.param_real(kIc);

        /* Assign the output and delay (cfunc.mod:27-35) */
        if (ctx.analysis() == Analysis::Dc) {
            *out = ic;
            if (ctx.init()) ctx.event_queue(delay);
        } else {
            *out = gain * (*in + in_offset) + out_offset;
            ctx.output_delay(kOut) = delay;
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_real_gain() { return std::make_unique<RealGain>(); }

}  // namespace neospice::event::models::digital
