// d_fdiv: translation of ngspice 47 src/xspice/icm/digital/d_fdiv/cfunc.mod
// (cm_d_fdiv). Citations are cfunc.mod line numbers; port, parameter and
// static-variable indices are the positions in ifspec.ifs
// (event/models/ifspec_tables.cpp).
#include "event/model.hpp"
#include "event/models/digital/common.hpp"
#include "event/models/digital/factory.hpp"

#include <memory>

namespace neospice::event::models::digital {
namespace {

// Connections.
constexpr int kFreqIn = 0;
constexpr int kFreqOut = 1;
// Parameters.
constexpr int kDivFactor = 0;
constexpr int kHighCycles = 1;
constexpr int kICount = 2;
constexpr int kRiseDelay = 3;
constexpr int kFallDelay = 4;
constexpr int kFreqInLoad = 5;

class DFdiv final : public EventModel {
public:
    // cm_d_fdiv (cfunc.mod:128-245)
    void call(CallContext& ctx) const override {
        int div_factor;                 // division factor
        DigitalState *freq_in,          // freq_in clock value
            *freq_in_old,               // previous freq_in value
            *freq_out,                  // current output for fdiv
            *freq_out_old;              // previous output for fdiv
        int *count, *count_old;         // counter value, previous counter value

        /*** Setup required state variables ***/

        if (ctx.init()) {  // initial pass
            /* allocate storage */
            ctx.event_alloc(0, sizeof(DigitalState));
            ctx.event_alloc(1, sizeof(DigitalState));
            ctx.event_alloc(2, sizeof(int));

            /* declare load values */
            ctx.load(kFreqIn) = ctx.param_real(kFreqInLoad);

            /* retrieve storage for the outputs */
            freq_in = freq_in_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            freq_out = freq_out_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            count = count_old = static_cast<int*>(ctx.event_get_ptr(2, 0));
        } else {  // Retrieve previous values
            /* retrieve storage for the outputs */
            freq_in = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            freq_in_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 1));
            freq_out = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            freq_out_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));
            count = static_cast<int*>(ctx.event_get_ptr(2, 0));
            count_old = static_cast<int*>(ctx.event_get_ptr(2, 1));
        }

        /*** Output the strength of freq_out (always strong)... ***/
        ctx.output_strength(kFreqOut) = DigitalStrength::Strong;

        /** Retrieve parameters */
        div_factor = ctx.param_int(kDivFactor);

        /******* Determine analysis type and output appropriate values *******/

        if (0.0 == ctx.time()) {  /****** DC analysis...output w/o delays ******/

            /* read initial count value, normalize, and if it is out of
               bounds, set to "zero" equivalent */
            *count = ctx.param_int(kICount);
            if ((div_factor <= *count) || (0 > *count)) {
                *count = 0;
                ctx.output_state(kFreqOut) = *freq_out = *freq_out_old = DigitalState::Zero;
            }

            if ((0 < *count) && (*count <= ctx.param_int(kHighCycles))) {
                ctx.output_state(kFreqOut) = *freq_out = *freq_out_old = DigitalState::One;
            }
        } else {  /****** Transient Analysis ******/

            /*** load current input value... ***/
            *freq_in = ctx.input_state(kFreqIn);

            /**** Test to see if the input has provided an edge... ****/
            if ((*freq_in != *freq_in_old) && (to_int(*freq_in) == 1)) {

                /** An edge has been provided...revise count value **/
                *count = *count_old + 1;

                /* If new count value is equal to the div_factor+1 value,
                   need to normalize count to "1", and raise output */
                if (((div_factor + 1) == *count) || (1 == *count)) {
                    *count = 1;
                    ctx.output_state(kFreqOut) = *freq_out = DigitalState::One;
                    ctx.output_delay(kFreqOut) = ctx.param_real(kRiseDelay);
                } else {
                    /* If new count value is equal to the
                       high_cycles+1 value, drop the output to ZERO   */
                    if ((ctx.param_int(kHighCycles) + 1) == *count) {
                        ctx.output_state(kFreqOut) = *freq_out = DigitalState::Zero;
                        ctx.output_delay(kFreqOut) = ctx.param_real(kFallDelay);
                    } else {
                        ctx.output_changed(kFreqOut) = false;
                    }
                }
            } else {  /** Output does not change!! **/
                ctx.output_changed(kFreqOut) = false;
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_fdiv() { return std::make_unique<DFdiv>(); }

}  // namespace neospice::event::models::digital
