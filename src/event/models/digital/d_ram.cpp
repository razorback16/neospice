// Translated from ngspice 47 src/xspice/icm/digital/d_ram/cfunc.mod
// (cm_d_ram and its static helpers cm_address_to_decimal, cm_mask_and_store,
// cm_mask_and_retrieve, cm_initialize_ram, cm_store_ram_value,
// cm_get_ram_value) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Random-access memory. The model reads no file: the ram is initialised from
// `ic` (default 2) at TIME == 0 (cfunc.mod:795-805). The ram array is event
// state (tag 3), packed as 2 bits per ram bit in shorts.
#include "event/model.hpp"
#include "event/models/digital/common.hpp"

#include <memory>

namespace neospice::event::models::digital {

namespace {

[[maybe_unused]] constexpr bool kEventReadsAnalogState = false;

// ifspec.ifs positions.
constexpr int kDataIn = 0;
constexpr int kDataOut = 1;
constexpr int kAddress = 2;
constexpr int kWriteEn = 3;
constexpr int kSelect = 4;
constexpr int kSelectValue = 0;
constexpr int kIc = 1;
constexpr int kReadDelay = 2;
constexpr int kDataLoad = 3;
constexpr int kAddressLoad = 4;
constexpr int kSelectLoad = 5;
constexpr int kEnableLoad = 6;

// cm_address_to_decimal (cfunc.mod:130-157): 1 when an address line is UNKNOWN.
int cm_address_to_decimal(const DigitalState* address, int address_size, int* total) {
    int i, multiplier, err;

    err = 0;
    *total = 0;
    multiplier = 1;

    for (i = 0; i < address_size; i++) {
        if (DigitalState::Unknown == address[i]) {
            err = 1;
            break;
        } else {
            if (address[i] == DigitalState::One) {
                *total += multiplier;
            }
        }
        multiplier *= 2;
    }

    return err;
}

// cm_mask_and_store (cfunc.mod:211-224)
void cm_mask_and_store(short* base, int ram_offset, DigitalState out) {
    int val;

    if (DigitalState::Zero == out)
        val = 0;
    else if (DigitalState::One == out)
        val = 1;
    else
        val = 2;

    *base &= static_cast<short>(~(3 << (ram_offset * 2)));
    *base |= static_cast<short>(val << (ram_offset * 2));
}

// cm_mask_and_retrieve (cfunc.mod:283-296)
DigitalState cm_mask_and_retrieve(short base, int ram_offset) {
    int value = 0x0003 & (base >> (ram_offset * 2));
    switch (value) {
    case 0: return DigitalState::Zero;
    case 1: return DigitalState::One;
    default: return DigitalState::Unknown;
    }
}

// cm_initialize_ram (cfunc.mod:347-373)
void cm_initialize_ram(DigitalState out, int word_width, int bit_number, int word_number, short* ram) {
    int int1, ram_index, ram_offset;
    short base;

    int1 = word_number * word_width + bit_number;
    ram_index = int1 >> 3;
    ram_offset = int1 & 7;

    base = ram[ram_index];
    cm_mask_and_store(&base, ram_offset, out);
    ram[ram_index] = base;
}

// cm_store_ram_value (cfunc.mod:438-471)
void cm_store_ram_value(DigitalState out, int word_width, int bit_number, const DigitalState* address,
                        int address_size, short* ram) {
    int err, int1, word_number, ram_index, ram_offset;
    short base;

    err = cm_address_to_decimal(address, address_size, &word_number);

    if (0 == err) { /** valid data was returned...store value **/
        int1 = word_number * word_width + bit_number;
        ram_index = int1 >> 3;
        ram_offset = int1 & 7;

        base = ram[ram_index];
        cm_mask_and_store(&base, ram_offset, out);
        ram[ram_index] = base;
    }
}

// cm_get_ram_value (cfunc.mod:536-571)
DigitalState cm_get_ram_value(int word_width, int bit_number, const DigitalState* address, int address_size,
                              const short* ram) {
    int err, int1, word_number, ram_index, ram_offset;
    short base;

    err = cm_address_to_decimal(address, address_size, &word_number);

    if (0 == err) { /** valid data was returned **/
        int1 = word_number * word_width + bit_number;
        ram_index = int1 >> 3;
        ram_offset = int1 & 7;

        base = ram[ram_index];
        return cm_mask_and_retrieve(base, ram_offset);
    } else { /** incorrect data returned...return UNKNOWN values **/
        return DigitalState::Unknown;
    }
}

class DRam final : public EventModel {
public:
    // cm_d_ram (cfunc.mod:630-944)
    void call(CallContext& ctx) const override {
        int i, j, ram_size, num_of_ram_ints, address_size, select_size, select_value, word_width, int_test;
        int address_changed, address_unknown;
        short *ram, *ram_old;
        DigitalState *address, *address_old, *write_en, *write_en_old, *select, *select_old, d_test, out;

        /** retrieve device size values...& other parameters **/
        address_size = ctx.port_size(kAddress);

        /* calculate ram word size from address size */
        ram_size = 1;
        for (i = 0; i < address_size; i++) {
            ram_size *= 2;
        }

        select_size = ctx.port_size(kSelect);
        select_value = ctx.param_int(kSelectValue);
        word_width = ctx.port_size(kDataIn);

        num_of_ram_ints = (ram_size * word_width + 7) / 8;

        /*** Setup required state variables ***/
        if (ctx.init()) { /* initial pass */

            /* allocate storage */
            ctx.event_alloc(0, address_size * static_cast<int>(sizeof(DigitalState)));
            ctx.event_alloc(1, static_cast<int>(sizeof(DigitalState)));
            ctx.event_alloc(2, select_size * static_cast<int>(sizeof(DigitalState)));

            /* allocate storage for ram memory */
            ctx.event_alloc(3, num_of_ram_ints * static_cast<int>(sizeof(short)));

            /* declare load values */
            for (i = 0; i < word_width; i++) {
                ctx.load(kDataIn, i) = ctx.param_real(kDataLoad);
            }
            for (i = 0; i < address_size; i++) {
                ctx.load(kAddress, i) = ctx.param_real(kAddressLoad);
            }
            ctx.load(kWriteEn) = ctx.param_real(kEnableLoad);
            for (i = 0; i < select_size; i++) {
                ctx.load(kSelect, i) = ctx.param_real(kSelectLoad);
            }

            /* retrieve storage for the outputs */
            address = address_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            write_en = write_en_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            select = select_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));

            /* retrieve ram base addresses */
            ram = ram_old = static_cast<short*>(ctx.event_get_ptr(3, 0));
        } else { /* Retrieve previous values */

            /* retrieve storage for the outputs */
            address = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            address_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 1));
            write_en = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            write_en_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));
            select = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            select_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 1));

            /* retrieve ram base addresses */
            ram = static_cast<short*>(ctx.event_get_ptr(3, 0));
            ram_old = static_cast<short*>(ctx.event_get_ptr(3, 1));

            for (i = 0; i < num_of_ram_ints; i++) ram[i] = ram_old[i];
        }

        /**** retrieve inputs ****/
        *write_en = ctx.input_state(kWriteEn);

        address_changed = 0;
        address_unknown = 0;
        for (i = 0; i < address_size; i++) {
            address[i] = ctx.input_state(kAddress, i);
            if (DigitalState::Unknown == address[i]) address_unknown = 1;
            if (address[i] != address_old[i]) address_changed = 1;
        }
        (void)address_changed;

        /** Determine whether we are selected or not... **/

        /* retrieve the bit equivalents for the select lines */
        *select = DigitalState::One;
        for (i = 0; i < select_size; i++) { /* compare each bit in succession with the
                                               value of each of the select input lines. */
            if ((d_test = ctx.input_state(kSelect, i)) != state_from_int(int_test = (select_value & 0x0001))) {
                *select = DigitalState::Zero;
            }

            /* shift the values select_value bits for next compare... */
            select_value = select_value >> 1;
        }

        /******* Determine analysis type and output appropriate values *******/

        if (0.0 == ctx.time()) { /****** DC analysis...output w/o delays ******/

            /** initialize ram to ic value **/
            out = state_from_int(ctx.param_int(kIc));
            for (i = 0; i < word_width; i++) {
                for (j = 0; j < ram_size; j++) {
                    cm_initialize_ram(out, word_width, i, j, ram);
                }
            }

            if ((DigitalState::One == *select) && (DigitalState::Zero == *write_en)) {
                /* output STRONG initial conditions */
                for (i = 0; i < word_width; i++) {
                    ctx.output_state(kDataOut, i) = state_from_int(ctx.param_int(kIc));
                    ctx.output_strength(kDataOut, i) = DigitalStrength::Strong;
                }
            } else { /* change output to high impedance */
                for (i = 0; i < word_width; i++) {
                    ctx.output_state(kDataOut, i) = DigitalState::Unknown;
                    ctx.output_strength(kDataOut, i) = DigitalStrength::HiImpedance;
                }
            }
        } else { /****** Transient Analysis ******/

            /***** Find input that has changed... *****/

            /**** Test select value for change ****/
            if (*select != *select_old) { /* either selected or de-selected */

                switch (*select) {
                case DigitalState::One: /** chip is selected **/
                    if (DigitalState::Zero == *write_en) { /* need to retrieve new output */
                        for (i = 0; i < word_width; i++) {
                            /* for each output bit in the word, retrieve the state value. */
                            out = cm_get_ram_value(word_width, i, address, address_size, ram);
                            ctx.output_state(kDataOut, i) = out;
                            ctx.output_strength(kDataOut, i) = DigitalStrength::Strong;
                            ctx.output_delay(kDataOut, i) = ctx.param_real(kReadDelay);
                        }
                    } else { /* store word & output current value */
                        for (i = 0; i < word_width; i++) {
                            if (address_unknown) {
                                /** entire ram goes unknown!!! **/
                                for (j = 0; j < ram_size; j++) {
                                    cm_initialize_ram(DigitalState::Unknown, word_width, i, j, ram);
                                }
                                ctx.output_state(kDataOut, i) = DigitalState::Unknown;
                            } else {
                                out = ctx.input_state(kDataIn, i);
                                cm_store_ram_value(out, word_width, i, address, address_size, ram);
                                ctx.output_state(kDataOut, i) = out;
                            }
                            ctx.output_strength(kDataOut, i) = DigitalStrength::HiImpedance;
                            ctx.output_delay(kDataOut, i) = ctx.param_real(kReadDelay);
                        }
                    }
                    break;

                case DigitalState::Unknown:
                case DigitalState::Zero: /* output goes tristate unless already so... */
                    if (DigitalState::Zero == *write_en) { /* output needs tristating */
                        for (i = 0; i < word_width; i++) {
                            ctx.output_state(kDataOut, i) = DigitalState::Unknown;
                            ctx.output_strength(kDataOut, i) = DigitalStrength::HiImpedance;
                            ctx.output_delay(kDataOut, i) = ctx.param_real(kReadDelay);
                        }
                    } else { /* output will not change */
                        for (i = 0; i < word_width; i++) {
                            ctx.output_changed(kDataOut, i) = false;
                        }
                    }
                    break;
                }
            } else {
                /**** Either a change in write_en, a change in address or a change in data
                      values must have occurred...all of these are treated similarly. ****/

                switch (*write_en) {
                case DigitalState::One:
                    if (DigitalState::One == *select) { /* need to output tristates & store current data word */
                        for (i = 0; i < word_width; i++) {
                            if (address_unknown) {
                                /** entire ram goes unknown!!! **/
                                for (j = 0; j < ram_size; j++) {
                                    cm_initialize_ram(DigitalState::Unknown, word_width, i, j, ram);
                                }
                                ctx.output_state(kDataOut, i) = DigitalState::Unknown;
                            } else {
                                out = ctx.input_state(kDataIn, i);
                                cm_store_ram_value(out, word_width, i, address, address_size, ram);
                                ctx.output_state(kDataOut, i) = out;
                            }
                            ctx.output_strength(kDataOut, i) = DigitalStrength::HiImpedance;
                            ctx.output_delay(kDataOut, i) = ctx.param_real(kReadDelay);
                        }
                    } else { /* output will not change */
                        for (i = 0; i < word_width; i++) {
                            ctx.output_changed(kDataOut, i) = false;
                        }
                    }
                    break;

                case DigitalState::Unknown:
                case DigitalState::Zero: /** output contents of current address if selected **/
                    if (DigitalState::One == *select) { /* store word & output current value */
                        for (i = 0; i < word_width; i++) {
                            if (address_unknown) {
                                /* output goes unknown */
                                ctx.output_state(kDataOut, i) = DigitalState::Unknown;
                            } else {
                                /* for each output bit in the word, retrieve the state value. */
                                out = cm_get_ram_value(word_width, i, address, address_size, ram);
                                ctx.output_state(kDataOut, i) = out;
                            }
                            ctx.output_strength(kDataOut, i) = DigitalStrength::Strong;
                            ctx.output_delay(kDataOut, i) = ctx.param_real(kReadDelay);
                        }
                    } else { /* output will not change */
                        for (i = 0; i < word_width; i++) {
                            ctx.output_changed(kDataOut, i) = false;
                        }
                    }
                    break;
                }
            }
        }
        (void)d_test;
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_ram() { return std::make_unique<DRam>(); }

}  // namespace neospice::event::models::digital
