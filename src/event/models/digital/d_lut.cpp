// d_lut: translation of ngspice 47 src/xspice/icm/digital/d_lut/cfunc.mod
// (cm_d_lut, lut_callback). Citations are cfunc.mod line numbers; indices
// are the positions in ifspec.ifs (event/models/ifspec_tables.cpp).
//
// The table that the C code callocs into STATIC_VAR(locdata) lives in the
// instance's static-variable storage (MifInstVarData::storage), so it is
// freed with the instance; that replaces lut_callback's MIF_CB_DESTROY free.
#include "event/model.hpp"
#include "event/models/digital/common.hpp"
#include "event/models/digital/factory.hpp"

#include <cstddef>
#include <cstring>
#include <memory>

namespace neospice::event::models::digital {
namespace {

// Connections.
constexpr int kIn = 0;   // vector input
constexpr int kOut = 1;
// Parameters.
constexpr int kRiseDelay = 0;
constexpr int kFallDelay = 1;
constexpr int kInputLoad = 2;
constexpr int kTableValues = 3;
// Static variables.
constexpr int kLocdata = 0;

class DLut final : public EventModel {
public:
    // cm_d_lut (cfunc.mod:127-269)
    void call(CallContext& ctx) const override {
        int i,         // generic loop counter index
            j,         // lookup index bit value
            idx,       // lookup index
            size,      // number of input & output ports
            tablelen;  // length of table (2^size)

        const char* table_string;

        DigitalState *out,     // temporary output for buffers
            *out_old,          // previous output for buffers
            input,             // temp storage for input bits
            *lookup_table;     // lookup table

        /** Retrieve size value and compute table length... **/
        size = ctx.port_size(kIn);
        tablelen = 1 << size;

        /*** Setup required state variables ***/

        if (ctx.init()) {  // initial pass

            /* allocate storage for the lookup table */
            std::shared_ptr<DigitalState[]> owned(
                new DigitalState[static_cast<std::size_t>(tablelen)]());  // calloc
            lookup_table = owned.get();
            ctx.static_var_inst(kLocdata).storage = owned;
            ctx.static_var(kLocdata).pvalue = lookup_table;
            /* CALLBACK = lut_callback: freed with the instance (file header). */

            /* allocate storage for the outputs */
            ctx.event_alloc(0, sizeof(DigitalState));
            ctx.event_alloc(1, size * static_cast<int>(sizeof(DigitalState)));

            /* set loading for inputs */
            for (i = 0; i < size; i++)
                ctx.load(kIn, i) = ctx.param_real(kInputLoad);

            /* retrieve storage for the outputs */
            out = out_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));

            /* read parameter string into lookup table */
            table_string = ctx.param_string(kTableValues).c_str();
            for (idx = 0; idx < static_cast<int>(std::strlen(table_string)); idx++) {
                if (idx == tablelen)
                    // If string is longer than 2^num_inputs, ignore
                    // the extra values at the end
                    break;
                if (table_string[idx] == '1')
                    lookup_table[idx] = DigitalState::One;
                else if (table_string[idx] == '0')
                    lookup_table[idx] = DigitalState::Zero;
                else
                    lookup_table[idx] = DigitalState::Unknown;
            }
            // If string is shorter than 2^num_inputs, fill
            // the remainder of the lookup table with UNKNOWN values.
            for (; idx < tablelen; idx++)
                lookup_table[idx] = DigitalState::Unknown;
        } else {  /* Retrieve previous values */

            /* retrieve lookup table */
            lookup_table = static_cast<DigitalState*>(ctx.static_var(kLocdata).pvalue);

            /* retrieve storage for the outputs */
            out = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            out_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 1));
        }

        /*** Calculate new output value based on inputs and table ***/

        *out = DigitalState::Zero;
        j = 1;
        idx = 0;
        for (i = 0; i < size; i++) {

            /* make sure this input isn't floating... */
            if (ctx.port_null(kIn) == false) {

                /* use inputs to find index into lookup table */
                if ((input = ctx.input_state(kIn, i)) == DigitalState::Unknown) {
                    *out = DigitalState::Unknown;
                    break;
                } else if (input == DigitalState::One) {
                    idx += j;
                }
                j <<= 1;
            } else {
                /* at least one port is floating...output is unknown */
                *out = DigitalState::Unknown;
                break;
            }
        }

        if (*out != DigitalState::Unknown)
            *out = lookup_table[idx];

        /*** Determine analysis type and output appropriate values ***/

        if (ctx.analysis() == Analysis::Dc) {  /** DC analysis...output w/o delays **/

            ctx.output_state(kOut) = *out;

        } else {  /** Transient Analysis **/

            if (*out != *out_old) {  /* output value is changing */

                switch (to_int(*out)) {

                /* fall to zero value */
                case 0:
                    ctx.output_state(kOut) = DigitalState::Zero;
                    ctx.output_delay(kOut) = ctx.param_real(kFallDelay);
                    break;

                /* rise to one value */
                case 1:
                    ctx.output_state(kOut) = DigitalState::One;
                    ctx.output_delay(kOut) = ctx.param_real(kRiseDelay);
                    break;

                /* unknown output */
                default:
                    ctx.output_state(kOut) = *out = DigitalState::Unknown;

                    /* based on old value, add rise or fall delay */
                    if (0 == to_int(*out_old))
                        ctx.output_delay(kOut) = ctx.param_real(kRiseDelay);
                    else
                        ctx.output_delay(kOut) = ctx.param_real(kFallDelay);
                    break;
                }
            } else {  /* output value not changing */
                ctx.output_changed(kOut) = false;
            }
        }

        ctx.output_strength(kOut) = DigitalStrength::Strong;
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_lut() { return std::make_unique<DLut>(); }

}  // namespace neospice::event::models::digital
