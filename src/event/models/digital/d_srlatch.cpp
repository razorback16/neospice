// d_srlatch: translation of ngspice 47
// src/xspice/icm/digital/d_srlatch/cfunc.mod (cm_d_srlatch). Citations are
// cfunc.mod line numbers. Port and parameter indices are the positions in the
// model's ifspec.ifs (event/models/ifspec_tables.cpp). The model keeps its
// input, set, reset and output values in event state blocks (cm_event_alloc
// tags) and reads the previous timepoint with cm_event_get_ptr(tag, 1).
#include "event/model.hpp"
#include "event/models/digital/common.hpp"
#include "event/models/digital/factory.hpp"

#include <memory>

namespace neospice::event::models::digital {
namespace {

// Connections.
constexpr int kS = 0;       // s: d
constexpr int kR = 1;       // r: d
constexpr int kEnable = 2;  // enable: d
constexpr int kSet = 3;     // set: d, null allowed
constexpr int kReset = 4;   // reset: d, null allowed
constexpr int kOut = 5;     // out: d, null allowed
constexpr int kNout = 6;    // Nout: d, null allowed
// Parameters.
constexpr int kSrDelay = 0;
constexpr int kEnableDelay = 1;
constexpr int kSetDelay = 2;
constexpr int kResetDelay = 3;
constexpr int kIc = 4;
constexpr int kRiseDelay = 5;
constexpr int kFallDelay = 6;
constexpr int kSrLoad = 7;
constexpr int kEnableLoad = 8;
constexpr int kSetLoad = 9;
constexpr int kResetLoad = 10;

// cm_eval_sr_result (cfunc.mod:186-231): the output for the S and R inputs
// and the last output.
DigitalState eval_sr_result(DigitalState s_input, DigitalState r_input, DigitalState old_output) {
    DigitalState output = DigitalState::Zero;

    switch (s_input) {

    case DigitalState::Zero:
        switch (r_input) {
        case DigitalState::Zero:
            output = old_output;
            break;
        case DigitalState::One:
            output = DigitalState::Zero;
            break;
        case DigitalState::Unknown:
            output = DigitalState::Unknown;
            break;
        }
        break;

    case DigitalState::One:
        switch (r_input) {
        case DigitalState::Zero:
            output = DigitalState::One;
            break;
        case DigitalState::One:
            output = DigitalState::Unknown;
            break;
        case DigitalState::Unknown:
            output = DigitalState::Unknown;
            break;
        }
        break;

    case DigitalState::Unknown:
        output = DigitalState::Unknown;
        break;
    }

    return output;
}

class DSrlatch final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        DigitalState *s,           /* current s-input value    */
                     *s_old,       /* previous s-input value   */
                     *r,           /* current r-input value    */
                     *r_old,       /* previous r-input value   */
                     *enable,      /* current enable value    */
                     *enable_old,  /* previous enable value   */
                     *set,         /* current set value for srlatch    */
                     *set_old,     /* previous set value for srlatch   */
                     *reset,       /* current reset value for srlatch      */
                     *reset_old,   /* previous reset value for srlatch     */
                     *out,         /* current output for srlatch   */
                     *out_old,     /* previous output for srlatch  */
                     temp;         /* temp storage for state values    */

        /*** Setup required state variables ***/

        // cfunc.mod:312-341
        if (ctx.init()) { /* initial pass */

            /* allocate storage */
            // cfunc.mod:315
            ctx.event_alloc(0, sizeof(DigitalState));
            ctx.event_alloc(1, sizeof(DigitalState));
            ctx.event_alloc(2, sizeof(DigitalState));
            ctx.event_alloc(3, sizeof(DigitalState));
            ctx.event_alloc(4, sizeof(DigitalState));
            ctx.event_alloc(5, sizeof(DigitalState));

            /* declare load values */
            // cfunc.mod:323
            ctx.load(kS) = ctx.param_real(kSrLoad);
            ctx.load(kR) = ctx.param_real(kSrLoad);
            ctx.load(kEnable) = ctx.param_real(kEnableLoad);
            // cfunc.mod:326-328
            if (!ctx.port_null(kSet)) {
                ctx.load(kSet) = ctx.param_real(kSetLoad);
            }
            // cfunc.mod:329-331
            if (!ctx.port_null(kReset)) {
                ctx.load(kReset) = ctx.param_real(kResetLoad);
            }

            /* retrieve storage for the outputs */
            // cfunc.mod:334
            s = s_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            r = r_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            enable = enable_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            set = set_old = static_cast<DigitalState*>(ctx.event_get_ptr(3, 0));
            reset = reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(4, 0));
            out = out_old = static_cast<DigitalState*>(ctx.event_get_ptr(5, 0));
        } else { /* Retrieve previous values */

            /* retrieve storage for the outputs */
            // cfunc.mod:345
            s = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            s_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 1));
            r = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            r_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));
            enable = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            enable_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 1));
            set = static_cast<DigitalState*>(ctx.event_get_ptr(3, 0));
            set_old = static_cast<DigitalState*>(ctx.event_get_ptr(3, 1));
            reset = static_cast<DigitalState*>(ctx.event_get_ptr(4, 0));
            reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(4, 1));
            out = static_cast<DigitalState*>(ctx.event_get_ptr(5, 0));
            out_old = static_cast<DigitalState*>(ctx.event_get_ptr(5, 1));
        }

        /******* load current input values if set or reset
                 are not connected, set to zero... *******/
        // cfunc.mod:363
        *s = ctx.input_state(kS);
        *r = ctx.input_state(kR);
        *enable = ctx.input_state(kEnable);
        // cfunc.mod:366-368
        if (ctx.port_null(kSet)) {
            *set = *set_old = DigitalState::Zero;
        } else {
            *set = ctx.input_state(kSet);
        }
        // cfunc.mod:372-374
        if (ctx.port_null(kReset)) {
            *reset = *reset_old = DigitalState::Zero;
        } else {
            *reset = ctx.input_state(kReset);
        }

        /******* Determine analysis type and output appropriate values *******/

        // cfunc.mod:384-404
        if (0.0 == ctx.time()) { /****** DC analysis...output w/o delays ******/

            // cfunc.mod:386
            temp = state_from_int(ctx.param_int(kIc));

            /** Modify output if set or reset lines are active **/
            // cfunc.mod:389
            if ((*enable == DigitalState::One) && (*s == DigitalState::One) && (*r == DigitalState::Zero)) temp = DigitalState::One;
            if ((*enable == DigitalState::One) && (*s == DigitalState::Zero) && (*r == DigitalState::One)) temp = DigitalState::Zero;
            // cfunc.mod:391
            if ((*set == DigitalState::One) && (*reset == DigitalState::Zero)) temp = DigitalState::One;
            if ((*set == DigitalState::Zero) && (*reset == DigitalState::One)) temp = DigitalState::Zero;
            if ((*set == DigitalState::One) && (*reset == DigitalState::One)) temp = DigitalState::Unknown;

            // cfunc.mod:395
            *out = *out_old = temp;

            // cfunc.mod:397-399
            if (!ctx.port_null(kOut)) {
                ctx.output_state(kOut) = temp;
            }
            // cfunc.mod:400-403
            if (!ctx.port_null(kNout)) {
                toggle_bit(temp);
                ctx.output_state(kNout) = temp;
            }
        } else { /****** Transient Analysis ******/

            /***** Find input that has changed... *****/

            /**** Test set value for change ****/
            // cfunc.mod:412-534
            if (*set != *set_old) { /* either set or set release */
                switch (*set) {

                // cfunc.mod:415-464
                case DigitalState::One:
                    // cfunc.mod:416-439
                    if (DigitalState::One != *reset) {
                        // cfunc.mod:417-429
                        if (*out_old != DigitalState::One) { /* set will change output */
                            *out = DigitalState::One;  /* output goes to ONE */

                            if (!ctx.port_null(kOut)) {
                                ctx.output_state(kOut) = DigitalState::One;
                                ctx.output_delay(kOut) = ctx.param_real(kSetDelay);
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_state(kNout) = DigitalState::Zero;
                                ctx.output_delay(kNout) = ctx.param_real(kSetDelay);
                            }
                        } else {
                            *out = *out_old;     /* output already set */
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    } else {
                        // cfunc.mod:441-453
                        if (*out_old != DigitalState::Unknown) { /* set will change output */
                            *out = DigitalState::Unknown;  /* output goes to UNKNOWN */

                            if (!ctx.port_null(kOut)) {
                                ctx.output_state(kOut) = DigitalState::Unknown;
                                ctx.output_delay(kOut) = ctx.param_real(kSetDelay);
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_state(kNout) = DigitalState::Unknown;
                                ctx.output_delay(kNout) = ctx.param_real(kSetDelay);
                            }
                        } else {
                            *out = *out_old;     /* output already unknown */
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    }
                    break;

                // cfunc.mod:466-531
                case DigitalState::Zero:
                case DigitalState::Unknown:
                    // cfunc.mod:468-506
                    if (DigitalState::One != *reset) {
                        // cfunc.mod:469-495
                        if (DigitalState::One == *enable) {
                            /* active level...save & output current value */
                            // cfunc.mod:471
                            temp = eval_sr_result(*s, *r, *out_old);

                            // cfunc.mod:473-485
                            if (*out_old != temp) { /* enable will change output */
                                *out = temp;

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = temp;
                                    ctx.output_delay(kOut) = ctx.param_real(kSetDelay);
                                }

                                if (!ctx.port_null(kNout)) {
                                    toggle_bit(temp);
                                    ctx.output_state(kNout) = temp;
                                    ctx.output_delay(kNout) = ctx.param_real(kSetDelay);
                                }
                            } else {
                                *out = *out_old; /* output same as before */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        } else {
                            /* output remains at current value */
                            *out = *out_old;
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    } else {
                        // cfunc.mod:508-520
                        if (*out_old != DigitalState::Zero) { /* set will change output */
                            /* output returns to reset condition */
                            *out = DigitalState::Zero;
                            if (!ctx.port_null(kOut)) {
                                ctx.output_state(kOut) = DigitalState::Zero;
                                ctx.output_delay(kOut) = ctx.param_real(kSetDelay);
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_state(kNout) = DigitalState::One;
                                ctx.output_delay(kNout) = ctx.param_real(kSetDelay);
                            }
                        } else {
                            *out = *out_old;     /* output already reset */
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    }
                    break;
                }
            } else {

                /**** Test reset value for change ****/
                // cfunc.mod:538-659
                if (*reset != *reset_old) { /* either reset or reset release */
                    switch (*reset) {

                    // cfunc.mod:541-590
                    case DigitalState::One:
                        // cfunc.mod:542-565
                        if (DigitalState::One != *set) {
                            // cfunc.mod:543-555
                            if (*out_old != DigitalState::Zero) { /* reset will change output */
                                *out = DigitalState::Zero;  /* output goes to ZERO */

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = DigitalState::Zero;
                                    ctx.output_delay(kOut) = ctx.param_real(kResetDelay);
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_state(kNout) = DigitalState::One;
                                    ctx.output_delay(kNout) = ctx.param_real(kResetDelay);
                                }
                            } else {
                                *out = *out_old;     /* output already reset */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        } else {
                            // cfunc.mod:567-579
                            if (*out_old != DigitalState::Unknown) { /* reset will change output */
                                *out = DigitalState::Unknown;  /* output goes to UNKNOWN */

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = DigitalState::Unknown;
                                    ctx.output_delay(kOut) = ctx.param_real(kResetDelay);
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_state(kNout) = DigitalState::Unknown;
                                    ctx.output_delay(kNout) = ctx.param_real(kResetDelay);
                                }
                            } else {
                                *out = *out_old;     /* output already unknown */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        }
                        break;

                    // cfunc.mod:592-657
                    case DigitalState::Zero:
                    case DigitalState::Unknown:
                        // cfunc.mod:594-632
                        if (DigitalState::One != *set) {
                            // cfunc.mod:595-621
                            if (DigitalState::One == *enable) {
                                /* active level...save & output current value */
                                // cfunc.mod:597
                                temp = eval_sr_result(*s, *r, *out_old);

                                // cfunc.mod:599-611
                                if (*out_old != temp) { /* enable will change output */
                                    *out = temp;

                                    if (!ctx.port_null(kOut)) {
                                        ctx.output_state(kOut) = temp;
                                        ctx.output_delay(kOut) = ctx.param_real(kResetDelay);
                                    }

                                    if (!ctx.port_null(kNout)) {
                                        toggle_bit(temp);
                                        ctx.output_state(kNout) = temp;
                                        ctx.output_delay(kNout) = ctx.param_real(kResetDelay);
                                    }
                                } else {
                                    *out = *out_old; /* output same as before */
                                    if (!ctx.port_null(kOut)) {
                                        ctx.output_changed(kOut) = false;
                                    }
                                    if (!ctx.port_null(kNout)) {
                                        ctx.output_changed(kNout) = false;
                                    }
                                }
                            } else {
                                /* output remains at current value */
                                *out = *out_old;
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        } else {
                            // cfunc.mod:634-646
                            if (*out_old != DigitalState::One) { /* reset will change output */
                                /* output returns to set condition */
                                *out = DigitalState::One;
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = DigitalState::One;
                                    ctx.output_delay(kOut) = ctx.param_real(kResetDelay);
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_state(kNout) = DigitalState::Zero;
                                    ctx.output_delay(kNout) = ctx.param_real(kResetDelay);
                                }
                            } else {
                                *out = *out_old;     /* output already reset */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        }
                        break;
                    }
                } else {

                    /**** Test for enable change... ****/
                    // cfunc.mod:663
                    if ((*enable != *enable_old) && (*reset != DigitalState::One) &&
                        (*set != DigitalState::One)) { /* enable or enable release */
                        switch (*enable) {

                        // cfunc.mod:667-693
                        case DigitalState::One:
                            /* active edge...save & output current data value */
                            // cfunc.mod:669
                            temp = eval_sr_result(*s, *r, *out_old);

                            // cfunc.mod:671-683
                            if (*out_old != temp) { /* enable will change output */
                                *out = temp;

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = temp;
                                    ctx.output_delay(kOut) = ctx.param_real(kEnableDelay);
                                }

                                if (!ctx.port_null(kNout)) {
                                    toggle_bit(temp);
                                    ctx.output_state(kNout) = temp;
                                    ctx.output_delay(kNout) = ctx.param_real(kEnableDelay);
                                }
                            } else {
                                *out = *out_old; /* output same as before */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                            break;

                        // cfunc.mod:695-705
                        case DigitalState::Zero:
                        case DigitalState::Unknown:
                            /* inactive edge...return previous values */
                            *out = *out_old;
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                            break;
                        }
                    } else { /* test data value for change... */

                        // cfunc.mod:711
                        if (((*s != *s_old) || (*r != *r_old)) &&
                            (*reset != DigitalState::One) && (*set != DigitalState::One)) {
                            /* input values have changed...
                               test enable, and if active, update
                               the output...else return w/o change. */
                            // cfunc.mod:716-757
                            switch (*enable) {

                            // cfunc.mod:718-744
                            case DigitalState::One:
                                /* active level...save & output current data value */
                                // cfunc.mod:720
                                temp = eval_sr_result(*s, *r, *out_old);

                                // cfunc.mod:722-734
                                if (*out_old != temp) { /* enable will change output */
                                    *out = temp;

                                    if (!ctx.port_null(kOut)) {
                                        ctx.output_state(kOut) = temp;
                                        ctx.output_delay(kOut) = ctx.param_real(kSrDelay);
                                    }

                                    if (!ctx.port_null(kNout)) {
                                        toggle_bit(temp);
                                        ctx.output_state(kNout) = temp;
                                        ctx.output_delay(kNout) = ctx.param_real(kSrDelay);
                                    }
                                } else {
                                    *out = *out_old; /* output same as before */
                                    if (!ctx.port_null(kOut)) {
                                        ctx.output_changed(kOut) = false;
                                    }
                                    if (!ctx.port_null(kNout)) {
                                        ctx.output_changed(kNout) = false;
                                    }
                                }
                                break;

                            // cfunc.mod:746-756
                            case DigitalState::Zero:
                            case DigitalState::Unknown:
                                /* inactive level...return previous values */
                                *out = *out_old;
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                                break;
                            }
                        } else { /* nothing has changed!!! This shouldn't happen! */
                            *out = *out_old;
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    }
                }
            }

            /***** Add additional rise or fall delays, if appropriate *****/

            // cfunc.mod:774-819
            if (*out != *out_old) { /*** output value is changing ***/

                switch (to_int(*out)) {

                /** fall to zero value **/
                case 0:
                    if (!ctx.port_null(kOut)) {
                        ctx.output_delay(kOut) += ctx.param_real(kFallDelay);
                    }
                    if (!ctx.port_null(kNout)) {
                        ctx.output_delay(kNout) += ctx.param_real(kRiseDelay);
                    }
                    break;

                /** rise to one value **/
                case 1:
                    if (!ctx.port_null(kOut)) {
                        ctx.output_delay(kOut) += ctx.param_real(kRiseDelay);
                    }
                    if (!ctx.port_null(kNout)) {
                        ctx.output_delay(kNout) += ctx.param_real(kFallDelay);
                    }
                    break;

                /** unknown output **/
                default:
                    /* based on old value, add rise or fall delay */
                    if (0 == to_int(*out_old)) { /* add rising delay */
                        if (!ctx.port_null(kOut)) {
                            ctx.output_delay(kOut) += ctx.param_real(kRiseDelay);
                        }
                        if (!ctx.port_null(kNout)) {
                            ctx.output_delay(kNout) += ctx.param_real(kFallDelay);
                        }
                    } else { /* add falling delay */
                        if (!ctx.port_null(kOut)) {
                            ctx.output_delay(kOut) += ctx.param_real(kFallDelay);
                        }
                        if (!ctx.port_null(kNout)) {
                            ctx.output_delay(kNout) += ctx.param_real(kRiseDelay);
                        }
                    }
                    break;
                }
            }
        }

        /*** output strength values ***/
        // cfunc.mod:822
        if (!ctx.port_null(kOut)) {
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }
        if (!ctx.port_null(kNout)) {
            ctx.output_strength(kNout) = DigitalStrength::Strong;
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_srlatch() { return std::make_unique<DSrlatch>(); }

}  // namespace neospice::event::models::digital
