// d_genlut: translation of ngspice 47 src/xspice/icm/digital/d_genlut/cfunc.mod
// (cm_d_genlut, genlut_callback). Citations are cfunc.mod line numbers;
// indices are the positions in ifspec.ifs (event/models/ifspec_tables.cpp).
//
// The table that the C code callocs into STATIC_VAR(locdata) lives in the
// instance's static-variable storage (MifInstVarData::storage), so it is
// freed with the instance; that replaces genlut_callback's MIF_CB_DESTROY
// free.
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
constexpr int kOut = 1;  // vector output
// Parameters.
constexpr int kRiseDelay = 0;
constexpr int kFallDelay = 1;
constexpr int kInputLoad = 2;
constexpr int kInputDelay = 3;
constexpr int kTableValues = 4;
// Static variables.
constexpr int kLocdata = 0;

class DGenlut final : public EventModel {
public:
    // cm_d_genlut (cfunc.mod:127-401)
    void call(CallContext& ctx) const override {
        int i,          // generic loop counter index
            j,          // lookup index bit value
            k,          // generic loop counter index
            idx,        // lookup index
            ivalid,     // check for valid input
            isize,      // number of input ports
            osize,      // number of output ports
            dsize,      // number of input delay params
            rsize,      // number of output rise delay params
            fsize,      // number of output fall delay params
            lsize,      // number of input load params
            entrylen,   // length of table per output (2^isize)
            tablelen;   // length of table (osize * (2^isize))

        const char* table_string;
        double maxdelay,  // maximum input-to-output delay
            testdelay;

        DigitalState *in,  // temp storage for input bits
            *in_old;       // previous input for buffers
        Digital *out,      // temporary output for buffers
            *out_old,      // previous output for buffers
            *lookup_table; // lookup table

        /** Retrieve size values and compute table length... **/
        isize = ctx.port_size(kIn);
        osize = ctx.port_size(kOut);

        if (ctx.param_null(kInputLoad))
            lsize = 0;
        else
            lsize = ctx.param_size(kInputLoad);

        if (ctx.param_null(kInputDelay))
            dsize = 0;
        else
            dsize = ctx.param_size(kInputDelay);

        if (ctx.param_null(kRiseDelay))
            rsize = 0;
        else
            rsize = ctx.param_size(kRiseDelay);

        if (ctx.param_null(kFallDelay))
            fsize = 0;
        else
            fsize = ctx.param_size(kFallDelay);

        entrylen = (1 << isize);
        tablelen = osize * entrylen;

        /*** Setup required state variables ***/

        if (ctx.init()) {  // initial pass

            /* allocate storage for the lookup table */
            std::shared_ptr<Digital[]> owned(
                new Digital[static_cast<std::size_t>(tablelen)]());  // calloc
            lookup_table = owned.get();
            ctx.static_var_inst(kLocdata).storage = owned;
            ctx.static_var(kLocdata).pvalue = lookup_table;
            /* CALLBACK = genlut_callback: freed with the instance (file header). */

            /* allocate storage for the outputs */
            ctx.event_alloc(0, osize * static_cast<int>(sizeof(Digital)));
            ctx.event_alloc(1, isize * static_cast<int>(sizeof(DigitalState)));

            /* set loading for inputs */
            for (i = 0; i < isize; i++)
                if (i < lsize)
                    ctx.load(kIn, i) = ctx.param_real(kInputLoad, i);
                else if (lsize > 0)
                    ctx.load(kIn, i) = ctx.param_real(kInputLoad, lsize - 1);
                else
                    ctx.load(kIn, i) = 1.0e-12;

            /* retrieve storage for the outputs */
            out = out_old = static_cast<Digital*>(ctx.event_get_ptr(0, 0));
            in = in_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));

            /* read parameter string into lookup table */
            table_string = ctx.param_string(kTableValues).c_str();
            for (idx = 0; idx < static_cast<int>(std::strlen(table_string)); idx++) {
                if (idx == tablelen)
                    // If string is longer than 2^num_inputs, ignore
                    // the extra values at the end
                    break;
                if (table_string[idx] == '1') {
                    lookup_table[idx].state = DigitalState::One;
                    lookup_table[idx].strength = DigitalStrength::Strong;
                } else if (table_string[idx] == '0') {
                    lookup_table[idx].state = DigitalState::Zero;
                    lookup_table[idx].strength = DigitalStrength::Strong;
                } else if (table_string[idx] == 'z') {
                    lookup_table[idx].state = DigitalState::Unknown;
                    lookup_table[idx].strength = DigitalStrength::HiImpedance;
                } else {
                    lookup_table[idx].state = DigitalState::Unknown;
                    lookup_table[idx].strength = DigitalStrength::Undetermined;
                }
            }
            for (; idx < tablelen; idx++) {
                // If string is shorter than 2^num_inputs, fill
                // the remainder of the lookup table with UNKNOWN
                // values.
                lookup_table[idx].state = DigitalState::Unknown;
                lookup_table[idx].strength = DigitalStrength::Undetermined;
            }
        } else {  /* Retrieve previous values */

            /* retrieve lookup table */
            lookup_table = static_cast<Digital*>(ctx.static_var(kLocdata).pvalue);

            /* retrieve storage for the inputs and outputs */
            out = static_cast<Digital*>(ctx.event_get_ptr(0, 0));
            out_old = static_cast<Digital*>(ctx.event_get_ptr(0, 1));
            in = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            in_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));
        }

        /*** Calculate new output value based on inputs and table ***/

        j = 1;
        idx = 0;
        ivalid = 1;
        for (k = 0; k < osize; k++) {
            out[k].state = DigitalState::Unknown;
            out[k].strength = DigitalStrength::Undetermined;
        }
        for (i = 0; i < isize; i++) {

            /* make sure this input isn't floating... */
            if (ctx.port_null(kIn) == false) {

                /* use inputs to find index into lookup table */
                if ((in[i] = ctx.input_state(kIn, i)) == DigitalState::Unknown) {
                    ivalid = 0;
                    break;
                } else if (in[i] == DigitalState::One) {
                    idx += j;
                }
                j <<= 1;
            } else {
                /* at least one port is floating...output is unknown */
                ivalid = 0;
                break;
            }
        }

        if (ivalid)
            for (k = 0; k < osize; k++)
                out[k] = lookup_table[idx + (k * entrylen)];

        /*** Determine analysis type and output appropriate values ***/

        // The rise or fall delay of output i (cfunc.mod:305-396 and the
        // identical chains below): the parameter element i, else the last
        // element, else 1.0e-9.
        auto rise = [&](int n) {
            if (n < rsize)
                return ctx.param_real(kRiseDelay, n);
            else if (rsize > 0)
                return ctx.param_real(kRiseDelay, rsize - 1);
            else
                return 1.0e-9;
        };
        auto fall = [&](int n) {
            if (n < fsize)
                return ctx.param_real(kFallDelay, n);
            else if (fsize > 0)
                return ctx.param_real(kFallDelay, fsize - 1);
            else
                return 1.0e-9;
        };

        if (ctx.analysis() == Analysis::Dc) {  /** DC analysis...output w/o delays **/

            for (i = 0; i < osize; i++) {
                ctx.output_state(kOut, i) = out[i].state;
                ctx.output_strength(kOut, i) = out[i].strength;
            }
        } else {  /** Transient Analysis **/

            /* Determine maximum input-to-output delay */
            maxdelay = 0.0;
            for (i = 0; i < isize; i++)
                if (in[i] != in_old[i]) {
                    if (i < dsize)
                        testdelay = ctx.param_real(kInputDelay, i);
                    else if (dsize > 0)
                        testdelay = ctx.param_real(kInputDelay, dsize - 1);
                    else
                        testdelay = 0.0;
                    if (maxdelay < testdelay)
                        maxdelay = testdelay;
                }

            for (i = 0; i < osize; i++) {
                if (out[i].state != out_old[i].state) {  /* output value is changing */

                    ctx.output_delay(kOut, i) = maxdelay;
                    switch (out[i].state) {

                    /* fall to zero value */
                    case DigitalState::Zero:
                        ctx.output_state(kOut, i) = DigitalState::Zero;
                        ctx.output_delay(kOut, i) += fall(i);
                        ctx.output_strength(kOut, i) = out[i].strength;
                        break;

                    /* rise to one value */
                    case DigitalState::One:
                        ctx.output_state(kOut, i) = DigitalState::One;
                        ctx.output_delay(kOut, i) += rise(i);
                        ctx.output_strength(kOut, i) = out[i].strength;
                        break;

                    /* unknown output */
                    default:
                        ctx.output_state(kOut, i) = out[i].state = DigitalState::Unknown;
                        ctx.output_strength(kOut, i) = out[i].strength;

                        /* based on old value, add rise or fall delay */
                        if (to_int(out_old[i].state) == 0) {  /* add rising delay */
                            ctx.output_delay(kOut, i) += rise(i);
                        } else {  /* add falling delay */
                            ctx.output_delay(kOut, i) += fall(i);
                        }
                        break;
                    }
                } else if (out[i].strength != out_old[i].strength) {
                    /* output strength is changing */
                    ctx.output_strength(kOut, i) = out[i].strength;
                    switch (out[i].strength) {
                    case DigitalStrength::Strong:
                        if (to_int(out_old[i].state) == 0) {  /* add falling delay */
                            ctx.output_delay(kOut, i) += fall(i);
                        } else {  /* add rising delay */
                            ctx.output_delay(kOut, i) += rise(i);
                        }
                        break;
                    default:
                        if (to_int(out_old[i].state) == 0) {  /* add rising delay */
                            ctx.output_delay(kOut, i) += rise(i);
                        } else {  /* add falling delay */
                            ctx.output_delay(kOut, i) += fall(i);
                        }
                        break;
                    }
                } else {  /* output value not changing */
                    ctx.output_changed(kOut, i) = false;
                }
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_genlut() { return std::make_unique<DGenlut>(); }

}  // namespace neospice::event::models::digital
