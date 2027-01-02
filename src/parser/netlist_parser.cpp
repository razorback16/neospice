#include "parser/netlist_parser.hpp"
#include <string_view>
#include <deque>
#include <bit>
#include <array>
#include <charconv>
#include <cstdarg>
#include <functional>
#include "parser/tokenizer.hpp"
#include "parser/subcircuit.hpp"
#include "parser/string_params.hpp"
#include "parser/subcircuit_expand.hpp"
#include "parser/conditionals.hpp"
#include "parser/temper_params.hpp"
#include "parser/meas_current.hpp"
#include "parser/passive_compat.hpp"
#include "parser/expression.hpp"
#include "parser/model_cards.hpp"
#include "parser/mos_binning.hpp"
#include "parser/temperature_model_card.hpp"
#include "devices/device_registry.hpp"
#include "devices/frontend_scale.hpp"
#include "devices/resistor.hpp"
#include "devices/resistor_model.hpp"
#include "devices/capacitor.hpp"
#include "devices/capacitor_model.hpp"
#include "devices/inductor.hpp"
#include "devices/inductor_model.hpp"
#include "devices/coupled_inductor.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/vcvs.hpp"
#include "devices/vccs.hpp"
#include "devices/ccvs.hpp"
#include "devices/cccs.hpp"
#include "devices/switch.hpp"
#include "devices/vcvs_nonlinear.hpp"
#include "devices/vccs_nonlinear.hpp"
#include "devices/ccvs_nonlinear.hpp"
#include "devices/cccs_nonlinear.hpp"
#include "devices/xspice_pwl.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "devices/xspice_xfer.hpp"
#include "event/elaborate.hpp"
#include "event/external_code.hpp"
#include "event/models/registry.hpp"
#include "parser/front_end_variables.hpp"
#include "parser/freq_card.hpp"
#include <optional>
#include "devices/tline.hpp"
#include "devices/ltra.hpp"
#include "devices/cpl.hpp"
#include "devices/txl.hpp"
#include "devices/urc.hpp"
#include "devices/asrc/asrc_device.hpp"
#include <algorithm>
#include <functional>
#include <cctype>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace neospice {

// A card of the circuit that cannot be built as written. It is input the
// circuit uses, so the parse fails: dropping the card would simulate a
// partial circuit (docs/source-compatibility.md, "Input errors").
[[noreturn]] __attribute__((format(printf, 1, 2)))
static void card_error(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    throw ParseError(buf);
}

static void refuse_event_instances(const ParseState& state);
static void parse_urc_card(ParseState& state, const TokenizedLine& line, const ModelCard* model);
using ModelFinder = std::function<const ModelCard*(const std::string&)>;
static void parse_txl_card(ParseState& state, const TokenizedLine& line, const ModelFinder& find);
static void parse_cpl_card(ParseState& state, const TokenizedLine& line, const ModelFinder& find);
static void parse_xspice_a_card(ParseState& state, const TokenizedLine& line);

// A card at the top level of a file read through .include or .lib. If it
// cannot be built, it is library text that the circuit does not use, so the
// error is a warning and the card is ignored (docs/source-compatibility.md,
// "Input errors"). Cards of the deck itself and cards of an instantiated
// subcircuit body (hierarchical names) stay fatal.
static bool unused_library_card(const TokenizedLine& line) {
    return line.library_text && line.designator_pos == 0;
}

static void warn_unused_library_card(const std::string& error) {
    std::fprintf(stderr,
                 "Warning: %s — ignored: the card is at the top level of an included "
                 "file and cannot be built\n",
                 error.c_str());
}

// What pass 2 has built before a card, so that a top-level library card that
// fails part way through can be taken back. A card that already added a
// device is not taken back; its error stays fatal.
namespace {
struct CardCheckpoint {
    int32_t nodes = 0;
    std::size_t devices = 0;
    std::size_t ccvs = 0, cccs = 0, poly_ccvs = 0, poly_cccs = 0, coupled = 0;
    std::size_t vswitches = 0, cswitches = 0, ltras = 0, urcs = 0, asrcs = 0;
    std::size_t txls = 0;
    std::size_t cpls = 0;
    std::unordered_map<char, std::size_t> parsed;
};
} // namespace

// ngspice 47 creates a device type's model when the first instance names
// it (INPgetMod; the type's default model is created the same way) and
// links each new model and each new instance at its list head. `key` names
// the model within the device type. Circuit::rebuild_device_load_order()
// turns the two counters into 47's setup/load order.
static void set_model_setup_order(ParseState& state, Device& dev, const std::string& key) {
    auto [it, inserted] = state.setup_model_order.emplace(key, state.next_setup_model_order);
    if (inserted) ++state.next_setup_model_order;
    dev.set_ngspice_setup_order(it->second, state.next_setup_instance_order++);
}

// INPpas4 (inppas4.c): `.options cshunt` adds a capacitor of the default model
// from each node of the deck to ground. Device-internal nodes do not exist yet.
static void add_cshunt_capacitors(ParseState& state) {
    if (state.cshunt == 0.0) return;
    const int32_t nodes = state.ckt.num_nodes();
    int added = 0;
    for (int32_t i = 0; i < nodes; ++i) {
        const std::string name = "capac" + std::to_string(i + 1) + "shunt";
        if (state.ckt.find_device_ptr(name)) {
            std::fprintf(stderr, "WARNING: non-cshunt instance %s already exists\n", name.c_str());
            continue;
        }
        auto c = std::make_unique<Capacitor>(name, i, GROUND_INTERNAL, state.cshunt);
        set_model_setup_order(state, *c, "c:");
        state.ckt.add_device(std::move(c));
        ++added;
    }
    std::fprintf(stderr, "Option cshunt: %d capacitors added with %g F each\n", added, state.cshunt);
}

static CardCheckpoint card_checkpoint(const ParseState& state) {
    CardCheckpoint cp;
    cp.nodes = state.ckt.num_nodes();
    cp.devices = state.ckt.devices().size();
    cp.ccvs = state.deferred_ccvs.size();
    cp.cccs = state.deferred_cccs.size();
    cp.poly_ccvs = state.deferred_poly_ccvs.size();
    cp.poly_cccs = state.deferred_poly_cccs.size();
    cp.coupled = state.deferred_coupled_inductors.size();
    cp.vswitches = state.deferred_vswitches.size();
    cp.cswitches = state.deferred_cswitches.size();
    cp.ltras = state.deferred_ltras.size();
    cp.urcs = state.deferred_urcs.size();
    cp.txls = state.deferred_txls.size();
    cp.cpls = state.deferred_cpls.size();
    cp.asrcs = state.deferred_asrcs.size();
    for (const auto& [prefix, elements] : state.parsed_elements)
        cp.parsed[prefix] = elements.size();
    return cp;
}

template <typename T>
static void truncate_to(std::vector<T>& v, std::size_t n) {
    if (v.size() > n) v.erase(v.begin() + static_cast<std::ptrdiff_t>(n), v.end());
}

// Take back what the card added since `cp`. Returns false if it cannot.
static bool restore_card_checkpoint(ParseState& state, const CardCheckpoint& cp) {
    if (state.ckt.devices().size() != cp.devices) return false;
    truncate_to(state.deferred_ccvs, cp.ccvs);
    truncate_to(state.deferred_cccs, cp.cccs);
    truncate_to(state.deferred_poly_ccvs, cp.poly_ccvs);
    truncate_to(state.deferred_poly_cccs, cp.poly_cccs);
    truncate_to(state.deferred_coupled_inductors, cp.coupled);
    truncate_to(state.deferred_vswitches, cp.vswitches);
    truncate_to(state.deferred_cswitches, cp.cswitches);
    truncate_to(state.deferred_ltras, cp.ltras);
    truncate_to(state.deferred_urcs, cp.urcs);
    truncate_to(state.deferred_txls, cp.txls);
    truncate_to(state.deferred_cpls, cp.cpls);
    truncate_to(state.deferred_asrcs, cp.asrcs);
    for (auto& [prefix, elements] : state.parsed_elements) {
        const auto it = cp.parsed.find(prefix);
        truncate_to(elements, it == cp.parsed.end() ? 0 : it->second);
    }
    state.ckt.discard_nodes_from(cp.nodes);
    return true;
}

// The word INPgetTok (spicelib/parser/inpgtok.c) reads from the start of
// `text`: it stops at a separator, at '*', '/' or '^', and at a '+' or '-'
// that follows a digit-less or completed number.
static std::string inp_get_tok_word(const std::string& text) {
    size_t end = 0;
    int signstate = 0;
    for (; end < text.size(); ++end) {
        const char c = text[end];
        if (c == ' ' || c == '\t' || c == '\r' || c == '=' || c == '(' || c == ')' ||
            c == ',' || c == '*' || c == '/' || c == '^')
            break;
        if (c == '+' || c == '-') {
            if (signstate == 1 || signstate == 3) break;
            signstate += 1;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
            signstate = signstate > 1 ? 3 : 1;
        else if (std::tolower(static_cast<unsigned char>(c)) == 'e' && signstate == 1)
            signstate = 2;
        else
            signstate = 3;
    }
    if (end == 0 && !text.empty()) end = 1;
    return text.substr(0, end);
}

// ngspice 47 INPdevParse (spicelib/parser/inpdpar.c) looks every keyword
// after the device value up in the device's instance parameter table and
// fails the card with "unknown parameter (name)" when it is absent. These
// are the settable keywords of RESpTable (res.c), CAPpTable (cap.c) and
// INDpTable (ind.c). RAC= on a resistor is a named neospice extension
// (docs/source-compatibility.md).
static size_t check_instance_keywords(const TokenizedLine& line, size_t from,
                                      std::initializer_list<const char*> keywords) {
    for (size_t k = from; k < line.tokens.size(); ++k) {
        const std::string& tok = line.tokens[k];
        const size_t eq = tok.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        std::string key = tok.substr(0, eq);
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        bool known = false;
        for (const char* kw : keywords) known = known || key == kw;
        if (known) continue;
        // inp_dodeck (frontend/inp.c): a card whose text holds ".model" only
        // warns. The device stays, with the keywords read before the error.
        std::string text;
        for (const auto& t : line.tokens) text += (text.empty() ? "" : " ") + t;
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (text.find(".model") == std::string::npos)
            card_error("Line %d: %s: unknown parameter (%s)", line.line_number,
                       line.tokens[0].c_str(), key.c_str());
        std::fprintf(stderr, "Warning: Model issue on line %d :\n  %.72s ...\n  unknown parameter (%s)\n",
                     line.line_number, text.c_str(), key.c_str());
        return k;
    }
    return line.tokens.size();
}

// ngspice 47 INP2R (inp2r.c), INP2C (inp2c.c) and INP2L (inp2l.c): the token
// after the value names a model (on a C or L card only a model named before
// the value is read; one after it is an unknown instance parameter). When it
// is a defined model of another type
// the card fails with "incorrect model type" and no instance is made; its
// nodes are already entered. inp_dodeck (frontend/inp.c) reports that as a
// warning when the card text holds ".model", otherwise as a fatal error.
// Returns true when the card is dropped with a warning.
template <class Ensure>
static bool drop_for_wrong_model_type(ParseState& state, const TokenizedLine& line,
                                      size_t model_index, const char* want_type,
                                      const char* message, Ensure ensure) {
    if (model_index >= line.tokens.size()) return false;
    const std::string& tok = line.tokens[model_index];
    if (tok.empty() || tok.find('=') != std::string::npos) return false;
    std::string lc = tok;
    std::transform(lc.begin(), lc.end(), lc.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    // The device letter is the model token's own default ("r", "c", "l").
    if (lc == want_type) return false;
    if (state.model_raw.find(lc) == state.model_raw.end()) return false;
    const ModelCard* card = ensure(lc);
    if (card == nullptr || card->type == want_type) return false;
    std::string text;
    for (const auto& t : line.tokens) text += (text.empty() ? "" : " ") + t;
    std::string text_lc = text;
    std::transform(text_lc.begin(), text_lc.end(), text_lc.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (text_lc.find(".model") == std::string::npos)
        card_error("Line %d: %s: %s", line.line_number, line.tokens[0].c_str(), message);
    std::fprintf(stderr, "Warning: Model issue on line %d :\n  %.72s ...\n  %s\n",
                 line.line_number, text.c_str(), message);
    return true;
}

// Give every device from a subcircuit the designator position expansion
// recorded for its name.  Runs after the last device has been created and
// before anything asks a device for its type or output name.
static void bind_hierarchy_metadata(ParseState& state) {
    if (state.hierarchical_designators.empty()) return;
    std::string key;
    for (const auto& dev : state.ckt.devices()) {
        key = dev->name();
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (auto it = state.hierarchical_designators.find(key);
            it != state.hierarchical_designators.end())
            dev->set_designator_pos(it->second.designator_pos, it->second.name_groups);
    }
}

// The model a device of a hand-converted type (SW, CSW, R, C, L) follows
// when its card has TEMPER expressions: made once per model, owned by the
// circuit and updated before each analysis (TemperatureModelCard). Null for
// a card without them. Only a model that a device uses is made, as 47
// evaluates only the models entered into the circuit (inp_evaluate_temper).
template <class T>
static const T* temperature_model(ParseState& state, const char* kind, const ModelCard* card,
                                  T (*convert)(const ModelCard&)) {
    if (card == nullptr || card->temperature_expressions.empty()) return nullptr;
    std::string key = std::string(kind) + ":" + card->name;
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (auto found = state.temperature_models.find(key); found != state.temperature_models.end())
        return static_cast<const T*>(found->second);
    auto holder = std::make_unique<TemperatureModelCard<T>>(*card, convert);
    const T* model = &holder->model;
    state.ckt.add_model_card(std::move(holder));
    state.temperature_models.emplace(std::move(key), model);
    return model;
}

namespace {

std::string to_lower(const std::string& s) {
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}

// Scanner that yields "node atoms" from a whitespace-split token stream while
// following ngspice gettok_node semantics: '(', ')', ',' and whitespace ALL act
// as delimiters. This makes every controlled-source node-list form parse
// identically — e.g. "(np,nn)", "(np nn)", "np nn", two separate parenthesized
// groups "(out+,out-) (nc+,nc-)", and even "POLY(1),(2,3)" where control nodes
// are glued onto the POLY token after its count.
//
// `tok_index` is where scanning begins; `char_offset` is an offset into that
// first token (used to resume scanning past "POLY(n)" inside the same token).
// After construction, `next()` returns successive atoms and advances state.
// POLY(N) header geometry: the polynomial dimension and where control-node
// scanning resumes.  "poly(n)" glues the count onto the type token; "poly (n)"
// puts it in the next one.  Shared by the E/G control-node pre-scan (which
// pre-creates control nodes in ngspice's port order) and by the E/G POLY
// coefficient parse further below, so the four sites cannot drift apart.
struct PolyHeader {
    int    dim      = 1;
    size_t scan_tok = 0;
    size_t scan_off = 0;
};

static PolyHeader parse_poly_header(const std::vector<std::string>& tokens,
                                    const std::string& type_tok,
                                    size_t tok_offset, size_t kw_strip) {
    PolyHeader h;
    bool dim_in_token = false;
    // SPICE2 bare count, "poly 2 a 0 b 0 ...". ngspice 47 translates a
    // top-level POLY card with ENHtranslate_poly (xspice/enh/enhtrans.c):
    // get_poly_dimension reads the token after "poly" with MIFgettok, which
    // treats '(', ')', ',' and '=' as whitespace, and takes atoi() of it as
    // the dimension, so the parentheses are optional there. The whole token
    // is the count; control-node scanning resumes after it. (In a subcircuit
    // the card never gets here: 47's translate() rejects a missing '('.)
    if (type_tok.find('(') == std::string::npos && tokens.size() > 4 - tok_offset) {
        const std::string& count = tokens[4 - tok_offset];
        if (!count.empty() && std::isdigit(static_cast<unsigned char>(count.front()))) {
            const int dim = std::atoi(count.c_str());
            if (dim > 0) {
                h.dim = dim;
                h.scan_tok = 4 - tok_offset;
                h.scan_off = std::min(count.find_first_of("(),="), count.size());
                return h;
            }
        }
    }
    const size_t open = type_tok.find('(');
    if (open != std::string::npos) {
        const size_t close = type_tok.find(')');
        if (close != std::string::npos && close > open) {
            h.dim = std::stoi(type_tok.substr(open + 1, close - open - 1));
            dim_in_token = true;
        }
    } else if (tokens.size() > 4 - tok_offset) {
        const std::string& count = tokens[4 - tok_offset];
        if (!count.empty() && count.front() == '(') {
            const size_t close = count.find(')');
            if (close != std::string::npos)
                h.dim = std::stoi(count.substr(1, close - 1));
        }
    }
    h.scan_tok = 3 - tok_offset;
    if (dim_in_token) {
        // +kw_strip re-aligns to the original (unstripped) token.
        h.scan_off = type_tok.find(')') + 1 + kw_strip;  // resume after the count
    } else {
        h.scan_tok = 4 - tok_offset;
        if (h.scan_tok < tokens.size() && !tokens[h.scan_tok].empty()
                && tokens[h.scan_tok].front() == '(')
            ++h.scan_tok;  // skip separate "(N)" token
    }
    return h;
}

// Reads node names across white-space tokens. The default rule is gettok_node
// and MIFgettok (misc/string.c, xspice/mif/mifutil.c): '(', ')' and ',' all
// separate names. The NetTok rule is ngspice 47 INPgetNetTok
// (spicelib/parser/inpgtok.c:150-232), which the INP2x device parsers use:
// '(' ')' ',' '=' before a name are skipped and ')' ',' '=' end it, but a '('
// inside a name is part of it ("net_(analog)" reads as "net_(analog").
class NodeAtomScanner {
public:
    enum class Rule { GettokNode, NetTok };

    NodeAtomScanner(const std::vector<std::string>& tokens, size_t tok_index,
                    size_t char_offset = 0, Rule rule = Rule::GettokNode)
        : tokens_(tokens), idx_(tok_index), off_(char_offset), rule_(rule) {}

    // Fetch the next node atom. Returns false when the token stream is
    // exhausted with no further atom.
    bool next(std::string& out) {
        out.clear();
        while (idx_ < tokens_.size()) {
            const std::string& tok = tokens_[idx_];
            while (off_ < tok.size()) {
                char c = tok[off_];
                const bool sep = rule_ == Rule::NetTok
                                     ? (c == ')' || c == ',' || c == '=' ||
                                        (c == '(' && out.empty()))
                                     : (c == '(' || c == ')' || c == ',');
                if (sep) {
                    ++off_;
                    if (!out.empty()) return true;
                    continue;  // skip leading delimiters
                }
                out += c;
                ++off_;
            }
            // End of this token == whitespace delimiter; advance to next token.
            ++idx_;
            off_ = 0;
            if (!out.empty()) return true;
        }
        return !out.empty();
    }

    // Index of the next token not yet (fully) consumed. After reading the node
    // list, scanning of remaining numeric data (coeffs/gain) resumes here.
    // If we are mid-token, point at the next whole token so the consumer (which
    // works on whole tokens) does not re-read partially-consumed node data.
    size_t resume_token_index() const {
        // Once any char of the current token has been consumed (off_ > 0), that
        // token's content has been read as node atoms — whether consumption
        // stopped mid-token or exactly at its end (e.g. the trailing ')' of
        // "(3,4)"). Either way, whole-token resumption must skip it. When
        // off_ == 0 the scanner advanced cleanly to a fresh token, so idx_
        // already points at the next unread token.
        if (idx_ < tokens_.size() && off_ > 0)
            return idx_ + 1;
        return idx_;
    }

private:
    const std::vector<std::string>& tokens_;
    size_t idx_;
    size_t off_;
    Rule rule_;
};

// Parse the PWL point list of an E/G TABLE form. ngspice's gettok_node treats
// '(', ')', ',', and whitespace all as delimiters, so the parenthesized comma
// form "(x,y) (x,y)", the parenthesized space form "(x y) (x y)", and the bare
// newline-separated form "x y\n x y" all tokenize identically. We collect the
// numeric tokens and pair them up. Non-numeric tokens are skipped (table data
// is purely numeric once the control expression has been separated out).
std::vector<TablePoint> parse_table_points(const std::string& joined) {
    std::vector<TablePoint> pts;
    std::vector<double> nums;
    std::string cur;
    auto flush = [&]() {
        if (!cur.empty()) {
            try { nums.push_back(parse_spice_number(cur)); } catch (...) {}
            cur.clear();
        }
    };
    for (char ch : joined) {
        if (ch == '(' || ch == ')' || ch == ',' ||
            std::isspace(static_cast<unsigned char>(ch)))
            flush();
        else
            cur += ch;
    }
    flush();
    for (size_t i = 0; i + 1 < nums.size(); i += 2)
        pts.push_back({nums[i], nums[i + 1]});
    return pts;
}

// The control expression and the table-point text of an E/G TABLE card.
struct TableCard {
    std::string control;  // the expression inside the outermost {...}
    std::string points;   // everything after the closing '}'
};

// Read an E/G TABLE card the way ngspice 47 inp_compat does
// (frontend/inpcom.c, E branch at 6250-6276, G branch at 6558-6587). The card
// is read as one statement from the TABLE keyword (token kw_tok) to its end,
// independent of how whitespace split it into tokens: the control may be glued
// to its data ("{expr}(0,0)(100,100)", "{expr}=(0,0)"), span continuation
// lines, or hold nested parameter braces ("{V(c)*{RI}}").
//
// 47 skips "table" and an optional '=', discards any text before the first
// '{' (gettok_char(&cut_line, '{', FALSE, FALSE)) and takes the balanced
// outermost {...} with gettok_char(&cut_line, '}', TRUE, TRUE). A card with no
// '{' or no balancing '}' stops the run with "bad syntax", so it throws here.
// In the remainder 47 blanks the first '=', '{' and '}' before reading pairs.
//
// Inner braces become parentheses. That is the PSpice-mode rem_double_braces
// pass (frontend/inpcompat.c), which runs on every subcircuit line before
// inp_compat. A nested group is a parameter expression, so in either mode it
// evaluates to the same value as the parenthesised form.
TableCard read_table_card(const std::vector<std::string>& tokens, size_t kw_tok,
                          int line_number) {
    std::string text;
    for (size_t i = kw_tok; i < tokens.size(); ++i) {
        if (!text.empty()) text += ' ';
        text += tokens[i];
    }
    auto bad_syntax = [&]() {
        throw ParseError("Line " + std::to_string(line_number) +
                         ": Error: bad syntax in line " + text);
    };
    size_t pos = 5;  // past "table"
    if (pos < text.size() && text[pos] == '=') ++pos;
    const size_t open = text.find('{', pos);
    if (open == std::string::npos) bad_syntax();
    int depth = 0;
    size_t close = std::string::npos;
    for (size_t i = open; i < text.size(); ++i) {
        if (text[i] == '{') {
            ++depth;
        } else if (text[i] == '}' && --depth == 0) {
            close = i;
            break;
        }
    }
    if (close == std::string::npos) bad_syntax();

    TableCard card;
    card.control = text.substr(open + 1, close - open - 1);
    for (char& c : card.control) {
        if (c == '{') c = '(';
        else if (c == '}') c = ')';
    }
    card.points = text.substr(close + 1);
    for (char c : {'=', '{', '}'}) {
        const size_t at = card.points.find(c);
        if (at != std::string::npos) card.points[at] = ' ';
    }
    return card;
}

// Case-insensitive equality of a token against a lowercase literal, without
// allocating a lowercased copy. Used in the hot per-line directive dispatch
// loops (pass025 / pass04 / pass1) which would otherwise lowercase tokens[0]
// of every line in a large included library.
inline bool iequals(const std::string& tok, const char* lit) {
    size_t i = 0;
    for (; i < tok.size(); ++i) {
        char c = tok[i];
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (lit[i] == '\0' || c != lit[i]) return false;
    }
    return lit[i] == '\0';
}

// A SPICE instance name: a letter followed by name characters only.
inline bool is_spice_instance_name(const std::string& tok) {
    if (tok.empty() || !std::isalpha(static_cast<unsigned char>(tok[0])))
        return false;
    for (char c : tok) {
        if (std::isalnum(static_cast<unsigned char>(c))) continue;
        if (std::strchr("_$.#+-", c) == nullptr) return false;
    }
    return true;
}

// Is this a PSpice digital primitive card?  The discriminator is the primitive
// type keyword in the second token, not the leading `U`: vendor libraries carry
// uncommented prose, and "Use of this model ..." would otherwise be read as a
// device.  The keyword set is the documented PSpice primitive list; it accepts
// all 35 keywords that occur in the 34,908-model corpus and rejects the three
// prose lines there that merely begin with a `u`.
// A PSpice digital interface device (`N` digital input, `O` digital output)
// is marked by its DGTLNET attribute.  All 89 lines carrying that keyword in
// the 34,908-model corpus are such cards; no prose line carries it.
inline bool has_digital_net_attribute(const std::vector<std::string>& tokens) {
    if (tokens.size() < 3 || !is_spice_instance_name(tokens[0])) return false;
    for (const auto& tok : tokens)
        if (tok.size() > 8 && iequals(tok.substr(0, 8), "dgtlnet=")) return true;
    return false;
}

inline bool is_digital_primitive_card(const std::vector<std::string>& tokens) {
    if (tokens.size() < 3 || !is_spice_instance_name(tokens[0])) return false;
    // `NAND(4)` and `LOGICEXP(20,1)` carry an argument list on the keyword.
    std::string kw = tokens[1].substr(0, tokens[1].find('('));
    for (char& c : kw) c = char(std::toupper(static_cast<unsigned char>(c)));
    static const std::set<std::string> primitives = {
        // combinational gates, plus their array and tri-state forms
        "BUF", "INV", "AND", "NAND", "OR", "NOR", "XOR", "NXOR",
        "BUFA", "INVA", "ANDA", "NANDA", "ORA", "NORA", "XORA", "NXORA",
        "BUF3", "INV3", "BUF3A", "INV3A", "AO", "AOI", "OA", "OAI",
        // storage
        "JKFF", "DFF", "SRFF", "DLTCH",
        // pullups, programmable arrays, behavioral and timing primitives
        "PULLUP", "PULLDN", "LOGICEXP", "PINDLY", "CONSTRAINT", "DLYLINE",
        "PLAND", "PLOR", "PLXOR", "PLNAND", "PLNOR", "PLNXOR",
        "PLANDC", "PLORC", "PLXORC", "PLNANDC", "PLNORC", "PLNXORC",
        // mixed-signal interface and stimulus
        "ADC", "DAC", "ROM", "RAM", "STIM",
    };
    return primitives.count(kw) != 0;
}

// Accept both `.param` and `.params` (and trailing plural) — ngspice matches
// the directive via ciprefix, so `.params` (source.lib) is treated as `.param`.
inline bool is_param_card(const std::string& tok) {
    return iequals(tok, ".param") || iequals(tok, ".params");
}

// Parse a .func directive from a tokenized line and add to func_defs.
// .func name(arg1, arg2, ...) {body}
// The tokenizer splits on whitespace, so tokens will be like:
//   [".func", "name(arg1,arg2,...)", "{body}"] or with spaces in body
//   [".func", "name(arg1,", "arg2,...)", "{body}"]
// (definition moved below the anonymous namespace so it has external linkage
//  and can be reused from subcircuit_expand.cpp — see parse_func_def near the
//  end of the anonymous namespace block.)

// The value a source card gets for an expression: numparam splices the
// evaluated {expr} back into the card as text (xpressn.c:1222-1230,
// double_to_string, "% 23.15e") and the source parser reads that text with
// INPevaluate (inpeval.c:200-201, mantissa * pow(10, exponent)). The text
// decides the double: {1/5meg/2} is "1.000000000000000e-07", which
// INPevaluate reads as 1e15 * 1e-22, one ulp above 1e-07.
static double spliced_numparam_value(double value) {
    return parse_spice_number(format_numparam_value(value));
}

// Parse content between parentheses from token list starting at position idx.
// Returns the values as doubles. Advances idx past the closing ')'.
std::vector<double> parse_paren_params(const std::vector<std::string>& tokens,
                                       size_t& idx,
                                       const std::unordered_map<std::string, double>* params = nullptr) {
    // Evaluate a single source-function argument token: a plain SPICE number,
    // or a {expr}/param-reference resolved against `params`. PSpice/ngspice
    // allow {Ua/Ri} etc. as PULSE/EXP/SIN args; without resolution they must
    // not silently become 0.
    auto eval_arg = [&](const std::string& t) -> double {
        try { return parse_spice_number(t); }
        catch (const ParseError&) {
            if (!params) throw;
            try { return spliced_numparam_value(eval_expression(t, *params)); }
            catch (const ParseError& e) {
                throw ParseError("source function argument '" + t + "': " + e.what());
            }
        }
    };
    // Join tokens from idx onward to find (...) content
    std::string joined;
    for (size_t i = idx; i < tokens.size(); ++i) {
        if (!joined.empty()) joined += ' ';
        joined += tokens[i];
    }

    size_t open = joined.find('(');
    size_t close = joined.find(')');
    if (open == std::string::npos || close == std::string::npos || close <= open) {
        // No parentheses — parse remaining tokens as bare values
        // (e.g. PULSE -0.68 0.02 148NS 0.33US 0.33US 6US 6.66US)
        // Skip the keyword token (PULSE/SIN/etc.) that idx currently points to
        ++idx;
        std::vector<double> values;
        for (; idx < tokens.size(); ++idx) {
            std::string t = tokens[idx];
            // Lowercase for keyword detection
            std::string tl = t;
            std::transform(tl.begin(), tl.end(), tl.begin(), ::tolower);
            if (tl == "dc" || tl == "ac" || tl == "pulse" || tl == "sin" ||
                tl == "pwl" || tl == "exp" || tl == "sffm" || tl == "am")
                break;
            // A {expr} or known-param token is a valid arg — evaluate it.
            bool is_brace = !t.empty() && t.front() == '{';
            bool is_param = params && params->count(tl) != 0;
            if (is_brace || is_param) { values.push_back(eval_arg(t)); continue; }
            try { values.push_back(parse_spice_number(t)); }
            catch (...) { break; }
        }
        return values;
    }

    // A '(' before the first ')' opens an inner group, as in
    // `PWL( (0 0.0) (2 0.0) )`. ngspice 47 reads the vector with
    // INPgetValue (IF_REALVEC, inpgval.c:36-61), whose INPevaluate takes
    // each number with INPgetUTok; that skips '(' and ')' before a token
    // and ends a token at them (inpgtok.c:41-57, 65-80), so the inner
    // parentheses only separate numbers. The vector is every number up to
    // the ')' that closes the outer group; parentheses inside a {..}
    // expression belong to it.
    if (joined.find('(', open + 1) < close) {
        int depth = 0;
        int brace = 0;
        size_t outer = std::string::npos;
        for (size_t k = open; k < joined.size() && outer == std::string::npos; ++k) {
            const char c = joined[k];
            if (c == '{') ++brace;
            else if (c == '}' && brace > 0) --brace;
            else if (brace == 0 && c == '(') ++depth;
            else if (brace == 0 && c == ')' && --depth == 0) outer = k;
        }
        if (outer != std::string::npos) {
            std::string inner = joined.substr(open + 1, outer - open - 1);
            brace = 0;
            for (char& c : inner) {
                if (c == '{') ++brace;
                else if (c == '}' && brace > 0) --brace;
                else if (brace == 0 && (c == '(' || c == ')')) c = ' ';
            }
            close = outer;
            joined.replace(open + 1, outer - open - 1, inner);
        }
    }

    std::string content = joined.substr(open + 1, close - open - 1);

    // Advance idx past the token containing ')'
    // Count the joining spaces from the first token, not from the advancing
    // idx; otherwise the token after ')' (for example `AC` or `r=`) is lost.
    size_t chars_consumed = 0;
    const size_t first = idx;
    for (size_t i = first; i < tokens.size(); ++i) {
        chars_consumed += tokens[i].size();
        if (i > first) chars_consumed += 1; // space
        idx = i + 1;
        if (chars_consumed > close) break;
    }

    // Parse the content as space-separated numbers
    std::vector<double> values;
    std::istringstream iss(content);
    std::string tok;
    while (iss >> tok) {
        values.push_back(eval_arg(tok));
    }
    return values;
}

// Parse a source line (VSource or ISource) for DC, AC, PULSE, SIN keywords
struct ParsedSourceSpec {
    double dc_val = 0.0;
    bool   dc_given = false;  // ngspice VSRCdcGiven: explicit "DC x" or bare leading value
    // vsrcpar.c / isrcpar.c: VSRCacGiven, VSRCacMGiven. vsrctemp.c and
    // isrctemp.c make an AC without a magnitude magnitude 1, phase 0.
    bool ac_given = false;
    bool ac_mag_given = false;
    double ac_mag = 0.0;
    double ac_phase = 0.0;
    double m = 1.0;  // ISRC_M, the current source multiplier (isrcpar.c)
    SourceFunction func = SourceFunction::DC;
    PulseParams pulse;
    SinParams sin;
    PwlParams pwl;
    ExpParams exp;
    SffmParams sffm;
    AmParams am;
    // TRNOISE and TRRANDOM calls in card order: each one draws, the last wins.
    struct RandomCall {
        bool trnoise;
        std::vector<double> values;
    };
    std::vector<RandomCall> random;
};

// Parse POLY coefficients from tokens starting at idx.
// ngspice 47 reads every coefficient with MIFgettok (xspice/enh/enhtrans.c
// two2three_translate), which treats whitespace, '(', ')' and ',' as token
// delimiters (xspice/mif/mifutil.c). Split each token on that delimiter set,
// so space-separated, comma-separated ("2.5M,-2.0M,-2.0M") and parenthesized
// ("(1,2,3)") coefficient lists all yield the same vector. Scanning stops at
// the first piece that is not a number.
static void parse_poly_coeffs(const std::vector<std::string>& tokens, size_t& idx,
                               std::vector<double>& coeffs) {
    auto is_delim = [](char c) {
        return c == ',' || c == '(' || c == ')' ||
               std::isspace(static_cast<unsigned char>(c));
    };
    for (; idx < tokens.size(); ++idx) {
        const auto& tok = tokens[idx];
        size_t pos = 0;
        bool bad = false;
        while (pos < tok.size()) {
            while (pos < tok.size() && is_delim(tok[pos])) ++pos;
            if (pos >= tok.size()) break;
            size_t end = pos;
            while (end < tok.size() && !is_delim(tok[end])) ++end;
            const std::string piece = tok.substr(pos, end - pos);
            pos = end;
            try { coeffs.push_back(parse_spice_number(piece)); }
            catch (...) { bad = true; break; }
        }
        if (bad) break;
    }
}

// Match `key=value`, `key= value`, `key =value` or `key = value` for one of
// `keys` at tokens[i]. On a match, advance i past the value and return the
// lowercase key and the value token.
//
// 47 reads an IF_REAL parameter with INPevaluate after the keyword
// (inpdpar.c), and INPgetTok treats '=' as a separator, so `key value` is the
// same parameter. `value_like` says whether a token reads as a value; a
// keyword at the end of the card, or followed by a token that is not a value
// and not '=', takes the value 0: INPgetValue (inpgval.c) ignores the
// INPevaluate failure, which returns 0 and leaves the token unread.
static std::optional<std::pair<std::string, std::string>> source_keyed_value(
        const std::vector<std::string>& tokens, size_t& i,
        std::initializer_list<const char*> keys,
        const std::function<bool(const std::string&)>& value_like = nullptr) {
    const std::string lower = to_lower(tokens[i]);
    for (const char* key_cstr : keys) {
        const std::string key = key_cstr;
        if (!lower.starts_with(key)) continue;
        std::string rest = tokens[i].substr(key.size());
        size_t next = i + 1;
        if (rest.empty()) {
            if (next >= tokens.size() ||
                (!tokens[next].starts_with("=") && !(value_like && value_like(tokens[next])))) {
                if (!value_like) continue;
                i = next;
                return std::make_pair(key, std::string("0"));
            }
            if (!tokens[next].starts_with("=")) {
                i = next + 1;
                return std::make_pair(key, tokens[next]);
            }
            rest = tokens[next++];
        }
        if (!rest.starts_with("=")) continue;
        rest.erase(0, 1);
        if (rest.empty()) {
            if (next >= tokens.size()) continue;
            rest = tokens[next++];
        }
        i = next;
        return std::make_pair(key, rest);
    }
    return std::nullopt;
}

// ngspice 47 vsrcpar.c/isrcpar.c return E_BADPARM for a PULSE, SIN, EXP,
// PWL, SFFM or AM vector with fewer than two values, and the card fails.
static void require_waveform_values(const std::vector<double>& vals, const char* kind) {
    if (vals.size() < 2)
        throw ParseError(std::string("source waveform ") + kind +
                         " needs at least two values");
}

// ngspice 47 reads the parentheses of a waveform call as separators, so a
// keyword assignment inside them (`pwl(0 0 1m 1 r=0)`) ends the number vector
// and is an instance parameter like one after the ')'. Emit the group with
// the values closed by ')' and the keyword part, and what follows the ')',
// as the tokens after it.
static void split_inner_keyword(const std::vector<std::string>& group,
                                std::vector<std::string>& out) {
    std::string joined;
    for (const auto& t : group) {
        if (!joined.empty()) joined += ' ';
        joined += t;
    }
    const size_t open = joined.find('(');
    const size_t close = joined.find(')');
    size_t keyword = std::string::npos;
    if (open != std::string::npos && close != std::string::npos && close > open) {
        int brace = 0;
        char quote = 0;
        for (size_t k = open + 1; k < close && keyword == std::string::npos; ++k) {
            const char c = joined[k];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '\'') {
                quote = c;
            } else if (c == '{') {
                ++brace;
            } else if (c == '}' && brace > 0) {
                --brace;
            } else if (brace == 0 && (std::isalpha(static_cast<unsigned char>(c)) || c == '_') &&
                       (k == open + 1 || joined[k - 1] == ' ')) {
                size_t e = k;
                while (e < close && (std::isalnum(static_cast<unsigned char>(joined[e])) ||
                                     joined[e] == '_'))
                    ++e;
                while (e < close && joined[e] == ' ') ++e;
                if (e < close && joined[e] == '=') keyword = k;
            }
        }
    }
    if (keyword == std::string::npos) {
        out.insert(out.end(), group.begin(), group.end());
        return;
    }
    std::vector<std::string> head;
    std::istringstream hs(joined.substr(0, keyword));
    for (std::string t; hs >> t;) head.push_back(t);
    head.back() += ')';
    out.insert(out.end(), head.begin(), head.end());
    std::istringstream rs(joined.substr(keyword, close - keyword) + ' ' + joined.substr(close + 1));
    for (std::string t; rs >> t;) out.push_back(t);
}

// INPgetTok ends the keyword of a vector parameter at '=' too, so `ac=1 90` and
// `pulse = 0 1` read like `ac 1 90` and `pulse 0 1`. brace_assignment_values
// has put braces around a value that starts with '('. numparam makes one
// number of that group: `pulse=(0 1)` is an error.
static std::vector<std::string> separate_vector_keywords(const std::vector<std::string>& raw,
                                                         size_t start_idx) {
    static const std::unordered_set<std::string> kKeywords = {
        "ac",  "pulse", "sin", "sine",    "exp",      "pwl",
        "sffm", "am",   "trnoise", "trrandom"};
    std::vector<std::string> out(raw.begin(), raw.begin() + std::min(start_idx, raw.size()));
    for (size_t i = start_idx; i < raw.size(); ++i) {
        const size_t eq = raw[i].find('=');
        const std::string key = to_lower(raw[i].substr(0, eq));
        std::string value;
        if (!kKeywords.contains(key) ||
            (eq == std::string::npos && !(i + 1 < raw.size() && raw[i + 1].starts_with("=")))) {
            out.push_back(raw[i]);
            continue;
        }
        value = eq == std::string::npos ? raw[++i].substr(1) : raw[i].substr(eq + 1);
        if (value.empty() && i + 1 < raw.size()) value = raw[++i];
        if (value.starts_with("(") ||
            (value.starts_with("{(") &&
             value.find_first_of(key == "ac" ? " " : " ,") != std::string::npos))
            throw ParseError("source parameter " + key + "=" + value + " cannot be evaluated");
        const std::string name = value.substr(0, value.find_first_of("=("));
        static const std::unordered_set<std::string> kOther = {
            "dc", "acmag", "acphase", "r", "td", "distof1", "distof2", "m", "c",
            "z0", "portnum", "pwr", "freq", "phase", "file", "external"};
        if (!name.empty() && std::isalpha(static_cast<unsigned char>(name[0])) &&
            !kKeywords.contains(to_lower(name)) && !kOther.contains(to_lower(name)))
            throw ParseError("unknown parameter (" + to_lower(name) + ")");
        out.push_back(key);
        if (kKeywords.contains(to_lower(name))) --i;  // `ac= pulse=0 1`
        else if (!value.empty()) out.push_back(value);
    }
    return out;
}

// ngspice 47 INPgetTok/INPgetUTok (inpgtok.c) skip '(' ')' ',' before a token
// and end a token at them, so `DC(0.18)`, `DC (0.18)`, `(0.18)` and `AC(1,90)`
// read like `DC 0.18`, `0.18` and `AC 1 90`. Split the tokens after the node
// fields the same way. A waveform call (PULSE, SIN, PWL, EXP, SFFM, AM,
// TRNOISE, TRRANDOM, EXTERNAL) keeps its own parenthesized list for the
// waveform parser, and a {..} or '..' expression is never split.
static std::vector<std::string> split_source_tokens(const std::vector<std::string>& raw,
                                                    size_t start_idx) {
    static constexpr const char* kWaveforms[] = {"pulse", "sin", "pwl", "exp", "sffm",
                                                 "am", "trnoise", "trrandom", "external"};
    std::vector<std::string> out(raw.begin(), raw.begin() + std::min(start_idx, raw.size()));
    for (size_t i = start_idx; i < raw.size(); ++i) {
        const std::string& tok = raw[i];
        const std::string lower = to_lower(tok);
        bool waveform = false;
        for (const char* w : kWaveforms)
            if (lower.starts_with(w)) waveform = true;
        if (waveform && (tok.find('(') != std::string::npos ||
                         (i + 1 < raw.size() && raw[i + 1].starts_with("(")))) {
            int depth = 0;
            bool opened = false;
            std::vector<std::string> group;
            for (; i < raw.size(); ++i) {
                group.push_back(raw[i]);
                for (char c : raw[i]) {
                    if (c == '(') { ++depth; opened = true; }
                    else if (c == ')') --depth;
                }
                if (opened && depth <= 0) break;
            }
            split_inner_keyword(group, out);
            continue;
        }
        std::string piece;
        char quote = 0;
        int brace = 0;
        const auto flush = [&]() {
            if (!piece.empty()) out.push_back(piece);
            piece.clear();
        };
        for (char c : tok) {
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '\'' && brace == 0) {
                quote = c;
            } else if (c == '{') {
                ++brace;
            } else if (c == '}' && brace > 0) {
                --brace;
            } else if (brace == 0 && (c == '(' || c == ')' || c == ',')) {
                flush();
                continue;
            }
            piece += c;
        }
        flush();
    }
    return out;
}

// A waveform call token is the keyword alone or followed by '(' ("pulse(0"):
// 47 matches the keyword exactly (find_instance_parameter, inpdpar.c).
static bool is_waveform_call(const std::string& lower, const char* name) {
    const size_t open = lower.find('(');
    return (open == std::string::npos ? lower : lower.substr(0, open)) == name;
}

ParsedSourceSpec parse_source_spec(const std::vector<std::string>& raw_tokens, size_t start_idx,
                                   const std::unordered_map<std::string, double>* params = nullptr,
                                   bool current_source = false) {
    ParsedSourceSpec spec;
    const std::vector<std::string> tokens =
        split_source_tokens(separate_vector_keywords(raw_tokens, start_idx), start_idx);
    size_t i = start_idx;
    const auto source_value = [&](const std::string& token) {
        if (params && (token.starts_with("{") || token.starts_with("'") ||
                       params->contains(to_lower(token))))
            return spliced_numparam_value(eval_expression(token, *params));
        return parse_spice_number(token);
    };
    // A braced/quoted value or a parameter name is an expression; when it
    // does not evaluate (an undefined parameter), the card fails as in
    // ngspice 47 numparam rather than taking a value of 0.
    const auto is_expression_token = [&](const std::string& token) {
        return token.starts_with("{") || token.starts_with("'") ||
               (params && params->contains(to_lower(token)));
    };
    const auto checked_source_value = [&](const std::string& token, const char* what) {
        try {
            return source_value(token);
        } catch (const ParseError& e) {
            throw ParseError(std::string("source ") + what + " '" + token +
                             "' cannot be evaluated: " + e.what());
        }
    };

    // Whether a token reads as a number or expression (INPevaluate succeeds).
    const auto value_like = [&](const std::string& token) {
        if (is_expression_token(token)) return true;
        try {
            parse_spice_number(token);
            return true;
        } catch (const ParseError&) {
            return false;
        }
    };
    // IF_REALVEC (INPgetValue, inpgval.c) reads numbers until one fails, so
    // numbers after the closing ')' of a waveform call join its vector.
    // The vector of the latest waveform call (VSRCcoeffs/ISRCcoeffs): the R
    // parameter is checked against it, whatever kind of waveform it is.
    std::vector<double> coeffs;
    const auto waveform_values = [&]() {
        auto vals = parse_paren_params(tokens, i, params);
        while (i < tokens.size() && value_like(tokens[i])) {
            vals.push_back(source_value(tokens[i]));
            ++i;
        }
        coeffs = vals;
        return vals;
    };

    // ngspice 47 INPdevParse (inpdpar.c) reads an optional leading number
    // before any keyword, and inp2v.c/inp2i.c set it as "dc" after every
    // keyword has been parsed, so it overrides a later DC assignment.
    std::optional<double> leading_dc;

    while (i < tokens.size()) {
        std::string lower = to_lower(tokens[i]);

        if (const auto keyed = source_keyed_value(tokens, i, {"dc"}, value_like)) {
            // DC=value, DC= value, DC =value and DC = value. INPgetTok
            // (inpgtok.c) treats '=' as a separator, so these are the same
            // "dc" instance parameter as "DC value". A value that cannot be
            // read stops ngspice 47 with an error on the line.
            try {
                spec.dc_val = source_value(keyed->second);
            } catch (const std::exception& e) {
                throw ParseError("source DC value '" + keyed->second +
                                 "' cannot be evaluated: " + e.what());
            }
            spec.dc_given = true;
        } else if (lower == "dc=" ||
                   (lower == "dc" && i + 1 < tokens.size() && tokens[i + 1] == "=")) {
            // source_keyed_value found no value after the '='.
            throw ParseError("source DC assignment has no value");
        } else if (const auto keyed = source_keyed_value(tokens, i, {"acmag", "acphase"}, value_like)) {
            // VSRC_AC_MAG / VSRC_AC_PHASE (vsrcpar.c, isrcpar.c): each also
            // sets acGiven, so ACPHASE alone gives magnitude 1.
            spec.ac_given = true;
            if (keyed->first == "acmag") {
                spec.ac_mag = checked_source_value(keyed->second, "AC magnitude");
                spec.ac_mag_given = true;
            } else {
                spec.ac_phase = checked_source_value(keyed->second, "AC phase");
            }
        } else if (lower == "ac") {
            // VSRC_AC / ISRC_AC is IF_REALVEC: INPgetValue reads the numbers
            // that follow, none, one (magnitude) or two (and phase), and
            // stops at the first token that is not one.
            ++i;
            spec.ac_given = true;
            const auto ac_number = [&](double& out, const char* what) {
                if (i >= tokens.size()) return false;
                if (is_expression_token(tokens[i])) {
                    out = checked_source_value(tokens[i], what);
                    ++i;
                    return true;
                }
                try {
                    out = parse_spice_number(tokens[i]);
                    ++i;
                    return true;
                } catch (const ParseError&) {
                    return false;  // a keyword: leave it for the next iteration
                }
            };
            if (ac_number(spec.ac_mag, "AC magnitude")) {
                spec.ac_mag_given = true;
                ac_number(spec.ac_phase, "AC phase");
            }
        } else if (lower == "external") {
            // VSRC_EXTERNAL reads a value from the host program through the
            // shared-library callback and is an unknown parameter in the
            // ngspice 47 CLI. Refuse it rather than read its values as a DC
            // value.
            throw ParseError("source waveform EXTERNAL is not supported");
        } else if (is_waveform_call(lower, "trnoise") || is_waveform_call(lower, "trrandom")) {
            // VSRC_TRNOISE, VSRC_TRRANDOM (vsrcpar.c, isrcpar.c). A missing
            // second value, the time step, reads as 0. ngspice 47 crashes on
            // an empty vector and does not end for a negative TRNOISE step.
            const bool trnoise = is_waveform_call(lower, "trnoise");
            auto vals = waveform_values();
            if (vals.empty())
                throw ParseError(std::string("source waveform ") +
                                 (trnoise ? "TRNOISE" : "TRRANDOM") + " needs a value");
            if (trnoise && vals.size() > 1 && vals[1] < 0)
                throw ParseError("source waveform TRNOISE has a negative time step");
            spec.func = SourceFunction::RANDOM;
            spec.random.push_back({trnoise, std::move(vals)});
        } else if (is_waveform_call(lower, "pulse")) {
            // PULSE(...) — could be "PULSE(..." or "PULSE" "(" ...
            auto vals = waveform_values();
            require_waveform_values(vals, "PULSE");
            spec.func = SourceFunction::PULSE;
            if (vals.size() >= 1) spec.pulse.v1  = vals[0];
            if (vals.size() >= 2) spec.pulse.v2  = vals[1];
            if (vals.size() >= 3) spec.pulse.td  = vals[2];
            if (vals.size() >= 4) spec.pulse.tr  = vals[3];
            if (vals.size() >= 5) spec.pulse.tf  = vals[4];
            if (vals.size() >= 6) spec.pulse.pw  = vals[5];
            if (vals.size() >= 7) spec.pulse.per = vals[6];
            if (vals.size() >= 8) spec.pulse.np  = vals[7];
            // ngspice 47 defaults depend on the number of values given.
            spec.pulse.nvals = static_cast<int>(vals.size());
        } else if (is_waveform_call(lower, "sin") || is_waveform_call(lower, "sine")) {
            auto vals = waveform_values();
            require_waveform_values(vals, "SIN");
            spec.func = SourceFunction::SIN;
            if (vals.size() >= 1) spec.sin.v0    = vals[0];
            if (vals.size() >= 2) spec.sin.va    = vals[1];
            if (vals.size() >= 3) spec.sin.freq  = vals[2];
            if (vals.size() >= 4) spec.sin.td    = vals[3];
            if (vals.size() >= 5) spec.sin.theta = vals[4];
            if (vals.size() >= 6) spec.sin.phase = vals[5];
            // ngspice 47 defaults depend on the number of values given.
            spec.sin.nvals = static_cast<int>(vals.size());
        } else if (is_waveform_call(lower, "pwl")) {
            auto vals = waveform_values();
            require_waveform_values(vals, "PWL");
            spec.func = SourceFunction::PWL;
            spec.pwl.coeffs = vals;  // copy_coeffs: the vector as given, odd or not
        } else if (is_waveform_call(lower, "exp")) {
            auto vals = waveform_values();
            require_waveform_values(vals, "EXP");
            spec.func = SourceFunction::EXP;
            if (vals.size() >= 1) spec.exp.v1   = vals[0];
            if (vals.size() >= 2) spec.exp.v2   = vals[1];
            if (vals.size() >= 3) spec.exp.td1  = vals[2];
            if (vals.size() >= 4) spec.exp.tau1 = vals[3];
            if (vals.size() >= 5) spec.exp.td2  = vals[4];
            if (vals.size() >= 6) spec.exp.tau2 = vals[5];
            // ngspice 47 defaults depend on the number of values given.
            spec.exp.nvals = static_cast<int>(vals.size());
        } else if (is_waveform_call(lower, "sffm")) {
            auto vals = waveform_values();
            require_waveform_values(vals, "SFFM");
            spec.func = SourceFunction::SFFM;
            if (vals.size() >= 1) spec.sffm.vo  = vals[0];
            if (vals.size() >= 2) spec.sffm.va  = vals[1];
            if (vals.size() >= 3) spec.sffm.fc  = vals[2];
            if (vals.size() >= 4) spec.sffm.mdi = vals[3];
            if (vals.size() >= 5) spec.sffm.fs  = vals[4];
            if (vals.size() >= 6) spec.sffm.td  = vals[5];
            if (vals.size() >= 7) spec.sffm.phasem = vals[6];
            if (vals.size() >= 8) spec.sffm.phasec = vals[7];
            spec.sffm.nvals = static_cast<int>(vals.size());
        } else if (is_waveform_call(lower, "am")) {
            auto vals = waveform_values();
            require_waveform_values(vals, "AM");
            spec.func = SourceFunction::AM;
            spec.am.vo = vals[0];
            spec.am.vmo = vals[1];
            if (vals.size() >= 3) spec.am.vma = vals[2];
            if (vals.size() >= 4) spec.am.fm = vals[3];
            if (vals.size() >= 5) spec.am.fc = vals[4];
            if (vals.size() >= 6) spec.am.td = vals[5];
            if (vals.size() >= 7) spec.am.phasem = vals[6];
            if (vals.size() >= 8) spec.am.phasec = vals[7];
        } else if (const auto keyed = current_source
                                          ? source_keyed_value(tokens, i, {"m"}, value_like)
                                          : std::nullopt) {
            // ISRC_M (isrc.c, isrcpar.c). A voltage source has no M.
            spec.m = checked_source_value(keyed->second, "M");
        } else if (const auto keyed = current_source
                                          ? source_keyed_value(tokens, i, {"c"}, value_like)
                                          : std::nullopt) {
            // ISRC_DC under its second keyword "c" (isrc.c).
            spec.dc_val = checked_source_value(keyed->second, "C");
            spec.dc_given = true;
        } else if (const auto keyed = current_source
                                          ? std::nullopt
                                          : source_keyed_value(
                                                tokens, i,
                                                {"portnum", "z0", "pwr", "freq", "phase"},
                                                value_like)) {
            // RFSPICE port parameters of vsrc.c. PORTNUM makes an RF port (a
            // z0 resistor, the port power source and the S-parameter
            // stamps; vsrcset.c, vsrcload.c, vsrctemp.c), and PWR or FREQ
            // replaces the waveform by the port source (vsrcpar.c sets
            // VSRCfunctionType = PORT). neospice implements neither. Z0 and
            // PHASE alone change nothing and are read and not used.
            if (keyed->first == "portnum" || keyed->first == "pwr" || keyed->first == "freq")
                throw UnsupportedInputError(
                    "voltage source parameter " + keyed->first +
                    ": ngspice 47 builds an RF port (vsrc.c RFSPICE parameters portnum, pwr, "
                    "freq); neospice does not implement RF ports");
            checked_source_value(keyed->second, "port parameter");
        } else if (lower == "distof1" || lower == "distof2" ||
                   lower.starts_with("distof1=") || lower.starts_with("distof2=")) {
            // IF_REALVEC distortion inputs (vsrc.c, isrc.c); .disto is not
            // supported, so the numbers are read and not used.
            const size_t eq = tokens[i].find('=');
            ++i;
            if (eq != std::string::npos && eq + 1 < tokens[i - 1].size()) {
                checked_source_value(tokens[i - 1].substr(eq + 1), "DISTOF");
            } else if (i < tokens.size() && tokens[i] == "=") {
                ++i;
            }
            while (i < tokens.size() && value_like(tokens[i])) {
                checked_source_value(tokens[i], "DISTOF");
                ++i;
            }
        } else if (!current_source && lower == "file") {
            // VSRC_FILE is an IF_STRING (vsrc.c); its value is the next token.
            i += (i + 1 < tokens.size()) ? 2 : 1;
        } else if (const auto keyed = source_keyed_value(tokens, i, {"r", "td"}, value_like)) {
            // ngspice 47 vsrc.c/isrc.c instance parameters `r` and `td`
            // (PWL repeat and delay). They apply in card order.
            const double value = checked_source_value(keyed->second, "R/TD");
            if (keyed->first == "td") {
                spec.pwl.rdelay = value;
            } else {
                // VSRC_R / ISRC_R (vsrcpar.c, isrcpar.c) check the value
                // against the latest waveform vector of any kind: below -0.5
                // or no vector of two values, no repetition; otherwise it
                // must be below the time at order-2 and equal a coefficient
                // at an even index, or the card fails.
                if (value < -0.5 || coeffs.size() < 2) {
                    spec.pwl.r_given = false;
                } else {
                    size_t breakpt = 0;
                    for (size_t k = 0; k < coeffs.size(); k += 2) {
                        breakpt = k;
                        if (value == coeffs[k]) break;
                    }
                    if (value >= coeffs[coeffs.size() - 2])
                        throw ParseError("repeat start time value " + keyed->second +
                                         " for pwl source must be smaller than final time point given");
                    if (value != coeffs[breakpt])
                        throw ParseError("repeat start time value " + keyed->second +
                                         " for pwl source does not match any time point given");
                    spec.pwl.r_given = true;
                    spec.pwl.r_breakpt = breakpt;
                }
            }
        } else {
            // A bare number is the leading DC value only as the first token
            // after the nodes (INPdevParse, inpdpar.c). Any other token that
            // is not a parameter keyword stops the deck with "unknown
            // parameter".
            if (i == start_idx && is_expression_token(tokens[i])) {
                leading_dc = checked_source_value(tokens[i], "value");
                spec.dc_given = true;
                ++i;
                continue;
            }
            if (i == start_idx && value_like(tokens[i])) {
                leading_dc = source_value(tokens[i]);
                spec.dc_given = true;
                ++i;
                continue;
            }
            if (lower == "$")
                throw ParseError("unknown parameter ($). Check the compatibility flag!");
            throw ParseError("unknown parameter (" + lower + ")");
        }
    }

    if (leading_dc) spec.dc_val = *leading_dc;
    return spec;
}

// ---------------------------------------------------------------------------
// extract_lib_section
// ---------------------------------------------------------------------------
// Given the text content of a library file and a section name, return the
// lines that appear between ".lib section_name" and ".endl [section_name]".
// Section name comparison is case-insensitive.
// Throws ParseError if the named section is not found.
// If multiple matching sections exist, the first one is returned.
// A bare ".endl" (no section name) also terminates the current section.
static std::string extract_lib_section(const std::string& content,
                                       const std::string& section,
                                       int* first_line = nullptr) {
    std::string section_lower = to_lower(section);

    std::istringstream input(content);
    std::string line;
    bool in_section = false;
    std::ostringstream result;
    bool found = false;
    int number = 0;

    while (std::getline(input, line)) {
        ++number;
        // Tokenize the line minimally: split on whitespace
        std::string stripped = line;
        // Find first non-space position
        size_t start = 0;
        while (start < stripped.size() &&
               std::isspace(static_cast<unsigned char>(stripped[start])))
            ++start;

        // Build lowercase version from start
        std::string lower_stripped = stripped.substr(start);
        std::transform(lower_stripped.begin(), lower_stripped.end(),
                       lower_stripped.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        // Tokenize by whitespace to get keyword and args
        std::vector<std::string> toks;
        {
            std::istringstream ss(lower_stripped);
            std::string tok;
            while (ss >> tok) toks.push_back(tok);
        }

        if (toks.empty()) {
            if (in_section) result << line << '\n';
            continue;
        }

        if (toks[0] == ".lib") {
            // ".lib section_name" — section start delimiter (2 tokens)
            if (toks.size() == 2 && toks[1] == section_lower) {
                if (!in_section) {
                    in_section = true;
                    found = true;
                    if (first_line) *first_line = number + 1;
                }
                // Skip the delimiter line itself
                continue;
            } else if (toks.size() == 2 && in_section) {
                // A different section start inside our section — treat as content
                // (shouldn't normally happen, but be defensive)
                result << line << '\n';
                continue;
            }
            // Any other .lib form (3+ tokens) while in_section — treat as content
            if (in_section) result << line << '\n';
            continue;
        }

        if (toks[0] == ".endl") {
            if (in_section) {
                // ".endl" with no name, or ".endl section_name" matching ours
                if (toks.size() == 1 ||
                    (toks.size() >= 2 && toks[1] == section_lower)) {
                    // End of our section
                    in_section = false;
                    break; // stop after the first matching section
                } else {
                    // .endl for a different section name — treat as content
                    result << line << '\n';
                }
            }
            continue;
        }

        if (in_section) {
            result << line << '\n';
        }
    }

    if (!found) {
        throw ParseError(".lib: section '" + section + "' not found in library file");
    }

    return result.str();
}

} // anonymous namespace

bool is_pspice_digital_primitive(const std::vector<std::string>& tokens) {
    return !tokens.empty() && (tokens[0][0] == 'u' || tokens[0][0] == 'U') &&
           is_digital_primitive_card(tokens);
}

// Parse a .func directive from a tokenized line and add to func_defs.
// .func name(arg1, arg2, ...) {body}
// The tokenizer splits on whitespace, so tokens will be like:
//   [".func", "name(arg1,arg2,...)", "{body}"] or with spaces in body
//   [".func", "name(arg1,", "arg2,...)", "{body}"]
// Declared in expression.hpp; external linkage so subcircuit_expand.cpp can
// reuse it to inline subckt-local funcs.
void parse_func_def(const std::vector<std::string>& tokens,
                    std::unordered_map<std::string, FuncDef>& func_defs) {
    if (tokens.size() < 3) return;

    // Join tokens 1..end to reconstruct the full signature + body string,
    // since the tokenizer may have split the signature across multiple tokens.
    std::string joined;
    for (size_t i = 1; i < tokens.size(); ++i) {
        if (!joined.empty()) joined += ' ';
        joined += tokens[i];
    }

    // Find the function name: everything before '('
    auto paren = joined.find('(');
    if (paren == std::string::npos) return;
    std::string fname = to_lower(joined.substr(0, paren));
    // Trim trailing whitespace from fname
    while (!fname.empty() && std::isspace(static_cast<unsigned char>(fname.back())))
        fname.pop_back();
    if (fname.empty()) return;

    // Find closing ')' for the argument list
    auto close_paren = joined.find(')', paren);
    if (close_paren == std::string::npos) return;

    // Extract argument names
    std::string args_str = joined.substr(paren + 1, close_paren - paren - 1);
    FuncDef def;
    std::istringstream argss(args_str);
    std::string arg;
    while (std::getline(argss, arg, ',')) {
        auto s = arg.find_first_not_of(" \t");
        auto e = arg.find_last_not_of(" \t");
        if (s != std::string::npos)
            def.args.push_back(to_lower(arg.substr(s, e - s + 1)));
    }

    // Body is everything after ')' — skip optional '=' and whitespace
    std::string body = joined.substr(close_paren + 1);
    // Trim leading whitespace
    while (!body.empty() && std::isspace(static_cast<unsigned char>(body.front())))
        body.erase(0, 1);
    // Skip optional '='
    if (!body.empty() && body.front() == '=') {
        body.erase(0, 1);
        while (!body.empty() && std::isspace(static_cast<unsigned char>(body.front())))
            body.erase(0, 1);
    }
    // Strip surrounding braces if present
    if (body.size() >= 2 && body.front() == '{' && body.back() == '}')
        body = body.substr(1, body.size() - 2);
    // Trim whitespace from body
    while (!body.empty() && std::isspace(static_cast<unsigned char>(body.front())))
        body.erase(0, 1);
    while (!body.empty() && std::isspace(static_cast<unsigned char>(body.back())))
        body.pop_back();

    if (body.empty()) return;
    def.body = body;
    func_defs[fname] = std::move(def);
}

// Case-folded search for "gnd", as the text is already lower case at the
// point ngspice 47 runs its own scan.
static std::size_t find_gnd(const std::string& text, std::size_t from) {
    for (std::size_t i = from; i + 3 <= text.size(); ++i) {
        if ((text[i] == 'g' || text[i] == 'G') && (text[i + 1] == 'n' || text[i + 1] == 'N') &&
            (text[i + 2] == 'd' || text[i + 2] == 'D'))
            return i;
    }
    return std::string::npos;
}

// ngspice 47 search_plain_identifier(line, "gnd") (inpcom.c:5924).
static bool has_plain_gnd(const std::string& token) {
    const auto identifier_char = [](char c) {
        return c == '_' || std::isalnum(static_cast<unsigned char>(c));
    };
    for (std::size_t p = find_gnd(token, 0); p != std::string::npos; p = find_gnd(token, p + 3)) {
        if ((p == 0 || !identifier_char(token[p - 1])) &&
            (p + 3 == token.size() || !identifier_char(token[p + 3])))
            return true;
    }
    return false;
}

// Remove one pair of braces that encloses the whole text. "{a}*v(x)/{b}" holds
// two brace groups and keeps both.
static void strip_enclosing_braces(std::string& text) {
    if (text.size() < 2 || text.front() != '{') return;
    int depth = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '{') ++depth;
        else if (text[i] == '}' && --depth == 0) {
            if (i + 1 == text.size()) text = text.substr(1, text.size() - 2);
            return;
        }
    }
}

// ngspice 47 find_assignment (inpcom.c:874): the first '=' that is not part
// of '==', '!=', '<=' or '>='.
static std::size_t find_assignment(const std::string& text) {
    for (std::size_t p = text.find('='); p != std::string::npos; p = text.find('=', p + 1)) {
        if (p + 1 < text.size() && text[p + 1] == '=') { ++p; continue; }
        if (p > 0 && (text[p - 1] == '!' || text[p - 1] == '<' || text[p - 1] == '>'))
            continue;
        return p;
    }
    return std::string::npos;
}

// ngspice 47 inp_fix_param_values (inpcom.c:4922, called at inpcom.c:1160
// before numparam expands the deck) puts braces around the right-hand side of
// an assignment unless the value already reads as a number, a brace
// expression, a string or a boolean. "R 1 2 R=if((x==y),Rmin,Rmax)" thereby
// becomes "R 1 2 R={if((x==y),Rmin,Rmax)}" and numparam evaluates it like any
// other brace expression. The value extends to the next white space outside
// parentheses.
//
// This applies the rule to device cards, the cards whose values neospice reads
// as numbers. It leaves alone:
//  - B cards, cards starting with "set" and cards naming ic.file, which 47
//    also skips;
//  - E and G cards, whose VALUE/TABLE expression neospice lowers from the
//    whole rest of the card, as 47 inp_compat does;
//  - X cards and dot cards (.param, .model, .subckt), whose values neospice
//    already reads as expressions;
//  - '[' vector and '<' complex values, which only XSPICE A cards take, and
//    neospice rejects A cards;
//  - quoted values: 47 has turned 'expr' into {expr} by this point
//    (inp_change_quotes) and neospice reads 'expr' as an expression.
// Only an assignment written in one token (key=value) is braced.
static void brace_assignment_values(std::vector<TokenizedLine>& lines) {
    const auto starts_ci = [](const std::string& text, const char* prefix) {
        const std::size_t length = std::strlen(prefix);
        return text.size() >= length && iequals(text.substr(0, length), prefix);
    };
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    for (auto& line : lines) {
        auto& tokens = line.tokens;
        if (tokens.empty() || tokens[0].empty()) continue;
        const char type = static_cast<char>(std::tolower(static_cast<unsigned char>(tokens[0][0])));
        if (type == '.' || type == 'b' || type == 'e' || type == 'g' || type == 'x') continue;
        if (starts_ci(tokens[0], "set")) continue;
        if (std::any_of(tokens.begin(), tokens.end(), [](const std::string& t) {
                return t.find("ic.file") != std::string::npos;
            }))
            continue;
        // inp_remove_excess_ws (inpcom.c:3913, run at inpcom.c:1118 before
        // inp_fix_param_values) has removed the white space around '=', so
        // "Q = (expr)" reaches the braces as one "Q=(expr)" assignment.
        // A lone "=" and a name or value that ends or starts at an '=' are
        // joined as inp_remove_ws does; a '{...}' group is one token already.
        for (std::size_t i = 0; i + 1 < tokens.size();) {
            if (i > 0 && !tokens[i].empty() && !tokens[i + 1].empty() &&
                (tokens[i].back() == '=' || tokens[i + 1][0] == '=')) {
                tokens[i] += tokens[i + 1];
                tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            } else {
                ++i;
            }
        }
        // inp_check_syntax reads "ac=" on a V or I card before the braces: a
        // word after it is not the magnitude but the next keyword.
        if (type == 'v' || type == 'i')
            for (std::size_t i = 3; i < tokens.size(); ++i)
                if (tokens[i].size() > 3 && starts_ci(tokens[i], "ac=") &&
                    std::isalpha(static_cast<unsigned char>(tokens[i][3]))) {
                    tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                                  tokens[i].substr(3));
                    tokens[i].erase(3);
                }
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            const std::size_t eq = find_assignment(tokens[i]);
            if (eq == std::string::npos || eq == 0 || eq + 1 == tokens[i].size()) continue;
            const std::string value = tokens[i].substr(eq + 1);
            const char c0 = value[0];
            const char c1 = value.size() > 1 ? value[1] : '\0';
            const char c2 = value.size() > 2 ? value[2] : '\0';
            if (digit(c0) || c0 == '{' || c0 == '.' || c0 == '"' || c0 == '\'' ||
                c0 == '[' || c0 == '<' ||
                ((c0 == '-' || c0 == '+') && digit(c1)) ||
                ((c0 == '-' || c0 == '+') && c1 == '.' && digit(c2)) ||
                starts_ci(value, "true") || starts_ci(value, "false"))
                continue;
            // The value runs to white space outside parentheses, so an
            // argument list written with spaces continues into later tokens.
            int parens = 0;
            for (char c : value) {
                if (c == '(') ++parens;
                else if (c == ')') --parens;
            }
            std::string braced = tokens[i].substr(0, eq + 1) + "{" + value;
            std::size_t last = i;
            while (parens > 0 && last + 1 < tokens.size()) {
                const std::string& next = tokens[++last];
                braced += ' ';
                braced += next;
                for (char c : next) {
                    if (c == '(') ++parens;
                    else if (c == ')') --parens;
                }
            }
            braced += '}';
            tokens[i] = std::move(braced);
            tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                         tokens.begin() + static_cast<std::ptrdiff_t>(last) + 1);
        }
    }
}

// A '{' written in front of a parameter name on a .subckt or X card, as in
//     .SUBCKT MP58270 1 2 10 {N=1 DCR=.1M IC=0 }
// ngspice 47 does not read it as an expression. inp_fix_subckt (inpcom.c:3723)
// and inp_get_params (inpcom.c:4091) cut each assignment from the
// non-white-space run before its '=' to the end of its value (a brace group
// only when the value itself starts with '{'), and drop the text after the
// last assignment, here the lone '}'. nupa_subcktcall (xpressn.c:1568) then
// names each parameter by the identifier that ends at its '=', so "{N=1"
// defines N. The tokenizer has joined such a group into one token; split it
// back into its assignments, named as numparam names them.
static void split_brace_led_parameter_names(std::vector<TokenizedLine>& lines) {
    const auto identifier_start = [](char c) {
        return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
    };
    const auto identifier_char = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    };
    // "{name=value...": the brace stands where a parameter name starts.
    const auto brace_led_name = [&](const std::string& token) {
        if (token.size() < 3 || token[0] != '{' || !identifier_start(token[1])) return false;
        std::size_t i = 2;
        while (i < token.size() && identifier_char(token[i])) ++i;
        return i + 1 < token.size() && token[i] == '=' && token[i + 1] != '=';
    };
    for (auto& line : lines) {
        auto& tokens = line.tokens;
        if (tokens.size() < 3 || tokens[0].empty()) continue;
        const bool subckt = iequals(tokens[0], ".subckt");
        const bool instance = tokens[0][0] == 'x' || tokens[0][0] == 'X';
        if (!subckt && !instance) continue;
        std::vector<std::string> out;
        out.reserve(tokens.size());
        bool changed = false;
        for (const auto& token : tokens) {
            if (!brace_led_name(token)) {
                out.push_back(token);
                continue;
            }
            changed = true;
            const std::string text = token.substr(1);
            const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
            std::size_t from = 0;
            for (;;) {
                const std::size_t rel = find_assignment(text.substr(from));
                if (rel == std::string::npos) break;
                const std::size_t eq = from + rel;
                std::size_t name_end = eq;
                while (name_end > from && space(text[name_end - 1])) --name_end;
                std::size_t name_begin = name_end;
                while (name_begin > from && !space(text[name_begin - 1])) --name_begin;
                std::size_t value_begin = eq + 1;
                while (value_begin < text.size() && space(text[value_begin])) ++value_begin;
                std::size_t value_end = value_begin;
                if (value_begin < text.size() && text[value_begin] == '{') {
                    int depth = 0;
                    for (; value_end < text.size(); ++value_end) {
                        if (text[value_end] == '{') ++depth;
                        else if (text[value_end] == '}' && --depth == 0) { ++value_end; break; }
                    }
                } else {
                    while (value_end < text.size() && !space(text[value_end])) ++value_end;
                }
                out.push_back(text.substr(name_begin, name_end - name_begin) + "=" +
                              text.substr(value_begin, value_end - value_begin));
                from = value_end;
            }
        }
        if (changed) tokens = std::move(out);
    }
}

// ngspice 47 inp_poly_2g6_compat (inpcom.c:9793). SPICE2G6 lets a
// one-dimensional polynomial E, F, G or H card omit "poly(1)":
// "h1 2 0 vled -.8 93.3" is V = -0.8 + 93.3*I(vled). ngspice 47 inserts
// "poly(1)" as the fourth white-space token of every such card whose fourth
// logical token is not a source keyword and that has more tokens after the
// controls and the gain, unless the next one starts with "ic=" or "m=".
// The cards that are too short for the walk stop the run ("No circuit
// loaded!", see reject_short_controlled_source). The walk below is a port of
// 47's, applied to the card text
// as 47 holds it at that point: quotes turned into braces
// (inp_change_quotes) and no white space around '=' (inp_remove_ws).
namespace {
namespace poly_2g6 {

constexpr std::size_t kNull = std::string::npos;

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

std::size_t skip_ws(const std::string& s, std::size_t p) {
    while (p < s.size() && is_space(s[p])) ++p;
    return p;
}

// string.c nexttok: skip one token; a ',' outside parentheses ends it.
std::size_t nexttok(const std::string& s, std::size_t p) {
    if (p == kNull) return kNull;
    p = skip_ws(s, p);
    if (p >= s.size()) return kNull;
    int paren = 0;
    for (; p < s.size() && !is_space(s[p]); ++p) {
        if (s[p] == '(') ++paren;
        else if (s[p] == ')') --paren;
        else if (s[p] == ',' && paren < 1) break;
    }
    while (p < s.size() && (is_space(s[p]) || s[p] == ',')) ++p;
    return p;
}

// string.c nexttok_noparens: '(', ')' and ',' end a token as white space does.
std::size_t nexttok_noparens(const std::string& s, std::size_t p) {
    if (p == kNull) return kNull;
    p = skip_ws(s, p);
    if (p >= s.size()) return kNull;
    for (; p < s.size() && !is_space(s[p]); ++p)
        if (s[p] == '(' || s[p] == ')' || s[p] == ',') break;
    while (p < s.size() &&
           (is_space(s[p]) || s[p] == ',' || s[p] == '(' || s[p] == ')'))
        ++p;
    return p;
}

// gettok_char(&s, '}', TRUE, TRUE) as the walk uses it: skip a nested
// {...} group and the white space after it. An unclosed group runs to the
// end of the line.
std::size_t skip_brace_group(const std::string& s, std::size_t p) {
    p = skip_ws(s, p);
    int count = 0;
    for (; p < s.size(); ++p) {
        if (s[p] == '{') ++count;
        else if (s[p] == '}') --count;
        if (count == 0) break;
    }
    if (p >= s.size()) return s.size();
    return skip_ws(s, p + 1);
}

bool ciprefix(const char* prefix, const std::string& s, std::size_t p) {
    for (; *prefix; ++prefix, ++p) {
        if (p >= s.size() ||
            std::tolower(static_cast<unsigned char>(s[p])) != *prefix)
            return false;
    }
    return true;
}

// The card text the 47 walk reads: inp_change_quotes turns each pair of
// single quotes into braces, inp_remove_ws drops white space next to '='.
std::string walk_text(const std::vector<std::string>& tokens) {
    std::string joined;
    for (const auto& token : tokens) {
        if (!joined.empty()) joined += ' ';
        joined += token;
    }
    bool open_quote = false;
    for (char& c : joined) {
        if (c == '\'') {
            c = open_quote ? '}' : '{';
            open_quote = !open_quote;
        }
    }
    std::string text;
    for (std::size_t i = 0; i < joined.size(); ++i) {
        if (is_space(joined[i])) {
            const std::size_t next = skip_ws(joined, i);
            if (next < joined.size() && joined[next] != '=') text += ' ';
            i = next - 1;
            continue;
        }
        text += joined[i];
        if (joined[i] == '=') i = skip_ws(joined, i + 1) - 1;
    }
    return text;
}

enum class Action { keep, insert_poly, reject_syntax, reject_parameters };

Action classify(const std::string& s, char type) {
    std::size_t p = 0;
    p = nexttok_noparens(s, p);
    p = nexttok_noparens(s, p);
    p = nexttok_noparens(s, p);
    if (p == kNull) return Action::reject_syntax;
    for (const char* keyword : {"poly", "value", "vol", "table", "laplace", "cur",
                                "vccs", "vcvs", "ccvs", "cccs"})
        if (ciprefix(keyword, s, p)) return Action::keep;
    if (type == 'e' || type == 'g') {
        p = nexttok_noparens(s, p);
        p = nexttok_noparens(s, p);
        if (p == kNull) return Action::reject_parameters;
        if (ciprefix("table", s, p)) return Action::keep;
    } else {
        p = nexttok(s, p);
        if (p == kNull) return Action::reject_parameters;
    }
    if (s[p] == '{')
        p = skip_brace_group(s, p);
    else
        p = nexttok(s, p);
    if (p == kNull) return Action::reject_parameters;
    if (p >= s.size()) return Action::keep;
    if (ciprefix("ic=", s, p) || ciprefix("m=", s, p)) return Action::keep;
    return Action::insert_poly;
}

// 47 inserts the token after three nexttok() steps over the card. Find that
// point in the token list, splitting a token when a ',' ends the step inside
// it.
void insert_poly(std::vector<std::string>& tokens) {
    std::string joined;
    std::vector<std::size_t> starts;
    for (const auto& token : tokens) {
        if (!joined.empty()) joined += ' ';
        starts.push_back(joined.size());
        joined += token;
    }
    std::size_t p = nexttok(joined, nexttok(joined, nexttok(joined, 0)));
    if (p == kNull) p = joined.size();
    std::size_t index = tokens.size();
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const std::size_t end = starts[i] + tokens[i].size();
        if (p <= starts[i]) { index = i; break; }
        if (p < end) {
            std::string tail = tokens[i].substr(p - starts[i]);
            tokens[i].erase(p - starts[i]);
            tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(i) + 1, std::move(tail));
            index = i + 1;
            break;
        }
    }
    tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(index), "poly(1)");
}

} // namespace poly_2g6
} // namespace

static std::string join_tokens(const std::vector<std::string>& tokens) {
    std::string joined;
    for (const auto& token : tokens) {
        if (!joined.empty()) joined += ' ';
        joined += token;
    }
    return joined;
}

// ngspice 47 ENHtranslate_poly (xspice/enh/enhtrans.c:86-145) turns a POLY
// E, F, G or H card into an spice2poly A instance and the model card
// ".model a$poly$<name> spice2poly coef = [ <coefficients> ]"
// (two2three_translate, enhtrans.c:300-520): the card without " m=<value>",
// read with MIFgettok, minus the name, the two outputs, POLY, the dimension
// and the controls, is the coefficient list. INPpas2 reads that model when
// it builds the instance (MIFgetMod), so a coefficient that is not a real
// number stops the run there: "MIF-ERROR - model: a$poly$<name> - Bad real
// value" (MIFget_real, mifgetvalue.c:336-348). neospice reads the
// coefficients itself (parse_poly_coeffs); this check gives the card 47's
// error.
static void check_poly_coefs_ngspice47(const TokenizedLine& line, int dim, char type) {
    if (dim < 1 || line.tokens.empty()) return;
    std::string card = to_lower(join_tokens(line.tokens));
    if (const auto mb = card.find(" m="); mb != std::string::npos) {
        std::size_t e = mb + 3;
        while (e < card.size() && card[e] == ' ') ++e;
        while (e < card.size() && card[e] != ' ') ++e;
        std::fill(card.begin() + static_cast<std::ptrdiff_t>(mb),
                  card.begin() + static_cast<std::ptrdiff_t>(e), ' ');
    }
    const auto toks = xspice::mif_tokens(card);
    const std::size_t conns = (type == 'e' || type == 'g') ? 2u * static_cast<std::size_t>(dim)
                                                           : static_cast<std::size_t>(dim);
    const std::size_t first = 5 + conns;
    if (toks.size() <= first) return;
    const xspice::CodeModelSpec* spec = xspice::find_lowered_code_model("spice2poly");
    if (!spec) return;
    const std::string model =
        "a$poly$" + to_lower(event::mif_instance_name(line.tokens[0], line.designator_pos,
                                                      line.name_groups));
    std::string text = ".model " + model + " spice2poly coef = [";
    for (std::size_t i = first; i < toks.size(); ++i) text += ' ' + toks[i];
    text += " ]";
    try {
        (void)xspice::read_a_model(text, model, *spec);
    } catch (const xspice::ACardError& e) {
        // Only a coefficient that is not a number stops the card here. 47
        // also rejects a single coefficient (spice2poly ifspec.ifs, coef
        // Vector_Bounds [2 -]: "Too few values for parameter 'coef'"); that
        // bound is not applied here, a one-coefficient POLY keeps its
        // existing reading.
        if (std::string_view(e.what()).find("Bad real value") != std::string_view::npos)
            card_error("Line %d: %s", line.line_number, e.what());
    }
}

// The FREQ card of an E or G line, read from its designator on (a subcircuit
// instance prefixes the name, replace_freq sees the name as written).
static std::optional<FreqCard> freq_card_of(const TokenizedLine& line) {
    if (line.tokens.empty()) return std::nullopt;
    std::vector<std::string> tokens = line.tokens;
    tokens[0] = tokens[0].substr(std::min(line.designator_pos, tokens[0].size()));
    return parse_freq_card(join_tokens(tokens));
}

// "Exxx n1 n2 vol={expr}" and "Gxxx n1 n2 cur={expr}" are the forms inp_compat
// writes for VALUE={expr} (inpcom.c:6210, 6490), and a netlist may use them
// itself. Give them the VALUE spelling, so one reading serves both.
static void vol_cur_to_value(std::vector<std::string>& tokens, char type) {
    if (tokens.size() < 4) return;
    const std::string word = to_lower(tokens[3].substr(0, 3));
    if (word != (type == 'e' ? "vol" : "cur")) return;
    const bool assigned = tokens[3].size() > 3
        ? tokens[3][3] == '='
        : tokens.size() > 4 && tokens[4].front() == '=';
    if (assigned) tokens[3].replace(0, 3, "value");
}

static void poly_2g6_compat(std::vector<TokenizedLine>& lines) {
    for (auto& line : lines) {
        auto& tokens = line.tokens;
        if (tokens.empty() || tokens[0].empty()) continue;
        const char type = static_cast<char>(std::tolower(static_cast<unsigned char>(tokens[0][0])));
        if (type != 'e' && type != 'f' && type != 'g' && type != 'h') continue;
        // replace_freq runs before inp_poly_2g6_compat and removes the card.
        if ((type == 'e' || type == 'g') && freq_card_of(line))
            continue;
        if (type == 'e' || type == 'g') vol_cur_to_value(tokens, type);
        if (poly_2g6::classify(poly_2g6::walk_text(tokens), type) ==
            poly_2g6::Action::insert_poly)
            poly_2g6::insert_poly(tokens);
    }
}

// The cards too short for the inp_poly_2g6_compat walk stop the whole run in
// ngspice 47. 47 has commented out the unused subcircuits by then
// (comment_out_unused_subckt_models), so neospice checks the cards it
// builds, not every card of a library.
static void reject_short_controlled_source(const TokenizedLine& line, char type) {
    if ((type == 'e' || type == 'g') && freq_card_of(line))
        return;
    const auto action = poly_2g6::classify(poly_2g6::walk_text(line.tokens), type);
    if (action != poly_2g6::Action::reject_syntax &&
        action != poly_2g6::Action::reject_parameters)
        return;
    std::string card;
    for (const auto& token : line.tokens) card += (card.empty() ? "" : " ") + token;
    throw ParseError("Line " + std::to_string(line.line_number) +
                     (action == poly_2g6::Action::reject_syntax
                          ? ": bad syntax of line '"
                          : ": not enough parameters in line '") +
                     card + "'; no circuit loaded");
}

// ngspice 47 inp_fix_gnd_name (inpcom.c:2354): replace a gnd delimited by
// white space, ',', '(' or ')' with 0 on every card after its first token.
// In ps mode the cards from a .subckt line that names gnd through the next
// .ends are left alone, so there gnd is an ordinary formal or local node.
// Any .ends ends that range, including the .ends of a nested definition.
// ngspice removes the white space around '=' earlier (.param gnd = 1k stays a
// parameter), so a token next to a separate '=' is not delimited here.
static void fix_gnd_names(std::vector<TokenizedLine>& lines, bool ps_mode) {
    const auto starts_with = [](const std::string& text, const char* prefix) {
        const std::size_t length = std::strlen(prefix);
        return text.size() >= length && iequals(text.substr(0, length), prefix);
    };
    const auto space_or = [](char c, char other) {
        return std::isspace(static_cast<unsigned char>(c)) != 0 || c == ',' || c == other;
    };
    bool keep_gnd = false;
    for (auto& line : lines) {
        auto& tokens = line.tokens;
        if (tokens.empty()) continue;
        if (ps_mode) {
            if (starts_with(tokens[0], ".subckt") &&
                std::any_of(tokens.begin() + 1, tokens.end(), has_plain_gnd))
                keep_gnd = true;
            if (starts_with(tokens[0], ".ends")) keep_gnd = false;
        }
        if (keep_gnd) continue;
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            auto& token = tokens[i];
            for (std::size_t p = find_gnd(token, 0); p != std::string::npos;) {
                const bool glued_before = p == 0 && i > 1 && tokens[i - 1].back() == '=';
                const bool glued_after = p + 3 == token.size() && i + 1 < tokens.size() &&
                                         tokens[i + 1].front() == '=';
                const bool before = p == 0 ? !glued_before : space_or(token[p - 1], '(');
                const bool after = p + 3 == token.size() ? !glued_after : space_or(token[p + 3], ')');
                if (before && after) {
                    token.replace(p, 3, "0");
                    p = find_gnd(token, p + 1);
                } else {
                    p = find_gnd(token, p + 3);
                }
            }
        }
    }
}

// ngspice 47 inp_compat (inpcom.c:7061-7098) replaces a K card that names
// more than two inductors with one two-inductor card per pair, before any
// subcircuit is expanded:
//   K1 L1 L2 L3 k  ->  K1_1_2 L1 L2 k, K1_1_3 L1 L3 k, K1_2_3 L2 L3 k
// Every token between the name and the last one is an inductor name. The
// new cards follow the original in pair order and the original is dropped.
static void split_multi_inductor_k(std::vector<TokenizedLine>& lines) {
    std::vector<TokenizedLine> out;
    out.reserve(lines.size());
    for (auto& line : lines) {
        const auto& tokens = line.tokens;
        const bool is_k = !tokens.empty() && !tokens[0].empty() &&
                          std::tolower(static_cast<unsigned char>(tokens[0][0])) == 'k';
        if (!is_k || tokens.size() < 5) {
            out.push_back(std::move(line));
            continue;
        }
        const std::size_t inductors = tokens.size() - 2;
        for (std::size_t a = 0; a + 1 < inductors; ++a) {
            for (std::size_t b = a + 1; b < inductors; ++b) {
                TokenizedLine pair;
                pair.line_number = line.line_number;
                pair.designator_pos = line.designator_pos;
                pair.library_text = line.library_text;
                pair.source_file = line.source_file;
                pair.tokens = {tokens[0] + "_" + std::to_string(a + 1) + "_" +
                                   std::to_string(b + 1),
                               tokens[1 + a], tokens[1 + b], tokens.back()};
                out.push_back(std::move(pair));
            }
        }
    }
    lines = std::move(out);
}

// ngspice 47 newcompat as numparam reads it. pspice_compat() (inpcompat.c)
// adds its .func macros to the whole deck with `a` (pspice_compat_a) and to
// each file read through .include or .lib otherwise; the macros are global.
// hs and ps exclude each other (set_compat_mode keeps ps).
void NetlistParser::apply_numparam_mode(SpiceDialect dialect,
                                        const std::vector<TokenizedLine>& lines) const {
    const bool ps = ps_mode(dialect);
    const bool a = force_a_mode_.value_or(force_pspice_compat_.value_or(false));
    bool library = false;
    for (const auto& line : lines) {
        if (line.library_text) { library = true; break; }
    }
    NumparamMode mode;
    mode.pspice_macros = ps && (a || library);
    mode.ltspice = force_lt_mode_.value_or(false);
    mode.hspice = force_hs_mode_.value_or(false) && !ps;
    set_numparam_mode(mode);
}

Circuit NetlistParser::parse(const std::string& netlist) {
    auto prepared = prepare(netlist);
    // Keep the extracted definitions inspectable through subcircuit_defs().
    subcircuit_defs_ = std::move(prepared.subcircuit_defs);
    return build_circuit(std::move(prepared.lines), subcircuit_defs_, prepared.definition_scan,
                         prepared.title, prepared.dialect, prepared.infile_path);
}

// ngspice 47 pspice_compat (inpcompat.c:1105-1119): the PSpice substrate node
// of a Q card, "q1 c b e [sub] model", loses its brackets. 47 edits the card
// text before subcircuit expansion, so only brackets written on the Q card
// itself go; a node "[sub]" that an X card passes in keeps its name, and it is
// not the node "sub". Under `ps` without `a` only included files are edited.
static void pspice_substrate_compat(std::vector<TokenizedLine>& lines, bool whole_deck) {
    for (TokenizedLine& line : lines) {
        std::vector<std::string>& t = line.tokens;
        if (!whole_deck && line.source_file == 0) continue;
        if (t.size() < 5 || t[0].empty() || (t[0][0] != 'q' && t[0][0] != 'Q')) continue;
        if (t[4].empty() || t[4][0] != '[') continue;
        t[4].erase(0, 1);
        for (std::size_t i = 4; i < t.size(); ++i) {
            const std::size_t close = t[i].find(']');
            if (close == std::string::npos) continue;
            std::string rest = t[i].substr(close + 1);
            t[i].resize(close);
            if (!rest.empty())
                t.insert(t.begin() + static_cast<std::ptrdiff_t>(i) + 1, std::move(rest));
            break;
        }
        t.erase(std::remove(t.begin() + 4, t.end(), std::string()), t.end());
    }
}

// ngspice 47 inp_vdmos_model (inpcom.c:8707-8766): in a deck with a VDMOS
// model, the first M card that holds the word "thermal" needs a VDMOS model
// name after five nodes, or no circuit is loaded. The cards after it are not
// tested. The card is not tied to VDMOS: an M card of another model with that
// text fails here as well.
static void check_vdmos_thermal_card(const std::vector<TokenizedLine>& lines) {
    std::vector<std::string> models;
    for (const auto& line : lines)
        if (line.tokens.size() > 2 && iequals(line.tokens[0], ".model") &&
            to_lower(line.tokens[2]).compare(0, 5, "vdmos") == 0)
            models.push_back(to_lower(line.tokens[1]));
    if (models.empty()) return;
    for (const auto& line : lines) {
        const auto& tokens = line.tokens;
        if (tokens.empty() || tokens[0].empty() || (tokens[0][0] != 'm' && tokens[0][0] != 'M'))
            continue;
        if (std::none_of(tokens.begin(), tokens.end(), [](const std::string& t) {
                return to_lower(t).find("thermal") != std::string::npos;
            }))
            continue;
        if (tokens.size() > 6) {
            const std::string name = to_lower(tokens[6]);
            for (const auto& model : models)
                if (model.compare(0, name.size(), name) == 0) return;
        }
        throw ParseError("Line " + std::to_string(line.line_number) + ": '" + tokens[0] +
                         "': we need exactly 5 nodes, drain, gate, source, tjunction, tcase, "
                         "in the first VDMOS instance line with the thermal flag; no circuit "
                         "loaded");
    }
}

PreparedNetlist NetlistParser::prepare(const std::string& netlist) {
    PreparedNetlist prepared;
    prepared.infile_path = infile_path_;

    // The first line of a file is its title, also when it is blank (inp_readall).
    // Text from a caller may start with newlines before the title (a raw string
    // literal does), so they are skipped there.
    size_t start = 0;
    while (start < netlist.size() &&
           std::isspace(static_cast<unsigned char>(netlist[start])))
        ++start;
    if (infile_path_ && netlist.find('\n') < start) start = 0;
    std::string trimmed = netlist.substr(start);

    if (dialect_ == SpiceDialect::AUTO)
        dialect_ = detect_dialect(trimmed);
    prepared.dialect = dialect_;

    // Extract the title (first line) before tokenization discards it.
    {
        // A library-text marker is not netlist text (tokenize() skips it too).
        size_t title_start = 0;
        while (trimmed.compare(title_start, 1, "\x01") == 0) {
            const auto marker_end = trimmed.find('\n', title_start);
            if (marker_end == std::string::npos) { title_start = trimmed.size(); break; }
            title_start = marker_end + 1;
        }
        auto nl = trimmed.find('\n', title_start);
        std::string first_line = (nl != std::string::npos)
                                     ? trimmed.substr(title_start, nl - title_start)
                                     : trimmed.substr(title_start);
        while (!first_line.empty() && (first_line.back() == '\r' || first_line.back() == ' ' || first_line.back() == '\t'))
            first_line.pop_back();
        std::transform(first_line.begin(), first_line.end(), first_line.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        prepared.title = first_line;
    }

    // The PSpice U-device translator, first among the PSpice compatibility
    // steps as in ngspice 47 (udevice_stage.hpp explains the position). It
    // reads the cards before the single-quote rewrite, as 47's does.
    const bool udevice_stage = ps_mode(dialect_);
    prepared.lines = tokenize(trimmed,
                              TokenizeOptions{.ps_mode = ps_mode(dialect_),
                                              .defer_card_rewrites = udevice_stage},
                              &prepared.source_files);
    if (udevice_stage) {
        prepared.udevice_stage = run_udevice_stage(
            prepared.lines, prepared.source_files,
            UdeviceStageOptions{.ps = true, .a = a_mode(), .variables = &variables_});
        finish_card_tokens(prepared.lines);
    }
    apply_numparam_mode(dialect_, prepared.lines);
    fix_gnd_names(prepared.lines, ps_mode(dialect_));
    split_brace_led_parameter_names(prepared.lines);
    brace_assignment_values(prepared.lines);
    poly_2g6_compat(prepared.lines);
    meas_current(prepared.lines);
    split_multi_inductor_k(prepared.lines);
    if (ps_mode(dialect_)) add_pspice_predefined_params(prepared.lines);
    fix_temper_in_param(prepared.lines);
    if (ps_mode(dialect_)) pspice_tc_compat(prepared.lines);
    if (ps_mode(dialect_)) pspice_substrate_compat(prepared.lines, a_mode());
    behavioral_passive_compat(prepared.lines);
    // inp_spsource runs inp_casefix on every card after inp_readall and
    // before subcircuit expansion (inp.c:813-817).
    casefix_cards(prepared.lines);
    check_vdmos_thermal_card(prepared.lines);
    pass0_extract_subcircuits(prepared.lines, prepared.subcircuit_defs);
    prepared.definition_scan = scan_definitions(prepared.subcircuit_defs);
    return prepared;
}

static bool is_option_card(const TokenizedLine& line) {
    return !line.tokens.empty() && to_lower(line.tokens[0]).compare(0, 4, ".opt") == 0;
}

static bool has_a_card(const std::vector<TokenizedLine>& lines) {
    return std::any_of(lines.begin(), lines.end(), [](const TokenizedLine& line) {
        return !line.tokens.empty() && !line.tokens[0].empty() &&
               (line.tokens[0][0] == 'a' || line.tokens[0][0] == 'A');
    });
}

DefinitionScan scan_definitions(const std::unordered_map<std::string, SubcircuitDef>& defs) {
    DefinitionScan scan;
    scan.string_params = has_string_params(defs);
    for (const auto& [name, def] : defs) {
        scan.a_cards = scan.a_cards || has_a_card(def.body);
        scan.dot_if_balance += dot_if_balance(def.body);
        std::vector<TokenizedLine> cards;
        std::copy_if(def.body.begin(), def.body.end(), std::back_inserter(cards), is_option_card);
        if (!cards.empty()) scan.option_cards.push_back(std::move(cards));
    }
    return scan;
}

Circuit NetlistParser::parse_prepared(const PreparedNetlist& prepared) {
    return build_circuit(prepared.lines, prepared.subcircuit_defs, prepared.definition_scan,
                         prepared.title, prepared.dialect, prepared.infile_path);
}

// ngspice 47 frontend/parser/numparse.c ft_numparse(&s, FALSE, &v) with
// ft_strictnumparse off: a number with an optional scale factor, then any
// letters and underscores skipped. Returns -1 when no number is found.
static bool ft_decimal_number(const char*& p, double& val_out, bool& is_integer) {
    double sign = 1.0;
    const char* cur = p;
    char ch = *cur;
    if (ch == '+') ch = *++cur;
    else if (ch == '-') { ch = *++cur; sign = -1.0; }
    if ((!std::isdigit(static_cast<unsigned char>(ch)) && ch != '.') ||
        (ch == '.' && !std::isdigit(static_cast<unsigned char>(cur[1]))))
        return false;
    double val = 0.0;
    for (;; ++cur) {
        const unsigned digit = static_cast<unsigned>(*cur) - static_cast<unsigned>('0');
        if (digit > 9) break;
        val = val * 10.0 + static_cast<double>(digit);
    }
    is_integer = true;
    if (*cur == '.') {
        const char* p0 = ++cur;
        double numerator = 0.0;
        is_integer = false;
        for (;; ++cur) {
            const unsigned digit = static_cast<unsigned>(*cur) - static_cast<unsigned>('0');
            if (digit > 9) {
                val += numerator * std::pow(10.0, static_cast<double>(p0 - cur));
                break;
            }
            numerator = numerator * 10.0 + static_cast<double>(digit);
        }
    }
    val_out = sign * val;
    p = cur;
    return true;
}

static bool ft_numparse(const std::string& text, double& out) {
    const char* cur = text.c_str();
    double mant = 0.0, expo = 0.0;
    bool integer = false;
    if (!ft_decimal_number(cur, mant, integer)) return false;
    switch (*cur) {
    case 'e': case 'E': {
        ++cur;
        bool dummy = false;
        if (!ft_decimal_number(cur, expo, dummy)) { expo = 0.0; --cur; }
        break;
    }
    case 't': case 'T': expo = 12.0; ++cur; break;
    case 'g': case 'G': expo = 9.0; ++cur; break;
    case 'k': case 'K': expo = 3.0; ++cur; break;
    case 'u': case 'U': expo = -6.0; ++cur; break;
    case 'n': case 'N': expo = -9.0; ++cur; break;
    case 'p': case 'P': expo = -12.0; ++cur; break;
    case 'f': case 'F': expo = -15.0; ++cur; break;
    case 'a': case 'A': expo = -18.0; ++cur; break;
    case 'm': case 'M': {
        char c1 = cur[1], c2 = c1 ? cur[2] : '\0';
        if ((c1 == 'e' || c1 == 'E') && (c2 == 'g' || c2 == 'G')) { expo = 6.0; cur += 3; }
        else if ((c1 == 'i' || c1 == 'I') && (c2 == 'l' || c2 == 'L')) {
            expo = -6.0; mant *= 25.4; cur += 3;
        } else { expo = -3.0; ++cur; }
        break;
    }
    default: expo = 0.0;
    }
    out = mant * (expo == 0.0 ? 1.0 : std::pow(10.0, expo));
    return true;
}

// The "scale" front-end variable. ngspice 47 inp.c inp_dodeck turns every
// .options word of the deck into a variable (options.c inp_getopts removes
// the cards, cp_setparse reads them) before any device is parsed, and the
// device parameter code reads it with cp_getvar("scale", CP_REAL). Within a
// card the last word wins (cp_setparse prepends); across cards the first
// card with a scale word wins (cp_getvar finds the first variable of the
// name). A word that is not a number (a bare "scale", "scale=abc") finds
// the variable but not as a real, so scale stays 1.
// A card with '{' is left in the deck by inp_getopts and read by INPdoOpts,
// which has no "scale" option: the deck fails.
static void resolve_scale_option(
    const std::vector<TokenizedLine>& lines,
    const std::vector<std::vector<TokenizedLine>>& def_cards, SimOptions& options) {
    bool decided = false;
    auto scan = [&](const std::vector<TokenizedLine>& cards) {
        for (const auto& card : cards) {
            if (card.tokens.empty()) continue;
            const std::string head = to_lower(card.tokens[0]);
            if (head.compare(0, 4, ".opt") != 0) continue;
            const auto& tk = card.tokens;
            bool braced = false;
            for (const auto& t : tk) if (t.find('{') != std::string::npos) braced = true;
            // cp_setparse over the words after the card name.
            enum class Kind { Bool, Real, Str };
            bool have = false;
            Kind kind = Kind::Bool;
            double value = 0.0;
            auto record = [&](const std::string& name, Kind k, double v) {
                if (to_lower(name) != "scale") return;
                have = true; kind = k; value = v;
            };
            auto record_value = [&](const std::string& name, std::string val) {
                if (val.size() >= 2 && val.front() == '"' && val.back() == '"')
                    val = val.substr(1, val.size() - 2);
                double v = 0.0;
                if (ft_numparse(val, v)) record(name, Kind::Real, v);
                else record(name, Kind::Str, 0.0);
            };
            std::size_t i = 1;
            while (i < tk.size()) {
                std::string name = tk[i++];
                const bool has_eq = name.find('=') != std::string::npos;
                if ((i >= tk.size() || tk[i][0] != '=') && !has_eq) {
                    record(name, Kind::Bool, 0.0);
                    continue;
                }
                std::string val;
                if (i < tk.size() && tk[i] == "=") {
                    ++i;
                    if (i >= tk.size()) break;
                    val = tk[i++];
                } else if (i < tk.size() && tk[i][0] == '=') {
                    val = tk[i++].substr(1);
                } else {
                    const auto eq = name.find('=');
                    val = name.substr(eq + 1);
                    name = name.substr(0, eq);
                    if (val.empty()) {
                        if (i >= tk.size()) break;
                        val = tk[i++];
                    }
                }
                record_value(name, val);
            }
            if (!have) continue;
            if (braced)
                throw ParseError("Line " + std::to_string(card.line_number) +
                                 ": unknown option scale");
            if (decided) continue;
            decided = true;
            if (kind == Kind::Real) { options.scale_set = true; options.scale = value; }
        }
    };
    scan(lines);
    for (const auto& cards : def_cards) scan(cards);
}

// The `wnflag` front-end variable, which INPgetModBin reads with
// cp_getvar("wnflag", CP_NUM): a `set` variable, else a word of an .options
// card, in a .subckt or not. A card with '{' stays in the deck (see
// resolve_scale_option), and INPdoOpts has no "wnflag" option.
static int wnflag_variable(const std::vector<TokenizedLine>& lines,
                           const std::vector<std::vector<TokenizedLine>>& def_cards,
                           const FrontEndVariables& set_vars) {
    std::vector<std::vector<std::string>> cards;
    const auto scan = [&](const std::vector<TokenizedLine>& body) {
        for (const auto& line : body) {
            if (line.tokens.empty() ||
                to_lower(line.tokens[0]).compare(0, 4, ".opt") != 0)
                continue;
            std::vector<std::string> card;
            bool braced = false;
            for (const auto& token : line.tokens) {
                braced = braced || token.find('{') != std::string::npos;
                card.push_back(to_lower(token));
            }
            if (braced && event::options_card_variables({card}).contains("wnflag"))
                throw ParseError("Line " + std::to_string(line.line_number) +
                                 ": unknown option wnflag");
            cards.push_back(std::move(card));
        }
    };
    scan(lines);
    for (const auto& body : def_cards) scan(body);
    if (cards.empty() && set_vars.empty()) return 0;
    return event::FrontEndLookup(set_vars, event::options_card_variables(cards))
        .get_num("wnflag")
        .value_or(0);
}

// eval_opt (inp.c:430-475): the seed that `.options seed=` sets. inp_getopts
// puts each card in front of the ones before it and leaves out a card with
// '{', so the first card of the deck with a valid seed is the last one read
// and decides.
static std::optional<std::uint32_t> random_seed_option(const std::vector<TokenizedLine>& lines) {
    std::optional<std::uint32_t> seed;
    for (auto card = lines.rbegin(); card != lines.rend(); ++card) {
        if (card->tokens.empty() || to_lower(card->tokens[0]).compare(0, 4, ".opt") != 0) continue;
        std::string text;
        for (const auto& t : card->tokens) {
            if (!text.empty() && text.back() != '=' && t[0] != '=') text += ' ';
            text += to_lower(t);
        }
        const auto at = text.find("seed=");
        if (at == std::string::npos) continue;
        // inp_getopts leaves such a card to INPdoOpts, which has no seed.
        if (text.find('{') != std::string::npos)
            throw ParseError("Line " + std::to_string(card->line_number) + ": unknown option seed");
        const std::string token = text.substr(at + 5, text.find(' ', at) - at - 5);
        if (token == "random") {
            // The microseconds of the present time.
            const auto now = std::chrono::system_clock::now().time_since_epoch();
            seed = static_cast<std::uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(now).count() % 1000000);
            continue;
        }
        const int value = static_cast<int>(std::strtol(token.c_str(), nullptr, 10));  // atoi
        if (value > 0)
            seed = static_cast<std::uint32_t>(value);
        else
            std::fprintf(stderr, "Warning: Cannot convert 'option seed=%s' to seed value, skipped!\n",
                         token.c_str());
    }
    return seed;
}

Circuit NetlistParser::build_circuit(
    std::vector<TokenizedLine> lines,
    const std::unordered_map<std::string, SubcircuitDef>& given_defs,
    const DefinitionScan& given_scan, const std::string& title, SpiceDialect dialect,
    const std::optional<std::string>& infile_path) {
    std::unordered_map<std::string, SubcircuitDef> pasted_defs;
    std::map<std::string, std::string> strings;
    DefinitionScan pasted_scan;
    if (given_scan.string_params || has_string_params(lines)) {
        pasted_defs = given_defs;
        strings = paste_string_params(lines, pasted_defs);
        pasted_scan = scan_definitions(pasted_defs);
    }
    const DefinitionScan& scan = pasted_defs.empty() ? given_scan : pasted_scan;
    Circuit ckt;
    ParseState state(ckt, pasted_defs.empty() ? given_defs : pasted_defs);
    state.string_params = std::move(strings);
    state.variables = &variables_;
    state.parameter_overrides = parameter_overrides_;
    state.allow_external_code = allow_external_code_;
    state.lines = std::move(lines);
    state.dialect = dialect;
    state.ps_mode = ps_mode(dialect);
    state.xs_mode = force_xs_mode_.value_or(false);
    apply_numparam_mode(dialect, state.lines);
    ckt.title = title;

    // Surface PSpice/LTspice compatibility mode to the device layer. ngspice
    // applies several compat-only tweaks under -D ngbehavior=ps/lt/psa (e.g. the
    // diode RS=0 virtual series conductance in diosetup.c). Default is the
    // auto-detected dialect; an explicit override (CLI `-D ngbehavior=...`)
    // wins, since the keyword heuristic cannot classify keyword-free vendor libs.
    ckt.options.pspice_compat =
        force_pspice_compat_.value_or(dialect == SpiceDialect::PSPICE);

    resolve_scale_option(state.lines, scan.option_cards, ckt.options);
    frontend_vars::ScopedFrontendScale scale_guard(ckt.options.scale_set, ckt.options.scale);
    state.wnflag = wnflag_variable(state.lines, scan.option_cards, variables_);
    state.random_seed = random_seed_option(state.lines);
    for (auto it = scan.option_cards.begin();
         !state.random_seed && it != scan.option_cards.end(); ++it)
        state.random_seed = random_seed_option(*it);

    pass025_resolve_funcs_params(state);
    pass04_collect_globals(state);
    pass05_expand_subcircuits(state, scan);
    pass1_collect_models_params(state);
    pass2_parse_elements(state);
    bridge_event_nodes(state);
    add_cshunt_capacitors(state);
    pass3_resolve_deferred(state);
    refuse_event_instances(state);
    finish_event_side(state, infile_path);
    bind_hierarchy_metadata(state);

    ckt.finalize();
    return ckt;
}

// The front-end variables the event code reads with cp_getvar: the `set`
// variables, then the words of the deck's .options cards (ci_vars).
static event::FrontEndLookup event_variables(const ParseState& state,
                                             const FrontEndVariables& set_vars) {
    std::vector<std::vector<std::string>> cards;
    for (const auto& line : state.lines) {
        if (line.tokens.empty()) continue;
        if (to_lower(line.tokens[0]).compare(0, 4, ".opt") == 0) cards.push_back(line.tokens);
    }
    return event::FrontEndLookup(set_vars, event::options_card_variables(cards));
}

// inp_readall sets probe_alli_given when a card begins with ".probe" and
// names "alli" as a plain identifier (inpcom.c:9050-9058).
static bool probe_alli_given(const ParseState& state) {
    const auto identifier_char = [](char c) {
        return c == '_' || std::isalnum(static_cast<unsigned char>(c));
    };
    const auto scan = [&](const std::vector<TokenizedLine>& lines) {
        for (const auto& line : lines) {
            if (line.tokens.empty() || to_lower(line.tokens[0]).compare(0, 6, ".probe") != 0)
                continue;
            std::string text;
            for (const auto& t : line.tokens) text += t + ' ';
            for (std::size_t p = text.find("alli"); p != std::string::npos;
                 p = text.find("alli", p + 1)) {
                if ((p == 0 || !identifier_char(text[p - 1])) &&
                    (p + 4 >= text.size() || !identifier_char(text[p + 4])))
                    return true;
            }
        }
        return false;
    };
    if (scan(state.lines)) return true;
    for (const auto& [name, def] : state.subcircuit_defs)
        if (scan(def.body)) return true;
    return false;
}

// Evtcheck_nodes (evtcheck_nodes.c:684-817), run after INPpas2
// (spiceif.c:183-188).
void NetlistParser::bridge_event_nodes(ParseState& state) {
    if (!state.elaboration || !state.a_refusal.empty()) return;
    event::Elaboration& elab = *state.elaboration;
    const event::FrontEndLookup vars = event_variables(state, variables_);

    // evtcheck_nodes.c:699-706.
    if (elab.kernel.counts().num_nodes > 0 && probe_alli_given(state)) {
        std::fputs("\nError: Dot command '.probe alli' and digital nodes are not compatible.\n",
                   stderr);
        std::fputs("    Simulation will fail!\n\n", stderr);
        std::fputs("\nERROR: fatal error in ngspice, exit(1)\n", stderr);
        std::fflush(stderr);
        throw ControlledExitError(
            "Dot command '.probe alli' and digital nodes are not compatible: fatal error in "
            "ngspice, exit(1)",
            1);
    }

    const auto resolve = [&](const std::string& file) {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (fs::path(file).is_absolute()) return fs::exists(file, ec) ? file : std::string();
        if (!source_dir_.empty() && fs::exists(fs::path(source_dir_) / file, ec))
            return (fs::path(source_dir_) / file).string();
        return fs::exists(file, ec) ? file : std::string();
    };
    event::AutoBridgeContext ctx;
    ctx.vars = &vars;
    ctx.analog_node_exists = [&](const std::string& name) {
        if (name == "0") return true;
        // Circuit::find_node takes "gnd" for ground; ngspice's CKTnodes has
        // a node named "gnd" only when a card made one.
        if (name == "gnd" || name == "GND") return false;
        try {
            (void)state.ckt.find_node(name);
            return true;
        } catch (const std::out_of_range&) {
            return false;
        }
    };
    // nupa_get_param: the .param values of the deck, and those of each
    // subcircuit instance by their qualified name.
    ctx.real_param = [&](const std::string& name) -> std::optional<double> {
        const auto& scope =
            name.find('.') != std::string::npos ? state.instance_params.numbers : state.params;
        auto it = scope.find(name);
        if (it == scope.end()) return std::nullopt;
        return it->second;
    };
    ctx.string_param = [&](const std::string& name) -> std::optional<std::string> {
        const auto find = [&](const auto& scope) -> std::optional<std::string> {
            const auto it = scope.find(name);
            if (it == scope.end()) return std::nullopt;
            return it->second;
        };
        return name.find('.') != std::string::npos ? find(state.instance_params.strings)
                                                   : find(state.string_params);
    };
    ctx.file_exists = [&](const std::string& file) { return !resolve(file).empty(); };
    ctx.model_of = [&](const event::MifInstance& inst) -> const xspice::AModel* {
        const event::ElaboratedInstance* rec = elab.record_of(inst);
        if (!rec) return nullptr;
        auto it = state.a_models.find(rec->model_key);
        return it == state.a_models.end() ? nullptr : &it->second;
    };

    elab.auto_bridge = event::generate_auto_bridges(elab.kernel, ctx);
    if (!elab.auto_bridge.error.empty()) {
        // ft_sperror(E_PRIVATE, "Evtcheck_nodes") prints errMsg.
        throw ParseError("Evtcheck_nodes: " + elab.auto_bridge.error);
    }
    if (elab.auto_bridge.cards.empty()) return;
    if (vars.get_num("auto_bridge").value_or(1) >= 2) {
        for (const auto& l : elab.auto_bridge.listing) std::printf("%s\n", l.c_str());
        std::fflush(stdout);
    }

    // expand_deck (evtcheck_nodes.c:614-648): inp_readall and the
    // subcircuit expansion of the generated deck, then INPpas1 and INPpas2.
    std::string text;
    for (const auto& c : elab.auto_bridge.cards) text += c + "\n";
    std::set<std::string> include_stack;
    text = resolve_includes(text, source_dir_.empty() ? "." : source_dir_, include_stack);
    NetlistParser sub = *this;
    sub.dialect_ = state.dialect;
    const NumparamMode saved_mode = numparam_mode();
    PreparedNetlist bridge_deck = sub.prepare(text);
    const std::vector<TokenizedLine> cards = bridge_deck.subcircuit_defs.empty()
                                                 ? std::move(bridge_deck.lines)
                                                 : sub.expand_prepared(bridge_deck);
    set_numparam_mode(saved_mode);
    std::vector<TokenizedLine> elements;
    for (const auto& line : cards) {
        if (line.tokens.empty()) continue;
        const std::string head = to_lower(line.tokens[0]);
        if (head[0] == '*') continue;
        // The PSpice compatibility parameters inp_readall adds to every
        // deck (add_pspice_predefined_params) go to the bridge deck's own
        // numparam dictionary, which nothing reads after the expansion.
        if (head == ".param" || head == ".end") continue;
        if (head == ".model") {
            if (line.tokens.size() >= 2) {
                const std::string key = to_lower(line.tokens[1]);
                if (state.model_raw.find(key) == state.model_raw.end()) {
                    ParseState::RawModel rm;
                    rm.tokens = line.tokens;
                    rm.source_order = state.next_model_order++;
                    state.model_raw.emplace(key, std::move(rm));
                }
            }
            continue;
        }
        elements.push_back(line);
    }
    // INPpas2 on the bridge deck.
    state.lines.swap(elements);
    pass2_parse_elements(state);
    state.lines.swap(elements);
    state.lines.insert(state.lines.end(), std::make_move_iterator(elements.begin()),
                       std::make_move_iterator(elements.end()));
    if (!state.a_refusal.empty()) refuse_event_instances(state);
}

// The TEMPER parameters of an A device's model. inp_evaluate_temper (inp.c)
// sets them before each analysis and at each point of a .dc TEMP sweep through
// com_altermod: doset (spiceif.c) rounds an integer or boolean, and MIFmParam
// (mifmpara.c) keeps the value inside the limits of the ifspec.
static void follow_temperature(Circuit& ckt, const xspice::AModel& model,
                               event::MifInstance& instance) {
    if (model.temperature_expressions.empty()) return;
    auto holder = std::make_unique<ModelCardRuntime>();
    holder->update_model_temperature = [spec = model.spec, name = model.name, &instance,
                                        expressions = model.temperature_expressions](double celsius) {
        const std::unordered_map<std::string, double> parameters{{"temper", celsius}};
        for (auto it = expressions.rbegin(); it != expressions.rend(); ++it) {
            const auto& info = spec->params[it->first];
            double value =
                temper_altermod_value(eval_temperature_expression(it->second, parameters));
            if (!std::isfinite(value))
                throw ParseError("Model '" + name + "': non-finite temperature expression for '" +
                                 info.name + "'");
            auto& element = instance.param[static_cast<std::size_t>(it->first)].element.at(0);
            if (info.type == event::models::DataType::Real) {
                if (info.has_lower_limit) value = std::max(value, info.lower_limit.rvalue_cmpp);
                if (info.has_upper_limit) value = std::min(value, info.upper_limit.rvalue_cmpp);
                element.rvalue = value;
                continue;
            }
            int number = static_cast<int>(std::floor(value + 0.5));
            if (info.type == event::models::DataType::Integer) {
                if (info.has_lower_limit) number = std::max(number, info.lower_limit.ivalue);
                if (info.has_upper_limit) number = std::min(number, info.upper_limit.ivalue);
            }
            element.ivalue = number;
            element.bvalue = number != 0;
        }
    };
    ckt.add_model_card(std::move(holder));
}

// EVTinit (spiceif.c:200-207) and the setup the event side needs before
// the analysis: MIFsetup's parameter defaults, the hybrid devices, and the
// run's file context (Infile_Path, NGSPICE_INPUT_DIR; event/run_files.hpp).
void NetlistParser::finish_event_side(ParseState& state,
                                      const std::optional<std::string>& infile_path) {
    if (!state.elaboration) return;
    const event::FrontEndLookup vars = event_variables(state, variables_);
    state.elaboration->kernel.set_files(event::RunFiles::capture(infile_path));
    state.elaboration->kernel.set_external_code_allowed(state.allow_external_code);
    state.elaboration->finish(state.ckt, state.a_models, state.a_instances, vars);
    for (const auto& record : state.elaboration->instances())
        follow_temperature(state.ckt, state.a_models.at(record.model_key), *record.mif);
    if (state.elaboration->kernel.counts().num_insts > 0)
        state.ckt.set_event_elaboration(state.elaboration);
}

std::vector<TokenizedLine> NetlistParser::expand_prepared(const PreparedNetlist& prepared) {
    // The first steps of build_circuit(), up to subcircuit expansion.
    Circuit ckt;
    auto lines = prepared.lines;
    std::unordered_map<std::string, SubcircuitDef> pasted_defs;
    DefinitionScan pasted_scan;
    if (prepared.definition_scan.string_params || has_string_params(lines)) {
        pasted_defs = prepared.subcircuit_defs;
        (void)paste_string_params(lines, pasted_defs);
        pasted_scan = scan_definitions(pasted_defs);
    }
    const DefinitionScan& scan = pasted_defs.empty() ? prepared.definition_scan : pasted_scan;
    ParseState state(ckt, pasted_defs.empty() ? prepared.subcircuit_defs : pasted_defs);
    state.parameter_overrides = parameter_overrides_;
    state.lines = std::move(lines);
    state.dialect = prepared.dialect;
    state.ps_mode = ps_mode(prepared.dialect);
    state.xs_mode = force_xs_mode_.value_or(false);
    apply_numparam_mode(prepared.dialect, state.lines);
    ckt.title = prepared.title;
    ckt.options.pspice_compat =
        force_pspice_compat_.value_or(prepared.dialect == SpiceDialect::PSPICE);
    resolve_scale_option(state.lines, scan.option_cards, ckt.options);
    frontend_vars::ScopedFrontendScale scale_guard(ckt.options.scale_set, ckt.options.scale);
    pass025_resolve_funcs_params(state);
    pass04_collect_globals(state);
    pass05_expand_subcircuits(state, scan);
    return std::move(state.lines);
}

// ---------------------------------------------------------------------------
// Pass 0: Extract .subckt/.ends blocks into subcircuit definitions
// ---------------------------------------------------------------------------
void NetlistParser::pass0_extract_subcircuits(
    std::vector<TokenizedLine>& lines,
    std::unordered_map<std::string, SubcircuitDef>& subcircuit_defs,
    bool root_is_circuit) {
    {
        subcircuit_defs.clear();
        join_quoted_tokens(lines);
        std::vector<TokenizedLine> remaining_lines;
        remaining_lines.reserve(lines.size());

        int depth = 0;
        SubcircuitDef current_def;
        // Stack of outer defs when nesting deeper than 1
        std::vector<SubcircuitDef> def_stack;
        // Top-level names already declared (declare_subcircuit renames later ones).
        std::unordered_set<std::string> declared;
        // Names declared in each open scope, outermost first, for the ngspice
        // 47 inp_add_levels()/add_subckt() redefinition warning. Nested
        // definitions are renamed when their enclosing body is expanded.
        std::vector<std::unordered_set<std::string>> scope_names(1);
        // For an .ends with no open .subckt (ngspice 47 inp_check_syntax in
        // inpcom.c: "Mismatch of .subckt ... .ends statements!"): the
        // top-level definition closed most recently, and the index into
        // remaining_lines where the text after it starts. That text was
        // meant to be inside a definition, but now reads as top-level.
        std::string last_closed;
        size_t after_last_close = 0;

        for (auto& line : lines) {
            if (line.tokens.empty()) {
                if (depth > 0) {
                    current_def.body.push_back(std::move(line));
                } else {
                    remaining_lines.push_back(std::move(line));
                }
                continue;
            }

            // Only lines beginning with '.' can be .subckt/.ends; for the bulk
            // of library lines (.model cards, elements) skip the lowercasing.
            const std::string& tok0 = line.tokens[0];
            bool is_subckt = false, is_ends = false;
            if (tok0[0] == '.') {
                is_subckt = iequals(tok0, ".subckt");
                // .ends matches ".ends" exactly or any token starting ".ends..."
                if (!is_subckt && tok0.size() >= 5 &&
                    (tok0[1]=='e'||tok0[1]=='E') && (tok0[2]=='n'||tok0[2]=='N') &&
                    (tok0[3]=='d'||tok0[3]=='D') && (tok0[4]=='s'||tok0[4]=='S'))
                    is_ends = true;
            }

            if (is_subckt) {
                if (line.tokens.size() < 2) {
                    fprintf(stderr, "Warning: Line %d: .subckt requires a subcircuit name — skipping\n", line.line_number);
                    continue;
                }

                if (depth > 0) {
                    // Nested .subckt — push current onto the stack and start a new one
                    def_stack.push_back(std::move(current_def));
                    current_def = SubcircuitDef{};
                }

                // Parse the .subckt header: .subckt name [port...] [key=val ...]
                current_def.name = to_lower(line.tokens[1]);
                if (!scope_names.back().insert(current_def.name).second)
                    fprintf(stderr, "Warning: redefinition of .subckt %s, ignored\n",
                            current_def.name.c_str());
                scope_names.emplace_back();
                current_def.ports.clear();
                current_def.default_params.clear();
                current_def.optional_nodes.clear();
                current_def.body.clear();
                current_def.source_line = line.line_number;

                bool seen_param = false;
                bool in_optional = false;  // inside a PSpice OPTIONAL: section
                const std::vector<std::string> fields = subckt_header_fields(line.tokens);
                for (size_t i = 0; i < fields.size(); ++i) {
                    std::string tok = fields[i];
                    // Commas separate parameters in PSpice subckt headers
                    // ("Params:B0=1, B1=1,"): drop a standalone comma and strip
                    // a trailing comma glued to a token.
                    if (tok == ",") continue;
                    if (!tok.empty() && tok.back() == ',') tok.pop_back();
                    std::string tok_lower = to_lower(tok);
                    // A PSpice section keyword may be glued to the first param
                    // ("Params:B0=1") — strip the prefix so the rest parses.
                    for (const char* kw : {"params:", "optional:", "text:"}) {
                        size_t kl = std::char_traits<char>::length(kw);
                        if (tok_lower.size() > kl && tok_lower.compare(0, kl, kw) == 0) {
                            if (kw[0] == 'p') seen_param = true;
                            in_optional = kw[0] == 'o';
                            tok = tok.substr(kl);
                            tok_lower = to_lower(tok);
                            break;
                        }
                    }
                    // PSpice section keywords — skip the keyword itself
                    if (tok_lower == "params:" || tok_lower == "optional:" || tok_lower == "text:") {
                        if (tok_lower == "params:") seen_param = true;
                        in_optional = tok_lower == "optional:";
                        continue;
                    }
                    auto eq_pos = tok.find('=');
                    if (eq_pos != std::string::npos) {
                        // key=value => parameter default
                        std::string key = to_lower(tok.substr(0, eq_pos));
                        std::string val = tok.substr(eq_pos + 1);
                        if (key.empty()) {
                            fprintf(stderr, "Warning: Line %d: .subckt %s: assignment '%s' has no "
                                            "parameter name — ignored\n",
                                    line.line_number, current_def.name.c_str(), tok.c_str());
                            continue;
                        }
                        if (in_optional) {
                            // OPTIONAL: declares interface nodes with default node
                            // connections, not parameters (PSpice .SUBCKT syntax).
                            current_def.optional_nodes.emplace_back(key, to_lower(val));
                            continue;
                        }
                        current_def.default_params.emplace_back(key, val);
                        seen_param = true;
                    } else {
                        // No '=' => port name (some dialects mix ports and params freely)
                        current_def.ports.push_back(to_lower(tok));
                    }
                }

                depth++;

            } else if (is_ends) {
                if (depth == 0) {
                    // An .ends that closes nothing: an earlier .ends ended a
                    // definition early. That definition is truncated, so an
                    // instance of it is an error. The text between the two
                    // .ends lines now reads as top-level circuit; any card
                    // there other than a .model is used by every circuit
                    // reading this text, so it is an error now.
                    const std::string mismatch =
                        "Mismatch of .subckt ... .ends statements: .ends at line " +
                        std::to_string(line.line_number) + " has no open .subckt";
                    std::string victim = last_closed;
                    if (line.tokens.size() >= 2 &&
                        subcircuit_defs.count(to_lower(line.tokens[1])))
                        victim = to_lower(line.tokens[1]);
                    if (!victim.empty())
                        subcircuit_defs.at(victim).body.push_back(
                            input_error_line(mismatch, line.line_number));
                    for (size_t k = after_last_close; k < remaining_lines.size(); ++k) {
                        const auto& leaked = remaining_lines[k];
                        if (leaked.tokens.empty() || iequals(leaked.tokens[0], ".model") ||
                            input_error_message(leaked))
                            continue;
                        throw ParseError("Line " + std::to_string(leaked.line_number) + ": " +
                                         mismatch + "; card '" + leaked.tokens[0] +
                                         "' lies outside every .subckt");
                    }
                    last_closed.clear();
                    after_last_close = remaining_lines.size();
                    continue;
                }

                depth--;
                scope_names.pop_back();

                if (depth == 0) {
                    // Finished the outermost subcircuit definition
                    // declare_subcircuit renames a redefinition to '_' + rest.
                    last_closed = current_def.name;
                    if (declared.count(last_closed) && last_closed[0] != '_')
                        last_closed[0] = '_';
                    declare_subcircuit(subcircuit_defs, declared, std::move(current_def));
                    after_last_close = remaining_lines.size();
                    current_def = SubcircuitDef{};
                } else {
                    // End of a nested subcircuit. Collect the inner def, pop the
                    // outer context from the stack, and store the inner subcircuit
                    // as raw lines in the outer def's body (Task 7.2 will parse them
                    // during expansion).
                    SubcircuitDef inner_def = std::move(current_def);
                    current_def = std::move(def_stack.back());
                    def_stack.pop_back();

                    // Reconstruct the .subckt header token line for the inner def
                    // so the outer body contains a complete, self-contained block.
                    TokenizedLine subckt_hdr;
                    subckt_hdr.line_number = inner_def.source_line;
                    subckt_hdr.tokens.push_back(".subckt");
                    subckt_hdr.tokens.push_back(inner_def.name);
                    for (const auto& port : inner_def.ports) {
                        subckt_hdr.tokens.push_back(port);
                    }
                    if (!inner_def.optional_nodes.empty()) {
                        subckt_hdr.tokens.push_back("optional:");
                        for (const auto& [node, dflt] : inner_def.optional_nodes)
                            subckt_hdr.tokens.push_back(node + "=" + dflt);
                        // Close the OPTIONAL: section so defaults stay parameters.
                        subckt_hdr.tokens.push_back("params:");
                    }
                    for (const auto& [key, val] : inner_def.default_params) {
                        subckt_hdr.tokens.push_back(key + "=" + val);
                    }
                    current_def.body.push_back(subckt_hdr);

                    // Add inner body lines to outer body
                    for (const auto& bl : inner_def.body) {
                        current_def.body.push_back(bl);
                    }

                    // Add the .ends line to the outer body
                    current_def.body.push_back(std::move(line));
                }

            } else {
                // Regular line
                if (depth > 0) {
                    current_def.body.push_back(std::move(line));
                } else {
                    remaining_lines.push_back(std::move(line));
                }
            }
        }

        if (depth > 0 && root_is_circuit)
            throw ParseError("Line " + std::to_string(current_def.source_line) +
                             ": Mismatch of .subckt ... .ends statements: .subckt " +
                             current_def.name + " has no .ends");
        while (depth > 0) {
            // A definitions library: the open definitions are defective and
            // fail only when instantiated.
            current_def.body.push_back(input_error_line(
                "Mismatch of .subckt ... .ends statements: .subckt " +
                    current_def.name + " has no .ends",
                current_def.source_line));
            if (depth == 1) {
                declare_subcircuit(subcircuit_defs, declared, std::move(current_def));
                current_def = SubcircuitDef{};
            } else if (!def_stack.empty()) {
                current_def = std::move(def_stack.back());
                def_stack.pop_back();
            }
            depth--;
        }

        // A card inside a definition is used when the definition is
        // instantiated, whichever file holds it; only top-level cards of an
        // included file keep library_text.
        for (auto& [name, def] : subcircuit_defs)
            for (auto& body_line : def.body) body_line.library_text = false;

        lines = std::move(remaining_lines);
    }
}

// ---------------------------------------------------------------------------
// Pass 0.25: Resolve .func and .param definitions
// ---------------------------------------------------------------------------
static void apply_parameter_overrides(
    std::vector<std::pair<std::string, std::string>>& raw,
    const std::map<std::string, double>& overrides) {
    std::set<std::string> seen;
    for (const auto& [name, value] : overrides) {
        if (!seen.insert(to_lower(name)).second)
            throw std::invalid_argument("Duplicate parameter override: " + name);
        if (!std::isfinite(value)) throw std::invalid_argument("Nonfinite parameter: " + name);
        char buffer[64];
        auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value);
        if (converted.ec != std::errc{}) throw std::invalid_argument("Invalid parameter: " + name);
        bool found = false;
        for (auto& [key, expression] : raw) {
            if (to_lower(key) == to_lower(name)) {
                expression.assign(buffer, converted.ptr);
                found = true;
            }
        }
        if (!found) throw std::invalid_argument("Unknown top-level parameter: " + name);
    }
}

void NetlistParser::pass025_resolve_funcs_params(ParseState& state) {
    // Pre-collect .func definitions, expand func calls in all
    // tokens, then collect top-level .param entries so that expansion
    // (Pass 0.5) can resolve parameter expressions like R={myR}.
    {
        // First collect .func definitions
        for (const auto& line : state.lines) {
            if (line.tokens.empty()) continue;
            if (iequals(line.tokens[0], ".func")) {
                parse_func_def(line.tokens, state.func_defs);
            }
        }

        // Expand .func calls in all tokens (modifies lines in place)
        if (!state.func_defs.empty()) {
            for (auto& line : state.lines) {
                for (auto& tok : line.tokens) {
                    tok = expand_funcs(tok, state.func_defs);
                }
            }
        }

        // Then collect .param entries
        std::vector<std::pair<std::string, std::string>> pre_raw_params;
        for (const auto& line : state.lines) {
            if (line.tokens.empty()) continue;
            if (is_param_card(line.tokens[0])) {
                for (size_t i = 1; i < line.tokens.size(); ++i) {
                    auto eq_pos = line.tokens[i].find('=');
                    if (eq_pos != std::string::npos) {
                        std::string key = to_lower(line.tokens[i].substr(0, eq_pos));
                        std::string val_str = line.tokens[i].substr(eq_pos + 1);
                        if (val_str.empty() && i + 1 < line.tokens.size()) {
                            val_str = line.tokens[++i];
                        }
                        if (!key.empty()) {
                            pre_raw_params.emplace_back(key, val_str);
                        }
                    } else if (line.tokens[i] != "=" &&
                               i + 1 < line.tokens.size() && line.tokens[i + 1] == "=" &&
                               i + 2 < line.tokens.size()) {
                        std::string key = to_lower(line.tokens[i]);
                        std::string val_str = line.tokens[i + 2];
                        pre_raw_params.emplace_back(key, val_str);
                        i += 2;
                    } else if (line.tokens[i] != "=" &&
                               i + 1 < line.tokens.size() &&
                               line.tokens[i + 1].size() > 1 &&
                               line.tokens[i + 1].front() == '=') {
                        // Glued form: "key", "=val"  (e.g. ".param Vpp =525mV")
                        std::string key = to_lower(line.tokens[i]);
                        std::string val_str = line.tokens[i + 1].substr(1);
                        pre_raw_params.emplace_back(key, val_str);
                        i += 1;
                    }
                }
            }
        }
        apply_parameter_overrides(pre_raw_params, state.parameter_overrides);
        if (!pre_raw_params.empty()) {
            state.global_params = resolve_params(pre_raw_params);
        }
    }
}

// ---------------------------------------------------------------------------
// Pass 0.4: Collect .global node declarations
// ---------------------------------------------------------------------------
void NetlistParser::pass04_collect_globals(ParseState& state) {
    // Nodes listed on .global lines are shared across all subcircuit
    // hierarchies and must NOT be prefixed during expansion.
    for (const auto& line : state.lines) {
        if (line.tokens.empty()) continue;
        if (iequals(line.tokens[0], ".global")) {
            for (size_t i = 1; i < line.tokens.size(); ++i) {
                state.global_nodes.insert(to_lower(line.tokens[i]));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Pass 0.5: Expand subcircuit instances
// ---------------------------------------------------------------------------
void NetlistParser::pass05_expand_subcircuits(ParseState& state, const DefinitionScan& scan) {
    // A defect recorded in top-level text (an unresolved include, say) is in
    // input the circuit uses. Defects inside definitions fail on instantiation.
    // A card at the top level of an included file that cannot be built is
    // library text the circuit does not use: it is ignored with a warning.
    for (const auto& line : state.lines)
        if (const auto msg = input_error_message(line)) {
            const std::string error = "Line " + std::to_string(line.line_number) + ": " + *msg;
            if (!(is_card_error_line(line) && line.library_text)) throw ParseError(error);
            warn_unused_library_card(error);
        }
    state.lines.erase(std::remove_if(state.lines.begin(), state.lines.end(),
                                     [](const TokenizedLine& line) {
                                         return is_card_error_line(line) && line.library_text;
                                     }),
                      state.lines.end());
    if (dot_if_balance(state.lines) + scan.dot_if_balance != 0)
        std::fprintf(stderr, "Error: Mismatch of .if ... .endif statements!\n"
                             "    This may cause subsequent errors.\n");
    // Expand X instances into primitive element lines.
    // After this step, `lines` contains no X elements.
    // Always call — even when subcircuit_defs is empty — so that X lines
    // referencing undefined subcircuits produce a proper ParseError.
    // Only the automatic bridges of A cards read the instances' parameters.
    const bool keep_scope = scan.a_cards || has_a_card(state.lines);
    state.lines = expand_all_instances(std::move(state.lines), state.subcircuit_defs,
                                       state.global_params, state.global_nodes,
                                       keep_scope ? &state.instance_params : nullptr);
    // .if/.elseif/.else/.endif on the flattened deck, as ngspice 47 dotifeval
    // runs after subcircuit expansion. Top-level conditions use the top-level
    // parameters; expanded ones were substituted per instance.
    state.lines = apply_dot_if(std::move(state.lines), state.global_params);
}

// Lists the models that an M card can name as bins: those with a name
// "nch.<digits>" on their own card, in deck order.
static void collect_mos_bins(ParseState& state) {
    struct Bin {
        int order;
        std::string key, base;
    };
    std::vector<Bin> bins;
    const auto add = [&](const std::string& key, std::size_t start, int order) {
        const std::size_t length = mos_bin_base_length(key, start);
        if (length != 0) bins.push_back({order, key, to_lower(key.substr(0, length))});
    };
    for (const auto& [key, raw] : state.model_raw) add(key, raw.local_start, raw.source_order);
    // Circuit::X() seeds `models` with the top-level cards of the include file.
    for (const auto& [key, card] : state.models)
        if (!state.model_raw.contains(to_lower(key))) add(key, 0, card.source_order);
    std::sort(bins.begin(), bins.end(), [](const Bin& a, const Bin& b) {
        return std::tie(a.order, a.key) < std::tie(b.order, b.key);
    });
    for (auto& bin : bins) state.mos_bins[std::move(bin.base)].push_back(std::move(bin.key));
}

// ---------------------------------------------------------------------------
// Pass 1: Collect .model, .func, and .param cards
// ---------------------------------------------------------------------------
void NetlistParser::pass1_collect_models_params(ParseState& state) {
    // Re-collect .func from post-expansion lines (subcircuit bodies may define .func)
    for (const auto& line : state.lines) {
        if (line.tokens.empty()) continue;
        if (iequals(line.tokens[0], ".func")) {
            parse_func_def(line.tokens, state.func_defs);
        }
    }

    // Expand .func calls in all tokens (post-subcircuit-expansion lines)
    if (!state.func_defs.empty()) {
        for (auto& line : state.lines) {
            for (auto& tok : line.tokens) {
                tok = expand_funcs(tok, state.func_defs);
            }
        }
    }

    std::vector<std::pair<std::string, std::string>> raw_params;
    for (const auto& line : state.lines) {
        if (line.tokens.empty()) continue;
        // Only .model / .param are handled here; both start with '.'.
        if (line.tokens[0][0] != '.') continue;

        if (iequals(line.tokens[0], ".model")) {
            // Lazy: store only the raw token vector keyed by lowercased name.
            // The expensive parse_model_card + AKO resolution is deferred to
            // ensure_model(), triggered on first reference by an instance.
            // source_order is assigned here, in card order, so that setup
            // ordering is identical to the old eager path regardless of the
            // order in which models are later materialized.
            if (line.tokens.size() >= 2) {
                std::string key = to_lower(line.tokens[1]);
                // First-wins: ngspice's INPmkMod (inpmkmod.c) silently ignores a
                // later .model with a name already in the model table — the FIRST
                // definition wins. Malformed vendor libs (e.g. Pmos_ST.lib) put
                // duplicate `.MODEL MOS PMOS` / `.MODEL DBS D` cards with DIFFERENT
                // params at global scope; matching ngspice means keeping the first.
                // emplace() is a no-op when the key already exists, so neither the
                // stored tokens nor source_order is overwritten by later dups.
                if (state.model_raw.find(key) == state.model_raw.end()) {
                    ParseState::RawModel rm;
                    rm.tokens = line.tokens;
                    rm.source_order = state.next_model_order++;
                    for (const auto& ref : line.listing_refs)
                        if (ref.token == 1 && ref.prefix > 0) rm.local_start = ref.prefix + 1;
                    state.model_raw.emplace(key, std::move(rm));
                }
            }
        } else if (is_param_card(line.tokens[0])) {
            // .param key=value  or  .param key={expr}  or  .param key = value
            // Collect raw (name, expression) pairs; resolve later in dependency order.
            for (size_t i = 1; i < line.tokens.size(); ++i) {
                auto eq_pos = line.tokens[i].find('=');
                if (eq_pos != std::string::npos) {
                    std::string key = line.tokens[i].substr(0, eq_pos);
                    std::string val_str = line.tokens[i].substr(eq_pos + 1);
                    if (val_str.empty() && i + 1 < line.tokens.size()) {
                        val_str = line.tokens[++i];
                    }
                    if (!key.empty()) {
                        raw_params.emplace_back(key, val_str);
                    }
                } else if (line.tokens[i] != "=" &&
                           i + 1 < line.tokens.size() && line.tokens[i + 1] == "=" &&
                           i + 2 < line.tokens.size()) {
                    std::string key = line.tokens[i];
                    std::string val_str = line.tokens[i + 2];
                    raw_params.emplace_back(key, val_str);
                    i += 2;
                } else if (line.tokens[i] != "=" &&
                           i + 1 < line.tokens.size() &&
                           line.tokens[i + 1].size() > 1 &&
                           line.tokens[i + 1].front() == '=') {
                    // Glued form: "key", "=val"  (e.g. ".param Rv =3k")
                    raw_params.emplace_back(line.tokens[i],
                                            line.tokens[i + 1].substr(1));
                    i += 1;
                }
            }
        }
    }
    collect_mos_bins(state);

    // NOTE: PSpice AKO (A Kind Of) inheritance and typed-map population are no
    // longer resolved eagerly here. They happen on demand in ensure_model(),
    // which is invoked the first time a model is referenced by an instance.

    apply_parameter_overrides(raw_params, state.parameter_overrides);
    // Resolve all .param definitions in dependency order (handles forward references)
    if (!raw_params.empty()) {
        state.params = resolve_params(raw_params);
    }
}

// ---------------------------------------------------------------------------
// ensure_model — lazily parse + AKO-resolve + memoize a single model card.
//
// Replaces the old eager parse-everything path: parse_model_card and AKO merge
// only run for models that an instance actually references. The result is cached
// in state.models (and the typed res/cap/ind maps) so subsequent lookups are
// O(1). AKO bases are materialized transitively. Behavior (warnings, merge
// semantics, source ordering, lowercase normalization) matches the old code for
// any model that is actually used.
// ---------------------------------------------------------------------------
ModelCard* NetlistParser::ensure_model(ParseState& state, const std::string& name) {
    std::string key = to_lower(name);

    auto raw_it = state.model_raw.find(key);
    if (raw_it == state.model_raw.end()) {
        // Not in the raw index. It may still be a pre-populated cache entry
        // (the expand_subcircuit_into / API path seeds state.models directly).
        auto cached = state.models.find(name);
        if (cached != state.models.end()) return &cached->second;
        return nullptr; // no such .model
    }

    ParseState::RawModel& raw = raw_it->second;

    // Already memoized?
    if (raw.parsed) {
        auto cached = state.models.find(raw.cache_key);
        if (cached != state.models.end()) return &cached->second;
    }

    // Cycle guard: if we re-enter for a model currently being resolved, this is
    // circular AKO inheritance. Match the old "circular inheritance detected"
    // behavior: warn and treat as if the AKO link were absent.
    if (raw.resolving) {
        fprintf(stderr, "Warning: .model %s AKO: circular inheritance detected — ignoring\n",
                name.c_str());
        return nullptr;
    }
    raw.resolving = true;

    ModelCard card = parse_model_card(raw.tokens, state.params, state.ckt.options.pspice_compat,
                                     state.ps_mode);
    card.source_order = raw.source_order;

    // Resolve AKO inheritance on demand.
    if (!card.ako_base.empty()) {
        // Normalize ako_base to lowercase so it matches the lowercased model
        // keys produced by subcircuit expansion (e.g. "QON" -> "qon").
        std::transform(card.ako_base.begin(), card.ako_base.end(),
                       card.ako_base.begin(), ::tolower);

        // ngspice 47 ako_model()/find_model (inpcompat.c:190-331) searches the
        // enclosing subckt first and the top level only when the subckt has no
        // such model. Instance-expanded model keys carry the subckt instance
        // prefix ("x1.qp"), so try the prefixed base before the plain name.
        std::string base_key = card.ako_base;
        bool base_exists = false;
        auto dot_pos = key.rfind('.');
        if (dot_pos != std::string::npos) {
            std::string prefixed = key.substr(0, dot_pos + 1) + card.ako_base;
            if (state.model_raw.count(prefixed) != 0) {
                base_key = prefixed;
                card.ako_base = prefixed;
                base_exists = true;
            }
        }
        if (!base_exists) base_exists = state.model_raw.count(base_key) != 0;

        if (!base_exists) {
            fprintf(stderr, "Warning: .model %s AKO: base model '%s' not found — skipping inheritance\n",
                    name.c_str(), card.ako_base.c_str());
            card.ako_base.clear();
        } else {
            ModelCard* base = ensure_model(state, base_key);
            if (base == nullptr) {
                // base resolution failed (e.g. circular) — drop the link.
                card.ako_base.clear();
            } else {
                // Inherit type if derived doesn't specify one.
                if (card.type.empty()) {
                    card.type = base->type;
                }
                // Merge params: start with base, overlay derived.
                auto merged = base->params;
                auto expressions = base->temperature_expressions;
                auto valueless = base->valueless_params;
                for (const auto& [pk, pv] : card.params) {
                    merged[pk] = pv;
                    if (!card.valueless_params.contains(pk)) valueless.erase(pk);
                    else valueless.insert(pk);
                }
                card.valueless_params = std::move(valueless);
                // AKO copies the base assignments before the derived ones.
                // Preserve that order for the later reverse temperature pass;
                // neither literals nor later expressions delete earlier ones.
                expressions.insert(expressions.end(), card.temperature_expressions.begin(),
                                   card.temperature_expressions.end());
                card.params = std::move(merged);
                card.temperature_expressions = std::move(expressions);
                // create_model reads the base assignments, then the derived.
                auto tokens = base->tokens.empty() && !base->params.empty()
                    ? model_card_tokens_from_params(*base) : base->tokens;
                tokens.insert(tokens.end(), card.tokens.begin(), card.tokens.end());
                card.tokens = std::move(tokens);
                card.ako_base.clear();
            }
        }
    }

    raw.resolving = false;
    raw.parsed = true;
    raw.cache_key = card.name;

    // Memoize. The cache is keyed by card.name (original case), exactly as the
    // old eager path keyed state.models. Some device resolve handlers (e.g.
    // MOSFET) look up by the original-case name only, so this preserves their
    // behavior. The raw index (model_raw) remains lowercase-keyed.
    std::string cache_key = card.name;
    auto [ins_it, _] = state.models.emplace(cache_key, std::move(card));
    ModelCard& stored = ins_it->second;

    // Populate typed model maps for r/c/l on first materialization. These are
    // lowercase-keyed (matching every res/cap/ind lookup site).
    if (stored.type == "r") {
        state.res_models[key] = to_resistor_model(stored);
    } else if (stored.type == "c") {
        state.cap_models[key] = to_capacitor_model(stored);
    } else if (stored.type == "l") {
        state.ind_models[key] = to_inductor_model(stored);
    }

    return &stored;
}

// ---------------------------------------------------------------------------
// materialize_all_models — eagerly parse every collected .model card. Used by
// the load_definitions() API path which must hand back a fully-populated map.
// ---------------------------------------------------------------------------
void NetlistParser::materialize_all_models(ParseState& state) {
    // Iterate over a snapshot of keys: ensure_model may insert into state.models
    // but does not modify model_raw's key set.
    std::vector<std::string> keys;
    keys.reserve(state.model_raw.size());
    for (const auto& [k, _] : state.model_raw) keys.push_back(k);
    for (const auto& k : keys) ensure_model(state, k);
}

// ---------------------------------------------------------------------------
// select_mos_bins — ngspice 47 INP2M (inp2m.c) reads the fields of an M card
// after its three first nodes in turn: the first one that names a model, or
// names bins one of which holds the device, is the model. INPgetModBin
// (inpgmod.c) walks the model table, whose newest entry comes first, so of
// two bins that hold the device the later card in the deck wins.
// ---------------------------------------------------------------------------
void NetlistParser::select_mos_bins(ParseState& state) {
    if (state.mos_bins.empty()) return;

    const auto limits_of = [&](const std::string& key) -> const std::optional<MosModelBin>& {
        auto [it, inserted] = state.mos_bin_limits.try_emplace(key);
        if (!inserted) return it->second;
        const auto raw = state.model_raw.find(key);
        if (raw != state.model_raw.end() && !raw->second.parsed) {
            // Read without keeping the card: most bins are never used.
            const ModelCard card = parse_model_card(
                raw->second.tokens, state.params, state.ckt.options.pspice_compat, state.ps_mode);
            if (card.ako_base.empty()) {
                it->second = mos_model_bin(card);
                return it->second;
            }
        }
        if (const ModelCard* card = ensure_model(state, key)) it->second = mos_model_bin(*card);
        return it->second;
    };
    const auto names_model = [&](const std::string& lower) {
        return state.model_raw.contains(lower) ||
               std::any_of(state.models.begin(), state.models.end(), [&](const auto& item) {
                   return to_lower(item.first) == lower;
               });
    };

    for (auto& line : state.lines) {
        auto& tokens = line.tokens;
        if (tokens.size() < 5 || line.designator_pos >= tokens[0].size() ||
            std::tolower(static_cast<unsigned char>(tokens[0][line.designator_pos])) != 'm' ||
            tokens[0][0] == '.')
            continue;
        std::string reason;
        constexpr std::size_t kLastModelField = 8;  // inp2m.c max_i = 7 nodes
        for (std::size_t i = 4; i < tokens.size() && i <= kLastModelField; ++i) {
            if (tokens[i].find('=') != std::string::npos ||
                (i + 1 < tokens.size() && !tokens[i + 1].empty() && tokens[i + 1][0] == '='))
                break;
            const std::string name = to_lower(tokens[i]);
            const auto bins = state.mos_bins.find(name);
            if (names_model(name)) {
                reason.clear();
                break;
            }
            if (bins == state.mos_bins.end()) continue;
            // A value that stays an expression is refused with the card.
            if (std::any_of(tokens.begin() + static_cast<std::ptrdiff_t>(i), tokens.end(),
                            [](const auto& t) { return t.find('{') != std::string::npos; }))
                break;
            const auto size = mos_bin_size(tokens, i + 1, state.wnflag);
            if (!size) {
                if (reason.empty())
                    reason = "the model '" + name + "' is binned, and the card lacks L or W";
                continue;
            }
            const double scale = frontend_vars::scale_or_one();
            const double l = size->l * scale, w = size->w * scale;
            const auto pick = std::find_if(
                bins->second.rbegin(), bins->second.rend(), [&](const std::string& key) {
                    const auto& limits = limits_of(key);
                    return limits && limits->holds(l, w);
                });
            if (pick != bins->second.rend()) {
                tokens[i] = *pick;
                reason.clear();
                break;
            }
            if (reason.empty()) {
                char text[96];
                std::snprintf(text, sizeof(text), "' holds L=%g and W=%g", l, w);
                reason = "no bin of the model '" + name + text;
            }
        }
        if (!reason.empty())
            state.mos_without_bin[&line] = "could not find a valid modelname: " + reason;
    }
}

// The instance name and the node fields of a device card as the ngspice 47
// INP2x parsers read them: INPgetNetTok (spicelib/parser/inpgtok.c:150-232)
// runs over the card text, not over white-space tokens. It skips '=' '(' ')'
// ',' before a name and ends the name at '=' ',' ')' (a '(' inside the name
// stays in it), then gobbles ',' and '='. So one white-space token can hold
// several fields ("a,b" is the nodes a and b), or none (","), and the fields
// after it move. read_net_tok_head returns `fields` such names as separate
// tokens, followed by the rest of the card; the text a token holds after its
// last name is a token of its own, unless it is only ')' characters, which
// every reader of the next field skips (INPgetTok, INPgetUTok, INPgetNetTok).
// A {...} token is one field. `split` is set when a head token held zero or
// several fields or more text than its field.
namespace {
struct NetTokHead {
    std::vector<std::string> tokens;
    bool split = false;
};

enum class HeadRule { NetTok, MifGetTok };

// One field of a white-space token from `p` on, by INPgetNetTok or by
// MIFgettok (xspice/mif/mifutil.c:62-135, which also ends a name at '(' and
// reads '%' '[' ']' '<' '>' '~' as fields of their own). Empty when the
// token has no further field. `p` ends past what the reader gobbles.
std::string head_field(const std::string& t, std::size_t& p, HeadRule rule) {
    const auto lead = [](char c) { return c == '=' || c == '(' || c == ')' || c == ','; };
    while (p < t.size() && lead(t[p])) ++p;
    if (p >= t.size()) return {};
    const std::size_t b = p;
    std::size_t e = b;
    if (rule == HeadRule::NetTok) {
        while (e < t.size() && t[e] != '=' && t[e] != ',' && t[e] != ')' && t[e] != '\r') ++e;
        if (e == b) ++e;  // "Weird items, 1 char"
        p = e;
        while (p < t.size() && (t[p] == ',' || t[p] == '=')) ++p;
    } else {
        const auto special = [](char c) { return std::strchr("<>[]~%", c) != nullptr; };
        if (special(t[e])) {
            ++e;
        } else {
            while (e < t.size() && !lead(t[e]) && !special(t[e])) ++e;
        }
        p = e;
        while (p < t.size() && lead(t[p])) ++p;
    }
    return t.substr(b, e - b);
}
} // namespace

// With `model_card`, the head ends before a white-space token that holds
// '=' or starts with '{' (an instance parameter or value) and before a field
// that names a .model card (`names_model`).
static NetTokHead read_net_tok_head(
    const std::vector<std::string>& tokens, int fields, HeadRule rule = HeadRule::NetTok,
    const std::function<bool(const std::string&)>& names_model = nullptr) {
    NetTokHead out;
    int got = 0;
    std::size_t i = 0;
    bool stopped = false;
    for (; i < tokens.size() && got < fields && !stopped; ++i) {
        const std::string& t = tokens[i];
        if (names_model && got > 0 &&
            (t.find('=') != std::string::npos || (!t.empty() && t[0] == '{')))
            break;
        if (!t.empty() && t[0] == '{') {
            out.tokens.push_back(t);
            ++got;
            continue;
        }
        std::size_t p = 0;
        int here = 0;
        while (got < fields) {
            const std::size_t before = p;
            std::string field = head_field(t, p, rule);
            if (field.empty()) break;
            if (names_model && got > 0 && names_model(field)) {
                p = before;
                stopped = true;
                break;
            }
            out.tokens.push_back(std::move(field));
            ++got;
            ++here;
        }
        if (stopped && here == 0) break;  // the model token itself is not head
        std::string rest = t.substr(std::min(p, t.size()));
        if (stopped) rest.erase(0, std::min(rest.find_first_not_of("=(),"), rest.size()));
        if (rest.find_first_not_of(')') == std::string::npos) rest.clear();
        if (!rest.empty()) out.tokens.push_back(rest);
        if (here != 1 || !rest.empty()) out.split = true;
    }
    out.tokens.insert(out.tokens.end(), tokens.begin() + static_cast<std::ptrdiff_t>(i),
                      tokens.end());
    return out;
}

// True when read_net_tok_head(tokens, fields, HeadRule::NetTok, ...) returns
// `tokens` unchanged with `split` false. That is so when each head token it
// reads is one whole field: a non-empty token with no '=' '(' ')' ',' '\r', or
// a token that starts with '{'. A model card's head also ends at a token that
// holds '=' or starts with '{'. The result then does not depend on
// names_model: where it ends the head, the tokens are appended as they are.
// Most cards are plain, so read_device_card_heads skips the copy for them.
static bool head_is_plain(const std::vector<std::string>& tokens, int fields, bool model_card) {
    int got = 0;
    for (std::size_t i = 0; i < tokens.size() && got < fields; ++i) {
        const std::string& t = tokens[i];
        if (t.empty()) return false;
        if (model_card && got > 0 && (t.find('=') != std::string::npos || t[0] == '{'))
            return true;
        if (t[0] != '{' && t.find_first_of("=(),\r") != std::string::npos) return false;
        ++got;
    }
    return true;
}

// XSPICE enhtrans.c needs_translating and count_tokens (xspice/enh/
// enhtrans.c:164-226): an E, F, G or H card is a POLY card, translated by
// MIFgettok, when its fourth MIFgettok field is a prefix of "poly" (any case)
// and the card has more than 6 (E, G) or 5 (F, H) MIFgettok fields. So
// "E1 out 0 p 0 2" (6 fields) is a linear card although "p" is such a prefix.
static bool mif_poly_card(const std::vector<std::string>& tokens, char type) {
    int n = 0;
    bool has_poly = false;
    for (const auto& t : tokens) {
        std::size_t p = 0;
        for (;;) {
            const std::string field = head_field(t, p, HeadRule::MifGetTok);
            if (field.empty()) break;
            if (n++ == 3) {
                const std::string lower = to_lower(field);
                has_poly = std::string("poly").compare(0, lower.size(), lower) == 0 &&
                           lower.size() <= 4;
            }
        }
    }
    return has_poly && n > (type == 'e' || type == 'g' ? 6 : 5);
}

// Reads the head of every device card (instance name and nodes, and for
// F, H, K and W the controlling names) as the INP2x parser of its type does:
// with INPgetNetTok, see read_net_tok_head. The name is the first such field
// of the card, so "V_(a)" names the source v_(a, and an F, H or W control
// "V_(a)" names it too (INPgetValue IF_INSTANCE, inpgval.c:91, uses
// INPgetNetTok). The INP2x readers of the fields are:
//   R C L V I B F H E G: name and 2 nodes (inp2r/c/l/v/i/b/f/h/e/g.c); a
//     linear F or H also its control (INPgetValue), K its 2 inductors
//     (inp2k.c), T its 4 nodes (inp2t.c). E and G read the linear control
//     nodes with INPgetNetTok too (NodeAtomScanner::Rule::NetTok below).
//     An E, F, G or H POLY card is read by MIFgettok (mif_poly_card).
//   D Q J Z M S W O U Y P and the other model cards: name, nodes and model.
// The 47 front end finds the model of a card by white-space tokens before
// INP2x runs: inp_rem_unused_models (frontend/inpcom.c:9552) takes the token
// after get_number_terminals white-space fields (get_model_name, inpcom.c:
// 2973) and comments out every .model no card names that way. When a head
// token holds zero or several fields, the two readings of that card
// disagree, and 47 finds the model only if some other card names it ("D1
// c,d dmod" fails with "could not find a valid modelname" unless another card
// names dmod). neospice reads such a card when another card whose head holds
// one field per token names the same model, and refuses it otherwise. An S
// or W card with a PSpice VSWITCH or ISWITCH model that pspice_compat turns
// into a code model (inpcompat.c:1176-1420) is rewritten with gettok_node
// first, which reads these fields alike. An A card (MIFgettok) and an X card
// (subckt.c settrans, gettok) are read by their own rules.
static void read_device_card_heads(ParseState& state) {
    struct Head {
        NetTokHead read;
        bool plain = false;  // head_is_plain: the card's tokens stay as they are
        bool device = false;
        bool model_card = false;
        char type = '\0';
    };
    std::vector<Head> heads(state.lines.size());
    const auto names_model = [&](const std::string& tok) {
        const std::string name = to_lower(inp_net_tok_name(tok));
        return state.model_raw.count(name) != 0 || state.mos_bins.count(name) != 0;
    };
    // pspice_compat rewrites the S or W card of a VSWITCH (ISWITCH) model
    // with VON/VOFF (ION/IOFF) and no VT/VH (IT/IH) into an A card.
    const auto pspice_code_model_switch = [&](const std::string& model, char type) {
        if (!state.ps_mode) return false;
        const auto it = state.model_raw.find(to_lower(model));
        if (it == state.model_raw.end() || it->second.tokens.size() < 3) return false;
        std::string text;
        for (const auto& t : it->second.tokens) text += (text.empty() ? "" : " ") + t;
        text = to_lower(inp_remove_ws(text));
        const std::string kind = to_lower(it->second.tokens[2]);
        if (type == 's')
            return kind.rfind("vswitch", 0) == 0 && text.find("vt=") == std::string::npos &&
                   text.find("vh=") == std::string::npos &&
                   (text.find("von=") != std::string::npos ||
                    text.find("voff=") != std::string::npos);
        return kind.rfind("iswitch", 0) == 0 && text.find("it=") == std::string::npos &&
               text.find("ih=") == std::string::npos &&
               (text.find("ion=") != std::string::npos || text.find("ioff=") != std::string::npos);
    };

    for (std::size_t n = 0; n < state.lines.size(); ++n) {
        const auto& line = state.lines[n];
        const auto& tokens = line.tokens;
        if (tokens.empty() || tokens[0].empty() || tokens[0][0] == '.') continue;
        const std::size_t at = std::min(line.designator_pos, tokens[0].size() - 1);
        const char type = static_cast<char>(std::tolower(static_cast<unsigned char>(tokens[0][at])));
        if (type == 'a' || type == 'x' || type == '*') continue;
        Head& h = heads[n];
        h.device = true;
        h.type = type;

        int fields = 0;
        switch (type) {
        case 'r': case 'c': case 'l': case 'v': case 'i': case 'b':
        case 'e': case 'g': case 'f': case 'h': case 'k':
            fields = 3; break;
        case 't': fields = 5; break;
        case 'd': fields = 4; h.model_card = true; break;
        case 'q': fields = 6; h.model_card = true; break;
        case 'j': case 'z': case 'u': fields = 4; h.model_card = true; break;
        case 'w': fields = 4; h.model_card = true; break;
        case 's': case 'o': case 'y': fields = 5; h.model_card = true; break;
        case 'p': fields = std::numeric_limits<int>::max(); h.model_card = true; break;
        case 'm': fields = 8; h.model_card = true; break;
        default: fields = 1; h.model_card = true; break;
        }

        if (type == 'e' || type == 'g' || type == 'f' || type == 'h') {
            const bool poly = mif_poly_card(tokens, type);
            h.read = read_net_tok_head(tokens, 3, poly ? HeadRule::MifGetTok : HeadRule::NetTok);
            std::string fourth = h.read.tokens.size() > 3 ? to_lower(h.read.tokens[3]) : "";
            fourth.erase(0, std::min(fourth.find_first_not_of("=(),"), fourth.size()));
            if (poly != (fourth.rfind("poly", 0) == 0)) {
                std::string card;
                for (const auto& t : tokens) card += (card.empty() ? "" : " ") + t;
                throw UnsupportedInputError(
                    "Line " + std::to_string(line.line_number) + ": '" + card + "': ngspice 47 "
                    "reads this card as " + std::string(poly ? "" : "not ") +
                    "a POLY card (the fourth MIFgettok field, enhtrans.c count_tokens), but "
                    "its fourth white-space field after the name and the output nodes says "
                    "otherwise; neospice does not read such a card");
            }
            if (!poly && (type == 'f' || type == 'h')) h.read = read_net_tok_head(tokens, 4);
            continue;
        }
        if (head_is_plain(tokens, fields, h.model_card)) {
            h.plain = true;
            continue;
        }
        h.read = h.model_card
                     ? read_net_tok_head(tokens, fields, HeadRule::NetTok, names_model)
                     : read_net_tok_head(tokens, fields);
    }

    // Only a split R, C, L or model card reads `named` below. On a P card
    // get_number_terminals counts every token up to the model.
    const auto checked = [](const Head& h) {
        return h.device && h.read.split && h.type != 'p' &&
               (h.model_card || h.type == 'r' || h.type == 'c' || h.type == 'l');
    };
    const bool any_checked = std::any_of(heads.begin(), heads.end(), checked);

    // The models that cards with one field per head token name.
    std::unordered_set<std::string> named;
    for (std::size_t n = 0; any_checked && n < state.lines.size(); ++n) {
        if (!heads[n].device || heads[n].read.split) continue;
        const auto& tokens = state.lines[n].tokens;
        for (std::size_t i = 1; i < tokens.size(); ++i)
            if (names_model(tokens[i])) named.insert(to_lower(inp_net_tok_name(tokens[i])));
    }

    for (std::size_t n = 0; n < state.lines.size(); ++n) {
        Head& h = heads[n];
        if (!h.device || h.plain) continue;
        auto& line = state.lines[n];
        if (checked(h)) {
            std::string model;
            for (std::size_t i = 1; i < h.read.tokens.size() && model.empty(); ++i)
                if (names_model(h.read.tokens[i]))
                    model = to_lower(inp_net_tok_name(h.read.tokens[i]));
            const bool code_model_switch =
                (h.type == 's' || h.type == 'w') && pspice_code_model_switch(model, h.type);
            if (!model.empty() && !named.count(model) && !code_model_switch) {
                std::string card;
                for (const auto& t : line.tokens) card += (card.empty() ? "" : " ") + t;
                throw UnsupportedInputError(
                    "Line " + std::to_string(line.line_number) + ": '" + card +
                    "': a name or node field holds no or several names as ngspice 47 "
                    "INPgetNetTok reads it, and no other card names the model '" + model +
                    "'; 47 then finds the model by white-space tokens "
                    "(inp_rem_unused_models), which neospice does not port");
            }
        }
        line.tokens = std::move(h.read.tokens);
    }
}

// The fields of a card from token `first`; '=' separates like a space.
static std::vector<std::string> card_words(const std::vector<std::string>& tokens,
                                           std::size_t first) {
    std::vector<std::string> words;
    for (std::size_t i = first; i < tokens.size(); ++i) {
        const std::string& token = tokens[i];
        const std::size_t eq = token.find('=');
        if (eq == std::string::npos) {
            words.push_back(token);
            continue;
        }
        if (eq > 0) words.push_back(token.substr(0, eq));
        if (eq + 1 < token.size()) words.push_back(token.substr(eq + 1));
    }
    return words;
}

// A number, or an expression in braces or quotes as numparam writes its value
// into the card.
static double card_number(const ParseState& state, const std::string& text) {
    if (text.size() >= 2 && ((text.front() == '{' && text.back() == '}') ||
                             (text.front() == '\'' && text.back() == '\'')))
        return spliced_numparam_value(
            eval_expression(text.substr(text.front() == '{' ? 0 : 1,
                                        text.size() - (text.front() == '{' ? 0 : 2)),
                            state.params));
    return parse_spice_number(text);
}

// Uname <node> <node> <node> <model> [l=<val>] [n=<val>] (ngspice 47 inp2u.c).
static void parse_urc_card(ParseState& state, const TokenizedLine& line, const ModelCard* model) {
    const auto& tokens = line.tokens;
    if (tokens.size() < 5)
        card_error("Line %d: %s: a U card needs three nodes and a URC model", line.line_number,
                   tokens[0].c_str());
    ParseState::DeferredUrc u;
    u.name = tokens[0];
    u.pos = state.node_raw(tokens[1]);
    u.neg = state.node_raw(tokens[2]);
    u.gnd = state.node_raw(tokens[3]);
    if (model == nullptr)
        card_error("Line %d: %s: Unable to find definition of model %s", line.line_number,
                   tokens[0].c_str(), tokens[4].c_str());
    if (to_lower(model->type) != "urc")
        card_error("Line %d: %s: incorrect model type: model '%s' is of type '%s', not URC",
                   line.line_number, tokens[0].c_str(), tokens[4].c_str(), model->type.c_str());
    u.model_name = to_lower(tokens[4]);
    if (!state.urc_models.count(u.model_name))
        state.urc_models.emplace(u.model_name, to_urc_model(*model));
    u.designator_pos = line.designator_pos;
    u.name_groups = line.name_groups;

    // INPdevParse: an optional leading number, which INP2U ignores, then
    // "keyword value" pairs of URCpTable.
    const std::vector<std::string> words = card_words(tokens, 5);
    const auto number = [&](const std::string& text) { return card_number(state, text); };
    std::size_t i = 0;
    if (i < words.size()) {
        try {
            number(words[i]);
            ++i;
        } catch (const ParseError&) {
        }
    }
    for (; i < words.size(); ++i) {
        const std::string key = to_lower(words[i]);
        if (key == "pos_node" || key == "neg_node" || key == "gnd")
            card_error("Line %d: %s: no such parameter on this device or parameter is missing",
                       line.line_number, tokens[0].c_str());
        if (key != "l" && key != "n")
            card_error("Line %d: %s: unknown parameter (%s)", line.line_number, tokens[0].c_str(),
                       key.c_str());
        const double value = i + 1 < words.size() ? number(words[++i]) : 0.0;
        if (key == "l") {
            u.length = value;
        } else {
            // INPgetValue, IF_INTEGER.
            u.lumps = static_cast<int>(std::floor(0.5 + value));
            u.lumps_given = true;
        }
    }
    state.deferred_urcs.push_back(std::move(u));
}

// INPdomodel (inpdomod.c) reads a .model card of type TXL as a CPL model when
// R/L, or R when L is zero, is in this range.
static double txl_ratio(const TxlModel& model) {
    return model.l != 0.0 ? model.r / model.l : model.r;
}
static bool txl_runs_as_cpl(const TxlModel& model) {
    const double ratio = txl_ratio(model);
    return ratio > 1.6e9 && ratio <= 1.6e10;
}

// Yname <node> <gnode> <node> <gnode> <model> [len=<val>] (ngspice 47
// inp2y.c). The two gnodes become circuit nodes, but the line does not
// connect to them.
static void parse_txl_card(ParseState& state, const TokenizedLine& line, const ModelFinder& find) {
    const auto& tokens = line.tokens;
    if (tokens.size() < 6)
        card_error("Line %d: %s: model name is not found: a Y card needs four nodes and a TXL "
                   "model",
                   line.line_number, tokens[0].c_str());
    const ModelCard* model = find(to_lower(tokens[5]));
    // INP2Y hands the card to INP2P when the model is a CPL model.
    if (model != nullptr && to_lower(model->type) == "txl" &&
        txl_runs_as_cpl(to_txl_model(*model))) {
        parse_cpl_card(state, line, find);
        return;
    }
    ParseState::DeferredTxl y;
    y.name = tokens[0];
    y.designator_pos = line.designator_pos;
    y.name_groups = line.name_groups;
    y.pos = state.node_raw(tokens[1]);
    const int32_t gnode = state.node_raw(tokens[2]);
    y.neg = state.node_raw(tokens[3]);
    state.node_raw(tokens[4]);
    if (model == nullptr)
        card_error("Line %d: %s: Unable to find definition of model %s", line.line_number,
                   tokens[0].c_str(), tokens[5].c_str());
    if (to_lower(model->type) != "txl")
        card_error("Line %d: %s: incorrect model type: model '%s' is of type '%s', not TXL",
                   line.line_number, tokens[0].c_str(), tokens[5].c_str(), model->type.c_str());
    const std::string key = to_lower(tokens[5]);
    auto& shared = state.txl_models[key];
    if (!shared) shared = std::make_shared<const TxlModel>(to_txl_model(*model));
    y.model = shared;
    y.model_name = key;
    // INP2Y reads LEN only as the first field after the model and ignores
    // every other field.
    const std::vector<std::string> words = card_words(tokens, 6);
    if (words.size() > 1 && to_lower(words[0]) == "len") {
        y.length = card_number(state, words[1]);
        y.length_given = true;
    }

    const double ratio = txl_ratio(*shared);
    const double length = y.length_given ? y.length : shared->length;
    if (length == 0.0 || shared->r == 0.0 || shared->l == 0.0 || !(ratio > 1.6e10)) {
        state.deferred_txls.push_back(std::move(y));
        return;
    }

    // INP2Y: a line of high resistance becomes three pi sections of default
    // resistors and capacitors. 47 gives each resistor 3/(R*length) ohms, the
    // conductance of a third of the line; its resistance is R*length/3.
    const double res = shared->r * length / 3.0;
    const double cap = shared->c * length / 6.0;
    std::string full = tokens[0];
    full = expanded_instance_name(full, y.designator_pos, y.name_groups);
    const auto make_node = [&](const char* prefix) {
        return static_cast<int32_t>(state.ckt.node(prefix + to_lower(full)));
    };
    const auto add = [&](std::unique_ptr<Device> dev, const char* model_key) {
        set_model_setup_order(state, *dev, model_key);
        state.ckt.add_device(std::move(dev));
    };
    const auto resistor = [&](const char* prefix, int32_t a, int32_t b) {
        add(std::make_unique<Resistor>(prefix + full, a, b, Resistor::clamp_given_resistance(res)),
            "r:");
    };
    const auto capacitor = [&](const char* prefix, int32_t a, double value) {
        add(std::make_unique<Capacitor>(prefix + full, a, gnode, value), "c:");
    };
    const int32_t inode1 = make_node("txlnd1");
    resistor("txlres1", y.pos, inode1);
    const int32_t inode2 = make_node("txlnd2");
    resistor("txlres2", inode1, inode2);
    resistor("txlres3", inode2, y.neg);
    capacitor("txlcap1", y.pos, cap);
    capacitor("txlcap2", inode1, cap * 2);
    capacitor("txlcap3", inode2, cap * 2);
    capacitor("txlcap4", y.neg, cap);
}

// The model of a P card: a CPL model, or a TXL model that INPdomodel reads as
// a CPL model. Null when it is neither.
static std::shared_ptr<const CplModel> cpl_model(ParseState& state, const std::string& key,
                                                 const ModelCard& card) {
    const std::string type = to_lower(card.type);
    if (type != "cpl" && !(type == "txl" && txl_runs_as_cpl(to_txl_model(card)))) return nullptr;
    auto& shared = state.cpl_models[key];
    if (!shared) shared = std::make_shared<const CplModel>(to_cpl_model(card));
    return shared;
}

// Pname <n1> .. <nN> <gnd> <n1'> .. <nN'> <gnd'> <model> [len=<val>] (ngspice
// 47 inp2p.c). The number of fields before LEN or LENGTH gives N. The ground
// nodes become circuit nodes, but the lines do not connect to them.
static void parse_cpl_card(ParseState& state, const TokenizedLine& line, const ModelFinder& find) {
    const auto& tokens = line.tokens;
    const std::vector<std::string> words = card_words(tokens, 1);
    const auto is_length = [&](std::size_t i) {
        if (i >= words.size()) return false;
        const std::string word = to_lower(words[i]);
        return word == "length" || word == "len";
    };
    std::size_t count = 0;
    while (count < words.size() && !is_length(count)) ++count;
    const std::size_t num = count < 4 ? 0 : (count - 2) / 2;
    const std::size_t model_field = 2 * num + 2;
    if (words.size() <= model_field)
        card_error("Line %d: %s: model name is not found: a P card needs the nodes and the ground "
                   "of each end and a CPL model",
                   line.line_number, tokens[0].c_str());
    ParseState::DeferredCpl p;
    p.name = tokens[0];
    p.designator_pos = line.designator_pos;
    p.name_groups = line.name_groups;
    for (std::size_t i = 0; i < num; ++i) p.pos.push_back(state.node_raw(words[i]));
    state.node_raw(words[num]);
    for (std::size_t i = 0; i < num; ++i) p.neg.push_back(state.node_raw(words[num + 1 + i]));
    state.node_raw(words[2 * num + 1]);

    p.model_name = to_lower(words[model_field]);
    const ModelCard* card = find(p.model_name);
    if (card == nullptr)
        card_error("Line %d: %s: Unable to find definition of model %s", line.line_number,
                   tokens[0].c_str(), words[model_field].c_str());
    p.model = cpl_model(state, p.model_name, *card);
    if (!p.model)
        card_error("Line %d: %s: incorrect model type: model '%s' is of type '%s', not CPL",
                   line.line_number, tokens[0].c_str(), words[model_field].c_str(),
                   card->type.c_str());
    // INP2P reads the length only right after the model and ignores every
    // other field there.
    if (is_length(model_field + 1) && model_field + 2 < words.size()) {
        p.length = card_number(state, words[model_field + 2]);
        p.length_given = true;
    }
    state.deferred_cpls.push_back(std::move(p));
}

// CPLsetup of every CPL device. A parameter set it refuses ends the run, also
// for a card of library text.
static void build_cpl_lines(ParseState& state) {
    for (auto& p : state.deferred_cpls) {
        auto lines = std::make_unique<CplLine>(p.name, std::move(p.pos), std::move(p.neg),
                                               p.length_given, p.length, p.model);
        lines->set_designator_pos(p.designator_pos, p.name_groups);
        set_model_setup_order(state, *lines, "p:" + p.model_name);
        state.ckt.add_device(std::move(lines));
    }
    state.deferred_cpls.clear();
}

// TXLsetup of every TXL line. A parameter set it refuses ends the run, also
// for a card of library text.
static void build_txl_lines(ParseState& state) {
    for (const auto& y : state.deferred_txls) {
        auto line = std::make_unique<TxlLine>(y.name, y.pos, y.neg, y.length_given, y.length,
                                              y.model);
        line->set_designator_pos(y.designator_pos, y.name_groups);
        set_model_setup_order(state, *line, "y:" + y.model_name);
        state.ckt.add_device(std::move(line));
    }
    state.deferred_txls.clear();
}

// The elements of the URC lines. ngspice 47 builds them in URCsetup, which
// runs before the setup of every other device type and after .nodeset and .ic
// are read: their nodes follow the nodes of the deck and come before the
// current equations. URCsetup walks its lists of models and instances from
// the last created one (CKTmodCrt and CKTcrtElt link at the head).
static void expand_urc_lines(ParseState& state) {
    auto& lines = state.deferred_urcs;
    if (lines.empty()) return;
    std::unordered_map<std::string, int> model_order;
    for (const auto& u : lines)
        model_order.emplace(u.model_name, static_cast<int>(model_order.size()));
    std::reverse(lines.begin(), lines.end());
    std::stable_sort(lines.begin(), lines.end(), [&](const auto& a, const auto& b) {
        return model_order.at(a.model_name) > model_order.at(b.model_name);
    });
    for (const auto& u : lines) {
        auto line = std::make_unique<UrcLine>(u.name, u.pos, u.neg, u.gnd, u.length, u.lumps,
                                              u.lumps_given, u.model_name,
                                              state.urc_models.at(u.model_name));
        line->set_designator_pos(u.designator_pos, u.name_groups);
        line->expand(state.ckt, [&](Device& dev, const std::string& model_key) {
            set_model_setup_order(state, dev, model_key);
            dev.set_designator_pos(u.designator_pos, u.name_groups);
        });
        state.ckt.add_device(std::move(line));
    }
    lines.clear();
}

// ---------------------------------------------------------------------------
// Pass 2: Parse element lines and dot commands
// ---------------------------------------------------------------------------
// ngspice 47 model types that are not code models: an A card naming such a
// model fails with "Invalid model type for A type device" (mif_inp2.c:232-237,
// DEVicesfl[type] == 0). The names are the INPtypelook keys of the devices
// neospice builds.
static bool is_spice_device_model_type(const std::string& type) {
    static const std::unordered_set<std::string> kTypes = {
        "r", "res", "c", "l", "sw", "csw", "urc", "ltra", "d", "npn", "pnp", "lpnp", "njf",
        "pjf", "nmos", "pmos", "nmf", "pmf", "nhfet", "phfet", "vdmos", "txl", "cpl",
        "isource", "vsource"};
    return kTypes.count(type) != 0;
}

// One XSPICE A card (ngspice 47 MIF_INP2A, xspice/mif/mif_inp2.c:166-500):
// the model lookup (MIFgetMod), the code-model binding, the .model
// parameters, and the connections. The parsed instance is kept in the
// ParseState; a code model that neospice parses but cannot simulate stops the
// run once every card is parsed (refuse_event_instances).
// A direct A card of an analog code model. The card has been read and checked
// as MIF_INP2A and MIFgetMod do; the parameters still null take the ifspec
// defaults (MIFsetup), and the instance becomes a MIF device
// (devices/xspice_analog/models.def). A model without a translation stops the
// deck. The devices that the E/G TABLE and FREQ cards and the PSpice switches
// become are built elsewhere.
static void add_lowered_a_device(ParseState& state, const TokenizedLine& line,
                                 const xspice::AInstance& inst, xspice::AModel model,
                                 const std::string& code_model, const std::string& where) {
    xspice::apply_param_defaults(model, {&inst});
    const std::string& name = line.tokens[0];
    const auto refuse = [&](const std::string& what) {
        throw UnsupportedInputError(where + ": XSPICE A device '" + name + "' (model '" +
                                    inst.model + "', code model '" + code_model +
                                    "') is not supported: " + what +
                                    ". See docs/capabilities.md.");
    };
    const auto param = [&](const char* pname) -> const xspice::AParam& {
        for (int i = 0; i < model.spec->num_params; ++i)
            if (std::string_view(model.spec->params[i].name) == pname) return model.params[i];
        throw std::logic_error(std::string("code model parameter ") + pname);
    };
    if (state.hierarchical_designators.count(to_lower(name)) == 0 && line.designator_pos != 0)
        state.hierarchical_designators[to_lower(name)] = {line.designator_pos, line.name_groups};

    // cm_pwl reads y_array over the length of x_array.
    if (code_model == "pwl" && param("y_array").size < param("x_array").size)
        refuse("y_array has fewer values than x_array");
    if (xspice_analog::has_translation(code_model)) {
        // MIFload instances (devices/xspice_analog) on the run's event
        // kernel, which a later event A card shares; every port type the
        // ifspec allows.
        if (!state.elaboration) state.elaboration = std::make_shared<event::Elaboration>();
        auto device = XspiceAnalogModelDevice::create(
            state.ckt, name,
            to_lower(event::mif_instance_name(name, line.designator_pos, line.name_groups)), inst,
            model, state.elaboration,
            [&](const std::string& n) { return static_cast<int32_t>(state.ckt.node(n)); });
        follow_temperature(state.ckt, model, device->adapter().instance());
        state.ckt.add_device(std::move(device));
        return;
    }
    if (xspice_analog::is_analog_model(code_model))
        refuse("neospice does not implement the code model '" + code_model + "'");
    // spice2poly: its device models what the SPICE2 POLY translation writes.
    refuse("neospice builds the " + code_model +
           " code model only as the translation of a SPICE2 POLY card, not from a direct A card");
}

static void parse_xspice_a_card(ParseState& state, const TokenizedLine& line) {
    const auto& tokens = line.tokens;
    const std::string where = "Line " + std::to_string(line.line_number);
    if (tokens.size() < 2)
        throw ParseError(where + ": missing model on A type device '" + tokens[0] + "'");
    std::string text;
    for (const auto& t : tokens) {
        if (!text.empty()) text += ' ';
        text += t;
    }
    const xspice::AHead head = xspice::read_a_head(text);
    const std::string& model = head.model.empty() ? tokens.back() : head.model;
    const auto rit = state.model_raw.find(to_lower(model));
    if (rit == state.model_raw.end())
        throw ParseError(where + ": unable to find definition of model '" + model +
                         "' for A device '" + tokens[0] + "'");
    const auto& card = rit->second.tokens;
    const std::string code_model =
        to_lower(card.size() > 2 ? card[2].substr(0, card[2].find('(')) : "");
    const auto lookup = event::models::find_code_model(code_model);
    const event::models::CodeModelSpec* lowered =
        lookup.spec ? nullptr : xspice::find_lowered_code_model(code_model);
    const event::models::CodeModelSpec* spec = lookup.spec ? lookup.spec : lowered;
    if (!spec) {
        if (xspice::is_ngspice_code_model(code_model))
            throw UnsupportedInputError(
                where + ": XSPICE A device '" + tokens[0] + "' (model '" + model +
                "', code model '" + code_model +
                "') is not supported: neospice does not implement the code model '" +
                code_model + "'. See docs/capabilities.md.");
        if (is_spice_device_model_type(code_model))
            throw ParseError(where + ": A device '" + tokens[0] +
                             "': Invalid model type for A type device");
        throw ParseError(where + ": A device '" + tokens[0] +
                         "': MIF: Unknown device type for model " + model);
    }

    const std::string key = to_lower(model);
    auto mit = state.a_models.find(key);
    if (mit == state.a_models.end()) {
        std::string card_text;
        for (const auto& t : card) {
            if (!card_text.empty()) card_text += ' ';
            card_text += t;
        }
        // numparam has replaced each {expr} (and 'expr', which
        // inp_change_quotes made {expr}) of the .model card with its value
        // before MIFgetMod reads the card.
        // inp_parse_temper has taken each assignment with TEMPER off the card.
        std::vector<std::pair<std::string, std::string>> temperature_expressions;
        if (card_text.find('{') != std::string::npos) {
            std::string out;
            for (std::size_t i = 0; i < card_text.size();) {
                if (card_text[i] != '{') {
                    out += card_text[i++];
                    continue;
                }
                std::size_t end = i;
                for (int depth = 0; end < card_text.size(); ++end) {
                    if (card_text[end] == '{') ++depth;
                    else if (card_text[end] == '}' && --depth == 0) break;
                }
                const std::string group =
                    card_text.substr(i, std::min(end + 1, card_text.size()) - i);
                try {
                    std::string expression = subst_param_names(group, state.params);
                    if (has_temperature_identifier(expression)) {
                        eval_temperature_expression(expression, {{"temper", 27.0}});
                        std::size_t equals = out.find_last_not_of(" \t");
                        if (equals == std::string::npos || equals == 0 || out[equals] != '=')
                            throw ParseError("TEMPER in a vector value");
                        const std::size_t end_name = out.find_last_not_of(" \t", equals - 1) + 1;
                        const std::size_t before = out.find_last_of(" \t(", end_name - 1);
                        const std::size_t begin = before == std::string::npos ? 0 : before + 1;
                        temperature_expressions.emplace_back(
                            to_lower(out.substr(begin, end_name - begin)), std::move(expression));
                        out.replace(begin, std::string::npos, " ");
                        i = end + 1;
                        continue;
                    }
                    out += ' ' + format_numparam_value(eval_expression(group, state.params)) + ' ';
                } catch (const std::exception& e) {
                    throw ParseError(where + ": A device '" + tokens[0] + "': model '" + model +
                                     "': " + e.what());
                }
                i = end + 1;
            }
            card_text = std::move(out);
        }
        try {
            mit = state.a_models
                      .emplace(key, xspice::read_a_model(card_text, to_lower(model), *spec))
                      .first;
            for (auto& [name, expression] : temperature_expressions)
                for (int i = 0; i < spec->num_params; ++i) {
                    if (name != spec->params[i].name) continue;
                    if (spec->params[i].is_array ||
                        spec->params[i].type == event::models::DataType::Complex ||
                        spec->params[i].type == event::models::DataType::String ||
                        spec->params[i].type == event::models::DataType::Pointer)
                        throw xspice::ACardError("model '" + model + "': TEMPER expression for '" +
                                                 name + "', which is not a scalar number");
                    mit->second.temperature_expressions.emplace_back(i, std::move(expression));
                    break;
                }
        } catch (const xspice::ACardError& e) {
            throw ParseError(where + ": A device '" + tokens[0] + "': " + e.what());
        }
    }
    xspice::AInstance inst;
    try {
        inst = xspice::read_a_instance(text, mit->second);
    } catch (const xspice::ACardError& e) {
        throw ParseError(where + ": A device '" + tokens[0] + "': " + e.what());
    }
    inst.line_number = line.line_number;
    if (lowered) {
        add_lowered_a_device(state, line, inst, mit->second, code_model, where);
        return;
    }
    const std::size_t a_index = state.a_instances.size();
    state.a_instances.push_back(std::move(inst));

    // A code model neospice parses but does not translate stops the deck
    // once every card is parsed.
    if (!lookup.implemented) {
        if (state.a_refusal.empty())
            state.a_refusal = where + ": XSPICE A device '" + tokens[0] + "' (model '" + model +
                              "', code model '" + code_model +
                              "') is not supported: neospice does not implement the code "
                              "model '" + code_model + "' yet. See docs/capabilities.md.";
        return;
    }
    // A model that starts a program or loads a library needs the caller's
    // permission.
    if (event::starts_external_code(code_model)) {
        const std::string why =
            event::external_code_refusal(code_model, state.allow_external_code);
        if (!why.empty()) {
            if (state.a_refusal.empty())
                state.a_refusal = where + ": XSPICE A device '" + tokens[0] + "' (model '" + model +
                                  "'): " + why + ". See docs/capabilities.md.";
            return;
        }
    }
    if (state.hierarchical_designators.count(to_lower(tokens[0])) == 0 && line.designator_pos != 0)
        state.hierarchical_designators[to_lower(tokens[0])] = {line.designator_pos, line.name_groups};
    if (!state.elaboration) state.elaboration = std::make_shared<event::Elaboration>();
    const std::string error = state.elaboration->add_instance(
        state.a_instances[a_index], a_index, mit->second, key,
        to_lower(event::mif_instance_name(tokens[0], line.designator_pos, line.name_groups)), tokens[0],
        [&](const std::string& n) { return static_cast<int32_t>(state.ckt.node(n)); });
    if (!error.empty()) throw ParseError(where + ": A device '" + tokens[0] + "': " + error);
}

// The stop for a parsed A instance that neospice cannot simulate yet, after
// every card has been parsed and bound (ngspice 47 reports every card error
// before the analysis starts).
static void refuse_event_instances(const ParseState& state) {
    if (!state.a_refusal.empty()) throw UnsupportedInputError(state.a_refusal);
}

// numparam evaluates the braces of a top-level D, J, M, Q or Z card before the
// card is parsed. Subcircuit expansion has done so for the other cards.
// The temperature of a .temp card in degrees Celsius (inp.c inp_spsource): an
// optional '=' and one number, which numparam has put in the place of a {...}
// or '...' expression. strtod reads it, so there is no scale factor and no
// second value: anything else gives a warning and 27 C.
static double read_temp_card(const TokenizedLine& line,
                             const std::unordered_map<std::string, double>& params) {
    std::string text = line.tokens[0].substr(5);
    for (std::size_t i = 1; i < line.tokens.size(); ++i) text += ' ' + line.tokens[i];
    const auto trim = [&text] {
        text.erase(0, std::min(text.find_first_not_of(" \t"), text.size()));
        text.erase(text.find_last_not_of(" \t") + 1);
    };
    trim();
    if (!text.empty() && text[0] == '=') {
        text.erase(0, 1);
        trim();
    }
    if (text.size() >= 2 && ((text.front() == '{' && text.back() == '}') ||
                             (text.front() == '\'' && text.back() == '\''))) {
        try {
            return eval_expression(text.substr(1, text.size() - 2), params);
        } catch (const std::exception& e) {
            throw ParseError("Line " + std::to_string(line.line_number) + ": .temp: " + e.what());
        }
    }
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (*end == '\0') return value;
    std::fprintf(stderr, "Warning: Could not set temperature to %s\n   Set to default 27 C instead.\n",
                 text.c_str());
    return 27.0;
}

static void evaluate_semiconductor_values(ParseState& state) {
    for (auto& line : state.lines) {
        if (line.tokens.empty() || line.designator_pos >= line.tokens[0].size()) continue;
        const int type = std::tolower(static_cast<unsigned char>(line.tokens[0][line.designator_pos]));
        if (type != 'd' && type != 'j' && type != 'm' && type != 'q' && type != 'z') continue;
        for (std::size_t i = 1; i < line.tokens.size(); ++i) {
            auto& token = line.tokens[i];
            const std::size_t brace = token.find('{');
            if (brace != std::string::npos && token.find('=') < brace)
                token = substitute_value_braces(token, state.params);
        }
    }
}

namespace inp_tok {
std::string number_aware(const std::string& s, std::size_t& p, bool gobble, bool utok);
}

// The words of a card after its name with each {...} replaced by its value, as
// numparam writes it: a number with spaces around it.
static std::string card_text_with_values(const TokenizedLine& line,
                                         const std::unordered_map<std::string, double>& params) {
    const auto fail = [&](const std::string& what) {
        throw ParseError("Line " + std::to_string(line.line_number) + ": " + line.tokens[0] +
                         ": " + what);
    };
    std::string out;
    for (std::size_t k = 1; k < line.tokens.size(); ++k) {
        const std::string& t = line.tokens[k];
        out += ' ';
        for (std::size_t i = 0; i < t.size();) {
            if (t[i] != '{') {
                out += t[i++];
                continue;
            }
            std::size_t end = i;
            for (int depth = 0; end < t.size(); ++end) {
                if (t[end] == '{') ++depth;
                else if (t[end] == '}' && --depth == 0) break;
            }
            if (end == t.size()) fail("no closing } in " + t.substr(i));
            try {
                out += ' ' + format_numparam_value(eval_expression(t.substr(i, end + 1 - i), params)) + ' ';
            } catch (const std::exception& e) {
                fail(e.what());
            }
            i = end + 1;
        }
    }
    return out;
}

// The name of an .options card that read_braced_options has read.
static const char* const kBracedOptions = ".braced_options";

// An .options card with a {...} value. ngspice 47 inp_getopts leaves it in the
// deck, and INPdoOpts (inpdoopt.c) reads it with the table OPTtbl (cktsopt.c)
// alone: any other word, front-end variables included, fails the deck.
static std::vector<std::string> read_braced_options(
    const TokenizedLine& line, const std::unordered_map<std::string, double>& params) {
    // r real, i integer, f flag, s string, u in the table but not implemented.
    static const std::unordered_map<std::string, char> table = [] {
        std::unordered_map<std::string, char> t;
        const auto add = [&t](char kind, std::initializer_list<const char*> names) {
            for (const char* name : names) t.emplace(name, kind);
        };
        add('r', {"ramptime", "convstep", "convabsstep", "rshunt", "cshunt", "gmin", "gshunt",
                  "reltol", "abstol", "vntol", "trtol", "chgtol", "pivtol", "pivrel", "tnom",
                  "temp", "gminfactor", "xmu", "defm", "defl", "defw", "minbreak", "defad",
                  "defas", "absdv", "reldv", "epsmin", "klu_memgrow_factor", "ltereltol",
                  "lteabstol", "ltetrtol"});
        add('i', {"maxopalter", "maxevtiter", "itl1", "itl2", "itl4", "itl6", "srcsteps",
                  "gminsteps", "maxord", "indverbosity", "bypass"});
        add('f', {"noopalter", "convlimit", "autopartial", "noopiter", "oldlimit",
                  "trytocompact", "badmos3", "keepopinfo", "copynodesets", "nodedamping",
                  "noopac", "sparse", "klu", "newtrunc"});
        add('s', {"method"});
        add('u', {"itl3", "itl5", "acct", "list", "nomod", "nopage", "node", "opts", "numdgt",
                  "cptime", "limtim", "limpts", "lvlcod", "lvltim"});
        return t;
    }();
    // inp.c:1584 then calls com_optran, which sets these three from the optran
    // command, before it applies the options of the cards without braces.
    const auto optran_overwrites = [](const std::string& name) {
        return name == "noopiter" || name == "gminsteps" || name == "srcsteps" || name == "itl6";
    };
    const std::string where = "Line " + std::to_string(line.line_number) + ": ";
    const std::string text = card_text_with_values(line, params);
    std::vector<std::string> out{kBracedOptions};
    for (std::size_t p = 0; p < text.size();) {
        const std::string name = to_lower(inp_tok::number_aware(text, p, true, false));
        const auto entry = table.find(name);
        if (entry == table.end()) {
            if (name.find_first_not_of("0123456789.e+-") == std::string::npos) continue;
            throw ParseError(where + "unknown option " + name);
        }
        switch (entry->second) {
        case 'u':
            throw ParseError(where + "option " + name + " is not implemented");
        case 'f':  // INPgetValue reads no value for a flag
            if (!optran_overwrites(name)) out.push_back(name);
            break;
        case 's': {
            const std::string value = to_lower(inp_tok::number_aware(text, p, true, false));
            if (value.compare(0, 4, "trap") != 0 && value != "gear")
                throw ParseError(where + "can't set option " + name);
            out.push_back(name + "=" + value);
            break;
        }
        default: {
            // INPevaluate: a word that is not a number is 0 and stays the next
            // option name.
            const std::size_t start = p;
            std::string value = inp_tok::number_aware(text, p, false, true);
            double number = 0.0;
            try {
                number = parse_spice_number(value);
            } catch (const ParseError&) {
                p = start;
                value = "0";
            }
            if (entry->second == 'i')
                value = std::to_string(static_cast<int>(std::floor(0.5 + number)));
            if (!optran_overwrites(name)) out.push_back(name + "=" + value);
        }
        }
    }
    return out;
}

// A braced .options card goes in front of the others: 47 applies it (INPpas2) before .temp and before the options that
// inp_getopts took from the cards without braces.
static void evaluate_braced_options(ParseState& state) {
    std::vector<TokenizedLine> braced_options;
    std::erase_if(state.lines, [&](TokenizedLine& line) {
        auto& tokens = line.tokens;
        if (tokens.empty() || to_lower(tokens[0]).compare(0, 4, ".opt") != 0 ||
            std::none_of(tokens.begin(), tokens.end(), [](const std::string& t) {
                return t.find('{') != std::string::npos;
            }))
            return false;
        tokens = read_braced_options(line, state.params);
        braced_options.push_back(line);
        return true;
    });
    state.lines.insert(state.lines.begin(), std::make_move_iterator(braced_options.begin()),
                       std::make_move_iterator(braced_options.end()));
}

// The number of points of an .ac or .noise card (INPgetValue, IF_INTEGER).
static int sweep_points(const std::string& token) {
    const double value = std::floor(0.5 + parse_spice_number(token));
    if (!(value > -2147483649.0 && value < 2147483648.0))
        throw ParseError("Integer out of range: " + token);
    return static_cast<int>(value);
}

// The random number state of the deck, made for its first random source.
// ngspice 47 fills its pool of normal variates from the process id, even
// under `.options seed=`. neospice takes the front-end variable `rndprocess`
// for that id, else the seed, else 1.
static const std::shared_ptr<RandomGenerator>& random_generator(ParseState& state) {
    if (!state.ckt.random_generator()) {
        static const FrontEndVariables kNone;
        const FrontEndVariables& vars = state.variables ? *state.variables : kNone;
        const auto& seed = state.random_seed;
        std::uint32_t process = seed.value_or(1);
        if (const auto it = vars.find("rndprocess"); it != vars.end()) {
            const FrontEndVariable& v = it->second;
            if (v.type == FrontEndVariable::Type::Num)
                process = static_cast<std::uint32_t>(v.num);
            else if (v.type == FrontEndVariable::Type::String)
                process = static_cast<std::uint32_t>(std::strtoul(v.str.c_str(), nullptr, 10));
        }
        auto generator = std::make_shared<RandomGenerator>(process);
        if (seed) generator->seed(*seed);
        std::vector<std::vector<std::string>> cards;
        for (const auto& line : state.lines) {
            if (line.tokens.empty() || to_lower(line.tokens[0]).compare(0, 4, ".opt") != 0) continue;
            std::vector<std::string>& card = cards.emplace_back();
            for (const auto& token : line.tokens) card.push_back(to_lower(token));
        }
        generator->notrnoise =
            event::FrontEndLookup(vars, event::options_card_variables(cards)).get_bool("notrnoise");
        state.ckt.set_random_generator(std::move(generator));
    }
    return state.ckt.random_generator();
}

template <class Source>
static void set_random_waveform(ParseState& state, const ParsedSourceSpec& spec,
                                Source& source) {
    if (spec.random.empty()) return;
    const auto& generator = random_generator(state);
    std::unique_ptr<RandomWaveform> waveform;
    for (const auto& call : spec.random)
        waveform = call.trnoise ? RandomWaveform::trnoise(call.values, generator)
                                : RandomWaveform::trrandom(call.values, generator);
    generator->mark();
    if (spec.func == SourceFunction::RANDOM) source.set_random(std::move(waveform));
}

// numparam (nupa_substitute) puts the value of a brace group into every card.
// The readers of the analysis cards take plain numbers.
static void evaluate_analysis_card_values(ParseState& state) {
    static const std::unordered_set<std::string> kCards = {
        ".tran", ".ac", ".dc", ".noise", ".tf", ".pz", ".sens", ".temp", ".four", ".fourier"};
    for (auto& line : state.lines) {
        auto& tokens = line.tokens;
        if (tokens.empty() || !kCards.contains(to_lower(tokens[0])) ||
            std::none_of(tokens.begin(), tokens.end(), [](const std::string& t) {
                return t.find('{') != std::string::npos;
            }))
            continue;
        std::istringstream words(card_text_with_values(line, state.params));
        tokens.resize(1);
        for (std::string word; words >> word;) {
            while (!word.empty() && word.front() == ',') word.erase(0, 1);
            while (!word.empty() && word.back() == ',') word.pop_back();
            if (!word.empty()) tokens.push_back(word);
        }
    }
}

// The names of the instances built so far, in an open-addressing table of
// indices. The views point to the tokens of the cards, which outlive the pass,
// or to `own_`.
class InstanceNames {
public:
    explicit InstanceNames(std::size_t cards) : table_(std::bit_ceil(2 * cards + 2), 0) {
        names_.reserve(cards);
    }

    /// Add `name`. `token` is the card's own spelling. False when it is there.
    bool insert(const std::string& name, const std::string& token) {
        const std::size_t hash = std::hash<std::string_view>{}(name);
        std::uint32_t& slot = find(name, hash);
        if (slot != 0) return false;
        names_.push_back({hash, name == token ? std::string_view(token)
                                              : std::string_view(own_.emplace_back(name))});
        slot = static_cast<std::uint32_t>(names_.size());
        return true;
    }
    /// The name stays in its chain as an empty one, which no card has.
    void erase(const std::string& name) {
        const std::uint32_t slot = find(name, std::hash<std::string_view>{}(name));
        if (slot != 0) names_[slot - 1].second = {};
    }

private:
    // The slot of `name`, or the free slot (0) at the end of its chain. A card
    // adds at most one name, so half of the table stays free.
    std::uint32_t& find(std::string_view name, std::size_t hash) {
        std::size_t i = hash & (table_.size() - 1);
        for (; table_[i] != 0; i = (i + 1) & (table_.size() - 1)) {
            const auto& [other_hash, other] = names_[table_[i] - 1];
            if (other_hash == hash && other == name) break;
        }
        return table_[i];
    }
    std::vector<std::uint32_t> table_;  // position in names_ + 1
    std::vector<std::pair<std::size_t, std::string_view>> names_;
    std::deque<std::string> own_;
};

void NetlistParser::pass2_parse_elements(ParseState& state) {
    evaluate_semiconductor_values(state);
    evaluate_braced_options(state);
    read_device_card_heads(state);

    // inp.c cktislinear: one card whose first letter is not r, l, c, i, v, e,
    // g, f, h, k, '*' or '.' makes the deck nonlinear. A subcircuit body is
    // checked as expanded.
    for (const auto& line : state.lines) {
        if (line.tokens.empty() || line.tokens[0].empty()) continue;
        const std::size_t at = std::min(line.designator_pos, line.tokens[0].size() - 1);
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(line.tokens[0][at])));
        if (std::strchr("rlcivegfhk*.", c) == nullptr)
            state.ckt.options.deck_is_linear = false;
    }
    for (const auto& line : state.lines)
        if (line.designator_pos != 0)
            state.hierarchical_designators.emplace(
                to_lower(line.tokens[0]),
                ParseState::ExpandedName{line.designator_pos, line.name_groups});

    auto& ckt = state.ckt;
    auto& node_raw = state.node_raw;
    auto& func_defs = state.func_defs;
    auto& res_models = state.res_models;
    auto& cap_models = state.cap_models;
    auto& ind_models = state.ind_models;
    auto& parsed_elements = state.parsed_elements;
    auto& models = state.models;
    auto& deferred_ccvs = state.deferred_ccvs;
    auto& deferred_cccs = state.deferred_cccs;
    auto& deferred_poly_ccvs = state.deferred_poly_ccvs;
    auto& deferred_poly_cccs = state.deferred_poly_cccs;
    auto& deferred_coupled_inductors = state.deferred_coupled_inductors;
    auto& deferred_vswitches = state.deferred_vswitches;
    auto& deferred_cswitches = state.deferred_cswitches;
    auto& deferred_ltras = state.deferred_ltras;
    auto& deferred_asrcs = state.deferred_asrcs;

    using DeferredCCVS = ParseState::DeferredCCVS;
    using DeferredCCCS = ParseState::DeferredCCCS;
    using DeferredPolyCCVS = ParseState::DeferredPolyCCVS;
    using DeferredPolyCCCS = ParseState::DeferredPolyCCCS;
    using DeferredCoupledInductor = ParseState::DeferredCoupledInductor;
    using DeferredVSwitch = ParseState::DeferredVSwitch;
    using DeferredCSwitch = ParseState::DeferredCSwitch;
    using DeferredLTRA = ParseState::DeferredLTRA;
    using DeferredASRC = ParseState::DeferredASRC;

    // Helper: parse a component value that may be a plain number, {expr}, or 'expr'
    auto parse_value = [&](const std::string& token) -> double {
        if (token.size() >= 2 && token.front() == '{' && token.back() == '}') {
            return eval_expression(token, state.params);
        }
        if (token.size() >= 2 && token.front() == '\'' && token.back() == '\'') {
            std::string expr = token.substr(1, token.size() - 2);
            return eval_expression(expr, state.params);
        }
        return parse_spice_number(token);
    };

    // Queue the voltage-mode B source that ngspice 47 inp_compat writes for
    // an E/G TABLE or FREQ card: "bName out 0 v = expr". The expression is
    // compiled first; the output node is created once it parses, then the
    // expression's own nodes. Returns false (after a card error) when the
    // expression does not compile.
    auto queue_b_voltage = [&](const TokenizedLine& line, const std::string& bname,
                               const std::string& out_node_name,
                               const std::string& control, const char* what,
                               bool internal_node) {
        std::string ctrl_expr = expand_funcs(control, func_defs);
        ctrl_expr = subst_params_outside_probes(ctrl_expr, state.params);
        asrc::CompiledExpression compiled;
        try {
            compiled = asrc::CompiledExpression::compile(ctrl_expr, state.ps_mode);
        } catch (const ParseError& e) {
            card_error("Line %d: %s expression error: %s", line.line_number, what,
                       e.what());
            return false;
        }

        const int32_t out_node = node_raw(out_node_name);
        if (internal_node) ckt.mark_internal_node(out_node);

        const auto& refs = compiled.var_refs();
        const int nv = compiled.num_vars();
        std::vector<int32_t> idx1(nv, -1);
        std::vector<int32_t> idx2(nv, -1);
        std::vector<std::string> vsrc_names(nv);
        for (int i = 0; i < nv; ++i) {
            const auto& ref = refs[i];
            switch (ref.kind) {
            case asrc::VarKind::NODE_VOLTAGE:
                // TIME/TEMPER/HERTZ are simulator variables, not nodes.
                if (ref.name1 == "__time__" || ref.name1 == "__temper__" ||
                    ref.name1 == "__hertz__")
                    idx1[i] = -2;
                else
                    idx1[i] = (ref.name1 == "0") ? GROUND_INTERNAL
                                                 : node_raw(ref.name1);
                break;
            case asrc::VarKind::DIFF_VOLTAGE:
                idx1[i] = (ref.name1 == "0") ? GROUND_INTERNAL : node_raw(ref.name1);
                idx2[i] = (ref.name2 == "0") ? GROUND_INTERNAL : node_raw(ref.name2);
                break;
            case asrc::VarKind::BRANCH_CURRENT:
                vsrc_names[i] = ref.name1;
                break;
            }
        }

        DeferredASRC bd;
        bd.name = bname;
        bd.np = out_node;
        bd.nn = GROUND_INTERNAL;
        bd.mode = ASRCDevice::Mode::VOLTAGE;
        bd.expr = std::move(compiled);
        bd.node_indices = std::move(idx1);
        bd.node_indices2 = std::move(idx2);
        bd.vsrc_names = std::move(vsrc_names);
        bd.line_number = line.line_number;
        deferred_asrcs.push_back(std::move(bd));
        return true;
    };

    // E/G FREQ {expr} [=] [MAG|DB|RAD|DEG|R_I] values: lower the card the way
    // ngspice 47 replace_freq does (frontend/inpcom.c):
    //
    //   b_gen_<name> gen_node_<name> 0 v = expr      (unless expr is a node
    //                                                 or v(node[,node]))
    //   a_gen_<name> <input> %vd(n1 n2) gen_model_<name>     (%id for G)
    //   .model gen_model_<name> xfer [r_i=true|rad=true|db=false] table = [..]
    //
    // The A instance is the xfer code model (XspiceXfer).
    auto lower_freq_card = [&](const TokenizedLine& line, const std::string& name,
                               const FreqCard& fc, bool is_g) {
        const size_t dpos = line.designator_pos;
        const std::string rest = name.substr(std::min(dpos + 1, name.size()));
        const std::string prefix = name.substr(0, dpos);

        // The model's table: numbers, with '(' ')' and ',' as separators as
        // in the MIF array reader. numparam has first replaced each {...}
        // group of the .model line with its value, printed as
        // double_to_string prints it ("{( 0, 13, 0)}" is the last value of
        // its comma list, 0).
        std::vector<double> table;
        {
            std::string text;
            for (size_t i = 0; i < fc.list.size();) {
                if (fc.list[i] != '{') {
                    text += fc.list[i++];
                    continue;
                }
                size_t end = i;
                for (int depth = 0; end < fc.list.size(); ++end) {
                    if (fc.list[end] == '{') ++depth;
                    else if (fc.list[end] == '}' && --depth == 0) break;
                }
                const std::string group =
                    fc.list.substr(i, std::min(end + 1, fc.list.size()) - i);
                try {
                    text += ' ' + format_numparam_value(eval_expression(group, state.params)) + ' ';
                } catch (const std::exception& e) {
                    card_error("Line %d: %s %s: %s", line.line_number,
                               is_g ? "VCCS" : "VCVS", name.c_str(), e.what());
                    return;
                }
                i = end + 1;
            }
            for (char& c : text)
                if (c == '(' || c == ')' || c == ',') c = ' ';
            std::istringstream in(text);
            std::string tok;
            while (in >> tok) {
                try {
                    table.push_back(parse_spice_number(tok));
                } catch (const std::exception&) {
                    card_error("Line %d: %s %s: unreadable table value '%s'",
                               line.line_number, is_g ? "VCCS" : "VCVS",
                               name.c_str(), tok.c_str());
                    return;
                }
            }
        }

        const auto atom_node = [&](const std::string& n) -> int32_t {
            return (n == "0") ? GROUND_INTERNAL : node_raw(n);
        };

        // replace_freq takes v(...) as the input whenever the expression starts
        // with "v(" and ends with ")", so "v(a)+v(b)" gives the input
        // "a)+v(b", which the A card reader cannot take.
        if (fc.in.find_first_of("()") != std::string::npos) {
            card_error("Line %d: %s %s: FREQ input '%s' is not a node: Too many "
                       "connections -- expecting model name but encountered other "
                       "tokens.",
                       line.line_number, is_g ? "VCCS" : "VCVS", name.c_str(),
                       fc.in.c_str());
            return;
        }

        int32_t in_pos, in_neg = GROUND_INTERNAL;
        if (fc.in.empty()) {
            // A B source drives the input.
            const std::string gen_node = prefix + "gen_node_" + rest;
            if (!queue_b_voltage(line,
                                 prefix + "b_gen_" + rest, gen_node, fc.expr,
                                 is_g ? "FREQ VCCS" : "FREQ VCVS", false))
                return;
            in_pos = node_raw(gen_node);
            if (dpos != 0)
                state.hierarchical_designators[to_lower(prefix + "b_gen_" + rest)] = {dpos, line.name_groups};
        } else if (fc.diff) {
            const size_t comma = fc.in.find(',');
            const auto trim = [](std::string t) {
                const size_t b = t.find_first_not_of(" \t");
                const size_t e = t.find_last_not_of(" \t");
                return b == std::string::npos ? std::string() : t.substr(b, e - b + 1);
            };
            in_pos = atom_node(trim(fc.in.substr(0, comma)));
            in_neg = atom_node(trim(fc.in.substr(comma + 1)));
        } else {
            in_pos = atom_node(fc.in);
        }
        const int32_t out_pos = atom_node(fc.n1);
        const int32_t out_neg = fc.n2.empty() ? GROUND_INTERNAL : atom_node(fc.n2);

        const std::string aname = prefix + "a_gen_" + rest;
        if (dpos != 0) state.hierarchical_designators[to_lower(aname)] = {dpos, line.name_groups};
        ckt.add_device(std::make_unique<XspiceXfer>(
            aname, in_pos, in_neg, out_pos, out_neg, !is_g, std::move(table),
            fc.ri, fc.db, fc.rad));
    };

    // E/G TABLE {expr} = (x0,y0) (x1,y1) ...: lower the card the way ngspice
    // 47 inp_compat does (frontend/inpcom.c, E at 6219-6340, G at 6498-6640):
    //
    //   Exxx n1 n2 Exxx_int1 0 1            (Gxxx n1 n2 Gxxx_int1 0 m)
    //   bExxx Exxx_int2 0 v = expr
    //   aExxx %v(Exxx_int2) %v(Exxx_int1) xfer_Exxx
    //   .model xfer_Exxx pwl(x_array=[..] y_array=[..]
    //                        input_domain=0.1 fraction=TRUE limit=TRUE)
    //
    // A single pair (x0,y0) becomes "vExxx Exxx_int1 0 y0" instead of the B
    // and A lines. For G, 47 takes everything after the first "m=" as the
    // multiplier, and replaces '[', ']' and '%' of the name with '_' in the
    // internal node and A instance names.
    auto lower_table_card = [&](const TokenizedLine& line, const std::string& name,
                                int32_t np, int32_t nn, size_t kw_tok,
                                bool is_g) {
        const size_t dpos = line.designator_pos;
        std::string stok = name;
        if (is_g)
            for (char& c : stok)
                if (c == '[' || c == ']' || c == '%') c = '_';

        std::string text;
        for (size_t i = kw_tok; i < line.tokens.size(); ++i) {
            if (!text.empty()) text += ' ';
            text += line.tokens[i];
        }
        double m = 1.0;
        if (is_g) {
            const std::string lower = to_lower(text);
            const size_t m_at = lower.find("m=");
            if (m_at != std::string::npos) {
                std::string m_text = text.substr(m_at + 2);
                text.erase(m_at);
                while (!m_text.empty() &&
                       std::isspace(static_cast<unsigned char>(m_text.back())))
                    m_text.pop_back();
                m = parse_value(m_text);
            }
        }
        TableCard table_card =
            read_table_card({text}, 0, line.line_number);
        std::vector<TablePoint> pts = parse_table_points(table_card.points);
        if (pts.empty()) {
            card_error("Line %d: TABLE %s: no table points found",
                       line.line_number, is_g ? "VCCS" : "VCVS");
            return;
        }

        const auto local_name = [&](char designator, const std::string& base) {
            std::string out = base.substr(0, dpos) + designator + base.substr(dpos);
            if (dpos != 0)
                state.hierarchical_designators[to_lower(out)] = {dpos, line.name_groups};
            return out;
        };

        const int32_t int1 = node_raw(stok + "_int1");
        ckt.mark_internal_node(int1);
        if (is_g)
            ckt.add_device(std::make_unique<VCCS>(name, np, nn, int1,
                                                  GROUND_INTERNAL, m));
        else
            ckt.add_device(std::make_unique<VCVS>(name, np, nn, int1,
                                                  GROUND_INTERNAL, m));

        if (pts.size() == 1) {
            ckt.add_device(std::make_unique<VSource>(
                local_name('v', name), int1, GROUND_INTERNAL, pts[0].y));
            return;
        }

        // The B card names its output node before its expression is parsed.
        if (!queue_b_voltage(line, local_name('b', name), stok + "_int2",
                             table_card.control, is_g ? "TABLE VCCS" : "TABLE VCVS",
                             true))
            return;
        const int32_t int2 = node_raw(stok + "_int2");

        std::vector<double> xs, ys;
        xs.reserve(pts.size());
        ys.reserve(pts.size());
        for (const auto& p : pts) {
            xs.push_back(p.x);
            ys.push_back(p.y);
        }
        ckt.add_device(std::make_unique<XspicePwl>(
            local_name('a', stok), int2, GROUND_INTERNAL, int1, GROUND_INTERNAL,
            std::move(xs), std::move(ys), 0.1, true, true));
    };

    // The value of a key=value token whose key is one of `keys` (any case),
    // or nullptr. INP2R/INP2C/INP2L (ngspice 47 inp2r.c, inp2c.c, inp2l.c)
    // read "R=val", "C=val" and "L=val" in the value position as the device
    // value on the default model; the instance parameter names resistance,
    // capacitance and cap, and inductance reach the same value through
    // INPdevParse (res.c, cap.c, ind.c parameter tables).
    std::string assigned;
    auto assignment_value = [&](const std::string& token,
                                std::initializer_list<const char*> keys) -> const std::string* {
        const auto eq = token.find('=');
        if (eq == std::string::npos || eq + 1 == token.size()) return nullptr;
        const std::string key = to_lower(token.substr(0, eq));
        for (const char* k : keys) {
            if (key == k) {
                assigned = token.substr(eq + 1);
                return &assigned;
            }
        }
        return nullptr;
    };

    // Lazy-model pre-pass: materialize every .model card that is actually
    // referenced by an element line before we start parsing elements. This
    // guarantees that membership tests against state.models / the typed
    // res/cap/ind maps (e.g. "is this token a model name or a node?") and all
    // later content lookups in pass 2/3 behave exactly as they did when every
    // model was parsed eagerly — but only for models that are used.
    //
    // Inspect model-reference positions only. Source keywords (DC/AC), node
    // names, instance names and parameter keys do not reference models merely
    // because a library contains an identically named declaration.
    select_mos_bins(state);
    if (!state.model_raw.empty()) {
        for (const auto& line : state.lines) {
            if (line.tokens.empty()) continue;
            if (!line.tokens[0].empty() && line.tokens[0][0] == '.') continue;
            const auto instance = to_lower(line.tokens[0]);
            const auto leaf = line.designator_pos;
            if (leaf >= instance.size()) continue;
            size_t first_model = 1;
            switch (instance[leaf]) {
            case 'r': case 'c': case 'l': case 'd': first_model = 3; break;
            case 'm': case 'q': case 'j': case 'z': case 'u':
                first_model = 4; break;
            case 'o': case 'y': first_model = 5; break;
            case 'a': first_model = line.tokens.size() - 1; break;
            case 's': case 'w': {
                // S: 4 node atoms; W: 2 node atoms and the controlling source.
                const int atoms = instance[leaf] == 's' ? 4 : 3;
                NodeAtomScanner scanner(line.tokens, 1, 0, NodeAtomScanner::Rule::NetTok);
                std::string node;
                bool complete = true;
                for (int i = 0; i < atoms; ++i) complete = scanner.next(node) && complete;
                first_model = complete ? scanner.resume_token_index() : line.tokens.size();
                break;
            }
            case 'v': case 'i': case 'e': case 'f': case 'g': case 'h':
            case 'b': case 'k': case 't': case 'x':
                continue;
            default: break; // Preserve extension-device model lookup.
            }
            for (size_t i = first_model; i < line.tokens.size(); ++i) {
                const auto& tok = line.tokens[i];
                if (tok.find('=') != std::string::npos ||
                    (i + 1 < line.tokens.size() && !line.tokens[i + 1].empty() &&
                     line.tokens[i + 1][0] == '=')) break;
                const std::string lc = to_lower(tok);
                auto rit = state.model_raw.find(lc);
                if (rit != state.model_raw.end()) {
                    auto [order_it, inserted] = state.setup_model_order.emplace(
                        lc, state.next_setup_model_order);
                    if (inserted) ++state.next_setup_model_order;
                    ModelCard* card = ensure_model(state, lc);
                    if (card && card->setup_order < 0)
                        card->setup_order = order_it->second;
                    break;
                }
            }
        }
    }

    // The body of this loop is one try block: a card at the top level of an
    // included file that cannot be built is taken back and ignored (see
    // unused_library_card). The body keeps its indentation.
    CardCheckpoint checkpoint;
    evaluate_analysis_card_values(state);
    // inp_spsource applies .temp after every .options card (inp.c:1193).
    bool temp_card = false;
    // Instance names of the cards built so far. ngspice 47 INPpas2 hands every
    // element card to CKTcrtElt (spicelib/devices/cktcrte.c:30-36), which
    // looks the name up in the one name table of the circuit (DEVnameHash,
    // all device types; the deck is lower case after inp_casefix) and
    // returns E_EXISTS_BAD for a name that is already there: "device already
    // exists, bail out" (spicelib/parser/sperror.c:32-33). inp.c then reports
    // the first card with an error and stops.
    InstanceNames instance_names(state.lines.size());
    std::string card_instance_name;
    for (const auto& line : state.lines) try {
        card_instance_name.clear();
        if (line.tokens.empty()) continue;
        const auto& tokens = line.tokens;
        std::string first = to_lower(tokens[0]);
        if (unused_library_card(line) && first[0] != '.') checkpoint = card_checkpoint(state);
        if (line.designator_pos < first.size() &&
            std::isalpha(static_cast<unsigned char>(first[line.designator_pos])) &&
            first[line.designator_pos] != 'x') {
            if (!instance_names.insert(first, tokens[0]))
                card_error("Line %d: %s: device already exists, bail out", line.line_number,
                           first.c_str());
            card_instance_name = first;
        }

        // Dot commands
        if (first[0] == '.') {
            if (first == ".op") {
                ckt.analyses.push_back(OpCmd{});
            } else if (first == ".tran") {
                if (tokens.size() < 3) {
                    fprintf(stderr, "Warning: Line %d: .tran requires tstep and tstop — skipping\n", line.line_number);
                    continue;
                }
                TranCmd tran;
                tran.tstep = parse_spice_number(tokens[1]);
                tran.tstop = parse_spice_number(tokens[2]);
                // Parse optional: tstart, tmax, uic
                // .tran tstep tstop [tstart [tmax]] [uic]
                for (size_t k = 3; k < tokens.size(); ++k) {
                    if (to_lower(tokens[k]) == "uic") {
                        tran.uic = true;
                    } else {
                        try {
                            double val = parse_spice_number(tokens[k]);
                            if (k == 3) tran.tstart = val;
                            else if (k == 4) tran.tmax = val;
                        } catch (const ParseError&) {
                            // Not a number and not "uic" — ignore
                        }
                    }
                }
                ckt.analyses.push_back(tran);
            } else if (first == ".ac") {
                if (tokens.size() < 5) {
                    fprintf(stderr, "Warning: Line %d: .ac requires mode npoints fstart fstop — skipping\n", line.line_number);
                    continue;
                }
                try {
                    ACCmd ac;
                    std::string mode = to_lower(tokens[1]);
                    if (mode == "dec") ac.mode = ACMode::DEC;
                    else if (mode == "oct") ac.mode = ACMode::OCT;
                    else if (mode == "lin") ac.mode = ACMode::LIN;
                    else { fprintf(stderr, "Warning: Line %d: Unknown AC mode '%s' — skipping\n", line.line_number, tokens[1].c_str()); continue; }
                    // ngspice 47 dot_ac (inp2dot.c) replaces each bad value
                    // with a default and warns once: npoints < 1 becomes 10,
                    // fstart < 0 becomes 1, and fstop < fstart becomes
                    // 1000 * fstart. It also warns when fstart or fstop does
                    // not start as a plain number.
                    const auto not_number_start = [](const std::string& t) {
                        return t.empty() ||
                               (t[0] != '.' && !std::isdigit(static_cast<unsigned char>(t[0]))) ||
                               (t[0] == '.' && (t.size() < 2 ||
                                    !std::isdigit(static_cast<unsigned char>(t[1]))));
                    };
                    bool defaulted = false;
                    ac.npoints = sweep_points(tokens[2]);
                    if (ac.npoints < 1) {
                        defaulted = true;
                        ac.npoints = 10;
                    }
                    if (not_number_start(tokens[3])) defaulted = true;
                    ac.fstart = parse_spice_number(tokens[3]);
                    if (ac.fstart < 0) {
                        defaulted = true;
                        ac.fstart = 1.0;
                    }
                    if (not_number_start(tokens[4])) defaulted = true;
                    ac.fstop = parse_spice_number(tokens[4]);
                    if (ac.fstop < ac.fstart) {
                        defaulted = true;
                        ac.fstop = 1000.0 * ac.fstart;
                    }
                    if (defaulted) {
                        std::string rest;
                        for (size_t k = 1; k < tokens.size(); ++k)
                            rest += (k > 1 ? " " : "") + tokens[k];
                        fprintf(stderr, "Warning: Line %d: assuming default parameter(s) for ac simulation\n"
                                        "    Check your input line '.ac %s'\n", line.line_number, rest.c_str());
                    }
                    ckt.analyses.push_back(ac);
                } catch (...) {
                    fprintf(stderr, "Warning: Line %d: .ac has invalid parameters — skipping\n", line.line_number);
                }
            } else if (first == ".noise") {
                // .noise V(out) Vin dec 10 1 1e9
                if (tokens.size() < 7) {
                    fprintf(stderr, "Warning: Line %d: .noise requires V(output) input_source mode npoints fstart fstop — skipping\n", line.line_number);
                    continue;
                }
                NoiseCmd ncmd;

                // inp2dot.c dot_noise: V(OUTPUT[,REF]); the reference node may
                // follow in the next token ("v(b, c)").
                std::string out_lower = to_lower(tokens[1]);
                size_t next = 2;
                while (out_lower.back() != ')' && next < tokens.size())
                    out_lower += to_lower(tokens[next++]);
                if (out_lower.size() > 3 && out_lower.substr(0, 2) == "v(" && out_lower.back() == ')') {
                    std::string inner = out_lower.substr(2, out_lower.size() - 3);
                    auto comma = inner.find(',');
                    ncmd.output = inner.substr(0, comma);
                    if (comma != std::string::npos) ncmd.output_ref = inner.substr(comma + 1);
                } else {
                    throw ParseError("Line " + std::to_string(line.line_number) +
                                     ": .noise output must be V(node) or V(node,ref)");
                }
                if (tokens.size() < next + 5) {
                    throw ParseError("Line " + std::to_string(line.line_number) +
                                     ": .noise requires V(output) input_source mode npoints fstart fstop");
                }
                // Field k of the card counts the output specification as one
                // token (field 1), however many tokens it took.
                const size_t shift = next - 2;
                auto tok = [&](size_t k) -> const std::string& { return tokens[k + shift]; };

                ncmd.input_src = tok(2);

                std::string mode = to_lower(tok(3));
                if (mode == "dec") ncmd.mode = ACMode::DEC;
                else if (mode == "oct") ncmd.mode = ACMode::OCT;
                else if (mode == "lin") ncmd.mode = ACMode::LIN;
                else { fprintf(stderr, "Warning: Line %d: Unknown noise sweep mode '%s' — skipping\n", line.line_number, tok(3).c_str()); continue; }
                ncmd.npoints = sweep_points(tok(4));
                ncmd.fstart = parse_spice_number(tok(5));
                ncmd.fstop = parse_spice_number(tok(6));
                // dot_noise: an optional points-per-summary integer.
                if (tokens.size() > 7 + shift) ncmd.pts_per_summary = sweep_points(tok(7));
                ckt.analyses.push_back(ncmd);
            } else if (first == ".dc") {
                // .dc Vsrc1 start1 stop1 step1 [Vsrc2 start2 stop2 step2]
                // Each sweep group is 4 tokens: source_name start stop step
                if (tokens.size() < 5) {
                    fprintf(stderr, "Warning: Line %d: .dc requires source start stop step — skipping\n", line.line_number);
                    continue;
                }
                DCSweepCmd dcmd;
                size_t i = 1;
                // Each sweep group needs 4 tokens: name start stop step.
                while (i + 3 < tokens.size()) {
                    DCSweepParam sp;
                    sp.source_name = tokens[i];
                    try {
                        sp.start = parse_spice_number(tokens[i + 1]);
                        sp.stop  = parse_spice_number(tokens[i + 2]);
                        sp.step  = parse_spice_number(tokens[i + 3]);
                    } catch (...) {
                        fprintf(stderr, "Warning: Line %d: .dc sweep parameters must be numbers — skipping\n", line.line_number);
                        break;
                    }
                    dcmd.params.push_back(sp);
                    i += 4;
                    if (dcmd.params.size() >= 2) break; // support at most 2 sweeps
                }
                if (dcmd.params.empty()) {
                    fprintf(stderr, "Warning: Line %d: .dc requires at least one sweep group — skipping\n", line.line_number);
                    continue;
                }
                ckt.analyses.push_back(dcmd);
            } else if (first.compare(0, 4, ".opt") == 0 || first == kBracedOptions) {
                // inp_getopts stores the words of a card in reverse order, so
                // of two values on one card without braces the first counts.
                std::unordered_set<std::string> read;
                for (size_t i = 1; i < tokens.size(); ++i) {
                    auto eq_pos = tokens[i].find('=');
                    if (eq_pos != std::string::npos && first != kBracedOptions &&
                        !read.insert(to_lower(tokens[i].substr(0, eq_pos))).second)
                        continue;
                    if (eq_pos == std::string::npos) {
                        // Bare flag options (no '=' sign)
                        std::string flag = to_lower(tokens[i]);
                        if (flag == "interp") ckt.options.interp = true;
                        else if (flag == "newtrunc") {
                            // The ngspice 47 reference is built without
                            // PREDICTOR, so cktsopt.c ignores the option.
                            std::fprintf(stderr, "Warning: Option 'newtrunc' ignored,\n"
                                         "    compilation with preprocessor flag "
                                         "'PREDICTOR' is required.\n");
                        }
                        else if (flag == "nonewtrunc") ckt.options.newtrunc = false;
                        else if (flag == "verbose") ckt.options.verbose = true;
                        else if (flag == "nodedamping") ckt.options.node_damping = true;
                        // inp.c stores every .options word as a front-end
                        // variable; a bare word is a CP_BOOL, which is what
                        // traninit.c asks cp_getvar for.
                        else if (flag == "nostepsizelimit") ckt.options.nostepsizelimit = true;
                        else if (flag == "trytocompact") ckt.options.trytocompact = true;
                        // cktsopt.c OPT_NOOPITER (IF_FLAG).
                        else if (flag == "noopiter") ckt.options.noopiter = true;
                        // cktsopt.c OPT_NOOPAC (IF_FLAG).
                        else if (flag == "noopac") ckt.options.noopac = true;
                        // cktsopt.c OPT_KEEPOPINFO (IF_FLAG).
                        else if (flag == "keepopinfo") ckt.options.keepopinfo = true;
                        // cktop.c asks cp_getvar("dyngmin", CP_BOOL).
                        else if (flag == "dyngmin") ckt.options.dyngmin = true;
                        // XSPICE IF_FLAG options (cktsopt.c:218-243): each
                        // sets its flag whatever the value.
                        else if (flag == "noopalter") ckt.options.noopalter = true;
                        else if (flag == "convlimit") ckt.options.convlimit = true;
                        else if (flag == "autopartial") ckt.options.autopartial = true;
                        continue;
                    }
                    std::string key = to_lower(tokens[i].substr(0, eq_pos));
                    std::string val_str = tokens[i].substr(eq_pos + 1);
                    // cp_lexer takes the quotes of "1e-4" away; eval_opt, which
                    // reads cshunt, does not.
                    if (val_str.size() > 2 && val_str.front() == '"' && val_str.back() == '"' &&
                        key != "cshunt")
                        val_str = val_str.substr(1, val_str.size() - 2);
                    // method is a string option; all others are numeric
                    if (key == "method") {
                        ckt.options.method = to_lower(val_str);
                    } else {
                        try {
                            double val = parse_spice_number(val_str);
                            if      (key == "reltol") ckt.options.reltol = val;
                            else if (key == "abstol") ckt.options.abstol = val;
                            else if (key == "vntol")  ckt.options.vntol  = val;
                            else if (key == "gmin")   ckt.options.gmin   = val;
                            else if (key == "trtol")  ckt.options.trtol  = val;
                            else if (key == "chgtol") ckt.options.chgtol = val;
                            else if (key == "minbreak") ckt.options.minbreak = val;
                            else if (key == "defm") ckt.options.defm = val;
                            else if (key == "defl") ckt.options.defl = val;
                            else if (key == "defw") ckt.options.defw = val;
                            else if (key == "defad") ckt.options.defad = val;
                            else if (key == "defas") ckt.options.defas = val;
                            else if (key == "temp") {
                                if (!temp_card) ckt.options.temp = val + 273.15;
                            } else if (key == "tnom") {
                                ckt.options.tnom = val + 273.15;
                            } else if (key == "itl1") {
                                ckt.options.itl1 = static_cast<int>(val);
                                ckt.options.max_iter = ckt.options.itl1;
                            } else if (key == "itl2") {
                                ckt.options.itl2 = static_cast<int>(val);
                            } else if (key == "itl4") {
                                ckt.options.itl4 = static_cast<int>(val);
                            } else if (key == "gshunt") {
                                ckt.options.gshunt = val;
                            } else if (key == "gminfactor") {
                                ckt.options.gminfactor = val;
                            } else if (key == "gminsteps" || key == "srcsteps" ||
                                       key == "noopiter" || key == "noopac" ||
                                       key == "keepopinfo") {
                                // IF_INTEGER and IF_FLAG options: if_option
                                // rounds a real with floor(x + 0.5).
                                const int iv = static_cast<int>(std::floor(val + 0.5));
                                if (key == "gminsteps") ckt.options.gminsteps = iv;
                                else if (key == "srcsteps") ckt.options.srcsteps = iv;
                                else if (key == "noopac") ckt.options.noopac = (iv != 0);
                                else if (key == "keepopinfo") ckt.options.keepopinfo = (iv != 0);
                                else ckt.options.noopiter = (iv != 0);
                            } else if (key == "maxopalter" || key == "maxevtiter") {
                                // XSPICE IF_INTEGER options (cktsopt.c:210-216),
                                // rounded by if_option with floor(x + 0.5).
                                const int iv = static_cast<int>(std::floor(val + 0.5));
                                if (key == "maxopalter") ckt.options.maxopalter = iv;
                                else ckt.options.maxevtiter = iv;
                            } else if (key == "noopalter" || key == "convlimit" ||
                                       key == "autopartial") {
                                // XSPICE IF_FLAG options: if_option takes a
                                // CP_NUM value (any value sets the flag,
                                // cktsopt.c:218-243) and refuses a CP_REAL one.
                                double nv = 0.0;
                                if (set_value_numparse(val_str, nv) == 1) {
                                    if (key == "noopalter") ckt.options.noopalter = true;
                                    else if (key == "convlimit") ckt.options.convlimit = true;
                                    else ckt.options.autopartial = true;
                                }
                            } else if (key == "rshunt") {
                                // cktsopt.c OPT_ENH_RSHUNT
                                if (val > 1.0e-30)
                                    ckt.options.node_shunt = 1.0 / val;
                                else
                                    std::fprintf(stderr, "WARNING - Rshunt option too small.  Ignored.\n");
                            } else if (key == "epsmin") {
                                ckt.options.epsmin = val;
                            } else if (key == "bypass") {
                                if (std::floor(0.5 + val) != 0.0 && !state.bypass_warned) {
                                    state.bypass_warned = true;
                                    std::fprintf(stderr, "Warning: Option 'bypass' ignored: neospice "
                                                 "evaluates every device in every iteration.\n");
                                }
                            } else if (key == "cshunt") {
                                // eval_opt (inp.c:472-487) reads the cards
                                // without braces, the first card last.
                                if (first == kBracedOptions) continue;
                                if (val <= 0)
                                    std::fprintf(stderr, "Warning: Cannot convert 'option cshunt=%s' to "
                                                 "capacitor value, skipped!\n", val_str.c_str());
                                else if (state.cshunt == 0.0)
                                    state.cshunt = val;
                            } else if (key == "ramptime") {
                                ckt.options.ramptime = val;
                            } else if (key == "convstep" || key == "convabsstep") {
                                // cktsopt.c:230-238: also enables the limit.
                                if (key == "convstep") ckt.options.convstep = val;
                                else ckt.options.convabsstep = val;
                                ckt.options.convlimit = true;
                            } else if (key == "xmu") {
                                // ngspice 47 cktsopt.c OPT_XMU stores the value
                                // unchanged; nicomcof.c uses it directly.
                                ckt.options.xmu = val;
                            } else if (key == "maxord") {
                                // ngspice 47 cktsopt.c OPT_MAXORD (IF_INTEGER,
                                // inpgval.c rounds with floor(0.5 + x)).
                                int maxord = static_cast<int>(std::floor(0.5 + val));
                                if (maxord < 1) {
                                    maxord = 1;
                                    std::fprintf(stderr, "\nWarning -- Option maxord < 1 not "
                                                 "allowed in ngspice\nSet to 1\n\n");
                                } else if (maxord > 6) {
                                    maxord = 6;
                                    std::fprintf(stderr, "\nWarning -- Option maxord > 6 not "
                                                 "allowed in ngspice\nSet to 6\n\n");
                                }
                                ckt.options.maxord = maxord;
                            }
                        } catch (...) {
                            // Silently ignore non-numeric option values
                        }
                    }
                }
            } else if (first == ".temp" || first.rfind(".temp=", 0) == 0) {
                ckt.options.temp = read_temp_card(line, state.params) + 273.15;
                temp_card = true;
            } else if (first == ".ic" || first == ".nodeset") {
                // Read after every device card (apply_node_parm_cards).
                state.node_parm_cards.push_back(line);
            } else if (first == ".save") {
                // .save V(out) I(V1) ...
                for (size_t i = 1; i < tokens.size(); ++i) {
                    std::string sig = to_lower(tokens[i]);
                    if (sig.empty()) continue;
                    if (sig == "all") { ckt.save_all = true; continue; }
                    // copynode (breakp2.c): v(out) and the bare name out are
                    // the same vector, and so are i(v1) and v1#branch.
                    if (sig[0] != '@' && sig.find('(') == std::string::npos) {
                        const auto branch = sig.rfind("#branch");
                        sig = branch == std::string::npos ? "v(" + sig + ")"
                                                          : "i(" + sig.substr(0, branch) + ")";
                    }
                    // Normalize branch current names to ngspice format:
                    // i(x1.ehf) → i(e.x1.ehf) for hierarchical devices.
                    // Only an expanded device name qualifies: a top-level
                    // dotted name such as i(l_2.2u) keeps its spelling, and a
                    // name already in ngspice format (i(e.x1.ehf)) is not one.
                    if (sig.size() > 3 && sig[0] == 'i' && sig[1] == '(') {
                        std::string inner = sig.substr(2, sig.size() - 3);
                        auto hier = state.hierarchical_designators.find(inner);
                        if (hier != state.hierarchical_designators.end())
                            sig = "i(" + expanded_instance_name(inner, hier->second.designator_pos,
                                                                hier->second.name_groups) + ")";
                    }
                    ckt.save_signals.push_back(sig);
                }
            } else if (first == ".meas" || first == ".measure") {
                // .meas analysis_type name measure_spec...
                if (tokens.size() < 4) {
                    fprintf(stderr, "Warning: Line %d: .meas requires analysis_type, name, and measure specification — skipping\n", line.line_number);
                    continue;
                }
                try {
                MeasureCommand mcmd;
                mcmd.analysis_type = to_lower(tokens[1]);
                mcmd.name = to_lower(tokens[2]);

                // Determine measure type from token 3+
                // Handle case where token 3 might be PARAM='expr' (keyword=value form)
                std::string tok3_full = to_lower(tokens[3]);
                std::string tok3 = tok3_full;
                auto tok3_eq = tok3_full.find('=');
                if (tok3_eq != std::string::npos) {
                    tok3 = tok3_full.substr(0, tok3_eq);
                }

                if (tok3 == "avg" || tok3 == "rms" || tok3 == "min" ||
                    tok3 == "max" || tok3 == "pp" || tok3 == "integ") {
                    // Statistical measure: .meas type name FUNC signal [FROM=x TO=y]
                    mcmd.measure_type = tok3;
                    if (tokens.size() < 5) {
                        throw ParseError("Line " + std::to_string(line.line_number) +
                                         ": .meas " + tok3 + " requires a signal name");
                    }
                    mcmd.signal = to_lower(tokens[4]);
                    // Parse optional FROM= and TO=
                    for (size_t i = 5; i < tokens.size(); ++i) {
                        auto eq_pos = tokens[i].find('=');
                        if (eq_pos == std::string::npos) continue;
                        std::string key = to_lower(tokens[i].substr(0, eq_pos));
                        double val = parse_spice_number(tokens[i].substr(eq_pos + 1));
                        if (key == "from") mcmd.from_val = val;
                        else if (key == "to") mcmd.to_val = val;
                    }
                } else if (tok3 == "trig") {
                    // TRIG/TARG: .meas type name TRIG signal VAL=v RISE=n|FALL=n|CROSS=n
                    //                            TARG signal VAL=v RISE=n|FALL=n|CROSS=n
                    mcmd.measure_type = "trig_targ";
                    // Parse TRIG section
                    size_t i = 4;
                    if (i >= tokens.size()) {
                        throw ParseError("Line " + std::to_string(line.line_number) +
                                         ": .meas TRIG requires a signal name");
                    }
                    mcmd.trig_signal = to_lower(tokens[i]);
                    ++i;
                    // Parse VAL=, RISE=, FALL=, CROSS= until we hit TARG
                    for (; i < tokens.size(); ++i) {
                        std::string lower = to_lower(tokens[i]);
                        if (lower == "targ") break;
                        auto eq_pos = lower.find('=');
                        if (eq_pos == std::string::npos) continue;
                        std::string key = lower.substr(0, eq_pos);
                        std::string valstr = tokens[i].substr(eq_pos + 1);
                        if (key == "val") mcmd.trig_val = parse_spice_number(valstr);
                        else if (key == "rise") { mcmd.trig_direction = "rise"; mcmd.trig_td_count = parse_spice_int(valstr); }
                        else if (key == "fall") { mcmd.trig_direction = "fall"; mcmd.trig_td_count = parse_spice_int(valstr); }
                        else if (key == "cross") { mcmd.trig_direction = "cross"; mcmd.trig_td_count = parse_spice_int(valstr); }
                    }
                    // Parse TARG section
                    if (i < tokens.size() && to_lower(tokens[i]) == "targ") {
                        ++i;
                        if (i >= tokens.size()) {
                            throw ParseError("Line " + std::to_string(line.line_number) +
                                             ": .meas TARG requires a signal name");
                        }
                        mcmd.targ_signal = to_lower(tokens[i]);
                        ++i;
                        for (; i < tokens.size(); ++i) {
                            std::string lower = to_lower(tokens[i]);
                            auto eq_pos = lower.find('=');
                            if (eq_pos == std::string::npos) continue;
                            std::string key = lower.substr(0, eq_pos);
                            std::string valstr = tokens[i].substr(eq_pos + 1);
                            if (key == "val") mcmd.targ_val = parse_spice_number(valstr);
                            else if (key == "rise") { mcmd.targ_direction = "rise"; mcmd.targ_td_count = parse_spice_int(valstr); }
                            else if (key == "fall") { mcmd.targ_direction = "fall"; mcmd.targ_td_count = parse_spice_int(valstr); }
                            else if (key == "cross") { mcmd.targ_direction = "cross"; mcmd.targ_td_count = parse_spice_int(valstr); }
                        }
                    } else {
                        throw ParseError("Line " + std::to_string(line.line_number) +
                                         ": .meas TRIG/TARG missing TARG keyword");
                    }
                } else if (tok3 == "find") {
                    // FIND/WHEN: .meas type name FIND signal WHEN signal2=val [RISE=n|FALL=n]
                    // or:        .meas type name FIND signal AT=val
                    mcmd.measure_type = "find_when";
                    if (tokens.size() < 5) {
                        throw ParseError("Line " + std::to_string(line.line_number) +
                                         ": .meas FIND requires a signal name");
                    }
                    mcmd.find_signal = to_lower(tokens[4]);
                    size_t i = 5;
                    // Look for WHEN or AT=
                    for (; i < tokens.size(); ++i) {
                        std::string lower = to_lower(tokens[i]);
                        auto eq_pos = lower.find('=');
                        if (eq_pos != std::string::npos) {
                            std::string key = lower.substr(0, eq_pos);
                            std::string valstr = tokens[i].substr(eq_pos + 1);
                            if (key == "at") {
                                mcmd.at_given = true;
                                mcmd.at_val = parse_spice_number(valstr);
                            } else if (key == "rise") {
                                mcmd.when_direction = "rise";
                                mcmd.when_td_count = parse_spice_int(valstr);
                            } else if (key == "fall") {
                                mcmd.when_direction = "fall";
                                mcmd.when_td_count = parse_spice_int(valstr);
                            } else if (key == "cross") {
                                mcmd.when_direction = "cross";
                                mcmd.when_td_count = parse_spice_int(valstr);
                            }
                        } else if (lower == "when") {
                            // WHEN signal2=val
                            ++i;
                            if (i >= tokens.size()) {
                                throw ParseError("Line " + std::to_string(line.line_number) +
                                                 ": .meas WHEN requires condition");
                            }
                            // The next token should be signal2=val
                            std::string cond = tokens[i];
                            auto cond_eq = cond.find('=');
                            if (cond_eq != std::string::npos) {
                                mcmd.when_signal = to_lower(cond.substr(0, cond_eq));
                                mcmd.when_val = parse_spice_number(cond.substr(cond_eq + 1));
                            }
                            // Default direction is cross if not specified
                            if (mcmd.when_direction.empty()) mcmd.when_direction = "cross";
                            // Continue parsing for RISE=/FALL=/CROSS=
                        }
                    }
                    // Default when_direction to "cross" if not set
                    if (mcmd.when_direction.empty() && !mcmd.at_given)
                        mcmd.when_direction = "cross";
                } else if (tok3 == "param") {
                    // PARAM: .meas type name PARAM='expression'
                    // or:    .meas type name PARAM 'expression'
                    mcmd.measure_type = "param";
                    std::string expr;
                    if (tok3_eq != std::string::npos) {
                        // Token 3 is PARAM='expr' — extract the expression after '='
                        expr = tokens[3].substr(tok3_eq + 1);
                        for (size_t i = 4; i < tokens.size(); ++i) {
                            expr += ' ';
                            expr += tokens[i];
                        }
                    } else {
                        // Token 3 is just "PARAM", expression starts at token 4+
                        for (size_t i = 4; i < tokens.size(); ++i) {
                            if (!expr.empty()) expr += ' ';
                            expr += tokens[i];
                        }
                    }
                    // Strip surrounding quotes (single or double). A single-quoted
                    // expression is already braced here (inp_change_quotes).
                    if (expr.size() >= 2 &&
                        ((expr.front() == '{' && expr.back() == '}' &&
                          expr.find('}') == expr.size() - 1) ||
                         (expr.front() == '"' && expr.back() == '"'))) {
                        expr = expr.substr(1, expr.size() - 2);
                    }
                    mcmd.param_expr = expr;
                } else {
                    fprintf(stderr, "Warning: Line %d: Unknown .meas type: %s — skipping\n", line.line_number, tokens[3].c_str());
                    continue;
                }
                ckt.measures.push_back(std::move(mcmd));
                } catch (const ParseError&) {
                    fprintf(stderr, "Warning: Line %d: .meas parse error — skipping\n", line.line_number);
                }
            } else if (first == ".print" || first == ".plot") {
                // .print tran V(out) V(in) I(V1)
                // .plot  tran V(out) I(V1)
                if (tokens.size() >= 2) {
                    PrintCommand pcmd;
                    pcmd.analysis_type = to_lower(tokens[1]);
                    pcmd.is_plot = (first == ".plot");
                    for (size_t i = 2; i < tokens.size(); ++i) {
                        if (!tokens[i].empty())
                            pcmd.signals.push_back(to_lower(tokens[i]));
                    }
                    ckt.prints.push_back(std::move(pcmd));
                }
            } else if (first == ".tf") {
                if (tokens.size() < 3) {
                    fprintf(stderr, "Warning: Line %d: .tf requires output variable and input source — skipping\n", line.line_number);
                    continue;
                }
                TFCmd tf;
                tf.output = to_lower(tokens[1]);
                tf.input_src = to_lower(tokens[2]);
                ckt.analyses.push_back(tf);
            } else if (first == ".sens") {
                if (tokens.size() < 2) {
                    fprintf(stderr, "Warning: Line %d: .sens requires output variable — skipping\n", line.line_number);
                    continue;
                }
                SensCmd sens;
                sens.output = to_lower(tokens[1]);
                ckt.analyses.push_back(sens);
            } else if (first == ".disto") {
                throw UnsupportedInputError("Line " + std::to_string(line.line_number) +
                                            ": .disto: neospice has no distortion analysis");
            } else if (first == ".pz") {
                if (tokens.size() < 7) {
                    fprintf(stderr, "Warning: Line %d: .pz requires 6 arguments — skipping\n", line.line_number);
                    continue;
                }
                PZCmd pzcmd;
                pzcmd.in_pos  = to_lower(tokens[1]);
                pzcmd.in_neg  = to_lower(tokens[2]);
                pzcmd.out_pos = to_lower(tokens[3]);
                pzcmd.out_neg = to_lower(tokens[4]);
                std::string transfer = to_lower(tokens[5]);
                if (transfer == "vol")
                    pzcmd.transfer = PZTransferType::VOLTAGE;
                else if (transfer == "cur")
                    pzcmd.transfer = PZTransferType::CURRENT;
                else { fprintf(stderr, "Warning: Line %d: .pz transfer type must be VOL or CUR — skipping\n", line.line_number); continue; }
                std::string pz = to_lower(tokens[6]);
                if (pz == "pol")      pzcmd.type = PZType::POLES;
                else if (pz == "zer") pzcmd.type = PZType::ZEROS;
                else if (pz == "pz")  pzcmd.type = PZType::BOTH;
                else { fprintf(stderr, "Warning: Line %d: .pz type must be POL, ZER, or PZ — skipping\n", line.line_number); continue; }
                ckt.analyses.push_back(pzcmd);
            } else if (first == ".four" || first == ".fourier") {
                // .four freq signal1 [signal2 ...]
                if (tokens.size() >= 3) {
                    FourierCommand fcmd;
                    fcmd.fundamental_freq = parse_spice_number(tokens[1]);
                    for (size_t i = 2; i < tokens.size(); ++i) {
                        if (!tokens[i].empty())
                            fcmd.signals.push_back(to_lower(tokens[i]));
                    }
                    ckt.fourier_commands.push_back(std::move(fcmd));
                }
            } else if (first == ".step") {
                // .step param <name> <start> <stop> <step>
                // .step param <name> LIST <v1> <v2> ...
                // .step <Vsource> <start> <stop> <step>
                // .step temp <start> <stop> <step>
                if (tokens.size() < 3) {
                    fprintf(stderr, "Warning: Line %d: .step requires arguments — skipping\n", line.line_number);
                    continue;
                }
                try {
                    StepCommand sc;
                    std::string kind_or_name = to_lower(tokens[1]);
                    if (kind_or_name == "param") {
                        sc.kind = StepCommand::PARAM;
                        if (tokens.size() < 4) {
                            fprintf(stderr, "Warning: Line %d: .step param requires more arguments — skipping\n", line.line_number);
                            continue;
                        }
                        sc.name = to_lower(tokens[2]);
                        if (tokens.size() >= 4 && to_lower(tokens[3]) == "list") {
                            // LIST form: just use the first value as start, ignored for now
                            if (tokens.size() >= 5) {
                                sc.start = parse_spice_number(tokens[4]);
                                sc.stop = sc.start;
                                sc.step = 1.0;
                            }
                        } else if (tokens.size() >= 6) {
                            sc.start = parse_spice_number(tokens[3]);
                            sc.stop  = parse_spice_number(tokens[4]);
                            sc.step  = parse_spice_number(tokens[5]);
                        } else {
                            fprintf(stderr, "Warning: Line %d: .step param requires name start stop step — skipping\n", line.line_number);
                            continue;
                        }
                    } else if (kind_or_name == "temp") {
                        if (tokens.size() < 5) {
                            fprintf(stderr, "Warning: Line %d: .step temp requires start stop step — skipping\n", line.line_number);
                            continue;
                        }
                        sc.kind  = StepCommand::TEMP;
                        sc.start = parse_spice_number(tokens[2]);
                        sc.stop  = parse_spice_number(tokens[3]);
                        sc.step  = parse_spice_number(tokens[4]);
                    } else {
                        if (tokens.size() < 5) {
                            fprintf(stderr, "Warning: Line %d: .step source requires start stop step — skipping\n", line.line_number);
                            continue;
                        }
                        sc.kind = StepCommand::SOURCE;
                        sc.name  = to_lower(tokens[1]);
                        sc.start = parse_spice_number(tokens[2]);
                        sc.stop  = parse_spice_number(tokens[3]);
                        sc.step  = parse_spice_number(tokens[4]);
                    }
                    ckt.step_commands.push_back(sc);
                } catch (...) {
                    fprintf(stderr, "Warning: Line %d: .step has invalid numeric parameters — skipping\n", line.line_number);
                }
            }
            // Skip .model, .param (already handled), .include, .lib, .endl, etc.
            continue;
        }

        // Element lines — dispatch on the device designator, the first
        // character of the name as written (inppas2.c).  Expansion recorded
        // where that is in a hierarchical name such as "x1.r_1.5".
        const char elem_type = first[line.designator_pos];

        // Every card must name a device type.  ngspice 47 turns the leading
        // characters listed below into comments (inp_sanitize_deck, inp_casefix,
        // inpcom.c); anything else reaches INPpas2's "unknown device type"
        // and stops the run.
        {
            static const std::string valid_prefixes = "rvlcdikmqjzxefghbostw";
            if (valid_prefixes.find(elem_type) == std::string::npos) {
                // A PSpice digital primitive is a real device card, not stray
                // comment text.  ngspice 47 simulates these under
                // `ngbehavior=psa`, so dropping the card silently returns an
                // analog operating point for a circuit that is missing its
                // devices.  In PSpice mode the U cards were translated to A
                // cards before this point (parser/udevices), so one that is
                // still here is rejected.
                // The keyword test leaves other `u` cards to the general
                // rejection below.
                if (elem_type == 'n' && has_digital_net_attribute(tokens)) {
                    throw UnsupportedInputError(
                        "Line " + std::to_string(line.line_number) +
                        ": digital interface device '" + tokens[0] +
                        "' (PSpice N device) is not supported. See docs/capabilities.md.");
                }
                // INP2U: the model follows the three nodes. ngspice 47
                // translates only the digital U cards of a subcircuit whose
                // elements are all digital (u_instances, inpcompat.c); every
                // other U card is a URC line.
                if (elem_type == 'u') {
                    const ModelCard* model =
                        tokens.size() > 4 ? ensure_model(state, to_lower(tokens[4])) : nullptr;
                    if ((model != nullptr && to_lower(model->type) == "urc") ||
                        !is_digital_primitive_card(tokens)) {
                        parse_urc_card(state, line, model);
                        continue;
                    }
                }
                if (elem_type == 'y' || elem_type == 'p') {
                    const auto find = [&](const std::string& name) {
                        return ensure_model(state, name);
                    };
                    if (elem_type == 'y') parse_txl_card(state, line, find);
                    else parse_cpl_card(state, line, find);
                    continue;
                }
                if (elem_type == 'u') {
                    throw UnsupportedInputError(
                        "Line " + std::to_string(line.line_number) +
                        ": digital primitive '" + tokens[0] + "' (" + tokens[1] +
                        ") is read only in PSpice compatibility mode (ngbehavior ps or psa). "
                        "See docs/capabilities.md.");
                }
                // An XSPICE A device: ngspice 47 MIF_INP2A (mif_inp2.c).
                if (elem_type == 'a') {
                    parse_xspice_a_card(state, line);
                    continue;
                }
                static const std::string comment_leaders = "=[]?()&%$\"!:,\f;#";
                if (comment_leaders.find(elem_type) != std::string::npos)
                    continue;
                // inp_casefix also comments out a lone non-printable character
                // (a DOS end-of-file ^Z at the end of a vendor library).
                if (line.designator_pos + 1 == first.size() &&
                    !std::isprint(static_cast<unsigned char>(elem_type)))
                    continue;
                // ngspice 47 builds this device type (inppas2.c); neospice
                // has no implementation, so the deck cannot run as written.
                // 47 needs a .model for it (inp2n.c "could not find a valid
                // modelname"). A card that names no defined model is one 47
                // cannot build either, so it is an ordinary card error rather
                // than missing neospice support.
                static const std::string unimplemented = "n";
                if (unimplemented.find(elem_type) != std::string::npos) {
                    const std::string message =
                        "Line " + std::to_string(line.line_number) +
                        ": device '" + tokens[0] + "' has type '" + elem_type +
                        "', which neospice does not implement.";
                    for (size_t k = 1; k < tokens.size(); ++k)
                        if (state.model_raw.count(to_lower(tokens[k])))
                            throw UnsupportedInputError(message);
                    throw ParseError(message);
                }
                throw ParseError(
                    "Line " + std::to_string(line.line_number) +
                    ": unknown device type '" + elem_type + "' in '" + tokens[0] + "'");
            }
        }

        if (elem_type == 'e' || elem_type == 'f' || elem_type == 'g' || elem_type == 'h')
            reject_short_controlled_source(line, elem_type);

        // A voltage-defined branch between one node and itself: ngspice 47
        // vsrcset.c, vcvsset.c and ccvsset.c stop the run ("instance v2 is a
        // shorted VSRC"); asrcset.c does the same for a V= B source below.
        if ((elem_type == 'v' || elem_type == 'e' || elem_type == 'h') && tokens.size() >= 3 &&
            node_raw(tokens[1]) == node_raw(tokens[2]))
            card_error("Line %d: instance %s is a shorted %s", line.line_number,
                       to_lower(tokens[0]).c_str(),
                       elem_type == 'v' ? "VSRC" : elem_type == 'e' ? "VCVS" : "CCVS");

        if (elem_type == 'r') {
            // R name n+ n- value [model] [TC1=val] [TC2=val] [SCALE=val] [TEMP=val] [DTEMP=val]
            if (tokens.size() < 4) {
                card_error("Line %d: Resistor requires name, n+, n-, value", line.line_number);
                continue;
            }
            std::string name = tokens[0];
            int32_t np = node_raw(tokens[1]);
            int32_t nn = node_raw(tokens[2]);
            double val = 0.0;
            bool val_given = true;
            size_t model_start = 4;
            bool val_given_in_tok3 = true;
            bool drop_card = false;
            std::string resistor_model_key = "__default_r__";
            try {
                if (const std::string* v = assignment_value(tokens[3], {"r", "resistance"}))
                    val = parse_value(*v);
                else
                    val = parse_value(tokens[3]);
            } catch (const ParseError& value_error) {
                // tokens[3] is not a number — treat as model name.
                // ngspice accepts both token orders:
                //   Rname n+ n- value MODEL   and   Rname n+ n- MODEL value
                // so when the model name comes first, the resistance is in a
                // later bare (non key=value) token. Also honor an r=<val> param.
                val_given_in_tok3 = false;
                auto mit = res_models.find(to_lower(tokens[3]));
                if (mit != res_models.end()) {
                    resistor_model_key = to_lower(tokens[3]);
                    val = 0.0; // resistance may follow the model name
                    val_given = false;
                    for (size_t k = 4; k < tokens.size(); ++k) {
                        std::string tl = to_lower(tokens[k]);
                        if (tl.starts_with("r=")) {
                            val = parse_value(tokens[k].substr(2));
                            val_given = true;
                            break;
                        }
                        if (tl.find('=') != std::string::npos) continue; // skip TC1=, etc.
                        try { val = parse_value(tokens[k]); val_given = true; break; }
                        catch (const ParseError&) {}
                    }
                } else {
                    if (drop_for_wrong_model_type(
                            state, line, 3, "r", "incorrect model type for resistor",
                            [&](const std::string& n) { return ensure_model(state, n); }))
                        drop_card = true;
                    else
                    card_error("Line %d: Resistor '%s' has unrecognized value/model '%s': %s",
                               line.line_number, name.c_str(), tokens[3].c_str(),
                               value_error.what());
                }
                model_start = 4;
            }
            // INP2R: the token after the value is the model.
            if (drop_card || drop_for_wrong_model_type(
                    state, line, val_given_in_tok3 ? 4 : 3, "r", "incorrect model type for resistor",
                    [&](const std::string& n) { return ensure_model(state, n); }))
                continue;
            auto r = std::make_unique<Resistor>(name, np, nn, val);
            if (!val_given) r->set_resistance_not_given();

            // The model the instance belongs to (INP2R INPgetMod). Its
            // parameters apply in RESupdate_conduct unless the instance
            // gives them.
            std::string resistor_card_key;
            for (size_t k = 3; k < tokens.size(); ++k) {
                std::string tok_lower = to_lower(tokens[k]);
                if (tok_lower.find('=') == std::string::npos) {
                    auto mit = res_models.find(tok_lower);
                    if (mit != res_models.end()) {
                        resistor_model_key = tok_lower;
                        resistor_card_key = tok_lower;
                        r->set_model(mit->second);
                    }
                }
            }

            // Instance parameters: RESpTable (res/res.c), set as RESparam.
            const size_t r_limit = check_instance_keywords(
                line, 4, {"resistance", "r", "ac", "temp", "dtemp", "l", "w", "m", "tc", "tc1",
                          "tc2", "tce", "bv_max", "scale", "noisy", "noise"});
            for (size_t k = 4; k < r_limit; ++k) {
                std::string tok = to_lower(tokens[k]);
                if (tok.starts_with("tc=")) {
                    // RESpTable "tc" is tc1. inp2r.c reads "tc=a b" as
                    // "tc=a tc2=b" when two numbers follow.
                    r->set_tc1(parse_spice_number(tok.substr(3)));
                    if (k + 1 < r_limit && !tokens[k + 1].empty() &&
                        (tokens[k + 1][0] == '+' || tokens[k + 1][0] == '-' ||
                         std::isdigit(static_cast<unsigned char>(tokens[k + 1][0]))) &&
                        tokens[k + 1].find('=') == std::string::npos) {
                        r->set_tc2(parse_spice_number(tokens[++k]));
                    }
                } else if (tok.starts_with("tc1=")) {
                    r->set_tc1(parse_spice_number(tok.substr(4)));
                } else if (tok.starts_with("tc2=")) {
                    r->set_tc2(parse_spice_number(tok.substr(4)));
                } else if (tok.starts_with("tce=")) {
                    r->set_tce(parse_spice_number(tok.substr(4)));
                } else if (tok.starts_with("scale="))
                    r->set_scale(parse_spice_number(tok.substr(6)));
                else if (tok.starts_with("m="))
                    r->set_multiplier(parse_spice_number(tok.substr(2)));
                else if (tok.starts_with("temp="))
                    r->set_temp(parse_spice_number(tok.substr(5)) + 273.15);
                else if (tok.starts_with("dtemp="))
                    r->set_dtemp(parse_spice_number(tok.substr(6)));
                else if (tok.starts_with("ac="))
                    r->set_ac_resistance(parse_spice_number(tok.substr(3)));
                else if (tok.starts_with("w="))
                    r->set_width(parse_spice_number(tok.substr(2)) * frontend_vars::scale_or_one());
                else if (tok.starts_with("l="))
                    r->set_length(parse_spice_number(tok.substr(2)) * frontend_vars::scale_or_one());
                else if (tok.starts_with("noisy="))
                    // RES_NOISY is IF_INTEGER: INPgetValue rounds floor(0.5 + x).
                    r->set_noisy(static_cast<int>(std::floor(0.5 + parse_spice_number(tok.substr(6)))));
                else if (tok.starts_with("noise="))
                    r->set_noisy(static_cast<int>(std::floor(0.5 + parse_spice_number(tok.substr(6)))));
            }
            // Made once the card has been read, so a card taken back from
            // library text leaves no model to evaluate.
            if (!resistor_card_key.empty())
                if (const auto* model = temperature_model(
                        state, "r", ensure_model(state, resistor_card_key), &to_resistor_model))
                    r->set_temperature_model(model);
            set_model_setup_order(state, *r, "r:" + resistor_model_key);
            ckt.add_device(std::move(r));

        } else if (elem_type == 'c') {
            // C name n+ n- value [model] [TC1=val] [TC2=val] [SCALE=val] [TEMP=val] [DTEMP=val]
            if (tokens.size() < 4) {
                card_error("Line %d: Capacitor requires name, n+, n-, value", line.line_number);
                continue;
            }
            std::string name = tokens[0];
            int32_t np = node_raw(tokens[1]);
            int32_t nn = node_raw(tokens[2]);
            // INP2C (inp2c.c): an optional value, then an optional model name,
            // then the instance parameters, the first of which may be a bare
            // value (INPdevParse's leading number).
            double val = 0.0;
            bool val_given = true;
            size_t c_param_start = 4;
            std::string capacitor_card_key;
            try {
                if (const std::string* v = assignment_value(tokens[3], {"c", "cap", "capacitance"}))
                    val = parse_value(*v);
                else
                    val = parse_value(tokens[3]);
            } catch (const ParseError& value_error) {
                if (!cap_models.count(to_lower(tokens[3])) &&
                    drop_for_wrong_model_type(
                        state, line, 3, "c", "incorrect model type",
                        [&](const std::string& n) { return ensure_model(state, n); }))
                    continue;
                if (!cap_models.count(to_lower(tokens[3])))
                    card_error("Line %d: Capacitor '%s' has unrecognized value '%s': %s",
                               line.line_number, name.c_str(), tokens[3].c_str(),
                               value_error.what());
                val_given = false;
                if (tokens.size() > 4 && tokens[4].find('=') == std::string::npos) {
                    try {
                        val = parse_value(tokens[4]);
                        val_given = true;
                        c_param_start = 5;
                    } catch (const ParseError&) {
                    }
                }
            }
            auto c = std::make_unique<Capacitor>(name, np, nn, val);
            if (!val_given) c->set_capacitance_not_given();

            // The model the instance belongs to (INP2C INPgetMod).
            for (size_t k = 3; k < tokens.size(); ++k) {
                std::string tok_lower = to_lower(tokens[k]);
                if (tok_lower.find('=') == std::string::npos) {
                    auto mit = cap_models.find(tok_lower);
                    if (mit != cap_models.end()) {
                        capacitor_card_key = tok_lower;
                        c->set_model(mit->second);
                    }
                }
            }

            // Instance parameters: CAPpTable (cap/cap.c), set as CAPparam.
            const size_t c_limit = check_instance_keywords(
                line, c_param_start, {"capacitance", "cap", "c", "ic", "temp", "dtemp", "w", "l",
                                      "m", "tc1", "tc2", "bv_max", "scale"});
            for (size_t k = c_param_start; k < c_limit; ++k) {
                std::string tok = to_lower(tokens[k]);
                if (tok.starts_with("tc1="))
                    c->set_tc1(parse_spice_number(tok.substr(4)));
                else if (tok.starts_with("tc2="))
                    c->set_tc2(parse_spice_number(tok.substr(4)));
                else if (tok.starts_with("scale="))
                    c->set_scale(parse_spice_number(tok.substr(6)));
                else if (tok.starts_with("m="))
                    c->set_multiplier(parse_spice_number(tok.substr(2)));
                else if (tok.starts_with("temp="))
                    c->set_temp(parse_spice_number(tok.substr(5)) + 273.15);
                else if (tok.starts_with("dtemp="))
                    c->set_dtemp(parse_spice_number(tok.substr(6)));
                else if (tok.starts_with("ic="))
                    c->set_ic(parse_spice_number(tok.substr(3)));
                else if (tok.starts_with("w="))
                    c->set_width(parse_spice_number(tok.substr(2)) * frontend_vars::scale_or_one());
                else if (tok.starts_with("l="))
                    c->set_length(parse_spice_number(tok.substr(2)) * frontend_vars::scale_or_one());
            }
            if (!capacitor_card_key.empty())
                if (const auto* model = temperature_model(
                        state, "c", ensure_model(state, capacitor_card_key), &to_capacitor_model))
                    c->set_temperature_model(model);
            set_model_setup_order(state, *c, "c:" + capacitor_card_key);
            ckt.add_device(std::move(c));

        } else if (elem_type == 'l') {
            // L name n+ n- [model] value [TC1=val] [TC2=val] [SCALE=val] [TEMP=val] [DTEMP=val]
            // ngspice allows:  L name n+ n- model value   (model before value)
            //                  L name n+ n- value          (no model)
            if (tokens.size() < 4) {
                card_error("Line %d: Inductor requires name, n+, n-, value", line.line_number);
                continue;
            }
            std::string name = tokens[0];
            int32_t np = node_raw(tokens[1]);
            int32_t nn = node_raw(tokens[2]);

            // INP2L (inp2l.c): an optional value, then an optional model name,
            // then the instance parameters, the first of which may be a bare
            // value (INPdevParse's leading number).
            double val = 0.0;
            bool val_given = true;
            size_t param_start;
            std::string tok3_lower = to_lower(tokens[3]);
            auto model_it = ind_models.find(tok3_lower);
            if (model_it != ind_models.end()) {
                val_given = false;
                param_start = 4;
                if (tokens.size() > 4 && tokens[4].find('=') == std::string::npos) {
                    try {
                        val = parse_value(tokens[4]);
                        val_given = true;
                        param_start = 5;
                    } catch (const ParseError&) {
                    }
                }
            } else {
                if (drop_for_wrong_model_type(
                        state, line, 3, "l", "incorrect model type",
                        [&](const std::string& n) { return ensure_model(state, n); }))
                    continue;
                try {
                    if (const std::string* v = assignment_value(tokens[3], {"l", "inductance"}))
                        val = parse_value(*v);
                    else
                        val = parse_value(tokens[3]);
                } catch (const ParseError& value_error) {
                    card_error("Line %d: Inductor '%s' has unrecognized value '%s': %s",
                               line.line_number, name.c_str(), tokens[3].c_str(),
                               value_error.what());
                }
                param_start = 4;
            }
            auto l = std::make_unique<Inductor>(name, np, nn, val);
            if (!val_given) l->set_inductance_not_given();

            // The model the instance belongs to (INP2L INPgetMod): tokens[3]
            // or a bare model name after the value.
            std::string inductor_card_key;
            if (model_it != ind_models.end()) {
                inductor_card_key = tok3_lower;
                l->set_model(model_it->second);
            }
            for (size_t k = param_start; k < tokens.size(); ++k) {
                std::string tok_lower = to_lower(tokens[k]);
                if (tok_lower.find('=') == std::string::npos) {
                    auto mit = ind_models.find(tok_lower);
                    if (mit != ind_models.end()) {
                        inductor_card_key = tok_lower;
                        l->set_model(mit->second);
                    }
                }
            }

            // Instance parameters: INDpTable (ind/ind.c), set as INDparam.
            const size_t l_limit = check_instance_keywords(
                line, param_start, {"inductance", "ic", "temp", "dtemp", "m", "tc1", "tc2",
                                    "scale", "nt"});
            for (size_t k = param_start; k < l_limit; ++k) {
                std::string tok = to_lower(tokens[k]);
                if (tok.starts_with("tc1="))
                    l->set_tc1(parse_spice_number(tok.substr(4)));
                else if (tok.starts_with("tc2="))
                    l->set_tc2(parse_spice_number(tok.substr(4)));
                else if (tok.starts_with("scale="))
                    l->set_scale(parse_spice_number(tok.substr(6)));
                else if (tok.starts_with("m="))
                    l->set_multiplier(parse_spice_number(tok.substr(2)));
                else if (tok.starts_with("temp="))
                    l->set_temp(parse_spice_number(tok.substr(5)) + 273.15);
                else if (tok.starts_with("dtemp="))
                    l->set_dtemp(parse_spice_number(tok.substr(6)));
                else if (tok.starts_with("ic="))
                    l->set_ic(parse_spice_number(tok.substr(3)));
                else if (tok.starts_with("nt="))
                    l->set_turns(parse_spice_number(tok.substr(3)));
            }
            if (!inductor_card_key.empty())
                if (const auto* model = temperature_model(
                        state, "l", ensure_model(state, inductor_card_key), &to_inductor_model))
                    l->set_temperature_model(model);
            set_model_setup_order(state, *l, "l:" + inductor_card_key);
            ckt.add_device(std::move(l));

        } else if (elem_type == 'v') {
            // V name n+ n- [DC val] [AC mag [phase]] [PULSE(...)] [SIN(...)]
            if (tokens.size() < 3) {
                card_error("Line %d: VSource requires name, n+, n-", line.line_number);
                continue;
            }
            std::string name = tokens[0];
            int32_t np = node_raw(tokens[1]);
            int32_t nn = node_raw(tokens[2]);

            ParsedSourceSpec spec = parse_source_spec(tokens, 3, &state.params);
            auto vs = std::make_unique<VSource>(name, np, nn, spec.dc_val);
            vs->set_dc_given(spec.dc_given);
            if (spec.ac_given)
                vs->set_ac(spec.ac_mag_given ? spec.ac_mag : 1.0, spec.ac_phase);
            if (spec.func == SourceFunction::PULSE) {
                spec.pulse.xs = state.xs_mode;
                vs->set_pulse(spec.pulse);
            }
            else if (spec.func == SourceFunction::SIN) vs->set_sin(spec.sin);
            else if (spec.func == SourceFunction::PWL) vs->set_pwl(spec.pwl);
            else if (spec.func == SourceFunction::EXP) vs->set_exp(spec.exp);
            else if (spec.func == SourceFunction::SFFM) vs->set_sffm(spec.sffm);
            else if (spec.func == SourceFunction::AM) vs->set_am(spec.am);
            set_random_waveform(state, spec, *vs);
            ckt.add_device(std::move(vs));

        } else if (elem_type == 'i') {
            if (tokens.size() < 3) {
                card_error("Line %d: ISource requires name, n+, n-", line.line_number);
                continue;
            }
            std::string name = tokens[0];
            int32_t np = node_raw(tokens[1]);
            int32_t nn = node_raw(tokens[2]);

            ParsedSourceSpec spec = parse_source_spec(tokens, 3, &state.params, true);
            auto is = std::make_unique<ISource>(name, np, nn, spec.dc_val);
            is->set_dc_given(spec.dc_given);
            is->set_multiplier(spec.m);
            if (spec.ac_given)
                is->set_ac(spec.ac_mag_given ? spec.ac_mag : 1.0, spec.ac_phase);
            if (spec.func == SourceFunction::PULSE) {
                spec.pulse.xs = state.xs_mode;
                is->set_pulse(spec.pulse);
            }
            else if (spec.func == SourceFunction::SIN) is->set_sin(spec.sin);
            else if (spec.func == SourceFunction::PWL) is->set_pwl(spec.pwl);
            else if (spec.func == SourceFunction::EXP) is->set_exp(spec.exp);
            else if (spec.func == SourceFunction::SFFM) is->set_sffm(spec.sffm);
            else if (spec.func == SourceFunction::AM) is->set_am(spec.am);
            set_random_waveform(state, spec, *is);
            ckt.add_device(std::move(is));

        } else if (elem_type == 'd' || elem_type == 'm' ||
                   elem_type == 'q' || elem_type == 'j' ||
                   elem_type == 'z') {
            // Semiconductor device — dispatch through DeviceRegistry
            auto* handler = DeviceRegistry::get_default().find_parser(elem_type);
            if (const auto without = state.mos_without_bin.find(&line);
                without != state.mos_without_bin.end())
                throw ParseError("Line " + std::to_string(line.line_number) + ": MOSFET '" +
                                 tokens[0] + "': " + without->second);
            if (handler) {
                auto error_fn = [&line](const std::string& msg) {
                    throw ParseError("Line " + std::to_string(line.line_number) + ": " + msg);
                };
                ParseContext parse_ctx{ckt, node_raw, models, line.line_number, error_fn, state.ps_mode};
                // A malformed semiconductor card must not become a valid
                // circuit with that device silently omitted.
                auto elem = handler->parse(tokens, parse_ctx);
                if (elem) {
                    elem->parse_order = state.next_element_order++;
                    parsed_elements[elem_type].push_back(std::move(elem));
                }
            }

        } else if (elem_type == 'e') {
            // E name np nn [POLY(N) cp1 cn1 ... coeffs | TABLE {V(in)} = (x,y)... | nc+ nc- gain]
            if (tokens.size() < 4) {
                card_error("Line %d: VCVS requires name, np, nn, and source specification", line.line_number);
                continue;
            }
            std::string name = tokens[0];

            // E FREQ {expr} table: the xfer code model (replace_freq).
            if (const auto fc = freq_card_of(line)) {
                lower_freq_card(line, name, *fc, false);
                continue;
            }

            // Support parenthesized output nodes: E name (np,nn) ...
            size_t e_tok_offset = 0;
            int32_t np, nn;
            std::string e_np_name, e_nn_name;
            {
                std::string t1 = tokens[1];
                if (t1.size() > 1 && t1[0] == '(' && t1.find(',') != std::string::npos) {
                    // Parse (np,nn)
                    std::string inner = t1;
                    if (inner.front() == '(') inner.erase(0, 1);
                    if (inner.back() == ')') inner.pop_back();
                    auto comma = inner.find(',');
                    e_np_name = inner.substr(0, comma);
                    e_nn_name = inner.substr(comma + 1);
                    e_tok_offset = 1;  // tokens shifted by 1
                } else {
                    e_np_name = tokens[1];
                    e_nn_name = tokens[2];
                }
            }

            // Detect POLY or TABLE keyword at token[3] (adjusted for parenthesized nodes)
            std::string tok3 = to_lower(tokens[3 - e_tok_offset]);
            // Tolerate a stray leading '(' glued onto the POLY keyword (e.g.
            // "(POLY(1)" in some ADI macromodels). Strip it for keyword/dim
            // detection; the scanner below reads the ORIGINAL token, so track
            // the strip offset to keep scan_off aligned to the original string.
            size_t e_kw_strip = 0;
            if (tok3.size() > 1 && tok3[0] == '(' && tok3.compare(1, 4, "poly") == 0) {
                tok3.erase(0, 1);
                e_kw_strip = 1;
            }

            // spice2poly parses its input ports before its output ports.  A
            // control node first encountered on a POLY line therefore gets a
            // lower CKT node number than a new output node (observable in the
            // sparse ordering and convergence path).  Pre-create the controls
            // in scanner order before materializing the output pair below.
            if (tok3.substr(0, 4) == "poly") {
                const PolyHeader ph =
                    parse_poly_header(tokens, tok3, e_tok_offset, e_kw_strip);
                NodeAtomScanner scan(tokens, ph.scan_tok, ph.scan_off);
                for (int k = 0; k < ph.dim; ++k) {
                    std::string sp, sn;
                    if (!scan.next(sp) || !scan.next(sn)) break;
                    node_raw(sp);
                    node_raw(sn);
                }
            }
            np = node_raw(e_np_name);
            nn = node_raw(e_nn_name);

            if (tok3.substr(0, 4) == "poly") {
                // POLY(N) form
                // Extract dimension N from "poly(n)" or "poly" followed by "(n)"
                const PolyHeader ph =
                    parse_poly_header(tokens, tok3, e_tok_offset, e_kw_strip);
                const int poly_dim = ph.dim;
                NodeAtomScanner psc(tokens, ph.scan_tok, ph.scan_off);
                std::vector<CtrlPair> ctrl_pairs;
                ctrl_pairs.reserve(poly_dim);
                bool poly_ok = true;
                for (int k = 0; k < poly_dim; ++k) {
                    std::string sp, sn;
                    if (!psc.next(sp) || !psc.next(sn)) {
                        card_error("Line %d: POLY VCVS: not enough control node pairs", line.line_number);
                        poly_ok = false;
                        break;
                    }
                    ctrl_pairs.push_back({node_raw(sp), node_raw(sn)});
                }
                size_t idx = psc.resume_token_index();
                if (!poly_ok) continue;
                // Remaining tokens are polynomial coefficients
                std::vector<double> coeffs;
                check_poly_coefs_ngspice47(line, poly_dim, 'e');
                parse_poly_coeffs(tokens, idx, coeffs);
                {
                    auto poly = std::make_unique<NonlinearVCVS>(
                        name, np, nn, std::move(ctrl_pairs), std::move(coeffs));
                    // 47 gives each lowered POLY instance a model of its own,
                    // created at the card (see DeviceLoadOrder tests).
                    poly->set_ngspice_setup_order(state.next_setup_model_order++, 0);
                    ckt.add_device(std::move(poly));
                }

            } else if (tok3 == "table" || tok3.substr(0, 6) == "table{" ||
                       tok3.substr(0, 6) == "table=") {
                lower_table_card(line, name, np, nn, 3 - e_tok_offset, false);

            } else if (tok3 == "value" || tok3.substr(0, 6) == "value=" ||
                       tok3.substr(0, 6) == "value{") {
                // PSpice VALUE={expr} form — lower to ASRCDevice with VOLTAGE mode
                // Extract expression from VALUE={expr} or VALUE = {expr} or VALUE ={expr}
                std::string expr_str;
                if (tok3.substr(0, 6) == "value{") {
                    // VALUE{expr} — brace attached directly; join remaining
                    // tokens from the first '{' (original case preserved).
                    std::string rest;
                    for (size_t i = 3 - e_tok_offset; i < tokens.size(); ++i) {
                        if (!rest.empty()) rest += ' ';
                        rest += tokens[i];
                    }
                    expr_str = rest.substr(rest.find('{'));
                } else if (tok3.substr(0, 6) == "value=") {
                    // VALUE={expr} as single token or VALUE=... — existing path
                    std::string rest;
                    for (size_t i = 3 - e_tok_offset; i < tokens.size(); ++i) {
                        if (!rest.empty()) rest += ' ';
                        rest += tokens[i];
                    }
                    expr_str = rest.substr(rest.find('=') + 1);
                } else {
                    // tok3 == "value", look for = or { in next tokens
                    size_t expr_start = 4 - e_tok_offset;
                    if (expr_start < tokens.size() && tokens[expr_start][0] == '=') {
                        if (tokens[expr_start].size() > 1) {
                            // "={expr}" — expression starts after =
                            expr_str = tokens[expr_start].substr(1);
                            for (size_t i = expr_start + 1; i < tokens.size(); ++i) {
                                expr_str += ' ';
                                expr_str += tokens[i];
                            }
                        } else {
                            // "=" alone — expression is in remaining tokens
                            for (size_t i = expr_start + 1; i < tokens.size(); ++i) {
                                if (!expr_str.empty()) expr_str += ' ';
                                expr_str += tokens[i];
                            }
                        }
                    } else if (expr_start < tokens.size()) {
                        // PSpice: VALUE {expr} — no equals sign, expression follows directly
                        for (size_t i = expr_start; i < tokens.size(); ++i) {
                            if (!expr_str.empty()) expr_str += ' ';
                            expr_str += tokens[i];
                        }
                    } else {
                        card_error("Line %d: E element VALUE form requires VALUE={expr}", line.line_number);
                        continue;
                    }
                }
                // Strip surrounding whitespace
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.front())))
                    expr_str.erase(0, 1);
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.back())))
                    expr_str.pop_back();
                // Strip surrounding braces
                strip_enclosing_braces(expr_str);
                // Strip whitespace again after brace removal
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.front())))
                    expr_str.erase(0, 1);
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.back())))
                    expr_str.pop_back();

                if (expr_str.empty()) {
                    card_error("Line %d: E element VALUE form has empty expression", line.line_number);
                    continue;
                }

                // Expand .func calls, then resolve any bare .param identifiers
                // so behavioral arithmetic (e.g. {1.63m - IEE}) folds to numeric
                // values (subckt-internal E/G already do this via the expander;
                // top-level E elements need it here too).
                expr_str = expand_funcs(expr_str, func_defs);
                expr_str = subst_params_outside_probes(expr_str, state.params);

                // Compile the expression
                asrc::CompiledExpression compiled;
                try {
                    compiled = asrc::CompiledExpression::compile(expr_str, state.ps_mode);
                } catch (const ParseError& e) {
                    card_error("Line %d: E element VALUE expression error: %s", line.line_number, e.what());
                    continue;
                }

                // The compatibility rewrite creates the E source's internal
                // control node before parsing the following B expression, so
                // expression-only nodes must be allocated after this one.
                const int32_t expr_node = node_raw(name + "_int1");
                ckt.mark_internal_node(expr_node);

                // Resolve variable references (same as B-source)
                const auto& refs = compiled.var_refs();
                int nv = compiled.num_vars();
                std::vector<int32_t> e_node_indices(nv, -1);
                std::vector<int32_t> e_node_indices2(nv, -1);
                std::vector<std::string> e_vsrc_names(nv);

                for (int i = 0; i < nv; ++i) {
                    const auto& ref = refs[i];
                    if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                        ref.name1 == "__time__") {
                        e_node_indices[i] = -2;
                        continue;
                    }
                    if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                        ref.name1 == "__temper__") {
                        e_node_indices[i] = -2;
                        continue;
                    }
                    if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                        ref.name1 == "__hertz__") {
                        e_node_indices[i] = -2;
                        continue;
                    }
                    switch (ref.kind) {
                    case asrc::VarKind::NODE_VOLTAGE: {
                        std::string lname = ref.name1;
                        if (lname == "0") {
                            e_node_indices[i] = GROUND_INTERNAL;
                        } else {
                            e_node_indices[i] = node_raw(lname);
                        }
                        break;
                    }
                    case asrc::VarKind::DIFF_VOLTAGE: {
                        std::string ln1 = ref.name1;
                        std::string ln2 = ref.name2;
                        e_node_indices2[i] = (ln2 == "0")
                                             ? GROUND_INTERNAL : node_raw(ln2);
                        e_node_indices[i]  = (ln1 == "0")
                                             ? GROUND_INTERNAL : node_raw(ln1);
                        break;
                    }
                    case asrc::VarKind::BRANCH_CURRENT:
                        e_vsrc_names[i] = ref.name1;
                        break;
                    }
                }

                // ngspice's PSpice compatibility pass does not stamp an
                // E VALUE expression directly at the output terminals.  It
                // lowers it to a unity-gain linear E source controlled by an
                // internal voltage-mode B source:
                //
                //   Ename np nn name_int1 0 1
                //   Bname name_int1 0 V={expr}
                //
                // The extra node is electrically equivalent, but its matrix
                // topology and pivot path are observable in singular vendor
                // macromodels (notably the Harris power-MOS family).
                ckt.add_device(std::make_unique<VCVS>(
                    name, np, nn, expr_node, GROUND_INTERNAL, 1.0));

                DeferredASRC bd;
                // ngspice 47 lowers the card before subcircuit expansion, so
                // the 'b' joins the local name: b.x1.be1 (inpcom.c).
                bd.name = name.substr(0, line.designator_pos) + "b" +
                          name.substr(line.designator_pos);
                if (line.designator_pos != 0)
                    state.hierarchical_designators[to_lower(bd.name)] = {line.designator_pos, line.name_groups};
                bd.np = expr_node;
                bd.nn = GROUND_INTERNAL;
                bd.mode = ASRCDevice::Mode::VOLTAGE;
                bd.expr = std::move(compiled);
                bd.node_indices = std::move(e_node_indices);
                bd.node_indices2 = std::move(e_node_indices2);
                bd.vsrc_names = std::move(e_vsrc_names);
                bd.line_number = line.line_number;
                bd.tc1 = 0.0;
                bd.tc2 = 0.0;
                bd.temp = -1.0;
                bd.dtemp = 0.0;
                deferred_asrcs.push_back(std::move(bd));

            } else {
                // Linear form. INP2E/INP2G read the control nodes with
                // INPgetNetTok, so "nc+ nc-", "(nc+,nc-)" and "(nc+ nc-)"
                // parse alike.
                int32_t ncp, ncn;
                double gain;
                size_t gain_idx;
                {
                    NodeAtomScanner csc(tokens, 3 - e_tok_offset, 0,
                                        NodeAtomScanner::Rule::NetTok);
                    std::string s_ncp, s_ncn;
                    if (!csc.next(s_ncp) || !csc.next(s_ncn)) {
                        card_error("Line %d: VCVS requires name, np, nn, nc+, nc-, gain", line.line_number);
                        continue;
                    }
                    ncp = node_raw(s_ncp);
                    ncn = node_raw(s_ncn);
                    gain_idx = csc.resume_token_index();
                }

                if (gain_idx >= tokens.size()) {
                    card_error("Line %d: VCVS requires gain value", line.line_number);
                    continue;
                }
                try {
                    gain = parse_spice_number(tokens[gain_idx]);
                } catch (...) {
                    card_error("Line %d: VCVS '%s' has invalid gain", line.line_number, name.c_str());
                    continue;
                }
                // An implicit coefficient list ("nc+ nc- c0 c1 ...") already
                // got "poly(1)" in poly_2g6_compat, so this card is linear.
                ckt.add_device(std::make_unique<VCVS>(name, np, nn, ncp, ncn, gain));
            }

        } else if (elem_type == 'g') {
            // G name np nn [POLY(N) cp1 cn1 ... coeffs | TABLE {V(in)} = (x,y)... | nc+ nc- gm]
            if (tokens.size() < 4) {
                card_error("Line %d: VCCS requires name, np, nn, and source specification", line.line_number);
                continue;
            }
            std::string name = tokens[0];

            // G FREQ {expr} table: the xfer code model (replace_freq).
            if (const auto fc = freq_card_of(line)) {
                lower_freq_card(line, name, *fc, true);
                continue;
            }

            // Support parenthesized output nodes: G name (np,nn) ...
            size_t g_tok_offset = 0;
            int32_t np, nn;
            std::string g_np_name, g_nn_name;
            {
                std::string t1 = tokens[1];
                if (t1.size() > 1 && t1[0] == '(' && t1.find(',') != std::string::npos) {
                    std::string inner = t1;
                    if (inner.front() == '(') inner.erase(0, 1);
                    if (inner.back() == ')') inner.pop_back();
                    auto comma = inner.find(',');
                    g_np_name = inner.substr(0, comma);
                    g_nn_name = inner.substr(comma + 1);
                    g_tok_offset = 1;
                } else {
                    g_np_name = tokens[1];
                    g_nn_name = tokens[2];
                }
            }

            std::string tok3g = to_lower(tokens[3 - g_tok_offset]);
            // Tolerate a stray leading '(' glued onto the POLY keyword (see the
            // E-element handling above for the rationale).
            size_t g_kw_strip = 0;
            if (tok3g.size() > 1 && tok3g[0] == '(' && tok3g.compare(1, 4, "poly") == 0) {
                tok3g.erase(0, 1);
                g_kw_strip = 1;
            }

            if (tok3g.substr(0, 4) == "poly") {
                const PolyHeader ph =
                    parse_poly_header(tokens, tok3g, g_tok_offset, g_kw_strip);
                NodeAtomScanner scan(tokens, ph.scan_tok, ph.scan_off);
                for (int k = 0; k < ph.dim; ++k) {
                    std::string sp, sn;
                    if (!scan.next(sp) || !scan.next(sn)) break;
                    node_raw(sp);
                    node_raw(sn);
                }
            }
            np = node_raw(g_np_name);
            nn = node_raw(g_nn_name);

            if (tok3g.substr(0, 4) == "poly") {
                // POLY(N) form for VCCS
                const PolyHeader ph =
                    parse_poly_header(tokens, tok3g, g_tok_offset, g_kw_strip);
                const int poly_dim = ph.dim;
                NodeAtomScanner psc(tokens, ph.scan_tok, ph.scan_off);
                std::vector<CtrlPair> ctrl_pairs;
                ctrl_pairs.reserve(poly_dim);
                bool poly_ok = true;
                for (int k = 0; k < poly_dim; ++k) {
                    std::string sp, sn;
                    if (!psc.next(sp) || !psc.next(sn)) {
                        card_error("Line %d: POLY VCCS: not enough control node pairs", line.line_number);
                        poly_ok = false;
                        break;
                    }
                    ctrl_pairs.push_back({node_raw(sp), node_raw(sn)});
                }
                size_t idx = psc.resume_token_index();
                if (!poly_ok) continue;
                std::vector<double> coeffs;
                check_poly_coefs_ngspice47(line, poly_dim, 'g');
                parse_poly_coeffs(tokens, idx, coeffs);
                {
                    auto poly = std::make_unique<NonlinearVCCS>(
                        name, np, nn, std::move(ctrl_pairs), std::move(coeffs));
                    // 47 gives each lowered POLY instance a model of its own,
                    // created at the card (see DeviceLoadOrder tests).
                    poly->set_ngspice_setup_order(state.next_setup_model_order++, 0);
                    ckt.add_device(std::move(poly));
                }

            } else if (tok3g == "table" || tok3g.substr(0, 6) == "table{" ||
                       tok3g.substr(0, 6) == "table=") {
                lower_table_card(line, name, np, nn, 3 - g_tok_offset, true);

            } else if (tok3g == "value" || tok3g.substr(0, 6) == "value=" ||
                       tok3g.substr(0, 6) == "value{") {
                // PSpice VALUE={expr} form — lower to ASRCDevice with CURRENT mode
                // Extract expression from VALUE={expr} or VALUE = {expr} or VALUE ={expr}
                std::string expr_str;
                if (tok3g.substr(0, 6) == "value{") {
                    std::string rest;
                    for (size_t i = 3 - g_tok_offset; i < tokens.size(); ++i) {
                        if (!rest.empty()) rest += ' ';
                        rest += tokens[i];
                    }
                    expr_str = rest.substr(rest.find('{'));
                } else if (tok3g.substr(0, 6) == "value=") {
                    // VALUE={expr} as single token or VALUE=... — existing path
                    std::string rest;
                    for (size_t i = 3 - g_tok_offset; i < tokens.size(); ++i) {
                        if (!rest.empty()) rest += ' ';
                        rest += tokens[i];
                    }
                    expr_str = rest.substr(rest.find('=') + 1);
                } else {
                    // tok3g == "value", look for = or { in next tokens
                    size_t expr_start = 4 - g_tok_offset;
                    if (expr_start < tokens.size() && tokens[expr_start][0] == '=') {
                        if (tokens[expr_start].size() > 1) {
                            // "={expr}" — expression starts after =
                            expr_str = tokens[expr_start].substr(1);
                            for (size_t i = expr_start + 1; i < tokens.size(); ++i) {
                                expr_str += ' ';
                                expr_str += tokens[i];
                            }
                        } else {
                            // "=" alone — expression is in remaining tokens
                            for (size_t i = expr_start + 1; i < tokens.size(); ++i) {
                                if (!expr_str.empty()) expr_str += ' ';
                                expr_str += tokens[i];
                            }
                        }
                    } else if (expr_start < tokens.size()) {
                        // PSpice: VALUE {expr} — no equals sign
                        for (size_t i = expr_start; i < tokens.size(); ++i) {
                            if (!expr_str.empty()) expr_str += ' ';
                            expr_str += tokens[i];
                        }
                    } else {
                        card_error("Line %d: G element VALUE form requires VALUE={expr}", line.line_number);
                        continue;
                    }
                }
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.front())))
                    expr_str.erase(0, 1);
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.back())))
                    expr_str.pop_back();
                strip_enclosing_braces(expr_str);
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.front())))
                    expr_str.erase(0, 1);
                while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.back())))
                    expr_str.pop_back();

                if (expr_str.empty()) {
                    card_error("Line %d: G element VALUE form has empty expression", line.line_number);
                    continue;
                }

                expr_str = expand_funcs(expr_str, func_defs);
                expr_str = subst_params_outside_probes(expr_str, state.params);

                asrc::CompiledExpression compiled;
                try {
                    compiled = asrc::CompiledExpression::compile(expr_str, state.ps_mode);
                } catch (const ParseError& e) {
                    card_error("Line %d: G element VALUE expression error: %s", line.line_number, e.what());
                    continue;
                }

                // The rewritten linear G source names its internal control
                // node before the following behavioral expression is parsed.
                const int32_t expr_node = node_raw(name + "_int1");
                ckt.mark_internal_node(expr_node);

                const auto& refs = compiled.var_refs();
                int nv = compiled.num_vars();
                std::vector<int32_t> g_node_indices(nv, -1);
                std::vector<int32_t> g_node_indices2(nv, -1);
                std::vector<std::string> g_vsrc_names(nv);

                for (int i = 0; i < nv; ++i) {
                    const auto& ref = refs[i];
                    if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                        ref.name1 == "__time__") {
                        g_node_indices[i] = -2;
                        continue;
                    }
                    if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                        ref.name1 == "__temper__") {
                        g_node_indices[i] = -2;
                        continue;
                    }
                    if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                        ref.name1 == "__hertz__") {
                        g_node_indices[i] = -2;
                        continue;
                    }
                    switch (ref.kind) {
                    case asrc::VarKind::NODE_VOLTAGE: {
                        std::string lname = ref.name1;
                        if (lname == "0") {
                            g_node_indices[i] = GROUND_INTERNAL;
                        } else {
                            g_node_indices[i] = node_raw(lname);
                        }
                        break;
                    }
                    case asrc::VarKind::DIFF_VOLTAGE: {
                        std::string ln1 = ref.name1;
                        std::string ln2 = ref.name2;
                        g_node_indices[i]  = (ln1 == "0")
                                             ? GROUND_INTERNAL : node_raw(ln1);
                        g_node_indices2[i] = (ln2 == "0")
                                             ? GROUND_INTERNAL : node_raw(ln2);
                        break;
                    }
                    case asrc::VarKind::BRANCH_CURRENT:
                        g_vsrc_names[i] = ref.name1;
                        break;
                    }
                }

                // Match ngspice's PSpice G VALUE/CUR lowering: a unity-gain
                // linear G source reads an internal voltage-mode B source.
                // As with E VALUE above, retaining this topology is important
                // for the reference simulator's nonlinear pivot trajectory.
                ckt.add_device(std::make_unique<VCCS>(
                    name, np, nn, expr_node, GROUND_INTERNAL, 1.0));

                DeferredASRC bd;
                // ngspice 47 lowers the card before subcircuit expansion, so
                // the 'b' joins the local name: b.x1.be1 (inpcom.c).
                bd.name = name.substr(0, line.designator_pos) + "b" +
                          name.substr(line.designator_pos);
                if (line.designator_pos != 0)
                    state.hierarchical_designators[to_lower(bd.name)] = {line.designator_pos, line.name_groups};
                bd.np = expr_node;
                bd.nn = GROUND_INTERNAL;
                bd.mode = ASRCDevice::Mode::VOLTAGE;
                bd.expr = std::move(compiled);
                bd.node_indices = std::move(g_node_indices);
                bd.node_indices2 = std::move(g_node_indices2);
                bd.vsrc_names = std::move(g_vsrc_names);
                bd.line_number = line.line_number;
                bd.tc1 = 0.0;
                bd.tc2 = 0.0;
                bd.temp = -1.0;
                bd.dtemp = 0.0;
                deferred_asrcs.push_back(std::move(bd));

            } else {
                // Linear form. INP2E/INP2G read the control nodes with
                // INPgetNetTok, so "nc+ nc-", "(nc+,nc-)" and "(nc+ nc-)"
                // parse alike.
                int32_t ncp, ncn;
                double gm;
                size_t gm_idx;
                {
                    NodeAtomScanner csc(tokens, 3 - g_tok_offset, 0,
                                        NodeAtomScanner::Rule::NetTok);
                    std::string s_ncp, s_ncn;
                    if (!csc.next(s_ncp) || !csc.next(s_ncn)) {
                        card_error("Line %d: VCCS requires name, np, nn, nc+, nc-, gm", line.line_number);
                        continue;
                    }
                    ncp = node_raw(s_ncp);
                    ncn = node_raw(s_ncn);
                    gm_idx = csc.resume_token_index();
                }

                if (gm_idx >= tokens.size()) {
                    card_error("Line %d: VCCS requires gm value", line.line_number);
                    continue;
                }
                try {
                    gm = parse_spice_number(tokens[gm_idx]);
                } catch (...) {
                    card_error("Line %d: VCCS '%s' has invalid gm", line.line_number, name.c_str());
                    continue;
                }
                // An implicit coefficient list ("nc+ nc- c0 c1 ...") already
                // got "poly(1)" in poly_2g6_compat, so this card is linear.
                auto vccs = std::make_unique<VCCS>(name, np, nn, ncp, ncn, gm);
                for (size_t k = gm_idx + 1; k < tokens.size(); ++k) {
                    std::string tok = to_lower(tokens[k]);
                    if (tok.starts_with("m="))
                        vccs->set_multiplier(parse_spice_number(tok.substr(2)));
                }
                ckt.add_device(std::move(vccs));
            }

        } else if (elem_type == 'h') {
            // H name np nn [POLY(N) Vs1 ... coeffs | Vsense transresistance]
            if (tokens.size() < 5) {
                card_error("Line %d: CCVS requires name, np, nn, Vsense, transresistance", line.line_number);
                continue;
            }
            // Output nodes may be a parenthesized group "(n+,n-)" — flatten.
            std::vector<std::string> htoks_storage;
            const std::vector<std::string>* htoks = &tokens;
            if (tokens[1].size() > 1 && tokens[1][0] == '(') {
                NodeAtomScanner hsc(tokens, 1, 0, NodeAtomScanner::Rule::NetTok);
                std::string hnp, hnn;
                if (hsc.next(hnp) && hsc.next(hnn)) {
                    htoks_storage.push_back(tokens[0]);
                    htoks_storage.push_back(hnp);
                    htoks_storage.push_back(hnn);
                    for (size_t i = hsc.resume_token_index(); i < tokens.size(); ++i)
                        htoks_storage.push_back(tokens[i]);
                    htoks = &htoks_storage;
                }
            }
            const std::vector<std::string>& tokens = *htoks;
            std::string tok3h = to_lower(tokens[3]);
            if (tok3h.substr(0, 4) == "poly") {
                // POLY(N) form
                const PolyHeader ph =
                    parse_poly_header(tokens, tok3h, 0, 0);
                const int poly_dim = ph.dim;
                NodeAtomScanner vsc(tokens, ph.scan_tok, ph.scan_off);
                std::vector<std::string> vsense_names;
                vsense_names.reserve(poly_dim);
                for (int k = 0; k < poly_dim; ++k) {
                    std::string vs;
                    if (!vsc.next(vs)) {
                        card_error("Line %d: POLY CCVS: not enough sensing VSource names", line.line_number);
                        break;
                    }
                    vsense_names.push_back(vs);
                }
                size_t idx = vsc.resume_token_index();
                if ((int)vsense_names.size() < poly_dim) continue;
                std::vector<double> coeffs;
                check_poly_coefs_ngspice47(line, poly_dim, 'h');
                parse_poly_coeffs(tokens, idx, coeffs);
                DeferredPolyCCVS hpd;
                hpd.name = tokens[0];
                hpd.np = node_raw(tokens[1]);
                hpd.nn = node_raw(tokens[2]);
                hpd.vsense_names = std::move(vsense_names);
                hpd.coeffs = std::move(coeffs);
                hpd.line_number = line.line_number;
                hpd.setup_order = state.next_setup_model_order++;
                deferred_poly_ccvs.push_back(std::move(hpd));
            } else {
                // Linear form: H name np nn Vsense transresistance
                try {
                    DeferredCCVS hd;
                    hd.name        = tokens[0];
                    hd.np          = node_raw(tokens[1]);
                    hd.nn          = node_raw(tokens[2]);
                    hd.vsense_name = tokens[3];
                    hd.rm          = parse_spice_number(tokens[4]);
                    hd.line_number = line.line_number;
                    deferred_ccvs.push_back(std::move(hd));
                } catch (...) {
                    card_error("Line %d: CCVS '%s' has invalid transresistance", line.line_number, tokens[0].c_str());
                }
            }

        } else if (elem_type == 'f') {
            // F name np nn [POLY(N) Vs1 ... coeffs | Vsense gain]
            if (tokens.size() < 5) {
                card_error("Line %d: CCCS requires name, np, nn, Vsense, gain", line.line_number);
                continue;
            }
            // Output nodes may be a parenthesized group "(n+,n-)" (cadlab). When
            // so, build a flattened token list with the two output node atoms
            // spliced in as separate tokens so the by-position logic below works.
            std::vector<std::string> ftoks_storage;
            const std::vector<std::string>* ftoks = &tokens;
            if (tokens[1].size() > 1 && tokens[1][0] == '(') {
                NodeAtomScanner fsc(tokens, 1, 0, NodeAtomScanner::Rule::NetTok);
                std::string fnp, fnn;
                if (fsc.next(fnp) && fsc.next(fnn)) {
                    ftoks_storage.push_back(tokens[0]);
                    ftoks_storage.push_back(fnp);
                    ftoks_storage.push_back(fnn);
                    for (size_t i = fsc.resume_token_index(); i < tokens.size(); ++i)
                        ftoks_storage.push_back(tokens[i]);
                    ftoks = &ftoks_storage;
                }
            }
            const std::vector<std::string>& tokens = *ftoks;
            std::string tok3f = to_lower(tokens[3]);
            if (tok3f.substr(0, 4) == "poly") {
                // POLY(N) form
                const PolyHeader ph =
                    parse_poly_header(tokens, tok3f, 0, 0);
                const int poly_dim = ph.dim;
                NodeAtomScanner vsc(tokens, ph.scan_tok, ph.scan_off);
                std::vector<std::string> vsense_names;
                vsense_names.reserve(poly_dim);
                for (int k = 0; k < poly_dim; ++k) {
                    std::string vs;
                    if (!vsc.next(vs)) {
                        card_error("Line %d: POLY CCCS: not enough sensing VSource names", line.line_number);
                        break;
                    }
                    vsense_names.push_back(vs);
                }
                size_t idx = vsc.resume_token_index();
                if ((int)vsense_names.size() < poly_dim) continue;
                std::vector<double> coeffs;
                check_poly_coefs_ngspice47(line, poly_dim, 'f');
                parse_poly_coeffs(tokens, idx, coeffs);
                DeferredPolyCCCS fpd;
                fpd.name = tokens[0];
                fpd.np = node_raw(tokens[1]);
                fpd.nn = node_raw(tokens[2]);
                fpd.vsense_names = std::move(vsense_names);
                fpd.coeffs = std::move(coeffs);
                fpd.line_number = line.line_number;
                fpd.setup_order = state.next_setup_model_order++;
                deferred_poly_cccs.push_back(std::move(fpd));
            } else {
                // Linear form: F name np nn Vsense gain
                try {
                    DeferredCCCS fd;
                    fd.name        = tokens[0];
                    fd.np          = node_raw(tokens[1]);
                    fd.nn          = node_raw(tokens[2]);
                    fd.vsense_name = tokens[3];
                    fd.gain        = parse_spice_number(tokens[4]);
                    fd.line_number = line.line_number;
                    for (size_t k = 5; k < tokens.size(); ++k) {
                        std::string tok = to_lower(tokens[k]);
                        if (tok.starts_with("m="))
                            fd.m = parse_spice_number(tok.substr(2));
                    }
                    deferred_cccs.push_back(std::move(fd));
                } catch (...) {
                    card_error("Line %d: CCCS '%s' has invalid gain", line.line_number, tokens[0].c_str());
                }
            }

        } else if (elem_type == 'k') {
            // K name L1 L2 [L3 ...] coupling_coefficient
            if (tokens.size() < 4) {
                card_error("Line %d: K element requires name, L1, L2, coupling_coefficient", line.line_number);
                continue;
            }
            // Last token is the coupling coefficient; everything between
            // tokens[1] and the last token are inductor names.
            double coupling = 0.0;
            try {
                coupling = parse_spice_number(tokens.back());
            } catch (...) {
                card_error("Line %d: K element '%s' has invalid coupling coefficient '%s'",
                        line.line_number, tokens[0].c_str(), tokens.back().c_str());
                continue;
            }
            std::vector<std::string> ind_names;
            for (size_t k = 1; k + 1 < tokens.size(); ++k) {
                ind_names.push_back(tokens[k]);
            }
            // Generate pairwise coupling entries
            for (size_t a = 0; a < ind_names.size(); ++a) {
                for (size_t b = a + 1; b < ind_names.size(); ++b) {
                    DeferredCoupledInductor kd;
                    kd.name = tokens[0];
                    kd.l1_name = ind_names[a];
                    kd.l2_name = ind_names[b];
                    kd.coupling = coupling;
                    kd.line_number = line.line_number;
                    kd.library_text = unused_library_card(line);
                    deferred_coupled_inductors.push_back(std::move(kd));
                }
            }

        } else if (elem_type == 't') {
            // T name p1+ p1- p2+ p2- Z0=val TD=val
            if (tokens.size() < 6) {
                card_error("Line %d: T element requires name, p1+, p1-, p2+, p2-, Z0=... TD=...", line.line_number);
                continue;
            }
            std::string tname = tokens[0];
            int32_t tp1p = node_raw(tokens[1]);
            int32_t tp1n = node_raw(tokens[2]);
            int32_t tp2p = node_raw(tokens[3]);
            int32_t tp2n = node_raw(tokens[4]);

            // ngspice 47 INP2T reads the keywords through INPdevParse and the
            // TRApTable (tra.c); TRAparam (traparam.c) stores each value with
            // its Given flag, in card order.
            double tz0 = 0.0, ttd = 0.0, tf = 0.0, tnl = 0.0;
            bool z0_given = false, td_given = false, f_given = false, nl_given = false;
            double ic_v1 = 0, ic_i1 = 0, ic_v2 = 0, ic_i2 = 0;
            double trel = 1.0, tabs = 1.0;
            static constexpr const char* kKeys[] = {
                "z0", "zo", "f", "td", "nl", "v1", "v2", "i1", "i2", "rel", "abs", "ic"};
            const auto is_key = [](const std::string& k) {
                return std::find_if(std::begin(kKeys), std::end(kKeys),
                    [&](const char* kw) { return k == kw; }) != std::end(kKeys);
            };
            size_t first = 5;
            // INPdevParse reads an optional leading number, which INP2T ignores.
            if (first < tokens.size() && tokens[first].find('=') == std::string::npos) {
                try { parse_spice_number(tokens[first]); ++first; } catch (...) {}
            }
            for (size_t i = first; i < tokens.size(); ++i) {
                const auto eq = tokens[i].find('=');
                if (eq == 0) continue;
                std::string key, val_str;
                if (eq != std::string::npos) {
                    key = to_lower(tokens[i].substr(0, eq));
                    val_str = tokens[i].substr(eq + 1);
                } else {
                    // A keyword and its value as separate tokens.
                    key = to_lower(tokens[i]);
                    if (is_key(key) && i + 1 < tokens.size()) val_str = tokens[++i];
                }
                if (key == "ic") {
                    // IF_REALVEC; TRAparam takes one to four values.
                    std::vector<double> ic_vals;
                    std::stringstream ss(val_str);
                    std::string tok;
                    while (std::getline(ss, tok, ',')) {
                        if (tok.empty()) continue;
                        ic_vals.push_back(parse_spice_number(tok));
                    }
                    if (ic_vals.empty() || ic_vals.size() > 4)
                        card_error("Line %d: %s: no such parameter on this device or "
                                   "parameter is missing", line.line_number, tname.c_str());
                    if (ic_vals.size() >= 4) ic_i2 = ic_vals[3];
                    if (ic_vals.size() >= 3) ic_v2 = ic_vals[2];
                    if (ic_vals.size() >= 2) ic_i1 = ic_vals[1];
                    ic_v1 = ic_vals[0];
                    continue;
                }
                if (!is_key(key)) {
                    // Output-only entries of TRApTable reach TRAparam's default.
                    if (key == "pos_node1" || key == "neg_node1" || key == "pos_node2" ||
                        key == "neg_node2" || key == "delays")
                        card_error("Line %d: %s: no such parameter on this device or "
                                   "parameter is missing", line.line_number, tname.c_str());
                    card_error("Line %d: %s: unknown parameter (%s)", line.line_number,
                               tname.c_str(), inp_get_tok_word(key).c_str());
                }
                double val;
                try {
                    val = parse_spice_number(val_str);
                } catch (...) {
                    try {
                        val = eval_expression(val_str, state.params);
                    } catch (...) {
                        card_error("Line %d: T element '%s' cannot evaluate '%s=%s'",
                                line.line_number, tname.c_str(), key.c_str(), val_str.c_str());
                    }
                }
                if      (key == "z0" || key == "zo") { tz0 = val; z0_given = true; }
                else if (key == "td") { ttd = val; td_given = true; }
                else if (key == "f")  { tf  = val; f_given = true; }
                else if (key == "nl") { tnl = val; nl_given = true; }
                else if (key == "v1") { ic_v1 = val; }
                else if (key == "i1") { ic_i1 = val; }
                else if (key == "v2") { ic_v2 = val; }
                else if (key == "i2") { ic_i2 = val; }
                else if (key == "rel") { trel = val; }
                else if (key == "abs") { tabs = val; }
            }
            // trasetup.c: "transmission line z0 must be given" (E_BADPARM).
            // Z0 has no sign check; tratemp.c takes TRAconduct = 1/Z0.
            if (!z0_given) {
                card_error("Line %d: %s: transmission line z0 must be given",
                           line.line_number, tname.c_str());
            }
            // trasetup.c defaults NL to 0.25 and F to 1e9; tratemp.c sets
            // TD = NL / F when TD is not given. A given TD is used as is.
            if (!nl_given) tnl = 0.25;
            if (!f_given) tf = 1e9;
            if (!td_given) ttd = tnl / tf;
            auto tl = std::make_unique<TransmissionLine>(tname, tp1p, tp1n, tp2p, tp2n, tz0, ttd);
            tl->set_ic(ic_v1, ic_i1, ic_v2, ic_i2);
            tl->set_reltol(trel);
            tl->set_abstol(tabs);
            ckt.add_device(std::move(tl));

        } else if (elem_type == 'o') {
            // O name p1+ p1- p2+ p2- modelname [IC=v1,i1,v2,i2]
            if (tokens.size() < 6) {
                card_error("Line %d: O element requires name, p1+, p1-, p2+, p2-, modelname", line.line_number);
                continue;
            }
            DeferredLTRA ol;
            ol.name       = tokens[0];
            ol.p1p        = node_raw(tokens[1]);
            ol.p1n        = node_raw(tokens[2]);
            ol.p2p        = node_raw(tokens[3]);
            ol.p2n        = node_raw(tokens[4]);
            ol.model_name = tokens[5];
            ol.line_number = line.line_number;

            // Parse optional parameters after modelname (IC=v1,i1,v2,i2 or V1= I1= V2= I2=)
            for (size_t ti = 6; ti < tokens.size(); ++ti) {
                std::string tok_lower = to_lower(tokens[ti]);
                if (tok_lower.substr(0, 3) == "ic=") {
                    // IC=v1[,i1[,v2[,i2]]]
                    std::string ic_str = tokens[ti].substr(3);
                    std::vector<double> ic_vals;
                    std::istringstream iss(ic_str);
                    std::string val_str;
                    while (std::getline(iss, val_str, ',')) {
                        if (!val_str.empty()) {
                            try { ic_vals.push_back(parse_spice_number(val_str)); }
                            catch (...) { break; }
                        }
                    }
                    if (ic_vals.size() >= 1) { ol.ic_v1 = ic_vals[0]; ol.ic_v1_given = true; }
                    if (ic_vals.size() >= 2) { ol.ic_i1 = ic_vals[1]; ol.ic_i1_given = true; }
                    if (ic_vals.size() >= 3) { ol.ic_v2 = ic_vals[2]; ol.ic_v2_given = true; }
                    if (ic_vals.size() >= 4) { ol.ic_i2 = ic_vals[3]; ol.ic_i2_given = true; }
                } else if (tok_lower.substr(0, 3) == "v1=") {
                    try { ol.ic_v1 = parse_spice_number(tokens[ti].substr(3)); ol.ic_v1_given = true; }
                    catch (...) {}
                } else if (tok_lower.substr(0, 3) == "i1=") {
                    try { ol.ic_i1 = parse_spice_number(tokens[ti].substr(3)); ol.ic_i1_given = true; }
                    catch (...) {}
                } else if (tok_lower.substr(0, 3) == "v2=") {
                    try { ol.ic_v2 = parse_spice_number(tokens[ti].substr(3)); ol.ic_v2_given = true; }
                    catch (...) {}
                } else if (tok_lower.substr(0, 3) == "i2=") {
                    try { ol.ic_i2 = parse_spice_number(tokens[ti].substr(3)); ol.ic_i2_given = true; }
                    catch (...) {}
                }
            }
            ol.library_text = unused_library_card(line);
            deferred_ltras.push_back(std::move(ol));

        } else if (elem_type == 's') {
            // S name n+ n- nc+ nc- modelname
            // Node lists may use ngspice gettok_node forms: bare "n+ n-",
            // comma/paren pairs "(n+,n-)", space-in-parens "(n+ n-)", or two
            // separate parenthesized groups "(n+,n-) (nc+,nc-)" (cadlab VSWITCH).
            // Minimum valid paren form is "name (n+,n-) (nc+,nc-) model" = 4
            // tokens; the NodeAtomScanner below extracts the four node atoms and
            // errors out itself if it cannot, so this guard only rejects
            // hopelessly short lines. (The W element below uses the same logic.)
            if (tokens.size() < 4) {
                card_error("Line %d: S element requires name, n+, n-, nc+, nc-, modelname", line.line_number);
                continue;
            }
            NodeAtomScanner s_scan(tokens, 1, 0, NodeAtomScanner::Rule::NetTok);
            std::string s_np, s_nn, s_ncp, s_ncn;
            if (!s_scan.next(s_np) || !s_scan.next(s_nn) ||
                !s_scan.next(s_ncp) || !s_scan.next(s_ncn)) {
                card_error("Line %d: S element requires name, n+, n-, nc+, nc-, modelname", line.line_number);
                continue;
            }
            size_t s_model_idx = s_scan.resume_token_index();
            if (s_model_idx >= tokens.size()) {
                card_error("Line %d: S element requires a model name", line.line_number);
                continue;
            }
            DeferredVSwitch sd;
            sd.name       = tokens[0];
            sd.np         = node_raw(s_np);
            sd.nn         = node_raw(s_nn);
            sd.ncp        = node_raw(s_ncp);
            sd.ncn        = node_raw(s_ncn);
            sd.model_name = tokens[s_model_idx];
            // SWpTable flags ON and OFF (sw/sw.c); the last one wins
            // (swparam.c sets or clears SWzero_stateGiven).
            for (size_t k = s_model_idx + 1; k < tokens.size(); ++k) {
                const std::string flag = to_lower(tokens[k]);
                if (flag == "on") sd.initial_on = true;
                else if (flag == "off") sd.initial_on = false;
            }
            sd.line_number = line.line_number;
            sd.library_text = unused_library_card(line);
            deferred_vswitches.push_back(std::move(sd));

        } else if (elem_type == 'w') {
            // W name n+ n- Vsense modelname
            // ngspice 47 INP2W reads both nodes and the controlling source
            // with INPgetNetTok, which skips '(', ')' and ',' as separators,
            // so "(n+,n-) (Vsense)" is the same card as "n+ n- Vsense".
            NodeAtomScanner w_scan(tokens, 1, 0, NodeAtomScanner::Rule::NetTok);
            std::string w_np, w_nn, w_vsense;
            if (!w_scan.next(w_np) || !w_scan.next(w_nn) || !w_scan.next(w_vsense) ||
                w_scan.resume_token_index() >= tokens.size()) {
                card_error("Line %d: W element requires name, n+, n-, Vsense, modelname", line.line_number);
                continue;
            }
            DeferredCSwitch wd;
            wd.name        = tokens[0];
            wd.np          = node_raw(w_np);
            wd.nn          = node_raw(w_nn);
            wd.vsense_name = w_vsense;
            wd.model_name  = tokens[w_scan.resume_token_index()];
            // CSWpTable flags ON and OFF (csw/csw.c), as for S.
            for (size_t k = w_scan.resume_token_index() + 1; k < tokens.size(); ++k) {
                const std::string flag = to_lower(tokens[k]);
                if (flag == "on") wd.initial_on = true;
                else if (flag == "off") wd.initial_on = false;
            }
            wd.line_number = line.line_number;
            wd.library_text = unused_library_card(line);
            deferred_cswitches.push_back(std::move(wd));

        } else if (elem_type == 'b') {
            // B name np nn V={expression} or I={expression} [tc1=val] [tc2=val] [temp=val] [dtemp=val]
            // Syntax: Bname node+ node- V={expr} | I={expr}
            if (tokens.size() < 4) {
                card_error("Line %d: B element requires name, np, nn, V={expr} or I={expr}", line.line_number);
                continue;
            }
            std::string name = tokens[0];
            int32_t np = node_raw(tokens[1]);
            int32_t nn = node_raw(tokens[2]);

            // ngspice 47 reads the card in three steps. inp_remove_ws
            // (inpcom.c) drops the white space around '='. The expression
            // after the first '=' ends where inp_modify_exp (inpcom.c) or
            // PTlex (inpptree.c) meets an instance parameter: one of tc1,
            // tc2, reciproctc, m, reciprocm, temp or dtemp followed by '='.
            // INPdevParse (inpdpar.c) then reads the rest as ASRCpTable
            // (asrc.c) name/value pairs; a later v= or i= replaces the
            // expression.
            std::string rest;
            for (size_t i = 3; i < tokens.size(); ++i) {
                if (!rest.empty()) rest += ' ';
                rest += tokens[i];
            }
            {
                std::string packed;
                for (size_t i = 0; i < rest.size(); ++i) {
                    const char c = rest[i];
                    if (std::isspace(static_cast<unsigned char>(c))) {
                        size_t j = i;
                        while (j < rest.size() &&
                               std::isspace(static_cast<unsigned char>(rest[j]))) ++j;
                        if (j < rest.size() && rest[j] != '=' &&
                            !(!packed.empty() && packed.back() == '='))
                            packed += ' ';
                        i = j - 1;
                        continue;
                    }
                    packed += c;
                }
                rest = std::move(packed);
            }
            auto is_ident_char = [](char c) {
                return std::isalnum(static_cast<unsigned char>(c)) || c == '!' ||
                       c == '#' || c == '$' || c == '%' || c == '_' || c == '[' ||
                       c == ']';
            };
            // Index in rest where the expression starting at `from` ends.
            auto expression_end = [&](size_t from) {
                size_t i = from;
                while (i < rest.size()) {
                    const char c = static_cast<char>(
                        std::tolower(static_cast<unsigned char>(rest[i])));
                    if ((c == 'v' || c == 'i') && i + 1 < rest.size() && rest[i + 1] == '(') {
                        const size_t close = rest.find(')', i);
                        i = (close == std::string::npos) ? rest.size() : close + 1;
                    } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                        size_t j = i;
                        while (j < rest.size() && is_ident_char(rest[j])) ++j;
                        if (j < rest.size() && rest[j] == '=') {
                            const std::string word = to_lower(rest.substr(i, j - i));
                            if (word == "tc1" || word == "tc2" || word == "reciproctc" ||
                                word == "m" || word == "reciprocm" || word == "temp" ||
                                word == "dtemp")
                                return i;
                        }
                        i = j;
                    } else if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
                        // A number and its unit or exponent, as INPevaluate reads it.
                        size_t j = i;
                        while (j < rest.size()) {
                            const char d = rest[j];
                            if (std::isalnum(static_cast<unsigned char>(d)) || d == '.') {
                                ++j;
                            } else if ((d == '+' || d == '-') &&
                                       (rest[j - 1] == 'e' || rest[j - 1] == 'E') &&
                                       std::isdigit(static_cast<unsigned char>(rest[j - 2]))) {
                                ++j;
                            } else {
                                break;
                            }
                        }
                        i = j;
                    } else {
                        ++i;
                    }
                }
                return rest.size();
            };
            auto trim = [](std::string text) {
                const size_t b = text.find_first_not_of(" \t");
                if (b == std::string::npos) return std::string();
                const size_t e = text.find_last_not_of(" \t");
                return text.substr(b, e - b + 1);
            };

            // Determine mode (V= or I=) and extract expression
            ASRCDevice::Mode mode;
            std::string expr_str;
            size_t eq = rest.find('=');
            const std::string lead =
                (eq == std::string::npos) ? std::string() : to_lower(trim(rest.substr(0, eq)));
            if (lead != "v" && lead != "i") {
                card_error("Line %d: B element requires V={expr} or I={expr}, got '%s'", line.line_number, rest.c_str());
                continue;
            }
            mode = (lead == "v") ? ASRCDevice::Mode::VOLTAGE : ASRCDevice::Mode::CURRENT;
            size_t pos = expression_end(eq + 1);
            expr_str = rest.substr(eq + 1, pos - (eq + 1));

            // INPdevParse: ASRCpTable parameters after the expression.
            double b_tc1 = 0.0, b_tc2 = 0.0, b_temp = -1.0, b_dtemp = 0.0, b_m = 1.0;
            int b_reciproctc = 0, b_reciprocm = 0;
            bool b_temp_given = false;
            bool b_param_ok = true;
            auto is_separator = [](char c) {
                return c == ' ' || c == '\t' || c == '\r' || c == '=' || c == '(' ||
                       c == ')' || c == ',';
            };
            while (pos < rest.size()) {
                while (pos < rest.size() && is_separator(rest[pos])) ++pos;
                if (pos >= rest.size()) break;
                size_t name_end = pos;
                while (name_end < rest.size() && !is_separator(rest[name_end])) ++name_end;
                const std::string key = to_lower(rest.substr(pos, name_end - pos));
                pos = name_end;
                while (pos < rest.size() && is_separator(rest[pos]) && rest[pos] != '(' &&
                       rest[pos] != ')')
                    ++pos;
                if (key == "v" || key == "i") {
                    mode = (key == "v") ? ASRCDevice::Mode::VOLTAGE
                                        : ASRCDevice::Mode::CURRENT;
                    const size_t e = expression_end(pos);
                    expr_str = rest.substr(pos, e - pos);
                    pos = e;
                    continue;
                }
                const bool known = key == "temp" || key == "dtemp" || key == "tc1" ||
                    key == "tc2" || key == "reciproctc" || key == "m" || key == "reciprocm";
                if (!known) {
                    card_error("Line %d: %s: unknown parameter (%s)", line.line_number,
                               name.c_str(), key.c_str());
                    b_param_ok = false;
                    break;
                }
                // INPevaluate: a value that is not a number reads as 0 and
                // is left for the next name.
                double value = 0.0;
                size_t value_end = pos;
                if (pos < rest.size() && rest[pos] == '{') {
                    int depth = 0;
                    while (value_end < rest.size()) {
                        if (rest[value_end] == '{') ++depth;
                        else if (rest[value_end] == '}' && --depth == 0) { ++value_end; break; }
                        ++value_end;
                    }
                    value = parse_value(rest.substr(pos, value_end - pos));
                    pos = value_end;
                } else {
                    while (value_end < rest.size() && !is_separator(rest[value_end]))
                        ++value_end;
                    const std::string text = rest.substr(pos, value_end - pos);
                    const size_t digit = (!text.empty() && (text[0] == '+' || text[0] == '-')) ? 1 : 0;
                    if (digit < text.size() &&
                        (std::isdigit(static_cast<unsigned char>(text[digit])) ||
                         text[digit] == '.')) {
                        value = parse_spice_number(text);
                        pos = value_end;
                    }
                }
                if (key == "temp") {
                    b_temp = value + 273.15;
                    b_temp_given = true;
                } else if (key == "dtemp") {
                    b_dtemp = value;
                } else if (key == "tc1") {
                    b_tc1 = value;
                } else if (key == "tc2") {
                    b_tc2 = value;
                } else if (key == "m") {
                    b_m = value;
                } else if (key == "reciproctc") {
                    b_reciproctc = static_cast<int>(std::floor(0.5 + value));
                } else {
                    b_reciprocm = static_cast<int>(std::floor(0.5 + value));
                }
            }
            if (!b_param_ok) continue;
            expr_str = trim(expr_str);
            if (mode == ASRCDevice::Mode::VOLTAGE && np == nn)
                card_error("Line %d: instance %s is a shorted ASRC", line.line_number,
                           to_lower(name).c_str());

            // Strip optional surrounding braces from expression
            while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.front())))
                expr_str.erase(0, 1);
            while (!expr_str.empty() && std::isspace(static_cast<unsigned char>(expr_str.back())))
                expr_str.pop_back();

            // Expand .func calls in the joined expression string
            // (token-level expansion may miss multi-token func calls like myfunc(V(in1), V(in2)))
            expr_str = expand_funcs(expr_str, func_defs);
            // ngspice 47 inp_bsource_compat (inpcom.c:7401) gives numparam
            // every identifier of the expression that is not a function name
            // or inside a v(...)/i(...) probe (inp_modify_exp), so a .param of
            // the card's scope is substituted. Subcircuit expansion has done
            // this for subcircuit bodies; a top-level card takes the
            // top-level parameters here.
            expr_str = subst_params_outside_probes(expr_str, state.params);

            // Compile the expression
            asrc::CompiledExpression compiled;
            try {
                compiled = asrc::CompiledExpression::compile(expr_str, state.ps_mode);
            } catch (const ParseError& e) {
                card_error("Line %d: B element expression error: %s", line.line_number, e.what());
                continue;
            }

            // Resolve variable references: V() refs use node_raw(), I() refs deferred
            const auto& refs = compiled.var_refs();
            int nv = compiled.num_vars();
            std::vector<int32_t> node_indices(nv, -1);
            std::vector<int32_t> node_indices2(nv, -1);
            std::vector<std::string> vsrc_names(nv);

            for (int i = 0; i < nv; ++i) {
                const auto& ref = refs[i];
                if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                    ref.name1 == "__time__") {
                    node_indices[i] = -2;  // TIME sentinel
                    continue;
                }
                if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                    ref.name1 == "__temper__") {
                    node_indices[i] = -2;  // TEMPER sentinel
                    continue;
                }
                if (ref.kind == asrc::VarKind::NODE_VOLTAGE &&
                    ref.name1 == "__hertz__") {
                    node_indices[i] = -2;  // HERTZ sentinel
                    continue;
                }

                switch (ref.kind) {
                case asrc::VarKind::NODE_VOLTAGE: {
                    std::string lname = ref.name1;
                    if (lname == "0") {
                        node_indices[i] = GROUND_INTERNAL;
                    } else {
                        node_indices[i] = node_raw(lname);
                    }
                    break;
                }
                case asrc::VarKind::DIFF_VOLTAGE: {
                    std::string ln1 = ref.name1;
                    std::string ln2 = ref.name2;
                    node_indices[i]  = (ln1 == "0")
                                       ? GROUND_INTERNAL : node_raw(ln1);
                    node_indices2[i] = (ln2 == "0")
                                       ? GROUND_INTERNAL : node_raw(ln2);
                    break;
                }
                case asrc::VarKind::BRANCH_CURRENT:
                    vsrc_names[i] = ref.name1;  // resolved in deferred pass
                    break;
                }
            }

            DeferredASRC bd;
            bd.name = name;
            bd.np = np;
            bd.nn = nn;
            bd.mode = mode;
            bd.expr = std::move(compiled);
            bd.node_indices = std::move(node_indices);
            bd.node_indices2 = std::move(node_indices2);
            bd.vsrc_names = std::move(vsrc_names);
            bd.line_number = line.line_number;
            bd.tc1 = b_tc1;
            bd.tc2 = b_tc2;
            bd.temp = b_temp;
            bd.temp_given = b_temp_given;
            bd.dtemp = b_dtemp;
            bd.m = b_m;
            bd.reciproctc = b_reciproctc;
            bd.reciprocm = b_reciprocm;
            deferred_asrcs.push_back(std::move(bd));

        }
        // Ignore unknown lines
    } catch (const UnsupportedInputError&) {
        throw;
    } catch (const ParseError& e) {
        if (!unused_library_card(line) || line.tokens.empty() || line.tokens[0][0] == '.' ||
            !restore_card_checkpoint(state, checkpoint))
            throw;
        if (!card_instance_name.empty()) instance_names.erase(card_instance_name);
        warn_unused_library_card(e.what());
    }
}

// The token readers of ngspice 47 spicelib/parser/inpgtok.c over card text,
// for INPpas3. `p` moves past the token and, as gobble does, past the white
// space (and with `gobble` the '=' and ',') after it.
namespace inp_tok {

bool sep_skip(char c) {
    return c == ' ' || c == '\t' || c == '=' || c == '(' || c == ')' || c == ',';
}

// INPgetTok (inpgtok.c:27-133) and INPgetUTok (inpgtok.c:241-345) share
// the number-aware body; INPgetTok also stops at '\r'. (INPgetUTok reads a
// quoted token; the quotes of a card are braces by now, inp_change_quotes.)
std::string number_aware(const std::string& s, std::size_t& p, bool gobble, bool utok) {
    while (p < s.size() && (sep_skip(s[p]) || (!utok && s[p] == '\r'))) ++p;
    const std::size_t b = p;
    int signstate = 0;
    std::size_t e = b;
    for (; e < s.size(); ++e) {
        const char c = s[e];
        if (c == ' ' || c == '\t' || c == '=' || c == '(' || c == ')' || c == ',') break;
        if (!utok && c == '\r') break;
        if (c == '+' || c == '-') {
            if (signstate == 1 || signstate == 3) break;
            ++signstate;
            continue;
        }
        if (c == '*' || c == '/' || c == '^') break;
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
            signstate = signstate > 1 ? 3 : 1;
        else if (std::tolower(static_cast<unsigned char>(c)) == 'e' && signstate == 1)
            signstate = 2;
        else
            signstate = 3;
    }
    if (e == b && b < s.size()) ++e;  // "Weird items, 1 char"
    std::string token = s.substr(b, e - b);
    p = e;
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || (!utok && s[p] == '\r') ||
                            (gobble && (s[p] == '=' || s[p] == ','))))
        ++p;
    return token;
}

std::string get_tok(const std::string& s, std::size_t& p, bool gobble) {
    return number_aware(s, p, gobble, false);
}

// INPgetNetTok (inpgtok.c:150-232).
std::string get_net_tok(const std::string& s, std::size_t& p, bool gobble) {
    while (p < s.size() && sep_skip(s[p])) ++p;
    const std::size_t b = p;
    std::size_t e = b;
    while (e < s.size() && s[e] != ' ' && s[e] != '\t' && s[e] != '\r' && s[e] != '=' &&
           s[e] != ',' && s[e] != ')')
        ++e;
    if (e == b && e < s.size()) ++e;
    std::string token = s.substr(b, e - b);
    p = e;
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' ||
                            (gobble && (s[p] == '=' || s[p] == ','))))
        ++p;
    return token;
}

// misc/string.c nexttok: the start of the next white-space token, where a
// ',' outside parentheses also ends a token; npos past the end.
std::size_t next_tok(const std::string& s, std::size_t p) {
    while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
    if (p >= s.size()) return std::string::npos;
    int paren = 0;
    for (; p < s.size() && !std::isspace(static_cast<unsigned char>(s[p])); ++p) {
        if (s[p] == '(') ++paren;
        else if (s[p] == ')') --paren;
        else if (s[p] == ',' && paren < 1) break;
    }
    while (p < s.size() && (std::isspace(static_cast<unsigned char>(s[p])) || s[p] == ','))
        ++p;
    return p;
}

} // namespace inp_tok

// INPevaluate(&line, &error, 1) (spicelib/parser/inpeval.c): the number of
// the next INPgetUTok token. numparam has replaced a {...} value by its
// number before INPpas3 runs, so a {...} value is evaluated here. 47 does not
// check the error of the call: a value that is not a number is 0, and the
// item after it starts at that token (".ic v(a)=foo" is then a syntax error).
static double evaluate_node_parm_value(const std::string& text,
                                       std::size_t& p,
                                       const std::unordered_map<std::string, double>& params) {
    std::size_t q = p;
    while (q < text.size() && inp_tok::sep_skip(text[q])) ++q;
    if (q < text.size() && text[q] == '{') {
        std::size_t e = q;
        for (int depth = 0; e < text.size(); ++e) {
            if (text[e] == '{') ++depth;
            else if (text[e] == '}' && --depth == 0) break;
        }
        const std::string group = text.substr(q, std::min(e + 1, text.size()) - q);
        p = std::min(e + 1, text.size());
        while (p < text.size() && (text[p] == ' ' || text[p] == '\t')) ++p;
        return eval_expression(group, params);
    }
    // INPevaluate (inpeval.c) gives 0 for a token that is not a number and
    // backs out the read, so the next item starts at that token.
    const std::size_t start = p;
    const std::string token = inp_tok::number_aware(text, p, false, true);
    try {
        return parse_spice_number(token);
    } catch (const ParseError&) {
        p = start;
        return 0.0;
    }
}

// ngspice 47 INPpas3 (spicelib/parser/inppas3.c:47-165) reads the .nodeset
// and .ic cards after every device card. Each item is INPgetTok "v" (or, for
// .nodeset, "all"), the node by INPgetNetTok and the value by INPevaluate, so
// "v(a)=1", "v( a ) = 1" and "v(a) 1" are alike and "v(net_(x))" is the
// node net_(x. INPtermSearch only looks the node up: a node no card named
// gets a warning and the rest of its white-space token is skipped; no node
// is created. ".nodeset all=val" sets every voltage node named so far and
// ends the card. Any other item is a syntax error, which stops the run.
static void apply_node_parm_cards(ParseState& state) {
    auto& ckt = state.ckt;
    for (const auto& line : state.node_parm_cards) {
        const bool nodeset = to_lower(line.tokens[0]) == ".nodeset";
        std::string text;
        for (const auto& t : line.tokens) text += (text.empty() ? "" : " ") + t;
        text = inp_fix_param_values_text(inp_remove_ws(text));
        std::size_t p = 0;
        inp_tok::get_tok(text, p, true);  // .ic / .nodeset
        auto& target = nodeset ? ckt.nodeset : ckt.ic;
        for (;;) {
            const std::string name = inp_tok::get_tok(text, p, true);
            if (name.empty()) break;
            if (nodeset && to_lower(name) == "all") {
                const double value = evaluate_node_parm_value(text, p, state.params);
                for (int32_t i = 0; i < ckt.num_nodes(); ++i)
                    if (ckt.is_voltage_variable(i)) target[NodeId{i}] = value;
                break;
            }
            if (name == "v" || name == "V") {
                const std::string node = inp_tok::get_net_tok(text, p, true);
                const bool ground = node == "0" || node == "gnd" || node == "GND";
                int32_t idx = -1;
                if (!ground) {
                    try {
                        idx = ckt.node_index(node);
                    } catch (const std::out_of_range&) {
                    }
                }
                if (!ground && idx < 0) {
                    std::fprintf(stderr,
                                 "Warning : %s on non-existent node - %s, ignored\n"
                                 "   Please check line %s\n\n",
                                 nodeset ? "Nodeset" : "IC", node.c_str(), text.c_str());
                    p = inp_tok::next_tok(text, p);
                    if (p == std::string::npos) break;
                    continue;
                }
                const double value = evaluate_node_parm_value(text, p, state.params);
                if (idx >= 0) target[NodeId{idx}] = value;
                continue;
            }
            throw ParseError("Line " + std::to_string(line.line_number) + ": '" + text +
                             "': Error: " + (nodeset ? ".nodeset" : ".ic") +
                             " syntax error");
        }
    }
}

// ---------------------------------------------------------------------------
// Pass 3: Resolve deferred elements
// ---------------------------------------------------------------------------
void NetlistParser::pass3_resolve_deferred(ParseState& state) {
    auto& ckt = state.ckt;
    auto& node_raw = state.node_raw;
    auto& models = state.models;
    auto& deferred_ccvs = state.deferred_ccvs;
    auto& deferred_cccs = state.deferred_cccs;
    auto& deferred_poly_ccvs = state.deferred_poly_ccvs;
    auto& deferred_poly_cccs = state.deferred_poly_cccs;
    auto& deferred_coupled_inductors = state.deferred_coupled_inductors;
    auto& deferred_vswitches = state.deferred_vswitches;
    auto& deferred_cswitches = state.deferred_cswitches;
    auto& deferred_ltras = state.deferred_ltras;
    auto& deferred_asrcs = state.deferred_asrcs;
    auto& parsed_elements = state.parsed_elements;

    // F, H, F POLY and H POLY controls. ngspice 47 resolves each control at
    // setup with CKTfndBranch (cccsset.c, ccvsset.c, mifsetup.c), after every
    // card is in the circuit, so a control may name a device on a later card.
    // The devices are added here, in card order, and bound at the end of this
    // pass once every branch provider exists (see bind_fh_controls below).
    struct PendingFhControl {
        Device* dev;
        std::vector<std::string> names;
        std::string element;
        int line_number;
    };
    std::vector<PendingFhControl> pending_fh_controls;

    for (const auto& hd : deferred_ccvs) {
        auto ccvs = std::make_unique<CCVS>(hd.name, hd.np, hd.nn, hd.rm);
        pending_fh_controls.push_back({ccvs.get(), {hd.vsense_name}, hd.name, hd.line_number});
        ckt.add_device(std::move(ccvs));
    }

    for (const auto& fd : deferred_cccs) {
        auto cccs = std::make_unique<CCCS>(fd.name, fd.np, fd.nn, fd.gain);
        if (fd.m != 1.0) cccs->set_multiplier(fd.m);
        pending_fh_controls.push_back({cccs.get(), {fd.vsense_name}, fd.name, fd.line_number});
        ckt.add_device(std::move(cccs));
    }

    for (const auto& hpd : deferred_poly_ccvs) {
        auto poly = std::make_unique<NonlinearCCVS>(
            hpd.name, hpd.np, hpd.nn,
            std::vector<const Device*>(hpd.vsense_names.size(), nullptr), hpd.coeffs);
        poly->set_ngspice_setup_order(hpd.setup_order, 0);
        pending_fh_controls.push_back({poly.get(), hpd.vsense_names, hpd.name, hpd.line_number});
        ckt.add_device(std::move(poly));
    }

    for (const auto& fpd : deferred_poly_cccs) {
        auto poly = std::make_unique<NonlinearCCCS>(
            fpd.name, fpd.np, fpd.nn,
            std::vector<const Device*>(fpd.vsense_names.size(), nullptr), fpd.coeffs);
        poly->set_ngspice_setup_order(fpd.setup_order, 0);
        pending_fh_controls.push_back({poly.get(), fpd.vsense_names, fpd.name, fpd.line_number});
        ckt.add_device(std::move(poly));
    }

    // Resolve semiconductor devices via DeviceRegistry element parsers
    {
        auto error_fn = [](const std::string& msg) {
            throw ParseError(msg);
        };
        auto& reg = DeviceRegistry::get_default();
        for (auto& [prefix, handler_entry] : reg.element_parsers()) {
            auto pe_it = parsed_elements.find(prefix);
            if (pe_it != parsed_elements.end() && !pe_it->second.empty()) {
                ParseContext resolve_ctx{ckt, node_raw, models, 0, error_fn};
                handler_entry.resolve(pe_it->second, models, ckt, resolve_ctx);
            }
        }
    }


    // Resolve deferred coupled inductors (K elements) — find inductor devices by name.
    // A top-level card of an included file that cannot be resolved here is
    // ignored as unused library text, as in pass 2. Its nodes stay as
    // unconnected nodes, which finalize() pins to 0 V.
    // Called from a catch handler: `throw;` rethrows the error being handled.
    auto tolerate = [](bool library_text, const ParseError& e) {
        if (!library_text || dynamic_cast<const UnsupportedInputError*>(&e)) throw;
        warn_unused_library_card(e.what());
    };
    for (const auto& kd : deferred_coupled_inductors) try {
        Inductor* l1 = nullptr;
        Inductor* l2 = nullptr;
        for (auto& dev : ckt.devices()) {
            if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
                if (to_lower(ind->name()) == to_lower(kd.l1_name)) {
                    l1 = ind;
                } else if (to_lower(ind->name()) == to_lower(kd.l2_name)) {
                    l2 = ind;
                }
            }
        }
        if (!l1) {
            card_error("Line %d: K element '%s' references unknown inductor '%s'",
                    kd.line_number, kd.name.c_str(), kd.l1_name.c_str());
            continue;
        }
        if (!l2) {
            card_error("Line %d: K element '%s' references unknown inductor '%s'",
                    kd.line_number, kd.name.c_str(), kd.l2_name.c_str());
            continue;
        }
        ckt.add_device(std::make_unique<CoupledInductor>(kd.name, l1, l2, kd.coupling));
    } catch (const ParseError& e) {
        tolerate(kd.library_text, e);
    }

    // Resolve deferred VSwitch (S elements)
    for (const auto& sd : deferred_vswitches) try {
        auto it = models.find(sd.model_name);
        if (it == models.end()) {
            auto it2 = models.find(to_lower(sd.model_name));
            if (it2 == models.end()) {
                throw ParseError("Line " + std::to_string(sd.line_number) +
                    ": S element references unknown model '" + sd.model_name + "'");
            }
            it = it2;
        }
        std::string model_type = to_lower(it->second.type);
        if (model_type != "sw") {
            card_error("Line %d: S element references non-SW model '%s'",
                    sd.line_number, sd.model_name.c_str());
            continue;
        }
        SwitchModel sm = to_switch_model(it->second);
        auto vswitch = std::make_unique<VSwitch>(sd.name, sd.np, sd.nn, sd.ncp, sd.ncn, sm,
                                                 sd.initial_on);
        // Every .options card has been read in pass 2, so this is the
        // CKTgmin that SWsetup sees.
        vswitch->set_default_off_conductance(ckt.options.gmin);
        vswitch->set_temperature_model(
            temperature_model(state, "sw", &it->second, &to_switch_model));
        set_model_setup_order(state, *vswitch, "s:" + to_lower(it->second.name));
        ckt.add_device(std::move(vswitch));
    } catch (const ParseError& e) {
        tolerate(sd.library_text, e);
    }

    // Resolve deferred CSwitch (W elements)
    for (const auto& wd : deferred_cswitches) try {
        auto it = models.find(wd.model_name);
        if (it == models.end()) {
            auto it2 = models.find(to_lower(wd.model_name));
            if (it2 == models.end()) {
                throw ParseError("Line " + std::to_string(wd.line_number) +
                    ": W element references unknown model '" + wd.model_name + "'");
            }
            it = it2;
        }
        std::string model_type = to_lower(it->second.type);
        if (model_type != "csw") {
            card_error("Line %d: W element references non-CSW model '%s'",
                    wd.line_number, wd.model_name.c_str());
            continue;
        }
        SwitchModel sm = to_switch_model(it->second);

        const VSource* vs = nullptr;
        for (const auto& dev : ckt.devices()) {
            if (auto* v = dynamic_cast<const VSource*>(dev.get())) {
                if (to_lower(v->name()) == to_lower(wd.vsense_name)) {
                    vs = v;
                    break;
                }
            }
        }
        if (!vs) {
            // ngspice 47 CSWsetup finds the control with CKTfndBranch and
            // stops the run with "unknown controlling source" when no V, E, H
            // or voltage-mode B device of that name exists (only those
            // implement DEVfindBranch). An E, H or B control is one neospice
            // does not model yet: reject the deck.
            const std::string want = to_lower(wd.vsense_name);
            bool branch_device = false;
            for (const auto& dev : ckt.devices()) {
                if (to_lower(dev->name()) != want) continue;
                const std::string type = dev->device_type();
                branch_device = type == "E" || type == "H" || type == "B";
                break;
            }
            for (const auto& bd : deferred_asrcs)
                if (!branch_device && bd.mode == ASRCDevice::Mode::VOLTAGE &&
                    to_lower(bd.name) == want)
                    branch_device = true;
            if (!branch_device)
                throw ParseError("Line " + std::to_string(wd.line_number) + ": " +
                                 to_lower(wd.name) + ": unknown controlling source " +
                                 want);
            throw UnsupportedInputError(
                "Line " + std::to_string(wd.line_number) + ": W element '" + wd.name +
                "' is controlled by '" + wd.vsense_name +
                "', an E, H or B branch; neospice supports only a V source as W control");
        }
        auto cswitch = std::make_unique<CSwitch>(wd.name, wd.np, wd.nn, vs, sm, wd.initial_on);
        cswitch->set_default_off_conductance(ckt.options.gmin);
        cswitch->set_temperature_model(
            temperature_model(state, "csw", &it->second, &to_switch_model));
        set_model_setup_order(state, *cswitch, "w:" + to_lower(it->second.name));
        ckt.add_device(std::move(cswitch));
    } catch (const ParseError& e) {
        tolerate(wd.library_text, e);
    }

    // Resolve deferred LTRA (O elements) — lossy transmission lines
    std::unordered_map<std::string, std::shared_ptr<LTRAModel>> ltra_models;
    for (const auto& ol : deferred_ltras) try {
        auto it = models.find(ol.model_name);
        if (it == models.end()) {
            auto it2 = models.find(to_lower(ol.model_name));
            if (it2 == models.end()) {
                throw ParseError("Line " + std::to_string(ol.line_number) +
                    ": O element references unknown model '" + ol.model_name + "'");
            }
            it = it2;
        }
        std::string model_type = to_lower(it->second.type);
        if (model_type != "ltra") {
            // ngspice 47 reports "model type mismatch" here and stops.  Skipping
            // dropped the device and solved the rest of the deck: the PSpice
            // digital output interface (`O0 ... IO_STD` against a `UIO` model)
            // collides with the LTRA letter and was silently discarded.
            throw ParseError("Line " + std::to_string(ol.line_number) +
                ": O element references model '" + ol.model_name +
                "' of type '" + it->second.type + "', not LTRA");
        }

        // LTRA reads its parameters once, when the line is set up. A TEMPER
        // assignment would be left at its default: refuse the card instead.
        if (!it->second.temperature_expressions.empty())
            throw UnsupportedInputError("Model '" + it->second.name +
                                        "': temperature expressions on LTRA models are not "
                                        "implemented");

        // Get or create the shared LTRA model
        auto& lmodel = ltra_models[ol.model_name];
        if (!lmodel) {
            lmodel = std::make_shared<LTRAModel>();
            // Parse model parameters
            for (const auto& [key, val] : it->second.params) {
                if      (key == "r")   { lmodel->R = val; lmodel->R_given = true; }
                else if (key == "l")   { lmodel->L = val; lmodel->L_given = true; }
                else if (key == "g")   { lmodel->G = val; lmodel->G_given = true; }
                else if (key == "c")   { lmodel->C = val; lmodel->C_given = true; }
                else if (key == "len") { lmodel->len = val; lmodel->len_given = true; }
                else if (key == "rel") { lmodel->reltol = val; }
                else if (key == "abs") { lmodel->abstol = val; }
                else if (key == "compactrel") { lmodel->stLineReltol = val; }
                else if (key == "compactabs") { lmodel->stLineAbstol = val; }
                // LTRAmPTable (ltra.c) has no choprel, chopabs, fullcontrol,
                // halfcontrol, nl, freq, print or noprint entry, so 47 never
                // sets them from a .model card.
                else if (key == "nocontrol") { lmodel->lteConType = LTRA_CTRL_NONE; }
                else if (key == "steplimit") { lmodel->stepLimit = LTRA_STEP_LIMIT; }
                else if (key == "nosteplimit") { lmodel->stepLimit = LTRA_STEP_NOLIMIT; }
                else if (key == "lininterp") { lmodel->howToInterp = LTRA_INTERP_LIN; }
                else if (key == "quadinterp") { lmodel->howToInterp = LTRA_INTERP_QUAD; }
                else if (key == "mixedinterp") { lmodel->howToInterp = LTRA_INTERP_MIXED; }
                else if (key == "truncnr") { lmodel->truncNR = true; }
                else if (key == "truncdontcut") { lmodel->truncDontCut = true; }
            }
            // ltraset.c takes the straight-line tolerances from CKTreltol
            // and CKTabstol when compactrel/compactabs are not given.
            if (!lmodel->setup(ckt.options.reltol, ckt.options.abstol,
                               ckt.options.trytocompact)) {
                card_error("Line %d: Invalid LTRA model parameters for '%s'",
                        ol.line_number, ol.model_name.c_str());
                continue;
            }
        }

        auto ltra_dev = std::make_unique<LossyTransmissionLine>(
            ol.name, ol.p1p, ol.p1n, ol.p2p, ol.p2n, lmodel);

        // Apply initial conditions if given
        if (ol.ic_v1_given) ltra_dev->set_ic_v1(ol.ic_v1);
        if (ol.ic_i1_given) ltra_dev->set_ic_i1(ol.ic_i1);
        if (ol.ic_v2_given) ltra_dev->set_ic_v2(ol.ic_v2);
        if (ol.ic_i2_given) ltra_dev->set_ic_i2(ol.ic_i2);
        set_model_setup_order(state, *ltra_dev, "o:" + to_lower(ol.model_name));

        ckt.add_device(std::move(ltra_dev));
    } catch (const ParseError& e) {
        // A model that failed its setup is not kept for later cards.
        if (ol.library_text) ltra_models.erase(ol.model_name);
        tolerate(ol.library_text, e);
    }

    // Resolve deferred ASRC (B elements) — find the branch for each I() ref.
    // An I() of a device without a branch was rewritten to a generated 0V
    // sense source before subcircuit expansion (meas_current, as ngspice 47
    // inp_meas_current does), so only branch owners are looked up here.
    //
    // Resolve I(name) to a branch-current-carrying device: an independent
    // voltage source, then any device that owns an MNA branch variable
    // (E/VCVS, H/CCVS, voltage-mode behavioral B/E/G sources, inductors).
    auto branch_provider_for = [&](const std::string& name) -> const Device* {
        std::string key = to_lower(name);
        const Device* vsrc = nullptr;     // independent V source has priority
        const Device* branchdev = nullptr;  // any other branch-carrying device
        for (const auto& dev : ckt.devices()) {
            if (to_lower(dev->name()) != key) continue;
            if (dynamic_cast<const VSource*>(dev.get())) { vsrc = dev.get(); break; }
            // Owns a branch variable (E/H/L/voltage-mode B). branch_index() is
            // not yet assigned here, but extra_vars()>0 marks branch ownership.
            if (dev->extra_vars() > 0) branchdev = dev.get();
        }
        if (vsrc) return vsrc;
        return branchdev;
    };
    // Deferred-ASRC resolution is two-pass so that I()-references between
    // behavioral sources are order-independent. A VOLTAGE-mode behavioral
    // source (E-type) owns an MNA branch variable, so I(name) of such a source
    // is a valid current. But devices are added in parse order: a CURRENT-mode
    // G-source (or any source) listed BEFORE the VOLTAGE-mode source it reads
    // would otherwise fail branch_provider_for (the provider is not yet in
    // ckt.devices()). Pass 1 adds every VOLTAGE-mode ASRC first (creating all
    // E-type branches), then Pass 2 resolves all I()/vsource_ptrs wiring for
    // every ASRC against the now-complete device list.
    //
    // Each ASRC's resolved raw pointer is kept so VOLTAGE-mode ones (added in
    // pass 1 with placeholder vsource_ptrs) can be patched in pass 2.
    struct PendingAsrc {
        ASRCDevice* dev;          // non-null once constructed/added (pass-1 E)
        size_t bd_index;          // index into deferred_asrcs
    };
    std::vector<PendingAsrc> voltage_pending;
    voltage_pending.reserve(deferred_asrcs.size());

    // Names of all deferred VOLTAGE-mode ASRCs (each owns an MNA branch). Used
    // to recognise a not-yet-added forward reference as resolvable in pass 1,
    // so a VOLTAGE-mode source whose ref is genuinely unknown is skipped (as
    // before) instead of being added with a dangling I() pointer.
    std::unordered_set<std::string> voltage_asrc_names;
    for (const auto& bd : deferred_asrcs)
        if (bd.mode == ASRCDevice::Mode::VOLTAGE)
            voltage_asrc_names.insert(to_lower(bd.name));

    // Pass 1: construct and add all VOLTAGE-mode ASRCs (with placeholder
    // vsource_ptrs) so every E-type branch exists in ckt.devices(). A source
    // whose I() reference resolves to neither an existing branch device nor
    // another deferred VOLTAGE-mode ASRC is unresolvable and is skipped here.
    for (size_t bi = 0; bi < deferred_asrcs.size(); ++bi) {
        auto& bd = deferred_asrcs[bi];
        if (bd.mode != ASRCDevice::Mode::VOLTAGE) continue;
        int nv = bd.expr.num_vars();

        const auto& refs0 = bd.expr.var_refs();
        std::string bd_key0 = to_lower(bd.name);
        bool resolvable = true;
        for (int i = 0; i < nv; ++i) {
            if (refs0[i].kind != asrc::VarKind::BRANCH_CURRENT ||
                bd.vsrc_names[i].empty())
                continue;
            std::string rk = to_lower(bd.vsrc_names[i]);
            if (rk == bd_key0) continue;                 // I(self): own branch
            if (voltage_asrc_names.count(rk)) continue;   // forward E-ref (pass 2a)
            if (branch_provider_for(bd.vsrc_names[i])) continue;
            card_error("Line %d: B element '%s' references unknown voltage source '%s' in I()",
                    bd.line_number, bd.name.c_str(), bd.vsrc_names[i].c_str());
            resolvable = false;
            break;
        }
        if (!resolvable) continue;

        std::vector<const Device*> placeholder(nv, nullptr);

        auto asrc_dev = std::make_unique<ASRCDevice>(
            bd.name, bd.np, bd.nn, bd.mode,
            std::move(bd.expr),            // expression() accessor reused in pass 2a
            std::move(bd.node_indices),
            std::move(bd.node_indices2),
            std::move(placeholder));

        asrc_dev->set_tc1(bd.tc1);
        asrc_dev->set_tc2(bd.tc2);
        if (bd.temp_given) asrc_dev->set_temp(bd.temp);
        asrc_dev->set_dtemp(bd.dtemp);
        asrc_dev->set_m(bd.m);
        asrc_dev->set_reciproctc(bd.reciproctc);
        asrc_dev->set_reciprocm(bd.reciprocm);

        ASRCDevice* raw = asrc_dev.get();
        ckt.add_device(std::move(asrc_dev));
        voltage_pending.push_back({raw, bi});
    }

    // Pass 2a: patch I()/vsource_ptrs wiring of the VOLTAGE-mode ASRCs added
    // in pass 1. All E-type branches now exist, so forward references resolve.
    for (const auto& pending : voltage_pending) {
        auto& bd = deferred_asrcs[pending.bd_index];
        // bd.expr was moved into pending.dev in pass 1; read refs from there.
        const auto& refs = pending.dev->expression().var_refs();
        int nv = pending.dev->expression().num_vars();
        std::string bd_key = to_lower(bd.name);
        for (int i = 0; i < nv; ++i) {
            if (refs[i].kind != asrc::VarKind::BRANCH_CURRENT ||
                bd.vsrc_names[i].empty())
                continue;
            if (to_lower(bd.vsrc_names[i]) == bd_key) {
                // I(self): wire to this device's own branch.
                pending.dev->set_vsource_ptr(i, pending.dev);
                continue;
            }
            // Pass 1 already verified every ref is resolvable (self, a
            // pass-1-added VOLTAGE ASRC, or an existing branch device), so this
            // lookup succeeds; the guard is defensive.
            const Device* vs = branch_provider_for(bd.vsrc_names[i]);
            if (vs) pending.dev->set_vsource_ptr(i, vs);
        }
    }

    // Pass 2b: resolve and add the CURRENT-mode ASRCs. Their I() targets may be
    // VOLTAGE-mode sources added in pass 1, so all forward references resolve.
    for (auto& bd : deferred_asrcs) {
        if (bd.mode == ASRCDevice::Mode::VOLTAGE) continue;  // already handled
        const auto& refs = bd.expr.var_refs();
        int nv = bd.expr.num_vars();
        std::vector<const Device*> vsource_ptrs(nv, nullptr);

        bool asrc_ok = true;
        for (int i = 0; i < nv; ++i) {
            if (refs[i].kind == asrc::VarKind::BRANCH_CURRENT &&
                !bd.vsrc_names[i].empty()) {
                const Device* vs = branch_provider_for(bd.vsrc_names[i]);
                if (!vs) {
                    card_error("Line %d: B element '%s' references unknown voltage source '%s' in I()",
                            bd.line_number, bd.name.c_str(), bd.vsrc_names[i].c_str());
                    asrc_ok = false;
                    break;
                }
                vsource_ptrs[i] = vs;
            }
        }
        if (!asrc_ok) continue;

        auto asrc_dev = std::make_unique<ASRCDevice>(
            bd.name, bd.np, bd.nn, bd.mode,
            std::move(bd.expr),
            std::move(bd.node_indices),
            std::move(bd.node_indices2),
            std::move(vsource_ptrs));

        asrc_dev->set_tc1(bd.tc1);
        asrc_dev->set_tc2(bd.tc2);
        if (bd.temp_given) asrc_dev->set_temp(bd.temp);
        asrc_dev->set_dtemp(bd.dtemp);
        asrc_dev->set_m(bd.m);
        asrc_dev->set_reciproctc(bd.reciproctc);
        asrc_dev->set_reciprocm(bd.reciprocm);

        ckt.add_device(std::move(asrc_dev));
    }

    // Bind the F/H controls now that every branch provider is in the circuit.
    // CKTfndBranch asks only the devices that implement DEVfindBranch: the
    // independent V source, linear E (VCVS) and H (CCVS) sources, and B
    // sources (ASRC). The frontend turns E VALUE and E TABLE cards into a
    // linear E driven by a B source, so those E cards are controls as well.
    // E POLY and H POLY become XSPICE A devices, and inductors and
    // current-mode B sources own no usable branch, so none of them controls.
    // No match stops the run with "unknown controlling source".
    auto fh_branch_provider = [&](const std::string& name) -> const Device* {
        const std::string key = to_lower(name);
        for (const auto& dev : ckt.devices()) {
            if (to_lower(dev->name()) != key) continue;
            const Device* d = dev.get();
            if (dynamic_cast<const VSource*>(d) || dynamic_cast<const VCVS*>(d) ||
                dynamic_cast<const CCVS*>(d))
                return d;
            if (auto* b = dynamic_cast<const ASRCDevice*>(d);
                b && b->mode() == ASRCDevice::Mode::VOLTAGE)
                return d;
        }
        return nullptr;
    };
    for (const auto& pc : pending_fh_controls) {
        std::vector<const Device*> controls;
        controls.reserve(pc.names.size());
        for (const auto& cname : pc.names) {
            const Device* provider = fh_branch_provider(cname);
            if (!provider)
                throw ParseError("Line " + std::to_string(pc.line_number) + ": " +
                                 to_lower(pc.element) + ": unknown controlling source " +
                                 to_lower(cname));
            controls.push_back(provider);
        }
        if (auto* f = dynamic_cast<CCCS*>(pc.dev))
            f->bind_control(controls.front());
        else if (auto* h = dynamic_cast<CCVS*>(pc.dev))
            h->bind_control(controls.front());
        else if (auto* fp = dynamic_cast<NonlinearCCCS*>(pc.dev))
            fp->bind_controls(std::move(controls));
        else if (auto* hp = dynamic_cast<NonlinearCCVS*>(pc.dev))
            hp->bind_controls(std::move(controls));
    }

    apply_node_parm_cards(state);
    build_txl_lines(state);
    build_cpl_lines(state);
    expand_urc_lines(state);
}

// Helper: case-insensitive prefix test starting at offset `off` in `s`.
// Returns true if s[off..] begins with the (lowercase) literal `prefix`.
static inline bool ci_prefix_at(const std::string& s, size_t off, const char* prefix) {
    size_t i = 0;
    for (; prefix[i] != '\0'; ++i) {
        size_t j = off + i;
        if (j >= s.size()) return false;
        char c = s[j];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != prefix[i]) return false;
    }
    return true;
}

// Helper: the character that would follow a matched prefix is end-of-line or a
// whitespace delimiter (so ".inc" doesn't match ".include" spuriously, etc.).
static inline bool is_word_boundary(const std::string& s, size_t pos) {
    if (pos >= s.size()) return true;
    char c = s[pos];
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Helper: resolve a filename token (possibly quoted) from a line.
// pos points to the start of the filename token in `line`.
// Returns the unquoted filename and advances pos past it.
static std::string parse_filename_token(const std::string& line, size_t& pos) {
    if (pos >= line.size()) return "";
    char quote_char = line[pos];
    std::string filename;
    if (quote_char == '"' || quote_char == '\'') {
        ++pos;
        size_t end = line.find(quote_char, pos);
        if (end == std::string::npos) {
            end = line.size();
        }
        filename = line.substr(pos, end - pos);
        pos = end + 1;
    } else {
        size_t end = pos;
        while (end < line.size() && !std::isspace(static_cast<unsigned char>(line[end])))
            ++end;
        filename = line.substr(pos, end - pos);
        pos = end;
    }
    return filename;
}

// ngspice 47 inp_read strips a UTF-8 byte order mark (EF BB BF) from the start
// of every line it reads (main deck and every included file).
static std::string strip_utf8_bom_lines(std::string text) {
    static const char kBom[] = "\xEF\xBB\xBF";
    size_t pos = 0;
    while (true) {
        if (text.compare(pos, 3, kBom) == 0)
            text.erase(pos, 3);
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return text;
}

// Helper: open, canonicalise and read a library/include file.
// Returns {canonical_path, file_content}.
static std::pair<std::filesystem::path, std::string>
open_lib_file(const std::string& filename,
              const std::string& base_dir,
              const std::string& directive_label) {
    std::filesystem::path fpath(filename);
    if (fpath.is_relative()) {
        fpath = std::filesystem::path(base_dir) / fpath;
    }
    std::filesystem::path canonical_path;
    try {
        canonical_path = std::filesystem::canonical(fpath);
    } catch (const std::filesystem::filesystem_error&) {
        throw ParseError(directive_label + ": cannot open file: " + fpath.string());
    }
    std::ifstream ifs(canonical_path);
    if (!ifs.is_open()) {
        throw ParseError(directive_label + ": cannot open file: " + canonical_path.string());
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return {canonical_path, strip_utf8_bom_lines(oss.str())};
}

static bool has_non_ascii(const std::string& text) {
    unsigned char bits = 0;
    for (const char c : text) bits |= static_cast<unsigned char>(c);
    return (bits & 0x80) != 0;
}

std::string NetlistParser::resolve_includes(const std::string& content,
                                             const std::string& base_dir,
                                             std::set<std::string>& include_stack,
                                             const IncludeSource& source) {
    std::ostringstream result;
    std::istringstream input(content);
    std::string line;
    int line_number = source.first_line - 1;
    // The UTF-8 check sees every card line of this file in deck order; it
    // translates micro signs in the line it is given.
    // Only a byte from 0x80 up can fail the check or be translated, and no
    // card spans two files (flush() below), so ASCII text needs no check.
    const bool needs_utf8_check = utf8_check_ && has_non_ascii(content);
    const auto check_utf8 = [&] {
        if (needs_utf8_check && !(source.title && line_number == source.first_line))
            utf8_check_->line(line, line_number, source.path);
    };
    // The path inp_pathresolve gives an included file: as written when
    // absolute, else after the including file's directory.
    const auto opened_path = [&](const std::string& filename) {
        std::filesystem::path p(filename);
        if (p.is_relative()) p = std::filesystem::path(base_dir) / p;
        return p.string();
    };

    while (std::getline(input, line)) {
        ++line_number;
        // Strip leading whitespace to find the directive keyword
        size_t start = 0;
        while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start])))
            ++start;

        // Fast path: only lines whose first non-whitespace char is '.' can be a
        // directive handled here (.include/.inc/.lib/.endl). Everything else
        // (the overwhelming majority of library lines: .model cards, element
        // lines, comments) is emitted verbatim without any lowercasing or
        // prefix matching. This avoids a full per-line string allocation for
        // every line of a large included library.
        if (start >= line.size() || line[start] != '.') {
            check_utf8();
            result << line << '\n';
            continue;
        }

        // ----------------------------------------------------------------
        // .include filename
        // ----------------------------------------------------------------
        bool is_include = false;
        size_t filename_start = 0;
        if (ci_prefix_at(line, start, ".include") && is_word_boundary(line, start + 8)) {
            is_include = true;
            filename_start = start + 8; // position in original line after ".include"
        } else if (ci_prefix_at(line, start, ".inc") && is_word_boundary(line, start + 4)) {
            is_include = true;
            filename_start = start + 4;
        } else if (ci_prefix_at(line, start, ".lib") && (ps_mode(dialect_) || force_lt_mode_.value_or(false))) {
            // ngspice 47 inp_read (inpcom.c:1460-1470): in ps or lt mode no
            // library section is defined, so every card whose text starts
            // with ".lib" (any section name, any word count) is
            // `.inc <file>`: .lib is replaced by .inc, and the file is the
            // first token after the first word of the card.
            is_include = true;
            filename_start = start;
            while (filename_start < line.size() &&
                   !std::isspace(static_cast<unsigned char>(line[filename_start])))
                ++filename_start;
        }

        if (is_include) {
            // Skip whitespace after ".include"
            size_t pos = filename_start;
            while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos])))
                ++pos;

            // ngspice 47 inp_read() (inpcom.c) stops the run when an include
            // has no file name or the file cannot be found. Here the failure
            // is recorded in place and is fatal when the text is reached
            // (input_error_card, docs/source-compatibility.md).
            if (pos >= line.size()) {
                if (utf8_check_) utf8_check_->read_error();
                result << input_error_card(".include filename missing") << '\n';
                continue;
            }

            std::string filename = parse_filename_token(line, pos);
            if (filename.empty()) {
                if (utf8_check_) utf8_check_->read_error();
                result << input_error_card(".include filename missing") << '\n';
                continue;
            }

            try {
                auto [canonical_path, file_content] = open_lib_file(filename, base_dir, ".include");
                std::string canonical_str = canonical_path.string();
                if (include_stack.count(canonical_str)) {
                    fprintf(stderr, "Warning: .include: circular include detected for file: %s — skipping\n",
                            canonical_str.c_str());
                    continue;
                }

                include_stack.insert(canonical_str);
                std::string included_base_dir = canonical_path.parent_path().string();
                if (utf8_check_) utf8_check_->flush();
                std::string expanded = resolve_includes(file_content, included_base_dir, include_stack,
                                                        IncludeSource{opened_path(filename), 1, false});
                include_stack.erase(canonical_str);

                // A .subckt left open at the end of an included file would
                // swallow the including text. Close it there, and record the
                // defect inside each open definition so that instantiating
                // one is an error (ngspice 47: "Mismatch of .subckt ... .ends
                // statements!" for the whole deck).
                {
                    int sub_depth = 0;
                    std::istringstream scan(expanded);
                    std::string scan_line;
                    while (std::getline(scan, scan_line)) {
                        size_t sp = scan_line.find_first_not_of(" \t");
                        if (sp == std::string::npos || scan_line[sp] != '.')
                            continue;
                        if (ci_prefix_at(scan_line, sp, ".subckt") && is_word_boundary(scan_line, sp + 7))
                            sub_depth++;
                        else if (ci_prefix_at(scan_line, sp, ".ends"))
                            sub_depth = std::max(0, sub_depth - 1);
                    }
                    if (sub_depth > 0) {
                        for (int k = 0; k < sub_depth; ++k) {
                            expanded += '\n' + input_error_card(
                                "Mismatch of .subckt ... .ends statements: a .subckt in " +
                                canonical_str + " has no .ends");
                            expanded += "\n.ends";
                        }
                        expanded += '\n';
                    }
                }

                // Strip top-level analysis commands from included files.
                // Library files sometimes contain .dc/.tran/.ac/.op etc.
                // outside .subckt blocks; these are library-author test
                // commands that must not override the main netlist's analysis.
                {
                    static const char* const kAnalysisCmds[] = {
                        ".dc", ".tran", ".ac", ".op",
                        ".noise", ".tf", ".sens", ".disto",
                        ".pz", ".fourier", ".four", ".meas",
                        ".measure", ".temp", ".step"};
                    std::ostringstream filtered;
                    std::istringstream flines(expanded);
                    std::string fline;
                    int subckt_depth = 0;
                    while (std::getline(flines, fline)) {
                        size_t fp = fline.find_first_not_of(" \t");
                        // Only lines whose first non-blank char is '.' can be a
                        // .subckt/.ends/analysis directive; everything else is
                        // emitted verbatim with no lowercasing.
                        if (fp == std::string::npos || fline[fp] != '.') {
                            filtered << fline << '\n';
                            continue;
                        }
                        if (ci_prefix_at(fline, fp, ".subckt") && is_word_boundary(fline, fp + 7))
                            subckt_depth++;
                        else if (ci_prefix_at(fline, fp, ".ends"))
                            subckt_depth = std::max(0, subckt_depth - 1);
                        if (subckt_depth == 0) {
                            bool is_analysis = false;
                            for (const char* cmd : kAnalysisCmds) {
                                if (ci_prefix_at(fline, fp, cmd) &&
                                    is_word_boundary(fline, fp + std::strlen(cmd)))
                                    { is_analysis = true; break; }
                            }
                            if (is_analysis) continue;
                        }
                        filtered << fline << '\n';
                    }
                    expanded = filtered.str();
                }

                // Mark the included text, so that a card at its top level that
                // cannot be built is ignored as unused library text, and so
                // that each card records the file it comes from.
                result << kLibraryTextBegin << ' ' << canonical_str << '\n' << expanded;
                if (!expanded.empty() && expanded.back() != '\n') result << '\n';
                result << kLibraryTextEnd << '\n';
            } catch (const ParseError& e) {
                if (utf8_check_) utf8_check_->read_error();
                result << input_error_card(std::string("Could not find include file ") +
                                           filename + " (" + e.what() + ")")
                       << '\n';
            }
            continue;
        }

        // ----------------------------------------------------------------
        // .lib  — two forms:
        //   3+ tokens: .lib filename section  => library call (include section)
        //   2 tokens:  .lib section_name      => section start delimiter (skip at top level)
        // Also skip bare .endl lines at top level.
        // ----------------------------------------------------------------
        bool is_lib = false;
        size_t lib_rest_start = 0;
        if (ci_prefix_at(line, start, ".lib") && is_word_boundary(line, start + 4)) {
            is_lib = true;
            lib_rest_start = start + 4; // position in original line after ".lib"
        }

        if (is_lib) {
            // Collect whitespace-separated tokens from rest of line
            std::string rest = line.substr(lib_rest_start);
            std::vector<std::string> toks;
            {
                std::istringstream ss(rest);
                std::string tok;
                while (ss >> tok) toks.push_back(tok);
            }

            if (toks.size() >= 2) {
                // .lib filename section — library call
                std::string filename_tok = toks[0];
                // The filename token may be quoted; parse it properly from the rest string
                size_t pos2 = 0;
                // Skip leading whitespace in rest
                while (pos2 < rest.size() && std::isspace(static_cast<unsigned char>(rest[pos2])))
                    ++pos2;
                std::string filename = parse_filename_token(rest, pos2);

                // The section name is the next non-whitespace token after the filename
                while (pos2 < rest.size() && std::isspace(static_cast<unsigned char>(rest[pos2])))
                    ++pos2;
                if (pos2 >= rest.size()) {
                    // Only one token after .lib => section delimiter, skip it
                    continue;
                }
                size_t sec_end = pos2;
                while (sec_end < rest.size() && !std::isspace(static_cast<unsigned char>(rest[sec_end])))
                    ++sec_end;
                std::string section = rest.substr(pos2, sec_end - pos2);

                if (section.empty()) {
                    // Treated as a section delimiter (only filename given) — skip
                    continue;
                }

                // Resolve the library file
                try {
                    auto [canonical_path, file_content] = open_lib_file(filename, base_dir, ".lib");
                    std::string canonical_str = canonical_path.string();
                    if (include_stack.count(canonical_str)) {
                        fprintf(stderr, "Warning: .lib: circular include detected for file: %s — skipping\n",
                                canonical_str.c_str());
                    } else {
                        int section_line = 1;
                        std::string section_content =
                            extract_lib_section(file_content, section, &section_line);
                        include_stack.insert(canonical_str);
                        std::string lib_base_dir = canonical_path.parent_path().string();
                        if (utf8_check_) utf8_check_->flush();
                        std::string expanded = resolve_includes(
                            section_content, lib_base_dir, include_stack,
                            IncludeSource{opened_path(filename), section_line, false});
                        include_stack.erase(canonical_str);

                        result << kLibraryTextBegin << ' ' << canonical_str << '\n' << expanded;
                        if (!expanded.empty() && expanded.back() != '\n') result << '\n';
                        result << kLibraryTextEnd << '\n';
                    }
                } catch (const ParseError& e) {
                    if (utf8_check_) utf8_check_->read_error();
                    result << input_error_card(e.what()) << '\n';
                }
            }
            // 0 or 1 tokens after .lib => bare ".lib" or ".lib section_name" delimiter — skip
            continue;
        }

        // ----------------------------------------------------------------
        // .endl — section end delimiter; skip at top level
        // ----------------------------------------------------------------
        bool is_endl = false;
        if (ci_prefix_at(line, start, ".endl") && is_word_boundary(line, start + 5)) {
            is_endl = true;
        }
        if (is_endl) {
            // Skip .endl lines that appear at the top-level (outside a lib section context)
            continue;
        }

        check_utf8();
        result << line << '\n';
    }
    if (utf8_check_) utf8_check_->flush();

    return result.str();
}

SpiceDialect NetlistParser::detect_dialect(const std::string& text) const {
    // The path on a kLibraryTextBegin line is not netlist text.
    std::string without_paths;
    if (text.find('\x01') != std::string::npos) {
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line))
            if (line.empty() || line[0] != '\x01') without_paths += line + '\n';
    }
    const std::string& content = without_paths.empty() ? text : without_paths;
    // One walk over the (possibly very large) expanded netlist finds any of the
    // words, in any case, without an uppercased copy.
    static constexpr std::string_view kWords[] = {
        "PARAMS:", "AKO:",     "VALUE=",    "OPTIONAL:", "TEXT:",
        " VSWITCH ", " ISWITCH ", " RES ", " CAP ",     " IND "};
    static const auto starts_word = [] {
        std::array<bool, 256> table{};
        for (const std::string_view word : kWords) {
            table[static_cast<unsigned char>(word[0])] = true;
            table[static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(word[0])))] =
                true;
        }
        return table;
    }();
    for (std::size_t i = 0; i < content.size(); ++i) {
        if (!starts_word[static_cast<unsigned char>(content[i])]) continue;
        for (const std::string_view word : kWords) {
            if (content.size() - i < word.size()) continue;
            std::size_t j = 0;
            for (; j < word.size(); ++j) {
                char c = content[i + j];
                if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
                if (c != word[j]) break;
            }
            if (j == word.size()) return SpiceDialect::PSPICE;
        }
    }

    return SpiceDialect::NGSPICE;
}

std::string NetlistParser::read_and_resolve_includes(const std::string& filepath) {
    source_dir_ = std::filesystem::path(filepath).parent_path().string();
    // Infile_Path = ngdirname(<deck path as given>) (main.c:1431-1434).
    infile_path_ = event::ngdirname(filepath);
    std::ifstream ifs(filepath);
    if (!ifs.is_open()) {
        throw ParseError("Cannot open file: " + filepath);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();

    // Resolve .include directives relative to the file's directory
    std::string base_dir = std::filesystem::path(filepath).parent_path().string();
    if (base_dir.empty()) {
        base_dir = ".";
    }
    std::set<std::string> include_stack;
    // Add the top-level file to the include stack to detect self-includes
    try {
        include_stack.insert(std::filesystem::canonical(filepath).string());
    } catch (const std::filesystem::filesystem_error&) {
        // If canonical fails (shouldn't happen since we already opened the file), just proceed
        include_stack.insert(std::filesystem::absolute(filepath).string());
    }
    // inp_readall runs utf8_syntax_check on the whole deck that inp_read
    // returns, title excluded, before every other step (inpcom.c:1095-1098).
    Utf8SyntaxCheck utf8(ps_mode(dialect_));
    utf8_check_ = &utf8;
    std::string text;
    try {
        text = resolve_includes(strip_utf8_bom_lines(oss.str()), base_dir, include_stack,
                                IncludeSource{filepath, 1, true});
    } catch (...) {
        utf8_check_ = nullptr;
        throw;
    }
    utf8_check_ = nullptr;
    if (utf8.failed()) {
        // utf8_syntax_check (inpcom.c:9764-9766), then controlled_exit(1)
        // (frontend/error.c:39-41).
        std::fputs(utf8.message().c_str(), stderr);
        std::fputs("\nERROR: fatal error in ngspice, exit(1)\n", stderr);
        std::fflush(stderr);
        throw ControlledExitError("UTF-8 syntax error in input deck: fatal error in ngspice, exit(1)", 1);
    }
    return text;
}

Circuit NetlistParser::parse_file(const std::string& filepath) {
    return parse(read_and_resolve_includes(filepath));
}

PreparedNetlist NetlistParser::prepare_file(const std::string& filepath) {
    return prepare(read_and_resolve_includes(filepath));
}

// ---------------------------------------------------------------------------
// load_definitions — read a file, resolve includes, extract definitions only
// ---------------------------------------------------------------------------
DefinitionSet NetlistParser::load_definitions(const std::string& filepath) {
    std::ifstream ifs(filepath);
    if (!ifs.is_open())
        throw ParseError("Cannot open file: " + filepath);
    std::ostringstream oss;
    oss << ifs.rdbuf();

    std::string base_dir = std::filesystem::path(filepath).parent_path().string();
    if (base_dir.empty()) base_dir = ".";

    std::set<std::string> include_stack;
    try {
        include_stack.insert(std::filesystem::canonical(filepath).string());
    } catch (const std::filesystem::filesystem_error&) {
        include_stack.insert(std::filesystem::absolute(filepath).string());
    }
    std::string expanded = resolve_includes(strip_utf8_bom_lines(oss.str()), base_dir, include_stack);

    // Auto-detect dialect if needed
    SpiceDialect d = dialect_;
    if (d == SpiceDialect::AUTO)
        d = detect_dialect(expanded);

    // Tokenize
    auto lines = tokenize(expanded, TokenizeOptions{.ps_mode = ps_mode(d)});
    apply_numparam_mode(d, lines);
    fix_gnd_names(lines, ps_mode(d));
    split_brace_led_parameter_names(lines);
    brace_assignment_values(lines);
    poly_2g6_compat(lines);
    meas_current(lines);
    split_multi_inductor_k(lines);
    if (ps_mode(d)) add_pspice_predefined_params(lines);
    fix_temper_in_param(lines);
    if (ps_mode(d)) pspice_tc_compat(lines);
    behavioral_passive_compat(lines);
    casefix_cards(lines);

    // Create temporary circuit and state for extraction passes
    Circuit tmp_ckt;
    std::unordered_map<std::string, SubcircuitDef> tmp_subdefs;
    ParseState state(tmp_ckt, tmp_subdefs);
    state.lines = std::move(lines);
    state.dialect = d;
    state.ps_mode = ps_mode(d);
    state.xs_mode = force_xs_mode_.value_or(false);
    apply_numparam_mode(d, state.lines);

    // Run only the definition-extraction passes
    pass0_extract_subcircuits(state.lines, tmp_subdefs, false);  // extracts .subckt/.ends
    pass025_resolve_funcs_params(state);   // .func + .param resolution
    pass1_collect_models_params(state);    // collect raw .model cards (lazy)
    // The API path must hand back a fully-populated model map, so force every
    // collected card to be parsed + AKO-resolved now.
    materialize_all_models(state);

    // Package results
    DefinitionSet defs;
    defs.subcircuit_defs = std::move(tmp_subdefs);
    defs.models = std::move(state.models);
    defs.func_defs = std::move(state.func_defs);
    defs.params = std::move(state.params);
    return defs;
}

// ---------------------------------------------------------------------------
// expand_subcircuit_into — instantiate a subcircuit into an existing circuit
// ---------------------------------------------------------------------------
void NetlistParser::expand_subcircuit_into(
    Circuit& ckt,
    const std::string& instance_name,
    const std::string& subckt_name,
    const std::vector<std::string>& port_nodes,
    const DefinitionSet& defs,
    const std::unordered_map<std::string, std::string>& instance_params) {

    // Look up subcircuit (case-insensitive, lowercase key)
    std::string key = to_lower(subckt_name);
    auto it = defs.subcircuit_defs.find(key);
    if (it == defs.subcircuit_defs.end())
        throw ParseError("Subcircuit not found: " + subckt_name);

    // Build a synthetic X-line
    TokenizedLine xline;
    xline.line_number = 0;
    xline.tokens.push_back("x" + instance_name);
    for (const auto& node : port_nodes)
        xline.tokens.push_back(node);
    xline.tokens.push_back(subckt_name);
    for (const auto& [k, v] : instance_params)
        xline.tokens.push_back(k + "=" + v);

    // Expand the X-line into primitive element lines
    auto expanded_lines = apply_dot_if(expand_all_instances(
        {xline}, defs.subcircuit_defs, defs.params, {}), defs.params);

    // Create ParseState targeting caller's circuit; definitions stay read-only.
    ParseState state(ckt, defs.subcircuit_defs);
    state.lines = std::move(expanded_lines);
    state.dialect = dialect_;
    state.ps_mode = ps_mode(dialect_);
    state.xs_mode = force_xs_mode_.value_or(false);
    apply_numparam_mode(dialect_, state.lines);

    // Pre-populate from defs
    state.models = defs.models;
    state.params = defs.params;
    state.func_defs = defs.func_defs;

    frontend_vars::ScopedFrontendScale scale_guard(ckt.options.scale_set, ckt.options.scale);

    // Run passes to parse elements and resolve deferred devices
    pass1_collect_models_params(state);  // picks up .model from expanded subcircuit body
    pass2_parse_elements(state);         // adds devices to ckt
    pass3_resolve_deferred(state);       // resolves deferred devices
    refuse_event_instances(state);
    // The event side of a circuit is built once, from its whole deck
    // (bridge_event_nodes, finish_event_side); an A card added to a built
    // circuit has no place in it.
    if (state.elaboration)
        throw UnsupportedInputError(
            "XSPICE event-driven A devices cannot be added to a built circuit by subcircuit "
            "expansion. See docs/capabilities.md.");
    bind_hierarchy_metadata(state);
}

} // namespace neospice
