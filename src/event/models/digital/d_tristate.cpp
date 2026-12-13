// d_tristate: translation of ngspice 47
// src/xspice/icm/digital/d_tristate/cfunc.mod (cm_d_tristate). Citations are
// cfunc.mod line numbers. Port, parameter and static-variable indices are the
// positions in the model's ifspec.ifs (event/models/ifspec_tables.cpp).
#include "event/model.hpp"
#include "event/models/digital/common.hpp"
#include "event/models/digital/factory.hpp"

#include <memory>

namespace neospice::event::models::digital {
namespace {

// Connections.
constexpr int kIn = 0;      // in: d
constexpr int kEnable = 1;  // enable: d
constexpr int kOut = 2;     // out: d
// Parameters.
constexpr int kDelay = 0;
constexpr int kInputLoad = 1;
constexpr int kEnableLoad = 2;
constexpr int kInertialDelay = 3;
constexpr int kFamily = 4;
// Static variables.
constexpr int kIsInertial = 0;  // boolean

class DTristate final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        // cfunc.mod:117-120
        DigitalState val;
        DigitalStrength str;
        Digital* out;
        IData* idp;

        // cfunc.mod:122
        if (ctx.init()) { /* initial pass */
            /* allocate storage for the outputs */

            // cfunc.mod:125
            ctx.event_alloc(0, sizeof(Digital));

            /* Inertial delay? */

            // cfunc.mod:129-131
            ctx.static_var(kIsInertial).bvalue = ctx.is_inertial(
                ctx.param_null(kInertialDelay)
                    ? InertialParam::NotSet
                    : static_cast<InertialParam>(ctx.param_bool(kInertialDelay) ? 1 : 0));
            // cfunc.mod:132-140
            if (ctx.static_var(kIsInertial).bvalue) {
                /* Allocate storage for event times. A little rude,
                 * as strength values will be stored in idp[1].prev.
                 */

                ctx.event_alloc(1, 2 * sizeof(IData));
                idp = static_cast<IData*>(ctx.event_get_ptr(1, 0));
                idp[1].when = idp[0].when = -1.0;
            }

            // cfunc.mod:142-143
            out = static_cast<Digital*>(ctx.event_get_ptr(0, 0));
            out->state = state_from_int(to_int(DigitalState::Unknown) + 1);  // Force initial output.

            /* define input loading... */
            // cfunc.mod:146-148
            ctx.load(kIn) = ctx.param_real(kInputLoad);
            ctx.load(kEnable) = ctx.param_real(kEnableLoad);
            ctx.output_delay(kOut) = ctx.param_real(kDelay);  // Never changes, unless inertial.
        } else {
            // cfunc.mod:149-151
            out = static_cast<Digital*>(ctx.event_get_ptr(0, 0));
        }

        /* Retrieve input values. */

        // cfunc.mod:155-166
        val = ctx.input_state(kIn);
        switch (ctx.input_state(kEnable)) {
        case DigitalState::Zero:
            str = DigitalStrength::HiImpedance;
            break;
        case DigitalState::One:
            str = DigitalStrength::Strong;
            break;
        default:
            str = DigitalStrength::Undetermined;
            break;
        }

        /*** Check for change and output appropriate values ***/

        // cfunc.mod:170-171
        if (val == out->state && str == out->strength) { /* output not changing */
            ctx.output_changed(kOut) = false;
        } else {
            // cfunc.mod:173
            if (ctx.static_var(kIsInertial).bvalue && ctx.analysis() == Analysis::Tran) {
                /* Each channel (State, Strength) of the output has three values,
                 * that set by the input, the current node value and its value
                 * following a pending change. The channel is in one of
                 * five states:
                 *  Idle - no new value and no pending output;
                 *  Normal - there is a new value with no pending output;
                 *  Same - no new value, there is pending output;
                 *  Revert - new value same as current, conflicting pending output;
                 *  Both - new value differs from both current and pending.
                 */

                // cfunc.mod:185-191
                enum { Idle, Normal, Same, Revert, Both } d_ctl, s_ctl, ctl1, ctl2;
                double first_time, second_time; /* Scheduled changes */
                double delay_1;                 /* Delay to first output. */
                double cancel_delay;            /* Delay to canclling. */
                int d_first;
                Digital reversion, restoration;

                // cfunc.mod:193
                idp = static_cast<IData*>(ctx.event_get_ptr(1, 0));

                /* Combine two independent streams (state and strength) into
                 * a sequence of output events.  Earlier changes cancel later ones
                 * that may need to be restored.
                 */

                /* Identify earlier change. */

                // cfunc.mod:202-210
                if (idp[0].when <= idp[1].when) {
                    first_time = idp[0].when;
                    second_time = idp[1].when;
                    d_first = 1;
                } else {
                    first_time = idp[1].when;
                    second_time = idp[0].when;
                    d_first = 0;
                }

                /* What happens to state? */

                // cfunc.mod:214-234
                ctx.output_delay(kOut) = ctx.param_real(kDelay);
                if (idp[0].when <= ctx.time()) {
                    if (val == out->state) {
                        d_ctl = Idle; /* Output is stable and no change. */
                        idp[0].prev = val;
                    } else {
                        d_ctl = Normal; /* Output was stable, changing now. */
                        idp[0].prev = out->state;
                        idp[0].when = ctx.time() + ctx.output_delay(kOut);
                    }
                } else {
                    if (val == out->state) {
                        d_ctl = Same; /* Output pending, no change. */
                    } else if (val == idp[0].prev) {
                        d_ctl = Revert; /* Returning to previous state. */
                        idp[0].when = -1.0;
                    } else {
                        d_ctl = Both; /* Output pending, now changing. */
                        idp[0].when = ctx.time() + ctx.output_delay(kOut);
                    }
                }

                /* Strength? */

                // cfunc.mod:238-259
                if (idp[1].when <= ctx.time()) {
                    if (str == out->strength) {
                        s_ctl = Idle;
                        // quietly rude
                        idp[1].prev = state_from_int(static_cast<int>(str));
                    } else {
                        s_ctl = Normal;
                        // quietly rude
                        idp[1].prev = state_from_int(static_cast<int>(out->strength));
                        idp[1].when = ctx.time() + ctx.output_delay(kOut);
                    }
                } else {
                    if (str == out->strength) {
                        s_ctl = Same;
                    } else if (str == static_cast<DigitalStrength>(to_int(idp[1].prev))) {
                        s_ctl = Revert;
                        idp[1].when = -1.0;
                    } else {
                        s_ctl = Both;
                        idp[1].when = ctx.time() + ctx.output_delay(kOut);
                    }
                }

                // cfunc.mod:261-267
                if (d_first) {
                    ctl1 = d_ctl;
                    ctl2 = s_ctl;
                } else {
                    ctl1 = s_ctl;
                    ctl2 = d_ctl;
                }
                // cfunc.mod:268-277 is `#if DEBUG` (DEBUG is not defined).
                // cfunc.mod:278-452
                switch (ctl1) {
                case Idle:
                    switch (ctl2) {
                    default:
                        break;
                    case Revert:
                        /* Normal output is used to revert. */

                        delay_1 = (second_time - ctx.time()) / 2.0;
                    direct_revert:
                        if (d_first) {
                            str = static_cast<DigitalStrength>(to_int(idp[1].prev));
                        } else {
                            val = idp[0].prev;
                        }
                        ctx.output_delay(kOut) = delay_1;
                        break;

                    case Both:
                        /* Push out reversion before normal output. */

                        cancel_delay = (second_time - ctx.time()) / 2.0;
                    push_revert:
                        if (d_first) {
                            reversion.state = out->state;
                            reversion.strength = static_cast<DigitalStrength>(to_int(idp[1].prev));
                        } else {
                            reversion.state = idp[0].prev;
                            reversion.strength = out->strength;
                        }
                        ctx.schedule_output(2, 0, cancel_delay, reversion);
                        break;
                    }
                    break;
                case Normal:
                    switch (ctl2) {
                    default:
                        break;
                    case Revert:
                        /* Push out reversion before normal output. */

                        if (d_first) {
                            reversion.state = out->state;
                            reversion.strength = static_cast<DigitalStrength>(to_int(idp[1].prev));
                            str = reversion.strength;
                        } else {
                            reversion.state = idp[0].prev;
                            val = reversion.state;
                            reversion.strength = out->strength;
                        }
                        cancel_delay = (second_time - ctx.time()) / 2.0;
                        ctx.schedule_output(2, 0, cancel_delay, reversion);
                        break;
                    case Both:
                        /* Push out reversion before normal output. */

                        cancel_delay = (second_time - ctx.time()) / 2.0;
                        goto push_revert;
                        break;
                    }
                    break;
                case Same:
                    switch (ctl2) {
                    default:
                        break;
                    case Revert:
                        /* Normal output is used to revert. */

                        delay_1 = (first_time + second_time) / 2.0 - ctx.time();
                        goto direct_revert;
                        break;
                    case Both:
                        /* Push out reversion before normal output. */

                        cancel_delay = (first_time + second_time) / 2.0 - ctx.time();
                        goto push_revert;
                        break;
                    }
                    break;
                case Revert:
                    switch (ctl2) {
                    default:
                        /* Ordinary reversion. */

                        delay_1 = (first_time - ctx.time()) / 2.0;
                        d_first = !d_first;
                        goto direct_revert;
                        break;

                    case Normal:
                        /* Push out state reversion before normal output. */

                        cancel_delay = (first_time - ctx.time()) / 2.0;
                        d_first = !d_first;
                        goto push_revert;
                        break;

                    case Same:
                        /* Set normal output time to restore scheduled output
                         * and push out reversion.
                         */

                        reversion.state = idp[0].prev;
                        reversion.strength = static_cast<DigitalStrength>(to_int(idp[1].prev));
                        cancel_delay = (first_time - ctx.time()) / 2.0;
                        ctx.schedule_output(2, 0, cancel_delay, reversion);
                        ctx.output_delay(kOut) = second_time - ctx.time();
                        break;

                    case Revert:
                        /* Revert both together. */

                        val = idp[0].prev;
                        str = static_cast<DigitalStrength>(to_int(idp[1].prev));
                        ctx.output_delay(kOut) = (first_time - ctx.time()) / 2.0;
                        break;

                    case Both:
                        /* Double revert with normal output. */

                        reversion.state = idp[0].prev;
                        reversion.strength = static_cast<DigitalStrength>(to_int(idp[1].prev));
                        cancel_delay = (first_time - ctx.time()) / 2.0;
                        ctx.schedule_output(2, 0, cancel_delay, reversion);

                        if (d_first) {
                            val = reversion.state;
                        } else {
                            str = reversion.strength;
                        }
                        break;
                    }
                    break;

                case Both:
                    switch (ctl2) {
                    default:
                        /* Push out state reversion before normal output. */

                        cancel_delay = (first_time - ctx.time()) / 2.0;
                        d_first = !d_first;
                        goto push_revert;
                        break;

                    case Same:
                        /* Push out reversion, then restore scheduled change,
                         * then normal output.
                         */

                        reversion.state = idp[0].prev;
                        reversion.strength = static_cast<DigitalStrength>(to_int(idp[1].prev));
                        cancel_delay = (first_time - ctx.time()) / 2.0;
                        ctx.schedule_output(2, 0, cancel_delay, reversion);

                        if (d_first) {
                            restoration.state = reversion.state;
                            restoration.strength = out->strength;
                        } else {
                            restoration.state = out->state;
                            restoration.strength = reversion.strength;
                        }
                        ctx.schedule_output(2, 0, second_time - ctx.time(), restoration);
                        break;

                    case Revert:
                    case Both:
                        /* Push out double reversion, then normal output. */

                        reversion.state = idp[0].prev;
                        reversion.strength = static_cast<DigitalStrength>(to_int(idp[1].prev));
                        cancel_delay = (first_time - ctx.time()) / 2.0;
                        ctx.schedule_output(2, 0, cancel_delay, reversion);
                        break;
                    }
                }
            }
            // cfunc.mod:454-456
            out->state = val;
            out->strength = str;
            ctx.output_digital(kOut) = *out;
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_tristate() { return std::make_unique<DTristate>(); }

}  // namespace neospice::event::models::digital
