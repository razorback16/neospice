// Translated from ngspice 47 src/xspice/icm/digital/d_state/cfunc.mod
// (cm_d_state and its static helpers CNVgettok, CNVget_token,
// cnv_get_spice_value, cm_inputs_mask_and_retrieve, cm_set_indices,
// cm_compare_to_inputs, cm_inputs_mask_and_store, cm_store_inputs_value,
// cm_bits_mask_and_store, cm_bits_mask_and_retrieve, cm_get_bits_value,
// cm_store_bits_value, cm_read_state_file) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// State machine: the INIT call reads the state table file named by
// `state_file` (cfunc.mod:1688-1790; every analysis re-reads it). A file that
// cannot be opened or read ends the run through cm_cexit(1)
// (cfunc.mod:1701-1705, 1760-1783; xspice/cm/cmutil.c:528-531), which throws
// RunTerminated from CallContext::cm_cexit (plan D9).
//
// The table lives in the instance's MifInstVarData::storage and is freed with
// it, which replaces the MIF_CB_DESTROY callback (cfunc.mod:1585-1605).
//
// This file's cnv_get_spice_value differs from d_source's: it lower-cases a
// suffix only when it is already lower case (`islower_c`, cfunc.mod:410), so
// an upper-case suffix such as "K" scales by 1.0, as in ngspice 47.
#include "event/model.hpp"
#include "event/models/digital/common.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace neospice::event::models::digital {

namespace {

[[maybe_unused]] constexpr bool kEventReadsAnalogState = false;

// ifspec.ifs positions.
constexpr int kIn = 0;
constexpr int kClk = 1;
constexpr int kReset = 2;
constexpr int kOut = 3;
constexpr int kClkDelay = 0;
constexpr int kResetDelay = 1;
constexpr int kStateFile = 2;
constexpr int kResetState = 3;
constexpr int kInputLoad = 4;
constexpr int kClkLoad = 5;
constexpr int kResetLoad = 6;
constexpr int kTable = 0;

constexpr int MAX_STRING_SIZE = 200;  // cfunc.mod:60
constexpr int HEADER = 1;
constexpr int CONTINUATION = 2;

// Dynamic_State_t (cfunc.mod:72-82): event state, byte-copied by the kernel.
struct Dynamic_State_t {
    int current_state;
    int index0;
    int indexN;
};

// State_Table_t (cfunc.mod:84-118). The C arrays are calloc'd to the sizes
// below and the packed short layout is kept.
struct State_Table_t {
    int num_outputs = 0;
    int num_inputs = 0;
    int depth = 0;
    std::vector<int> state;
    std::vector<int> next_state;
    std::vector<short> bits;
    std::vector<short> inputs;
};

enum class TokenType { NoTok, StringTok };

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool is_alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
bool is_sep(char c) { return is_space(c) || c == '=' || c == '(' || c == ')' || c == ','; }

// CNVgettok (cfunc.mod:173-232)
bool cnv_gettok(const char*& s, std::string& token) {
    while (is_sep(*s)) s++;
    if (*s == '\0') return false;
    token.clear();
    while (*s != '\0' && !is_sep(*s)) {
        token.push_back(*s);
        s++;
    }
    while (is_sep(*s)) s++;
    return true;
}

// CNVget_token (cfunc.mod:284-308)
bool cnv_get_token(const char*& s, TokenType& type, std::string& token) {
    if (!cnv_gettok(s, token)) {
        type = TokenType::NoTok;
        return false;
    }
    type = TokenType::StringTok;
    return true;
}

// cnv_get_spice_value (cfunc.mod:364-505)
void cnv_get_spice_value(const std::string& str, double* p_value) {
    constexpr std::size_t kLineT = 82;  // typedef char line_t[82]
    std::size_t len, i;
    char val_str[kLineT];
    char c = ' ';
    char c1;
    double scale_factor;
    double value;

    len = str.size();
    if (len > (kLineT - 1)) len = kLineT - 1;

    for (i = 0; i < len; i++) {
        c = str[i];
        if (is_alpha(c) && (c != 'E') && (c != 'e'))
            break;
        else if (is_space(c))
            break;
        else
            val_str[i] = c;
    }
    val_str[i] = '\0';

    if ((i >= len) || (!is_alpha(c)))
        scale_factor = 1.0;
    else {
        if (std::islower(static_cast<unsigned char>(c)))
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        switch (c) {
        case 't': scale_factor = 1.0e12; break;
        case 'g': scale_factor = 1.0e9; break;
        case 'k': scale_factor = 1.0e3; break;
        case 'u': scale_factor = 1.0e-6; break;
        case 'n': scale_factor = 1.0e-9; break;
        case 'p': scale_factor = 1.0e-12; break;
        case 'f': scale_factor = 1.0e-15; break;
        case 'a': scale_factor = 1.0e-18; break;
        case 'm':
            i++;
            if (i >= len) {
                scale_factor = 1.0e-3;
                break;
            }
            c1 = str[i];
            if (!is_alpha(c1)) {
                scale_factor = 1.0e-3;
                break;
            }
            if (std::islower(static_cast<unsigned char>(c1)))
                c1 = static_cast<char>(std::toupper(static_cast<unsigned char>(c1)));
            if (c1 == 'E')
                scale_factor = 1.0e6;
            else if (c1 == 'I')
                scale_factor = 25.4e-6;
            else
                scale_factor = 1.0e-3;
            break;
        default: scale_factor = 1.0;
        }
    }

    if (std::sscanf(val_str, "%le", &value) < 1) {
        *p_value = 0.0;
        return;
    }
    *p_value = value * scale_factor;
}

// cm_inputs_mask_and_retrieve (cfunc.mod:541-557)
DigitalState cm_inputs_mask_and_retrieve(short base, int bit_offset) {
    int value = 0x0003 & (base >> (bit_offset * 2));
    switch (value) {
    case 0: return DigitalState::Zero;
    case 1: return DigitalState::One;
    default: return DigitalState::Unknown;
    }
}

// cm_set_indices (cfunc.mod:616-653): true on a non-contiguous state.
bool cm_set_indices(Dynamic_State_t* states, const State_Table_t* table) {
    int i, index0_set, indexN_set;

    states->index0 = 0;
    states->indexN = 0;
    index0_set = 0;
    indexN_set = 0;
    (void)indexN_set;

    for (i = 0; i < table->depth; i++) {
        if (table->state[static_cast<std::size_t>(i)] == states->current_state) {
            if (0 == index0_set) {
                states->index0 = i;
                states->indexN = i;
                index0_set = 1;
            }

            if (1 < (i - states->indexN)) {
                /* ERROR!! A state match in a non-contiguous portion of the state file. */
                return true;
            } else {
                states->indexN = i;
            }
        }
    }
    return false;
}

// cm_compare_to_inputs (cfunc.mod:713-745)
int cm_compare_to_inputs(const State_Table_t* table, int index, int bit_number, DigitalState in) {
    int int1, bit_index, bit_offset;
    short base;
    DigitalState out;

    int1 = index * table->num_inputs + bit_number;
    bit_index = int1 >> 3;
    bit_offset = int1 & 7;

    base = table->inputs[static_cast<std::size_t>(bit_index)];

    out = cm_inputs_mask_and_retrieve(base, bit_offset);
    if (out == in) { /* bit matches */
        return 0;
    } else if (out == DigitalState::Unknown) { /* bit compared to is a "don't care" */
        return 0;
    } else { /* no match */
        return 1;
    }
}

// cm_inputs_mask_and_store (cfunc.mod:811-815)
void cm_inputs_mask_and_store(short* base, int bit_offset, int bit_value) {
    *base &= static_cast<short>(~(0x0003 << (bit_offset * 2)));
    *base |= static_cast<short>(bit_value << (bit_offset * 2));
}

// cm_store_inputs_value (cfunc.mod:875-900)
void cm_store_inputs_value(State_Table_t* table, int index, int bit_number, int in_val) {
    int int1, bit_index, bit_offset;
    short base;

    int1 = index * table->num_inputs + bit_number;
    bit_index = int1 >> 3;
    bit_offset = int1 & 7;

    base = table->inputs[static_cast<std::size_t>(bit_index)];
    cm_inputs_mask_and_store(&base, bit_offset, in_val);
    table->inputs[static_cast<std::size_t>(bit_index)] = base;
}

// cm_bits_mask_and_store (cfunc.mod:965-969)
void cm_bits_mask_and_store(short* base, int bit_offset, int bit_value) {
    *base &= static_cast<short>(~(0x000f << (bit_offset * 4)));
    *base |= static_cast<short>(bit_value << (bit_offset * 4));
}

// cm_bits_mask_and_retrieve (cfunc.mod:1030-1095)
void cm_bits_mask_and_retrieve(short base, int bit_offset, Digital* out) {
    int value = 0x000f & (base >> (bit_offset * 4));
    switch (value) {
    case 0: out->state = DigitalState::Zero; out->strength = DigitalStrength::Strong; break;
    case 1: out->state = DigitalState::One; out->strength = DigitalStrength::Strong; break;
    case 2: out->state = DigitalState::Unknown; out->strength = DigitalStrength::Strong; break;
    case 3: out->state = DigitalState::Zero; out->strength = DigitalStrength::Resistive; break;
    case 4: out->state = DigitalState::One; out->strength = DigitalStrength::Resistive; break;
    case 5: out->state = DigitalState::Unknown; out->strength = DigitalStrength::Resistive; break;
    case 6: out->state = DigitalState::Zero; out->strength = DigitalStrength::HiImpedance; break;
    case 7: out->state = DigitalState::One; out->strength = DigitalStrength::HiImpedance; break;
    case 8: out->state = DigitalState::Unknown; out->strength = DigitalStrength::HiImpedance; break;
    case 9: out->state = DigitalState::Zero; out->strength = DigitalStrength::Undetermined; break;
    case 10: out->state = DigitalState::One; out->strength = DigitalStrength::Undetermined; break;
    case 11: out->state = DigitalState::Unknown; out->strength = DigitalStrength::Undetermined; break;
    }
}

// cm_get_bits_value (cfunc.mod:1149-1175)
void cm_get_bits_value(const State_Table_t* table, int index, int bit_number, Digital* out) {
    int int1, bit_index, bit_offset;
    short base;

    int1 = index * table->num_outputs + bit_number;
    bit_index = int1 >> 2;
    bit_offset = int1 & 3;

    base = table->bits[static_cast<std::size_t>(bit_index)];
    cm_bits_mask_and_retrieve(base, bit_offset, out);
}

// cm_store_bits_value (cfunc.mod:1238-1265)
void cm_store_bits_value(State_Table_t* table, int index, int bit_number, int in_val) {
    int int1, bit_index, bit_offset;
    short base;

    int1 = index * table->num_outputs + bit_number;
    bit_index = int1 >> 2;
    bit_offset = int1 & 3;

    base = table->bits[static_cast<std::size_t>(bit_index)];
    cm_bits_mask_and_store(&base, bit_offset, in_val);
    table->bits[static_cast<std::size_t>(bit_index)] = base;
}

// cm_read_state_file (cfunc.mod:1328-1580). `messages` receives what the C
// function prints through cm_message_printf, in order.
int cm_read_state_file(std::FILE* state_file, State_Table_t* table, std::vector<std::string>& messages) {
    int i, j, num_tokens, string_type;
    TokenType type;
    char temp[MAX_STRING_SIZE];
    const char *s, *base_address;
    std::string token;
    double number;
    short bit_value = 0;

    if (!state_file) {
        return 2;
    }

    i = 0;
    while (std::fgets(temp, MAX_STRING_SIZE, state_file) != nullptr) {
        /* Test this string to see if it is whitespace... */
        s = temp;
        base_address = s;
        while (is_space(*s) || (*s == '*')) s++;

        if (*s != '\0') {
            /* This is not a blank line, so process... */
            s = base_address;
            if ('*' != s[0]) {
                /* Count up total number of tokens including \0... */
                j = 0;
                type = TokenType::StringTok;
                while (type != TokenType::NoTok) {
                    cnv_get_token(s, type, token);
                    j++;
                }
                num_tokens = (j - 1);

                /* Valid types: a State Header (state, bits, inputs, "->", next_state:
                   num_inputs + num_outputs + 3 tokens) and a continuation line
                   (inputs, "->", next_state: num_inputs + 2 tokens). */
                if (3 + table->num_inputs + table->num_outputs == num_tokens) {
                    string_type = HEADER;
                } else {
                    if ((2 + table->num_inputs) == num_tokens) {
                        string_type = CONTINUATION;
                    } else { /* Number of tokens is incorrect */
                        messages.push_back(std::string("\nError:\n    Number of tokens is incorrect in line\n    ") +
                                           temp + "\n");
                        return 1;
                    }
                }

                /* reset s to beginning... */
                s = base_address;

                if (HEADER == string_type) { /**** header type loop ****/

                    for (j = 0; j < table->num_inputs + table->num_outputs + 3; j++) {
                        if (!cnv_get_token(s, type, token)) return 1;
                        if (0 == j) { /* obtain state value... */
                            cnv_get_spice_value(token, &number);
                            table->state[static_cast<std::size_t>(i)] = static_cast<int>(number);
                        } else { /* obtain each bit value & set bits entry */

                            if (table->num_outputs >= j) {
                                bit_value = 12;

                                if (token == "0s") bit_value = 0;
                                if (token == "1s") bit_value = 1;
                                if (token == "Us") bit_value = 2;
                                if (token == "0r") bit_value = 3;
                                if (token == "1r") bit_value = 4;
                                if (token == "Ur") bit_value = 5;
                                if (token == "0z") bit_value = 6;
                                if (token == "1z") bit_value = 7;
                                if (token == "Uz") bit_value = 8;
                                if (token == "0u") bit_value = 9;
                                if (token == "1u") bit_value = 10;
                                if (token == "Uu") bit_value = 11;

                                if (12 == bit_value) {
                                    messages.push_back("\nError:\n    Token " + token + " is unknown in line\n    " +
                                                       temp + "\n");
                                    return 1;
                                } else {
                                    cm_store_bits_value(table, i, j - 1, bit_value);
                                }
                            } else { /* obtain inputs info... */
                                int idx;
                                if (table->num_outputs + table->num_inputs >= j) {
                                    bit_value = 3;

                                    if (token == "0") bit_value = 0;
                                    if (token == "1") bit_value = 1;
                                    if (token == "x") bit_value = 2;
                                    if (token == "X") bit_value = 2;

                                    if (3 == bit_value) {
                                        messages.push_back("Bit value " + token + " is unknown in line\n   " + temp +
                                                           "\n");
                                        return 1;
                                    } else {
                                        idx = j - 1 - table->num_outputs;
                                        cm_store_inputs_value(table, i, idx, bit_value);
                                    }
                                } else { /* obtain next_state value */
                                    idx = 1 + table->num_outputs + table->num_inputs;
                                    if (idx == j) {
                                        /* skip the "->" token */
                                    } else {
                                        cnv_get_spice_value(token, &number);
                                        table->next_state[static_cast<std::size_t>(i)] = static_cast<int>(number);
                                    }
                                }
                            }
                        }
                    }
                } else { /**** continuation type loop ****/
                    /* set state value to previous state value. (A continuation as the
                     * first line reads state[-1] in C; that read is undefined and is
                     * given 0 here.) */
                    table->state[static_cast<std::size_t>(i)] = (i > 0) ? table->state[static_cast<std::size_t>(i - 1)] : 0;
                    /* "set bits values to previous bits values": the C code stores the
                     * current bit_value, the last value any earlier token left in it. */
                    for (j = 0; j < table->num_outputs; j++) {
                        cm_store_bits_value(table, i, j, bit_value);
                    }
                    for (j = 0; j < (2 + table->num_inputs); j++) {
                        if (!cnv_get_token(s, type, token)) return 1;
                        if (j < table->num_inputs) {
                            bit_value = 3;

                            if (token == "0") bit_value = 0;
                            if (token == "1") bit_value = 1;
                            if (token == "x") bit_value = 2;
                            if (token == "X") bit_value = 2;

                            if (3 == bit_value) {
                                return 1;
                            } else {
                                cm_store_inputs_value(table, i, j, bit_value);
                            }
                        } else { /* obtain next_state value */
                            if (table->num_inputs == j) {
                                /* skip the "->" token */
                            } else {
                                cnv_get_spice_value(token, &number);
                                table->next_state[static_cast<std::size_t>(i)] = static_cast<int>(number);
                            }
                        }
                    }
                }
                i++;
            }
        }
    }
    return 0;
}

class DState final : public EventModel {
public:
    // cm_d_state (cfunc.mod:1658-2008)
    void call(CallContext& ctx) const override {
        int i, j, err = 0;
        State_Table_t* table;
        Dynamic_State_t *states, *states_old;
        Digital in, out;
        DigitalState *clk, *clk_old, *reset, *reset_old;

        const char* index_error =
            "\nERROR\n  D_STATE: An error exists in the ordering of states "
            "values\n  in the states->state[] array. This is usually caused\n"
            " by non-contiguous state definitions in the state.in file.\n";

        /****** Setup required state variables ******/

        if (ctx.init()) { /* initial pass */
            std::FILE* state_file;
            char temp[MAX_STRING_SIZE];
            const char* s;

            const char* open_error = "\nError:\n  D_STATE: failed to open state file.\n";
            const char* loading_error = "\nError:\n  D_STATE: state file was not read successfully.\n  ";

            /*** open file and count the number of vectors in it ***/
            state_file = ctx.fopen_with_path(ctx.param_string(kStateFile).c_str(), "r");
            if (!state_file) {
                ctx.message_send(open_error);
                ctx.cm_cexit(1);
            }

            /* Allocate storage for the state transition table. */
            auto owned = std::make_shared<State_Table_t>();
            table = owned.get();
            ctx.static_var_inst(kTable).storage = owned;
            ctx.static_var(kTable).pvalue = table;

            /* increment counter if not a comment until EOF reached... */
            i = 0;
            s = temp;
            if (state_file != nullptr)
                while (std::fgets(temp, MAX_STRING_SIZE, state_file) != nullptr) {
                    s = temp;
                    if ('*' != s[0]) {
                        while (is_space(*s) || (*s == '*')) s++;
                        if (*s != '\0') i++;
                    }
                }

            /* Store depth value */
            table->depth = i;

            /* Retrieve widths for bits[] and inputs[] */
            table->num_inputs = ctx.port_size(kIn);
            table->num_outputs = ctx.port_size(kOut);

            /* Assign storage for arrays to pointers in state table. */
            table->state.assign(static_cast<std::size_t>(table->depth + 1), 0);
            table->bits.assign(static_cast<std::size_t>(table->num_outputs * table->depth / 4 + 1), 0);
            table->inputs.assign(static_cast<std::size_t>(table->num_inputs * table->depth / 8 + 1), 0);
            table->next_state.assign(static_cast<std::size_t>(table->depth + 1), 0);
            /* CALLBACK = callback: the table is freed with the instance. */

            /*** allocate storage for *states... ***/
            ctx.event_alloc(0, static_cast<int>(sizeof(Dynamic_State_t)));

            /*** allocate storage for *clk, *clk_old, *reset & *reset_old... ***/
            ctx.event_alloc(1, static_cast<int>(sizeof(DigitalState)));
            ctx.event_alloc(2, static_cast<int>(sizeof(DigitalState)));

            clk = clk_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            *clk = DigitalState::Zero;
            reset = reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            *reset = DigitalState::Zero;

            /*** read the file ***/
            std::vector<std::string> messages;
            if (state_file) {
                std::rewind(state_file);
                err = cm_read_state_file(state_file, table, messages);
            } else {
                err = 2;
            }
            // cm_message_printf of cm_read_state_file, sent before the caller's own text.
            for (const std::string& m : messages) ctx.message_send(m);

            if (err == 1) /* Problem occurred in load. */
                ctx.message_send(loading_error);
            else if (err == 2) /* Problem opening the state file. */
                ctx.message_send(open_error);

            if (err > 0) {
                /* Reset arrays to zero */
                for (i = 0; i < table->depth; i++) {
                    table->state[static_cast<std::size_t>(i)] = 0;
                    table->next_state[static_cast<std::size_t>(i)] = 0;
                }
                for (i = 0; i < (table->num_outputs * table->depth) / 4; i++)
                    table->bits[static_cast<std::size_t>(i)] = 0;
                for (i = 0; i < (table->num_inputs * table->depth) / 8; i++)
                    table->inputs[static_cast<std::size_t>(i)] = 0;
                if (state_file) std::fclose(state_file);
                ctx.cm_cexit(1);
            }

            /* close state_file */
            if (state_file) std::fclose(state_file);

            /* declare load values */
            for (i = 0; i < table->num_inputs; i++) {
                ctx.load(kIn, i) = ctx.param_real(kInputLoad);
            }

            ctx.load(kClk) = ctx.param_real(kClkLoad);

            if (!ctx.port_null(kReset)) {
                ctx.load(kReset) = ctx.param_real(kResetLoad);
            }
        } else { /**** Retrieve previous values ****/

            table = static_cast<State_Table_t*>(ctx.static_var(kTable).pvalue);
            clk = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            clk_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));

            reset = static_cast<DigitalState*>(ctx.event_get_ptr(2, 0));
            reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(2, 1));
        }

        states = static_cast<Dynamic_State_t*>(ctx.event_get_ptr(0, 0));
        states_old = static_cast<Dynamic_State_t*>(ctx.event_get_ptr(0, 1));
        (void)states_old;

        /******* Determine analysis type and output appropriate values *******/

        if (0.0 == ctx.time()) { /****** DC analysis...output w/o delays ******/
            /* set current state to default */
            states->current_state = ctx.param_int(kResetState);

            /* set indices for this state */
            err = cm_set_indices(states, table);
            if (err == 1) {
                ctx.message_send(index_error);
                return;
            }

            /* Output new values... */
            for (i = 0; i < table->num_outputs; i++) {
                /* retrieve output value */
                cm_get_bits_value(table, states->index0, i, &out);

                ctx.output_state(kOut, i) = out.state;
                ctx.output_strength(kOut, i) = out.strength;
            }
        } else { /****** Transient Analysis ******/

            /*** load current input values if reset is not connected, set to zero... ***/
            *clk = ctx.input_state(kClk);

            if (ctx.port_null(kReset)) {
                *reset = *reset_old = DigitalState::Zero;
            } else {
                *reset = ctx.input_state(kReset);
            }

            /***** Find input that has changed... *****/

            /**** Test reset value for change ****/
            if (*reset != *reset_old) { /* either reset or reset release */
                switch (*reset) {
                case DigitalState::One:
                    states->current_state = ctx.param_int(kResetState);

                    /* set indices for this state */
                    err = cm_set_indices(states, table);
                    if (err == 1) {
                        ctx.message_send(index_error);
                        return;
                    }

                    /* Output new values... */
                    for (i = 0; i < table->num_outputs; i++) {
                        /* retrieve output value */
                        cm_get_bits_value(table, states->index0, i, &out);

                        ctx.output_state(kOut, i) = out.state;
                        ctx.output_strength(kOut, i) = out.strength;
                        ctx.output_delay(kOut, i) = ctx.param_real(kResetDelay);
                    }
                    break;

                case DigitalState::Zero:
                case DigitalState::Unknown:
                    /* output remains at current value */
                    for (i = 0; i < table->num_outputs; i++) {
                        ctx.output_changed(kOut, i) = false;
                    }
                    break;
                }
            } else {
                if (DigitalState::One != *reset) {
                    /**** model is not held to reset value ****/
                    /**** Test clk value for change ****/
                    if (*clk != *clk_old) { /* clock or clock release */
                        switch (*clk) {
                        case DigitalState::One:

                            /** active edge...need to find out if a match exists between the
                             * current inputs and any of the inputs which drive the state
                             * machine to the next state...if so, we need to retrieve that
                             * state value, and set the new index boundaries... **/

                            /* for each of the entries for the current_state... */
                            for (i = states->index0; i <= states->indexN; i++) {
                                /* first set err to zero... */
                                err = 0;

                                /* for each bit of the inputs value for this entry...*/
                                for (j = 0; j < table->num_inputs; j++) {
                                    /* retrieve the current input bit... */
                                    in.state = ctx.input_state(kIn, j);

                                    /* ...& compare to the corresponding inputs[i] value. */
                                    err = cm_compare_to_inputs(table, i, j, in.state);

                                    /* break if comparison was no-good... */
                                    if (0 != err) break;
                                }

                                /* if the comparison of the entire input word was good,
                                   break out of this loop too... */
                                if (0 == err) break;
                            }

                            /* if err == 0, then a match was found...otherwise, we will
                               not change states... */
                            if (0 == err) {
                                /* use "i" to retrieve the next state value: store this
                                   into current_state... */
                                states->current_state = table->next_state[static_cast<std::size_t>(i)];

                                /* set indices for this new state */
                                err = cm_set_indices(states, table);
                                if (err == 1) {
                                    ctx.message_send(index_error);
                                    return;
                                }

                                /* Output new values... */
                                for (i = 0; i < table->num_outputs; i++) {
                                    /* retrieve output value */
                                    cm_get_bits_value(table, states->index0, i, &out);
                                    ctx.output_state(kOut, i) = out.state;
                                    ctx.output_strength(kOut, i) = out.strength;
                                    ctx.output_delay(kOut, i) = ctx.param_real(kClkDelay);
                                }
                            } else { /* no change in state or in output */
                                for (i = 0; i < table->num_outputs; i++) {
                                    ctx.output_changed(kOut, i) = false;
                                }
                            }

                            break;

                        case DigitalState::Zero:
                        case DigitalState::Unknown:

                            /* no change in state or in output */
                            for (i = 0; i < table->num_outputs; i++) {
                                ctx.output_changed(kOut, i) = false;
                            }

                            break;
                        }
                    } else { /* input value must have changed...return previous output value. */

                        for (i = 0; i < table->num_outputs; i++) {
                            ctx.output_changed(kOut, i) = false;
                        }
                    }
                } else { /* Reset is active...return previous output values. */

                    for (i = 0; i < table->num_outputs; i++) {
                        ctx.output_changed(kOut, i) = false;
                    }
                }
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_state() { return std::make_unique<DState>(); }

}  // namespace neospice::event::models::digital
