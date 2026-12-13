// d_jkff: translation of ngspice 47
// src/xspice/icm/digital/d_jkff/cfunc.mod (cm_d_jkff). Citations are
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
constexpr int kJ = 0;      // j: d
constexpr int kK = 1;      // k: d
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
constexpr int kJkLoad = 6;
constexpr int kClkLoad = 7;
constexpr int kSetLoad = 8;
constexpr int kResetLoad = 9;

// cm_eval_jk_result (cfunc.mod:186-231): the output for the J and K inputs
// and the last output.
DigitalState eval_jk_result(DigitalState j_input, DigitalState k_input, DigitalState old_output) {
    DigitalState output = DigitalState::Unknown; /* returned output value */

    switch (j_input) {

    case DigitalState::Zero:
        switch (k_input) {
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
        switch (k_input) {
        case DigitalState::Zero:
            output = DigitalState::One;
            break;
        case DigitalState::One:
            output = old_output;
            toggle_bit(output);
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

class DJkff final : public EventModel {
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
        DigitalState j_input, /* current j input value    */
                     k_input; /* current k input value    */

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
            ctx.load(kJ) = ctx.param_real(kJkLoad);
            ctx.load(kK) = ctx.param_real(kJkLoad);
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
        // cfunc.mod:353
        *clk = ctx.input_state(kClk);
        // cfunc.mod:354-356
        if (ctx.port_null(kSet)) {
            *set = *set_old = DigitalState::Zero;
        } else {
            *set = ctx.input_state(kSet);
        }
        // cfunc.mod:360-362
        if (ctx.port_null(kReset)) {
            *reset = *reset_old = DigitalState::Zero;
        } else {
            *reset = ctx.input_state(kReset);
        }

        /******* Determine analysis type and output appropriate values *******/

        // cfunc.mod:373-394
        if (0.0 == ctx.time()) { /****** Initial conditions...output w/o delays ******/

            // cfunc.mod:375
            temp = state_from_int(ctx.param_int(kIc));

            /** Modify output if set or reset lines are active **/
            // cfunc.mod:378
            if ((*set == DigitalState::One) && (*reset == DigitalState::Zero)) temp = DigitalState::One;
            if ((*set == DigitalState::Zero) && (*reset == DigitalState::One)) temp = DigitalState::Zero;
            if ((*set == DigitalState::One) && (*reset == DigitalState::One)) temp = DigitalState::Unknown;

            // cfunc.mod:382
            *out = *out_old = temp;

            // cfunc.mod:384-386
            if (!ctx.port_null(kOut)) {
                ctx.output_state(kOut) = temp;
            }

            // cfunc.mod:388
            toggle_bit(temp);

            // cfunc.mod:390-392
            if (!ctx.port_null(kNout)) {
                ctx.output_state(kNout) = temp;
            }
        } else { /****** Transient Analysis ******/

            /***** Find input that has changed... *****/

            /**** Test set value for change ****/
            // cfunc.mod:402-519
            if (*set != *set_old) { /* either set or set release */
                switch (*set) {

                // cfunc.mod:405-454
                case DigitalState::One:
                    // cfunc.mod:406-429
                    if (DigitalState::One != *reset) {
                        // cfunc.mod:407-419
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
                        // cfunc.mod:431-443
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

                // cfunc.mod:456-491
                case DigitalState::Zero:
                    // cfunc.mod:457-466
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
                        // cfunc.mod:468-480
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

                // cfunc.mod:493-517
                case DigitalState::Unknown:
                    // cfunc.mod:495-507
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
                // cfunc.mod:523-639
                if (*reset != *reset_old) { /* either reset or reset release */
                    switch (*reset) {

                    // cfunc.mod:526-575
                    case DigitalState::One:
                        // cfunc.mod:527-550
                        if (DigitalState::One != *set) {
                            // cfunc.mod:528-540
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
                            // cfunc.mod:552-564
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

                    // cfunc.mod:577-612
                    case DigitalState::Zero:
                        // cfunc.mod:578-587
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
                            // cfunc.mod:589-601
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

                    // cfunc.mod:614-637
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

                        // cfunc.mod:647-677
                        case DigitalState::One:
                            /* active edge...calculate new data output  */
                            // cfunc.mod:649
                            j_input = ctx.input_state(kJ);
                            k_input = ctx.input_state(kK);
                            temp = eval_jk_result(j_input, k_input, *out_old);

                            // cfunc.mod:654-667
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

                        // cfunc.mod:679-689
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
                        // cfunc.mod:682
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

            // cfunc.mod:709-754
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
        // cfunc.mod:757
        if (!ctx.port_null(kOut)) {
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }
        if (!ctx.port_null(kNout)) {
            ctx.output_strength(kNout) = DigitalStrength::Strong;
        }

    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_jkff() { return std::make_unique<DJkff>(); }

}  // namespace neospice::event::models::digital
