// Translated from ngspice 47 src/xspice/icm/digital/d_pwm/cfunc.mod
// (cm_d_pwm, get_dc, cm_d_pwm_callback) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE); the cfunc.mod
// is the redesign of the controlled PWM oscillator.
//
// Hybrid: analog input `cntl_in`, digital output `out`, no analog state and
// no analog output. As d_osc, its non-EVENT call at TIME == 0 sets the
// initial state (cfunc.mod:136-161) and every other non-EVENT call returns;
// the EVENT branch reads INPUT(cntl_in), the event state and the parameters
// only, so the event transient may rotate the state vectors at accept
// (kEventReadsAnalogState = false). The model has no AC_GAIN entry.
//
// The PWL table that the C code mallocs into STATIC_VAR(locdata) lives in
// the instance's static-variable storage (MifInstVarData::storage), so it is
// freed with the instance; that replaces cm_d_pwm_callback (cfunc.mod:21-30),
// whose only work is the MIF_CB_DESTROY free.
#include "event/model.hpp"
#include "event/models/digital/common.hpp"
#include "event/models/digital/factory.hpp"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

namespace neospice::event::models::digital {

namespace {

[[maybe_unused]] constexpr bool kEventReadsAnalogState = false;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kCntlIn = 0;
constexpr int kOut = 1;
constexpr int kCntlArray = 0;
constexpr int kDcArray = 1;
constexpr int kFrequency = 2;
constexpr int kInitPhase = 3;
constexpr int kLocdata = 0;

constexpr int kZero = 0;
constexpr int kOne = 1;

// Controls for timing of next scheduled call (cfunc.mod:10-11).
constexpr double FACTOR1 = 0.75;
constexpr double FACTOR2 = 0.8;

/* PWL table entry (cfunc.mod:15-17). */
struct pwl {
    double ctl, dc;
};

/* The state data (cfunc.mod:67-70). */
struct state {
    double last_time;  // Time of last output change.
    int last;          // Last value output (Digital_State_t).
};

// The event state block is read and written by value, so its byte storage
// is never accessed through another type.
state get_state(const void* p) {
    state s;
    std::memcpy(&s, p, sizeof s);
    return s;
}
void set_state(void* p, const state& s) { std::memcpy(p, &s, sizeof s); }

/* Get the current duty cycle. get_dc (cfunc.mod:34-63) */
double get_dc(double ctl, const pwl* table, int csize) {
    double d;
    int i;

    for (i = 0; i < csize; ++i) {
        if (table[i].ctl > ctl)
            break;
    }

    /* Interpolation outside input range continues slope. */

    if (i > 0) {
        if (i == csize)
            i -= 2;
        else
            i--;
    }
    d = table[i].dc +
        (ctl - table[i].ctl) * ((table[i + 1].dc - table[i].dc) /
                                (table[i + 1].ctl - table[i].ctl));

    /* limit duty cycle d to 0.01 <= d <= 0.99 */
    if (d > 0.99)
        d = 0.99;
    else if (d < 0.01)
        d = 0.01;

    return d;
}

// cm_message_printf (icm/dlmain.c:555-590) of the one format the model
// uses: vsnprintf into a buffer, then cm_message_send.
std::string printf_text(const char* fmt, double v) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, fmt, v);
    return buf;
}

class DPwm final : public EventModel {
public:
    // cm_d_pwm (cfunc.mod:74-236)
    void call(CallContext& ctx) const override {
        pwl* table;
        void* state_ptr;
        state st;
        double ctl, delta, when, ddc;
        int csize, i;

        /* CALLBACK = cm_d_pwm_callback: the table is freed with the
         * instance (file header). */

        csize = ctx.param_size(kCntlArray);
        delta = 1.0 / ctx.param_real(kFrequency);

        if (ctx.init()) {  // cfunc.mod:86-129

            /* Validate PWL table. */

            for (i = 0; i < csize - 1; ++i) {
                if (ctx.param_real(kCntlArray, i) >= ctx.param_real(kCntlArray, i + 1))
                    break;
            }

            if (i < csize - 1 || csize != ctx.param_size(kDcArray)) {
                ctx.message_send("Badly-formed control table");
                ctx.static_var_inst(kLocdata).storage.reset();
                ctx.static_var(kLocdata).pvalue = nullptr;
                return;
            }

            /* Allocate PWL table. */

            std::shared_ptr<pwl[]> owned(new pwl[static_cast<std::size_t>(csize)]);
            table = owned.get();
            ctx.static_var_inst(kLocdata).storage = owned;
            ctx.static_var(kLocdata).pvalue = table;

            for (i = 0; i < csize; ++i) {
                table[i].ctl = ctx.param_real(kCntlArray, i);
                table[i].dc = ctx.param_real(kDcArray, i);
                if (table[i].dc <= 0) {
                    ctx.message_send(printf_text("Error: duty cycle %g is not positive, "
                                                 "value replaced by 0.01.",
                                                 table[i].dc));
                    table[i].dc = 0.01;
                } else if (table[i].dc >= 1) {
                    ctx.message_send(printf_text("Error: duty cycle %g is 1 or larger, "
                                                 "value replaced by 0.99.",
                                                 table[i].dc));
                    table[i].dc = 0.99;
                }
            }

            /* Allocate state data. */

            ctx.event_alloc(0, static_cast<int>(sizeof(state)));
            return;
        }

        table = static_cast<pwl*>(ctx.static_var(kLocdata).pvalue);  // cfunc.mod:131-134
        if (!table)
            return;
        state_ptr = ctx.event_get_ptr(0, 0);
        st = get_state(state_ptr);

        if (ctx.call_type() != CallType::EventDriven) {  // cfunc.mod:136-161
            if (ctx.time() == 0.0) {
                double phase;

                /* Set initial output and state data. */

                ctl = ctx.input(kCntlIn);
                ddc = get_dc(ctl, table, csize);

                phase = ctx.param_real(kInitPhase);
                phase /= 360.0;
                if (phase < 0.0)
                    phase += 1.0;

                /* When would a hypothetical previous transition have been? */

                st.last_time = delta * (1.0 - ddc - phase);
                if (st.last_time < 0.0) {
                    st.last = kOne;
                } else {
                    st.last = kZero;
                    st.last_time = -delta * phase;
                }
                set_state(state_ptr, st);
            }
            return;
        }

        /* Event call; either one requested previously or just before
         * a time-step is accepted.  (cfunc.mod:163-235)
         */

        if (ctx.time() == 0.0) {
            ctx.output_state(kOut) = state_from_int(st.last);
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }

        /* When is the next transition due? */

        ctl = ctx.input(kCntlIn);
        ddc = get_dc(ctl, table, csize);
        if (st.last)
            delta *= ddc;
        else
            delta *= (1.0 - ddc);
        when = st.last_time + delta;

        if (ctx.time() >= when) {
            // If the frequency rose rapidly, the transition has been missed.
            // Force a shorter time-step and schedule then.

            if (!ctx.analog_set_temp_bkpt(st.last_time + FACTOR2 * delta)) {
                ctx.output_changed(kOut) = false;
                return;
            }

            /* Requested breakpoint was in the fixed past, or otherwise ignored:
             * request it later.
             */

            if (when > ctx.t(1) && !ctx.analog_set_temp_bkpt((ctx.t(1) + when) / 2)) {
                ctx.output_changed(kOut) = false;
                return;
            }

            /* Force output immediately. */

            when = ctx.time();
        }

        if (ctx.time() >= st.last_time + FACTOR1 * delta) {
            /* TIME is reasonably close to transition time.  Request output. */

            st.last_time = when;
            st.last ^= kOne;
            set_state(state_ptr, st);
            ctx.output_state(kOut) = state_from_int(st.last);
            ctx.output_strength(kOut) = DigitalStrength::Strong;
            ctx.output_delay(kOut) = when - ctx.time();
            if (ctx.output_delay(kOut) < 0.0)
                ctx.output_delay(kOut) = 0.0;

            /* Request a call in the next half-cycle. delta is the value left
             * by the duty-cycle scaling above, as in cfunc.mod:218-224. */

            if (st.last)
                delta *= ddc;
            else
                delta *= (1.0 - ddc);
            ctx.event_queue(when + FACTOR2 * delta);
        } else {
            ctx.output_changed(kOut) = false;

            if (ctx.time() < st.last_time) {
                /* Output transition pending, nothing to do. */

                return;
            } else {
                /* Request a call nearer to transition time. */

                ctx.event_queue(st.last_time + FACTOR2 * delta);
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_pwm() { return std::make_unique<DPwm>(); }

}  // namespace neospice::event::models::digital
