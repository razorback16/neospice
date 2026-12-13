// real_delay: translation of ngspice 47 src/xspice/icm/xtraevt/real_delay/cfunc.mod
// (ucm_real_delay, cfunc.mod:6-42).
#include "event/model.hpp"

#include <cstring>
#include <memory>

namespace neospice::event::models::digital {
namespace {

constexpr int kIn = 0;   // in: real
constexpr int kClk = 1;  // clk: d
constexpr int kOut = 2;  // out: real
constexpr int kDelay = 0;
constexpr int kClkState = 0;  // CLK_STATE tag

// Digital_State_t block, read and written by value.
DigitalState get_state(const void* p) {
    int v;
    std::memcpy(&v, p, sizeof v);
    return static_cast<DigitalState>(v);
}
void set_state(void* p, DigitalState s) {
    int v = static_cast<int>(s);
    std::memcpy(p, &v, sizeof v);
}

class RealDelay final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        void* state;
        void* old_state;

        if (ctx.init()) {  // cfunc.mod:16-21
            ctx.event_alloc(kClkState, static_cast<int>(sizeof(int)));
            state = ctx.event_get_ptr(kClkState, 0);
            old_state = state;
            set_state(state, ctx.input_state(kClk));
        } else {  // cfunc.mod:22-25
            state = ctx.event_get_ptr(kClkState, 0);
            old_state = ctx.event_get_ptr(kClkState, 1);
        }

        if (ctx.analysis() != Analysis::Tran) {  // cfunc.mod:27-28
            ctx.output_changed(kOut) = false;
        } else {
            set_state(state, ctx.input_state(kClk));
            if (get_state(state) == get_state(old_state))
                ctx.output_changed(kOut) = false;
            else if (get_state(state) != DigitalState::One)
                ctx.output_changed(kOut) = false;
            else {
                ctx.output_real(kOut) = ctx.input_real(kIn);  // cfunc.mod:37-39
                ctx.output_delay(kOut) = ctx.param_real(kDelay);
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_real_delay() { return std::make_unique<RealDelay>(); }

}  // namespace neospice::event::models::digital
