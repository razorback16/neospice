// Translated from ngspice 47 src/xspice/icm/digital/d_osc/cfunc.mod
// (cm_d_osc, get_period, cm_d_osc_callback) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE); the cfunc.mod
// is the redesign for ngspice bug #629.
//
// Hybrid: analog input `cntl_in`, digital output `out`. The model has no
// analog state (no cm_analog_alloc) and no analog output. Its non-EVENT call
// at TIME == 0 sets the initial output state from the phase and duty cycle
// (cfunc.mod:122-147); every other non-EVENT call returns. The EVENT branch
// reads INPUT(cntl_in), the event state and the parameters only, never the
// analog state, so the event transient may rotate the state vectors at
// accept (kEventReadsAnalogState = false).
//
// The PWL table that the C code mallocs into STATIC_VAR(locdata) lives in
// the instance's static-variable storage (MifInstVarData::storage), so it is
// freed with the instance; that replaces cm_d_osc_callback (cfunc.mod:21-30),
// whose only work is the MIF_CB_DESTROY free.
#include "event/model.hpp"
#include "event/models/digital/common.hpp"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

namespace neospice::event::models::digital {

namespace {

// The EVENT branch reads no analog state (see the file header). The model
// allocates no analog state (analog_state_layout is empty), which is what
// EventModel reports for the event transient's rotation check.
[[maybe_unused]] constexpr bool kEventReadsAnalogState = false;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kCntlIn = 0;
constexpr int kOut = 1;
constexpr int kCntlArray = 0;
constexpr int kFreqArray = 1;
constexpr int kDutyCycle = 2;
constexpr int kInitPhase = 3;
constexpr int kLocdata = 0;

constexpr int kZero = 0;
constexpr int kOne = 1;

// Controls for timing of next scheduled call (cfunc.mod:10-11).
constexpr double FACTOR1 = 0.75;
constexpr double FACTOR2 = 0.8;

/* PWL table entry. (cfunc.mod:15-17) */
struct pwl {
    double ctl, freq;
};

/* The state data. (cfunc.mod:60-63) Same layout as the C struct: a double,
 * then a 4-byte Digital_State_t, padded to 16 bytes. */
struct state {
    double last_time;  // Time of last output change.
    int last;          // Last value output.
};

// The event state block is read and written by value, so its byte storage
// is never accessed through another type.
state get_state(const void* p) {
    state s;
    std::memcpy(&s, p, sizeof s);
    return s;
}
void set_state(void* p, const state& s) { std::memcpy(p, &s, sizeof s); }

/* Get the current period. get_period (cfunc.mod:34-56) */
double get_period(double ctl, const pwl* table, int csize) {
    double f;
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
    f = table[i].freq +
        (ctl - table[i].ctl) * ((table[i + 1].freq - table[i].freq) /
                                (table[i + 1].ctl - table[i].ctl));
    return 1.0 / f;
}

// cm_message_printf (icm/dlmain.c:555-590) of the one format the model
// uses: vsnprintf into a buffer, then cm_message_send.
std::string printf_text(const char* fmt, double v) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, fmt, v);
    return buf;
}

class DOsc final : public EventModel {
public:
    // cm_d_osc (cfunc.mod:67-225)
    void call(CallContext& ctx) const override {
        pwl* table;
        void* state_ptr;
        state st;
        double ctl, period, delta, when;
        int csize, i;

        csize = ctx.param_size(kCntlArray);

        if (ctx.init()) {  // cfunc.mod:76-115
            /* CALLBACK = cm_d_osc_callback: the table is freed with the
             * instance (file header). */

            /* Validate PWL table. */

            for (i = 0; i < csize - 1; ++i) {
                if (ctx.param_real(kCntlArray, i) >= ctx.param_real(kCntlArray, i + 1))
                    break;
            }

            if (i < csize - 1 || csize != ctx.param_size(kFreqArray)) {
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
                table[i].freq = ctx.param_real(kFreqArray, i);
                if (table[i].freq <= 0) {
                    ctx.message_send(printf_text("Error: frequency %g is not positive, "
                                                 "value replaced by 1e-16.",
                                                 table[i].freq));
                    table[i].freq = 1.0e-16;
                }
            }

            /* Allocate state data. */

            ctx.event_alloc(0, static_cast<int>(sizeof(state)));
            return;
        }

        table = static_cast<pwl*>(ctx.static_var(kLocdata).pvalue);  // cfunc.mod:117-120
        if (!table)
            return;
        state_ptr = ctx.event_get_ptr(0, 0);
        st = get_state(state_ptr);

        if (ctx.call_type() != CallType::EventDriven) {  // cfunc.mod:122-147
            if (ctx.time() == 0.0) {
                double phase;

                /* Set initial output and state data. */

                ctl = ctx.input(kCntlIn);
                period = get_period(ctl, table, csize);

                phase = ctx.param_real(kInitPhase);
                phase /= 360.0;
                if (phase < 0.0)
                    phase += 1.0;

                /* When would a hypothetical previous transition have been? */

                st.last_time = period * (1.0 - ctx.param_real(kDutyCycle) - phase);
                if (st.last_time < 0.0) {
                    st.last = kOne;
                } else {
                    st.last = kZero;
                    st.last_time = -period * phase;
                }
                set_state(state_ptr, st);
            }
            return;
        }

        /* Event call; either one requested previously or just before
         * a time-step is accepted.  (cfunc.mod:149-224)
         */

        if (ctx.time() == 0.0) {
            ctx.output_state(kOut) = state_from_int(st.last);
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }

        /* When is the next transition due? */

        ctl = ctx.input(kCntlIn);
        period = get_period(ctl, table, csize);
        if (st.last)
            delta = period * ctx.param_real(kDutyCycle);
        else
            delta = period * (1.0 - ctx.param_real(kDutyCycle));
        when = st.last_time + delta;

        if (ctx.time() >= when) {
            /* If the frequency rose rapidly, the transition has been missed.
             * Force a shorter time-step and schedule then.
             * Also some choices of phase and duty cycle may be rounded
             * to produce an expected transition before time zero.
             */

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

            /* Request a call in the next half-cycle. */

            if (st.last)
                delta = period * ctx.param_real(kDutyCycle);
            else
                delta = period * (1.0 - ctx.param_real(kDutyCycle));
            ctx.event_queue(st.last_time + FACTOR2 * delta);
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

std::unique_ptr<EventModel> make_d_osc() { return std::make_unique<DOsc>(); }

}  // namespace neospice::event::models::digital
