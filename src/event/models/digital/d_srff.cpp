// d_srff: translation of ngspice 47
// src/xspice/icm/digital/d_srff/cfunc.mod (cm_d_srff). Citations are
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
constexpr int kS = 0;      // s: d
constexpr int kR = 1;      // r: d
constexpr int kClk = 2;    // clk: d
constexpr int kSet = 3;    // set: d, null allowed
constexpr int kReset = 4;  // reset: d, null allowed
constexpr int kOut = 5;    // out: d, null allowed
constexpr int kNout = 6;   // Nout: d, null allowed
// Parameters.
constexpr int kClkDelay = 0;
constexpr int kSetDelay = 1;
constexpr int kResetDelay = 2;
constexpr int kIc = 3;
constexpr int kRiseDelay = 4;
constexpr int kFallDelay = 5;
constexpr int kSrLoad = 6;
constexpr int kClkLoad = 7;
constexpr int kSetLoad = 8;
constexpr int kResetLoad = 9;

// cm_eval_sr_result (cfunc.mod:186-231): the output for the S and R inputs
// and the last output. Unlike cm_eval_jk_result, S=R=ONE gives UNKNOWN and
// the result starts at ZERO.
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

class DSrff final : public EventModel {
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
        DigitalState s_input, /* current j input value    */
                     r_input; /* current k input value    */

        /*** Setup required state variables ***/

        // cfunc.mod:310-335
        if (ctx.init()) { /* initial pass */

            /* allocate storage */
            // cfunc.mod:313
            ctx.event_alloc(0, sizeof(DigitalState));
            ctx.event_alloc(1, sizeof(DigitalState));
            ctx.event_alloc(2, sizeof(DigitalState));
            ctx.event_alloc(3, sizeof(DigitalState));

            /* declare load values */
            // cfunc.mod:319
            ctx.load(kS) = ctx.param_real(kSrLoad);
            ctx.load(kR) = ctx.param_real(kSrLoad);
            ctx.load(kClk) = ctx.param_real(kClkLoad);
            // cfunc.mod:322-324
            if (!ctx.port_null(kSet)) {
                ctx.load(kSet) = ctx.param_real(kSetLoad);
            }
            // cfunc.mod:325-327
            if (!ctx.port_null(kReset)) {
                ctx.load(kReset) = ctx.param_real(kResetLoad);
            }

            /* retrieve storage for the outputs */
            // cfunc.mod:330
            clk = clk_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            set = set_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            reset = reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            out = out_old = static_cast<DigitalState*>(ctx.event_get_ptr(3, 0));
        } else { /* Retrieve previous values */

            /* retrieve storage for the outputs */
            // cfunc.mod:339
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
        // cfunc.mod:352
        *clk = ctx.input_state(kClk);
        // cfunc.mod:353-358
        if (ctx.port_null(kSet)) {
            *set = *set_old = DigitalState::Zero;
        } else {
            *set = ctx.input_state(kSet);
        }
        // cfunc.mod:359-364
        if (ctx.port_null(kReset)) {
            *reset = *reset_old = DigitalState::Zero;
        } else {
            *reset = ctx.input_state(kReset);
        }

        /******* Determine analysis type and output appropriate values *******/

        // cfunc.mod:370-392
        if (0.0 == ctx.time()) { /****** Initial conditions...output w/o delays ******/

            // cfunc.mod:372
            temp = state_from_int(ctx.param_int(kIc));

            /** Modify output if set or reset lines are active **/
            // cfunc.mod:375
            if ((*set == DigitalState::One) && (*reset == DigitalState::Zero)) temp = DigitalState::One;
            if ((*set == DigitalState::Zero) && (*reset == DigitalState::One)) temp = DigitalState::Zero;
            if ((*set == DigitalState::One) && (*reset == DigitalState::One)) temp = DigitalState::Unknown;

            // cfunc.mod:379
            *out = *out_old = temp;

            // cfunc.mod:382-384
            if (!ctx.port_null(kOut)) {
                ctx.output_state(kOut) = temp;
            }

            // cfunc.mod:386
            toggle_bit(temp);

            // cfunc.mod:388-390
            if (!ctx.port_null(kNout)) {
                ctx.output_state(kNout) = temp;
            }
        } else { /****** Transient Analysis ******/

            /***** Find input that has changed... *****/

            /**** Test set value for change ****/
            // cfunc.mod:401-518
            if (*set != *set_old) { /* either set or set release */
                switch (*set) {

                // cfunc.mod:404-453
                case DigitalState::One:
                    // cfunc.mod:405-428
                    if (DigitalState::One != *reset) {
                        // cfunc.mod:406-418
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
                        // cfunc.mod:430-442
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

                // cfunc.mod:455-490
                case DigitalState::Zero:
                    // cfunc.mod:456-465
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
                        // cfunc.mod:467-479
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

                // cfunc.mod:492-516
                case DigitalState::Unknown:
                    // cfunc.mod:494-506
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
                // cfunc.mod:522-639
                if (*reset != *reset_old) { /* either reset or reset release */
                    switch (*reset) {

                    // cfunc.mod:525-574
                    case DigitalState::One:
                        // cfunc.mod:526-549
                        if (DigitalState::One != *set) {
                            // cfunc.mod:527-539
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
                            // cfunc.mod:551-563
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

                    // cfunc.mod:576-611
                    case DigitalState::Zero:
                        // cfunc.mod:577-586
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
                            // cfunc.mod:588-600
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

                    // cfunc.mod:613-637
                    case DigitalState::Unknown:
                        // cfunc.mod:615-627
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
                    // cfunc.mod:643
                    if ((*clk != *clk_old) && (*reset != DigitalState::One) &&
                        (*set != DigitalState::One)) { /* clock or clock release */
                        switch (*clk) {

                        // cfunc.mod:647-679
                        case DigitalState::One:
                            /* active edge...calculate new data output  */
                            // cfunc.mod:649
                            s_input = ctx.input_state(kS);
                            r_input = ctx.input_state(kR);
                            temp = eval_sr_result(s_input, r_input, *out_old);

                            // cfunc.mod:654-669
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

                        // cfunc.mod:681-691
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
                        // cfunc.mod:696-705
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

            // cfunc.mod:712-757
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
        // cfunc.mod:761-766
        if (!ctx.port_null(kOut)) {
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }
        if (!ctx.port_null(kNout)) {
            ctx.output_strength(kNout) = DigitalStrength::Strong;
        }

    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_srff() { return std::make_unique<DSrff>(); }

}  // namespace neospice::event::models::digital
