// real_to_v: translation of ngspice 47 src/xspice/icm/xtraevt/real_to_v/cfunc.mod
// (ucm_real_to_v, cfunc.mod:7-74).
//
// Hybrid: real event input `in`, analog output `out`. The model allocates two
// event blocks (TS, VS: two doubles each) and no analog state, and its EVENT
// branch reads only the event state, the input and parameters, so the event
// transient may rotate the analog state vectors at accept.
//
// One deliberate difference: the ramp value is multiplied by `gain` as a
// whole, as the end branches do (see the ANALOG branch).
#include "event/model.hpp"

#include <cstring>
#include <memory>

namespace neospice::event::models::digital {
namespace {

constexpr int kIn = 0;   // in: real
constexpr int kOut = 1;  // out: v, vd, i, id
constexpr int kGain = 0;
constexpr int kTransitionTime = 1;
constexpr int kTs = 0;  // TS event tag
constexpr int kVs = 1;  // VS event tag

// A block of two doubles, read and written by value.
struct Pair {
    double a, b;
};
Pair get_pair(const void* p) {
    Pair r;
    std::memcpy(&r, p, sizeof r);
    return r;
}
void set_pair(void* p, const Pair& r) { std::memcpy(p, &r, sizeof r); }

class RealToV final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        void* tp;
        void* vp;
        Pair t, v;
        double in;

        in = ctx.input_real(kIn);  // cfunc.mod:15

        if (ctx.init()) {  // cfunc.mod:18-27
            ctx.event_alloc(kTs, 2 * static_cast<int>(sizeof(double)));
            ctx.event_alloc(kVs, 2 * static_cast<int>(sizeof(double)));
            tp = ctx.event_get_ptr(kTs, 0);
            vp = ctx.event_get_ptr(kVs, 0);
            t.a = -2.0;
            t.b = -1.0;
            v.a = in;
            v.b = in;
        } else {  // cfunc.mod:28-31
            tp = ctx.event_get_ptr(kTs, 0);
            vp = ctx.event_get_ptr(kVs, 0);
            t = get_pair(tp);
            v = get_pair(vp);
        }

        switch (ctx.call_type()) {
        case CallType::Analog:  // cfunc.mod:35-51
            if (ctx.time() == 0.0) {
                ctx.output(kOut) = in * ctx.param_real(kGain);
                v.a = in;
                v.b = in;
            } else {
                if (ctx.time() <= t.a)
                    ctx.output(kOut) = v.a * ctx.param_real(kGain);
                else if (ctx.time() >= t.b)
                    ctx.output(kOut) = v.b * ctx.param_real(kGain);
                else {
                    // ngspice 47 defect, not copied: cfunc.mod:47-48 computes
                    // v[0] + (v[1] - v[0]) * frac * gain, so gain scales only
                    // the interpolation term, while v[] holds unscaled inputs
                    // and the branches above output v * gain. The output then
                    // jumps at t[0] and t[1], and since every accepted step
                    // restarts the ramp (EVENT call of evtcall_hybrids.c:79),
                    // a constant input gives `in` instead of `in * gain`.
                    // Proof: docs/evidence/mixed-signal/phase6-defects/README.md
                    // item 6. With gain 1 the result is bit-identical.
                    ctx.output(kOut) = (v.a + (v.b - v.a) * (ctx.time() - t.a) / (t.b - t.a)) *
                                       ctx.param_real(kGain);
                }
            }
            break;

        case CallType::EventDriven:  // cfunc.mod:53-69
            if (ctx.time() == 0.0) {
                // The INIT call at time 0 still stores its initial values.
                set_pair(tp, t);
                set_pair(vp, v);
                return;
            }
            if (ctx.time() >= t.b) {
                v.a = v.b;
                v.b = in;
                t.a = ctx.time();
                t.b = ctx.time() + ctx.param_real(kTransitionTime);
            } else {
                v.a = v.a + (v.b - v.a) * (ctx.time() - t.a) / (t.b - t.a);
                v.b = in;
                t.a = ctx.time();
                t.b = ctx.time() + ctx.param_real(kTransitionTime);
            }
            break;

        default:
            break;
        }
        set_pair(tp, t);
        set_pair(vp, v);
    }
};

}  // namespace

std::unique_ptr<EventModel> make_real_to_v() { return std::make_unique<RealToV>(); }

}  // namespace neospice::event::models::digital
