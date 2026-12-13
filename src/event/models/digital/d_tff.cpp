// d_tff: translation of ngspice 47
// src/xspice/icm/digital/d_tff/cfunc.mod (cm_d_tff). Citations are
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
constexpr int kT = 0;      // t: d
constexpr int kClk = 1;    // clk: d
constexpr int kSet = 2;    // set: d, null allowed
constexpr int kReset = 3;  // reset: d, null allowed
constexpr int kOut = 4;    // out: d, null allowed
constexpr int kNout = 5;   // Nout: d, null allowed
// Parameters.
constexpr int kClkDelay = 0;
constexpr int kSetDelay = 1;
constexpr int kResetDelay = 2;
constexpr int kIc = 3;
constexpr int kRiseDelay = 4;
constexpr int kFallDelay = 5;
constexpr int kTLoad = 6;
constexpr int kClkLoad = 7;
constexpr int kSetLoad = 8;
constexpr int kResetLoad = 9;

class DTff final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        // Previous and current values.
        DigitalState *clk,        /* current clk value    */
                     *clk_old,    /* previous clk value   */
                     *set,        /* current set value for dff    */
                     *set_old,    /* previous set value for dff   */
                     *reset,      /* current reset value for dff      */
                     *reset_old,  /* previous reset value for dff     */
                     *out,        /* current output for dff   */
                     *out_old,    /* previous output for dff  */
                     temp;        /* temp storage for state values    */
        DigitalState toggle_input; /* current toggle input value    */

        /*** Setup required state variables ***/

        // cfunc.mod:234-258
        if (ctx.init()) { /* initial pass */

            /* allocate storage */
            // cfunc.mod:237
            ctx.event_alloc(0, sizeof(DigitalState));
            ctx.event_alloc(1, sizeof(DigitalState));
            ctx.event_alloc(2, sizeof(DigitalState));
            ctx.event_alloc(3, sizeof(DigitalState));

            /* declare load values */
            // cfunc.mod:243
            ctx.load(kT) = ctx.param_real(kTLoad);
            ctx.load(kClk) = ctx.param_real(kClkLoad);
            // cfunc.mod:245-247
            if (!ctx.port_null(kSet)) {
                ctx.load(kSet) = ctx.param_real(kSetLoad);
            }
            // cfunc.mod:248-250
            if (!ctx.port_null(kReset)) {
                ctx.load(kReset) = ctx.param_real(kResetLoad);
            }

            /* retrieve storage for the outputs */
            // cfunc.mod:253
            clk = clk_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            set = set_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            reset = reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            out = out_old = static_cast<DigitalState*>(ctx.event_get_ptr(3, 0));
        } else { /* Retrieve previous values */

            /* retrieve storage for the outputs */
            // cfunc.mod:262
            clk = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            clk_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 1));

            set = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            set_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));

            reset = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 1));

            out = static_cast<DigitalState*>(ctx.event_get_ptr(3, 0));
            out_old = static_cast<DigitalState*>(ctx.event_get_ptr(3, 1));
        }

        /******** load current input values if set or reset
                  are not connected, set to zero... ********/
        // cfunc.mod:276
        *clk = ctx.input_state(kClk);
        // cfunc.mod:277-282
        if (ctx.port_null(kSet)) {
            *set = *set_old = DigitalState::Zero;
        } else {
            *set = ctx.input_state(kSet);
        }
        // cfunc.mod:283-288
        if (ctx.port_null(kReset)) {
            *reset = *reset_old = DigitalState::Zero;
        } else {
            *reset = ctx.input_state(kReset);
        }

        /******* Determine analysis type and output appropriate values *******/

        // cfunc.mod:297-318
        if (0.0 == ctx.time()) { /****** Initial conditions...output w/o delays ******/

            // cfunc.mod:299
            temp = state_from_int(ctx.param_int(kIc));

            /** Modify output if set or reset lines are active **/
            // cfunc.mod:302
            if ((*set == DigitalState::One) && (*reset == DigitalState::Zero)) temp = DigitalState::One;
            if ((*set == DigitalState::Zero) && (*reset == DigitalState::One)) temp = DigitalState::Zero;
            if ((*set == DigitalState::One) && (*reset == DigitalState::One)) temp = DigitalState::Unknown;

            // cfunc.mod:306
            *out = *out_old = temp;

            // cfunc.mod:309-311
            if (!ctx.port_null(kOut)) {
                ctx.output_state(kOut) = temp;
            }

            // cfunc.mod:313
            toggle_bit(temp);

            // cfunc.mod:315-317
            if (!ctx.port_null(kNout)) {
                ctx.output_state(kNout) = temp;
            }
        } else { /****** Transient Analysis ******/

            /***** Find input that has changed... *****/

            /**** Test set value for change ****/
            // cfunc.mod:326-442
            if (*set != *set_old) { /* either set or set release */
                switch (*set) {

                // cfunc.mod:329-378
                case DigitalState::One:
                    // cfunc.mod:330-353
                    if (DigitalState::One != *reset) {
                        // cfunc.mod:331-343
                        if (*out_old != DigitalState::One) { /* set will change output */
                            /* output goes to ONE */
                            *out = DigitalState::One;

                            if (!ctx.port_null(kOut)) {
                                ctx.output_state(kOut) = DigitalState::One;
                                ctx.output_delay(kOut) = ctx.param_real(kSetDelay);
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_state(kNout) = DigitalState::Zero;
                                ctx.output_delay(kNout) = ctx.param_real(kSetDelay);
                            }
                        } else {
                            *out = *out_old; /* output already set */
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    } else {
                        // cfunc.mod:355-367
                        if (*out_old != DigitalState::Unknown) { /* set will change output */
                            /* output goes to UNKNOWN */
                            *out = DigitalState::Unknown;

                            if (!ctx.port_null(kOut)) {
                                ctx.output_state(kOut) = DigitalState::Unknown;
                                ctx.output_delay(kOut) = ctx.param_real(kSetDelay);
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_state(kNout) = DigitalState::Unknown;
                                ctx.output_delay(kNout) = ctx.param_real(kSetDelay);
                            }
                        } else {
                            *out = *out_old; /* output already unknown */
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    }
                    break;

                // cfunc.mod:380-415
                case DigitalState::Zero:
                    // cfunc.mod:381-390
                    if (DigitalState::One != *reset) {
                        /* output remains at current value */
                        *out = *out_old;
                        if (!ctx.port_null(kOut)) {
                            ctx.output_changed(kOut) = false;
                        }
                        if (!ctx.port_null(kNout)) {
                            ctx.output_changed(kNout) = false;
                        }
                    } else {
                        // cfunc.mod:392-404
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
                            *out = *out_old; /* output already reset */
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                    }
                    break;

                // cfunc.mod:417-440
                case DigitalState::Unknown:
                    // cfunc.mod:418-430
                    if (DigitalState::One == *reset) {
                        /* output goes to ZERO */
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
                        *out = *out_old; /* output already unknown */
                        if (!ctx.port_null(kOut)) {
                            ctx.output_changed(kOut) = false;
                        }
                        if (!ctx.port_null(kNout)) {
                            ctx.output_changed(kNout) = false;
                        }
                    }
                    break;
                }
            } else {

                /**** Test reset value for change ****/
                // cfunc.mod:446-562
                if (*reset != *reset_old) { /* either reset or reset release */
                    switch (*reset) {

                    // cfunc.mod:449-498
                    case DigitalState::One:
                        // cfunc.mod:450-473
                        if (DigitalState::One != *set) {
                            // cfunc.mod:451-463
                            if (*out_old != DigitalState::Zero) { /* reset will change output */
                                /* output goes to ZERO */
                                *out = DigitalState::Zero;

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = DigitalState::Zero;
                                    ctx.output_delay(kOut) = ctx.param_real(kResetDelay);
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_state(kNout) = DigitalState::One;
                                    ctx.output_delay(kNout) = ctx.param_real(kResetDelay);
                                }
                            } else {
                                *out = *out_old; /* output already reset */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        } else {
                            // cfunc.mod:475-487
                            if (*out_old != DigitalState::Unknown) { /* reset will change output */
                                /* output goes to UNKNOWN */
                                *out = DigitalState::Unknown;

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = DigitalState::Unknown;
                                    ctx.output_delay(kOut) = ctx.param_real(kResetDelay);
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_state(kNout) = DigitalState::Unknown;
                                    ctx.output_delay(kNout) = ctx.param_real(kResetDelay);
                                }
                            } else {
                                *out = *out_old; /* output already unknown */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        }
                        break;

                    // cfunc.mod:500-535
                    case DigitalState::Zero:
                        // cfunc.mod:501-510
                        if (DigitalState::One != *set) {
                            /* output remains at current value */
                            *out = *out_old;
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        } else {
                            // cfunc.mod:512-524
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
                                *out = *out_old; /* output already reset */
                                if (!ctx.port_null(kOut)) {
                                    ctx.output_changed(kOut) = false;
                                }
                                if (!ctx.port_null(kNout)) {
                                    ctx.output_changed(kNout) = false;
                                }
                            }
                        }
                        break;

                    // cfunc.mod:537-560
                    case DigitalState::Unknown:
                        // cfunc.mod:538-550
                        if (DigitalState::One == *set) {
                            /* output goes to ONE */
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
                            *out = *out_old; /* output already unknown */
                            if (!ctx.port_null(kOut)) {
                                ctx.output_changed(kOut) = false;
                            }
                            if (!ctx.port_null(kNout)) {
                                ctx.output_changed(kNout) = false;
                            }
                        }
                        break;
                    }
                } else {

                    /**** Test clk value for change ****/
                    // cfunc.mod:566
                    if ((*clk != *clk_old) && (*reset != DigitalState::One) &&
                        (*set != DigitalState::One)) { /* clock or clock release */
                        switch (*clk) {

                        // cfunc.mod:570-611
                        case DigitalState::One:
                            /* active edge...calculate new data output  */
                            // cfunc.mod:572
                            toggle_input = ctx.input_state(kT);

                            // cfunc.mod:574-586
                            switch (toggle_input) {
                            case DigitalState::One:
                                temp = *out_old;
                                toggle_bit(temp);
                                break;
                            case DigitalState::Zero:
                                temp = *out_old;
                                break;
                            case DigitalState::Unknown:
                            default:
                                temp = DigitalState::Unknown;
                                break;
                            }

                            // cfunc.mod:588-601
                            if (*out_old != temp) { /* clk will change output */

                                *out = temp;

                                if (!ctx.port_null(kOut)) {
                                    ctx.output_state(kOut) = temp;
                                    ctx.output_delay(kOut) = ctx.param_real(kClkDelay);
                                }

                                toggle_bit(temp);

                                if (!ctx.port_null(kNout)) {
                                    ctx.output_state(kNout) = temp;
                                    ctx.output_delay(kNout) = ctx.param_real(kClkDelay);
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

                        // cfunc.mod:613-623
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
                    } else { /* data value must have changed...
                                return previous output value.    */
                        // cfunc.mod:628-637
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

            /***** Add additional rise or fall delays, if appropriate *****/

            // cfunc.mod:644-689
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
        // cfunc.mod:693-698
        if (!ctx.port_null(kOut)) {
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }
        if (!ctx.port_null(kNout)) {
            ctx.output_strength(kNout) = DigitalStrength::Strong;
        }

    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_tff() { return std::make_unique<DTff>(); }

}  // namespace neospice::event::models::digital
