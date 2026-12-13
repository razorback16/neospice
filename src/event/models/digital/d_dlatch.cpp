// d_dlatch: translation of ngspice 47
// src/xspice/icm/digital/d_dlatch/cfunc.mod (cm_d_dlatch). Citations are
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
constexpr int kData = 0;    // data: d
constexpr int kEnable = 1;  // enable: d
constexpr int kSet = 2;     // set: d, null allowed
constexpr int kReset = 3;   // reset: d, null allowed
constexpr int kOut = 4;     // out: d, null allowed
constexpr int kNout = 5;    // Nout: d, null allowed
// Parameters.
constexpr int kDataDelay = 0;
constexpr int kEnableDelay = 1;
constexpr int kSetDelay = 2;
constexpr int kResetDelay = 3;
constexpr int kIc = 4;
constexpr int kRiseDelay = 5;
constexpr int kFallDelay = 6;
constexpr int kDataLoad = 7;
constexpr int kEnableLoad = 8;
constexpr int kSetLoad = 9;
constexpr int kResetLoad = 10;

class DDlatch final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        DigitalState *data,        /* current data value    */
                     *data_old,    /* previous data value   */
                     *enable,      /* current enable value    */
                     *enable_old,  /* previous enable value   */
                     *set,         /* current set value for dlatch    */
                     *set_old,     /* previous set value for dlatch   */
                     *reset,       /* current reset value for dlatch      */
                     *reset_old,   /* previous reset value for dlatch     */
                     *out,         /* current output for dlatch   */
                     *out_old,     /* previous output for dlatch  */
                     temp;         /* temp storage for state values    */

        /*** Setup required state variables ***/

        // cfunc.mod:222-248
        if (ctx.init()) { /* initial pass */

            /* allocate storage */
            // cfunc.mod:225
            ctx.event_alloc(0, sizeof(DigitalState));
            ctx.event_alloc(1, sizeof(DigitalState));
            ctx.event_alloc(2, sizeof(DigitalState));
            ctx.event_alloc(3, sizeof(DigitalState));
            ctx.event_alloc(4, sizeof(DigitalState));

            /* declare load values */
            // cfunc.mod:232
            ctx.load(kData) = ctx.param_real(kDataLoad);
            ctx.load(kEnable) = ctx.param_real(kEnableLoad);
            // cfunc.mod:234-236
            if (!ctx.port_null(kSet)) {
                ctx.load(kSet) = ctx.param_real(kSetLoad);
            }
            // cfunc.mod:237-239
            if (!ctx.port_null(kReset)) {
                ctx.load(kReset) = ctx.param_real(kResetLoad);
            }

            /* retrieve storage for the outputs */
            // cfunc.mod:242
            data = data_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            enable = enable_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            set = set_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            reset = reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(3, 0));
            out = out_old = static_cast<DigitalState*>(ctx.event_get_ptr(4, 0));
        } else { /* Retrieve previous values */

            /* retrieve storage for the outputs */
            // cfunc.mod:252
            data = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            data_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 1));
            enable = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            enable_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));
            set = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            set_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 1));
            reset = static_cast<DigitalState*>(ctx.event_get_ptr(3, 0));
            reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(3, 1));
            out = static_cast<DigitalState*>(ctx.event_get_ptr(4, 0));
            out_old = static_cast<DigitalState*>(ctx.event_get_ptr(4, 1));
        }

        /******* load current input values if set or reset
                 are not connected, set to zero... *******/
        // cfunc.mod:268
        *data = ctx.input_state(kData);
        *enable = ctx.input_state(kEnable);
        // cfunc.mod:270-272
        if (ctx.port_null(kSet)) {
            *set = *set_old = DigitalState::Zero;
        } else {
            *set = ctx.input_state(kSet);
        }
        // cfunc.mod:276-278
        if (ctx.port_null(kReset)) {
            *reset = *reset_old = DigitalState::Zero;
        } else {
            *reset = ctx.input_state(kReset);
        }

        /******* Determine analysis type and output appropriate values *******/

        // cfunc.mod:289-309
        if (0.0 == ctx.time()) { /****** DC analysis...output w/o delays ******/

            // cfunc.mod:291
            temp = state_from_int(ctx.param_int(kIc));

            /** Modify output if set or reset lines are active **/
            // cfunc.mod:294
            if (*enable == DigitalState::One) temp = *data;
            // cfunc.mod:295
            if ((*set == DigitalState::One) && (*reset == DigitalState::Zero)) temp = DigitalState::One;
            if ((*set == DigitalState::Zero) && (*reset == DigitalState::One)) temp = DigitalState::Zero;
            if ((*set == DigitalState::One) && (*reset == DigitalState::One)) temp = DigitalState::Unknown;

            // cfunc.mod:299
            *out = *out_old = temp;

            // cfunc.mod:302-304
            if (!ctx.port_null(kOut)) {
                ctx.output_state(kOut) = temp;
            }
            // cfunc.mod:305-308
            if (!ctx.port_null(kNout)) {
                toggle_bit(temp);
                ctx.output_state(kNout) = temp;
            }
        } else { /****** Transient Analysis ******/

            /***** Find input that has changed... *****/

            /**** Test set value for change ****/
            // cfunc.mod:317-441
            if (*set != *set_old) { /* either set or set release */
                switch (*set) {

                // cfunc.mod:320-369
                case DigitalState::One:
                    // cfunc.mod:321-344
                    if (DigitalState::One != *reset) {
                        // cfunc.mod:322-334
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
                        // cfunc.mod:346-358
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

                // cfunc.mod:372-439
                case DigitalState::Zero:
                case DigitalState::Unknown:
                    // cfunc.mod:374-415
                    if (DigitalState::One != *reset) {
                        // cfunc.mod:375-404
                        if (DigitalState::One == *enable) {
                            /* active level...save & output current data value */
                            // cfunc.mod:377
                            temp = *data;

                            // cfunc.mod:379-394
                            if (*out_old != temp) { /* enable will change output */
                                *out = temp;

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = temp;
                                    ctx.output_delay(kOut) = ctx.param_real(kSetDelay);
                                }

                                toggle_bit(temp);

                                if (!ctx.port_null(kNout)) {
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
                        // cfunc.mod:417-428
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
                // cfunc.mod:445-570
                if (*reset != *reset_old) { /* either reset or reset release */
                    switch (*reset) {

                    // cfunc.mod:448-497
                    case DigitalState::One:
                        // cfunc.mod:449-472
                        if (DigitalState::One != *set) {
                            // cfunc.mod:450-462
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
                            // cfunc.mod:474-486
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

                    // cfunc.mod:500-568
                    case DigitalState::Zero:
                    case DigitalState::Unknown:
                        // cfunc.mod:502-543
                        if (DigitalState::One != *set) {
                            // cfunc.mod:503-532
                            if (DigitalState::One == *enable) {
                                /* active level...save & output current data value */
                                // cfunc.mod:505
                                temp = *data;

                                // cfunc.mod:507-522
                                if (*out_old != temp) { /* enable will change output */
                                    *out = temp;

                                    if (!ctx.port_null(kOut)) {
                                        ctx.output_state(kOut) = temp;
                                        ctx.output_delay(kOut) = ctx.param_real(kResetDelay);
                                    }

                                    toggle_bit(temp);

                                    if (!ctx.port_null(kNout)) {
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
                            // cfunc.mod:545-557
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
                    // cfunc.mod:574
                    if ((*enable != *enable_old) && (*reset != DigitalState::One) &&
                        (*set != DigitalState::One)) { /* enable or enable release */
                        switch (*enable) {

                        // cfunc.mod:578-607
                        case DigitalState::One:
                            /* active edge...save & output current data value */
                            // cfunc.mod:580
                            temp = *data;

                            // cfunc.mod:582-597
                            if (*out_old != temp) { /* enable will change output */
                                *out = temp;

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = temp;
                                    ctx.output_delay(kOut) = ctx.param_real(kEnableDelay);
                                }

                                toggle_bit(temp);

                                if (!ctx.port_null(kNout)) {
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

                        // cfunc.mod:609-619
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

                        // cfunc.mod:625
                        if ((*data != *data_old) && (*reset != DigitalState::One) &&
                            (*set != DigitalState::One)) {
                            /* data value has changed...
                               test enable, and if active, update
                               the output...else return w/o change. */
                            // cfunc.mod:630-671
                            switch (*enable) {

                            // cfunc.mod:632-658
                            case DigitalState::One:
                                /* active level...save & output current data value */
                                // cfunc.mod:634
                                temp = *data;

                                // cfunc.mod:636-648
                                if (*out_old != temp) { /* enable will change output */
                                    *out = temp;

                                    if (!ctx.port_null(kOut)) {
                                        ctx.output_state(kOut) = temp;
                                        ctx.output_delay(kOut) = ctx.param_real(kDataDelay);
                                    }

                                    if (!ctx.port_null(kNout)) {
                                        toggle_bit(temp);
                                        ctx.output_state(kNout) = temp;
                                        ctx.output_delay(kNout) = ctx.param_real(kDataDelay);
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

                            // cfunc.mod:660-670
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

            // cfunc.mod:688-733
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
        // cfunc.mod:736
        if (!ctx.port_null(kOut)) {
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }
        if (!ctx.port_null(kNout)) {
            ctx.output_strength(kNout) = DigitalStrength::Strong;
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_dlatch() { return std::make_unique<DDlatch>(); }

}  // namespace neospice::event::models::digital
