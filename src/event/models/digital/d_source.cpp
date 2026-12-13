// Translated from ngspice 47 src/xspice/icm/digital/d_source/cfunc.mod
// (cm_d_source and its static helpers CNVgettok, CNVget_token,
// cnv_get_spice_value, cm_source_retrieve, cm_get_source_value,
// cm_read_source) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Digital source: the INIT call reads the table file named by `input_file`
// into the instance's static storage (cfunc.mod:948-1066), so every analysis
// re-reads it (INIT runs per analysis). Handles are opened and closed inside
// that call. The table is owned by the instance's MifInstVarData::storage
// and freed with it, which replaces cm_d_source_callback / free_local_data
// (cfunc.mod:872-882, 1196-1212).
//
// Plan D9 and docs/evidence/mixed-signal/phase6-defects/README.md item 5: the
// C code reads all_timepoints[*row_index] out of bounds when the file has no
// data rows (depth 0, cfunc.mod:1087). The branch it takes is the one the
// model provides for an empty table, so the translation tests `depth` before
// each table read and gives that result: outputs Uu, nothing queued.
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
constexpr int kOut = 0;
constexpr int kInputFile = 0;
constexpr int kLocdata = 0;

constexpr int MAX_STRING_SIZE = 1024;  // cfunc.mod:67
constexpr char DIR_PATHSEP = '/';      // cfunc.mod:73-77 (non-Windows)

// Local_Data_t (cfunc.mod:83-100). `all_data` holds only the rows read so far
// (the C code mallocs one row at a time and tracks imal); the freed-row
// bookkeeping has no counterpart.
struct LocalData {
    int width = 0;
    int depth = 0;
    std::vector<double> all_timepoints;
    std::vector<std::vector<char>> all_data;
    bool init_ok = false;
};

enum class TokenType { NoTok, StringTok };

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool is_alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }

bool is_sep(char c) { return is_space(c) || c == '=' || c == '(' || c == ')' || c == ','; }

// CNVgettok (cfunc.mod:132-196): returns false at the end of the string.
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

// CNVget_token (cfunc.mod:231-258)
bool cnv_get_token(const char*& s, TokenType& type, std::string& token) {
    if (!cnv_gettok(s, token)) {
        type = TokenType::NoTok;
        return false;
    }
    type = TokenType::StringTok;
    return true;
}

// cnv_get_spice_value (cfunc.mod:293-420). The C code returns FAIL for an
// unparsable number and sets *p_value to 0.0; every caller ignores the status.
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
        if (std::isupper(static_cast<unsigned char>(c)))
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

// cm_source_retrieve (cfunc.mod:455-523)
void cm_source_retrieve(char val, Digital* out) {
    int value = static_cast<int>(val);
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

// cm_get_source_value (cfunc.mod:566-574)
void cm_get_source_value(int row, int bit_number, const std::vector<std::vector<char>>& all_data,
                         Digital* out) {
    char val = all_data[static_cast<std::size_t>(row)][static_cast<std::size_t>(bit_number)];
    cm_source_retrieve(val, out);
}

// cm_read_source (cfunc.mod:620-765)
int cm_read_source(std::FILE* source, LocalData* loc) {
    int i, j, num_tokens;
    TokenType type;
    char temp[MAX_STRING_SIZE];
    const char *s, *base_address;
    std::string token;
    double number;
    char bit_value;

    i = 0;
    s = temp;
    while (std::fgets(temp, MAX_STRING_SIZE, source) != nullptr) {
        s = temp;
        /* Test this string to see if it is whitespace... */
        base_address = s;
        while (is_space(*s) || (*s == '*')) s++;

        if (*s != '\0') { /* This is not a blank line, so process... */
            s = base_address;

            if ('*' != s[0]) {
                /* Count up total number of tokens including \0... */
                j = 0;
                type = TokenType::StringTok;
                while (type != TokenType::NoTok) {
                    cnv_get_token(s, type, token);
                    j++;
                }
                num_tokens = j;

                /* If this number is incorrect, return with an error */
                if ((loc->width + 2) != num_tokens) {
                    return 2;
                }

                /* reset s to beginning... */
                s = base_address;

                /* set storage space for bits in a row and set them to 0 */
                loc->all_data[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(loc->width), 0);

                /** Retrieve each token, analyze, and store the timepoint and bit information **/
                for (j = 0; j < (loc->width + 1); j++) {
                    if (!cnv_get_token(s, type, token)) return 4;

                    if (0 == j) { /* obtain timepoint value... */
                        cnv_get_spice_value(token, &number);
                        loc->all_timepoints[static_cast<std::size_t>(i)] = number;

                        /* provided this is not the first timepoint to be written... */
                        if (0 != i) {
                            /* if current timepoint value is not greater than the previous
                               value, then return with an error message... */
                            if (loc->all_timepoints[static_cast<std::size_t>(i)] <=
                                loc->all_timepoints[static_cast<std::size_t>(i - 1)]) {
                                return 3;
                            }
                        }
                    } else { /* obtain each bit value & set bits entry */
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

                        /* if this bit was not recognized, return with an error */
                        if (12 == bit_value) {
                            return 4;
                        } else { /* need to store this value in the all_data[] array */
                            loc->all_data[static_cast<std::size_t>(i)][static_cast<std::size_t>(j - 1)] = bit_value;
                        }
                    }
                }
                i++;
            }
        }
    }
    return 0;
}

class DSource final : public EventModel {
public:
    // cm_d_source (cfunc.mod:932-1190)
    void call(CallContext& ctx) const override {
        int i, err;
        int *row_index, *row_index_old;
        LocalData* loc;
        std::FILE* source;
        Digital out;
        char temp[MAX_STRING_SIZE];
        const char* s;
        volatile double test_double;
        const char* loading_error = "\nERROR **\n D_SOURCE: source.in file was not read successfully. \n";

        if (ctx.init()) { /* initial pass */
            /*** open file and count the number of vectors in it ***/
            const std::string& filename = ctx.param_string(kInputFile);
            source = ctx.fopen_with_path(filename.c_str(), "r");

            if (!source) {
                const std::string* lbuffer = ctx.files().input_dir ? &*ctx.files().input_dir : nullptr;
                if (lbuffer && !lbuffer->empty()) {
                    std::string p = *lbuffer + DIR_PATHSEP + filename;
                    source = std::fopen(p.c_str(), "r");
                }
                if (!source)
                    ctx.message_send("cannot open file " + filename);  // cm_message_printf
            }

            /* increment counter if not a comment until EOF reached... */
            i = 0;
            if (source) {
                s = temp;
                while (std::fgets(temp, MAX_STRING_SIZE, source) != nullptr) {
                    s = temp;
                    if ('*' != s[0]) {
                        while (is_space(*s) || (*s == '*')) s++;
                        if (*s != '\0') i++;
                    }
                }
            }

            /*** allocate static storage for *loc ***/
            auto owned = std::make_shared<LocalData>();
            loc = owned.get();
            ctx.static_var_inst(kLocdata).storage = owned;
            ctx.static_var(kLocdata).pvalue = loc;
            /* CALLBACK = cm_d_source_callback: the table is freed with the instance. */

            /*** allocate storage for *index, *bits & *timepoint ***/
            ctx.event_alloc(0, static_cast<int>(sizeof(int)));
            ctx.event_alloc(1, ctx.port_size(kOut) * static_cast<int>(sizeof(char)));
            ctx.event_alloc(2, static_cast<int>(sizeof(double)));

            /**** Get all pointers again (to avoid realloc problems) ****/
            row_index = row_index_old = static_cast<int*>(ctx.event_get_ptr(0, 0));

            /* Initialize info values... */
            *row_index = 0;
            loc->depth = i;

            /* Retrieve width of the source */
            loc->width = ctx.port_size(kOut);

            /*** allocate storage for **all_data, & *all_timepoints ***/
            loc->all_timepoints.assign(static_cast<std::size_t>(i), 0.0);
            loc->all_data.assign(static_cast<std::size_t>(i), std::vector<char>());

            if (source) {
                std::rewind(source);
                err = cm_read_source(source, loc);
            } else {
                err = 1;
            }

            if (err) { /* problem occurred in load...send error msg. */
                ctx.message_send(loading_error);

                switch (err) {
                case 2:
                    ctx.message_send(" d_source word length and number of columns in file differ.\n");
                    break;
                case 3:
                    ctx.message_send(" Time values in first column have to increase monotonically.\n");
                    break;
                case 4:
                    ctx.message_send(" Unknown bit value.\n");
                    break;
                default:
                    break;
                }
            }

            /* close source file */
            if (source) std::fclose(source);

            if (err > 0) {
                loc->init_ok = false;
                ctx.message_send(" dsource will return only its initial state.\n");
                return;
            } else
                loc->init_ok = true;
        } else { /*** Retrieve previous values ***/

            /** Retrieve info... **/
            row_index = static_cast<int*>(ctx.event_get_ptr(0, 0));
            row_index_old = static_cast<int*>(ctx.event_get_ptr(0, 1));

            loc = static_cast<LocalData*>(ctx.static_var(kLocdata).pvalue);

            if (!loc->init_ok) return;

            /* Set old values to new... */
            *row_index = *row_index_old;

            /** Retrieve bits... **/
            char* bits = static_cast<char*>(ctx.event_get_ptr(1, 0));
            char* bits_old = static_cast<char*>(ctx.event_get_ptr(1, 1));

            for (i = 0; i < ctx.port_size(kOut); i++) bits[i] = bits_old[i];

            /** Retrieve timepoints... (cfunc.mod:1034-1041: the pointers are
             * fetched and `timepoint = timepoint_old` has no effect.) **/
            (void)ctx.event_get_ptr(2, 0);
            (void)ctx.event_get_ptr(2, 1);
        }

        // all_timepoints[row], with the depth tested before the read (plan D9):
        // a row outside the table reads as 0.0.
        auto timepoint_at = [loc](int row) -> double {
            if (row < 0 || row >= loc->depth) return 0.0;
            return loc->all_timepoints[static_cast<std::size_t>(row)];
        };

        /*** For the case of TIME==0.0, set special breakpoint ***/

        if (0.0 == ctx.time()) {
            test_double = timepoint_at(*row_index);
            if (0.0 == test_double && loc->depth > 0) { /* Set DC value */

                /* reset current breakpoint */
                test_double = timepoint_at(*row_index);
                if (test_double != 0) ctx.event_queue(test_double);

                /* Output new values... */
                for (i = 0; i < loc->width; i++) {
                    /* retrieve output value */
                    cm_get_source_value(*row_index, i, loc->all_data, &out);

                    ctx.output_state(kOut, i) = out.state;
                    ctx.output_strength(kOut, i) = out.strength;
                }

                /* increment breakpoint */
                (*row_index)++;

                /* set next breakpoint as long as depth has not been exceeded */
                if (*row_index < loc->depth) {
                    test_double = timepoint_at(*row_index) - 1.0e-10;
                    ctx.event_queue(test_double);
                }
            } else { /* Set breakpoint for first time index */

                /* set next breakpoint as long as depth has not been exceeded */
                if (*row_index < loc->depth) {
                    test_double = timepoint_at(*row_index) - 1.0e-10;
                    ctx.event_queue(test_double);
                }
                for (i = 0; i < loc->width; i++) {
                    ctx.output_state(kOut, i) = DigitalState::Unknown;
                    ctx.output_strength(kOut, i) = DigitalStrength::Undetermined;
                }
            }
        } else {
            /*** Retrieve last index value and branch to appropriate routine based on the
             *** last breakpoint's relationship to the current time value. ***/

            test_double = timepoint_at(*row_index) - 1.0e-10;

            if (ctx.time() < test_double) { /* Breakpoint has not occurred */

                /** Output hasn't changed...do nothing this time. **/
                for (i = 0; i < loc->width; i++) {
                    ctx.output_changed(kOut, i) = false;
                }

                if (*row_index < loc->depth) {
                    test_double = timepoint_at(*row_index) - 1.0e-10;
                    ctx.event_queue(test_double);
                }
            } else /* Breakpoint has been reached or exceeded */

                if (ctx.time() == test_double) { /* Breakpoint reached */

                /* reset current breakpoint */
                test_double = timepoint_at(*row_index) - 1.0e-10;
                if (ctx.time() != test_double) ctx.event_queue(test_double);

                /* Output new values... */
                for (i = 0; i < loc->width; i++) {
                    /* retrieve output value */
                    cm_get_source_value(*row_index, i, loc->all_data, &out);

                    ctx.output_state(kOut, i) = out.state;
                    ctx.output_delay(kOut, i) = 1.0e-10;
                    ctx.output_strength(kOut, i) = out.strength;
                }

                /* increment breakpoint */
                (*row_index)++;

                /* set next breakpoint as long as depth has not been exceeded */
                if (*row_index < loc->depth) {
                    test_double = timepoint_at(*row_index) - 1.0e-10;
                    ctx.event_queue(test_double);
                }
            } else { /* Last source file breakpoint has been exceeded...
                        do not change the value of the output */

                for (i = 0; i < loc->width; i++) {
                    ctx.output_changed(kOut, i) = false;
                }
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_source() { return std::make_unique<DSource>(); }

}  // namespace neospice::event::models::digital
