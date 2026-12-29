// XSPICE A-device cards: the connection grammar of ngspice 47 MIF_INP2A
// (xspice/mif/mif_inp2.c), the .model binding and parameter reading of
// MIFgetMod (mifgetmod.c), MIFgetValue (mifgetvalue.c) and MIFmParam
// (mifmpara.c), and the parameter defaulting of MIFsetup (mifsetup.c).
//
// The parser builds one AInstance per A card and one AModel per .model card
// that an A card names. The records hold what ngspice keeps in MIFinstance
// (conn, port data) and MIFmodel (param data) after parsing, in the order of
// the code model's ifspec tables (event/models/ifspec_tables.hpp), so that
// the event kernel can build its MifInstance data from them.
#pragma once

#include "event/models/ifspec_tables.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace neospice::xspice {

using event::models::CodeModelSpec;
using event::models::DataType;
using event::models::PortType;

// Mif_Token_Type_t (miftypes.h), as MIFget_token classifies a token.
enum class MifTokenType {
    String, LArray, RArray, LComplex, RComplex, Percent, Tilde, Null, None
};

struct MifToken {
    std::string text;
    MifTokenType type = MifTokenType::None;
};

// MIFgettok / MIFget_token (xspice/mif/mifutil.c:62-200) over one card.
// '(', ')', ',', '=' and white space separate tokens; '[', ']', '<', '>',
// '~' and '%' are tokens of their own; a token in double quotes is read up
// to the closing quote, without the quotes.
class MifTokenReader {
public:
    explicit MifTokenReader(std::string_view text) : s_(text) {}
    // MIFgettok: the next token, or nothing at the end of the card.
    std::optional<std::string> gettok();
    // MIFget_token: the next token with its type (None at the end).
    MifToken get_token();
    // get_string (mifgetvalue.c:71-108) for a string parameter value.
    MifToken get_string(bool is_array);
    // `*line == '\0'`: nothing but separators is left.
    bool at_end() const { return pos_ >= s_.size(); }
    // The unread rest of the card.
    std::string_view rest() const { return s_.substr(pos_); }

private:
    void skip_separators();
    std::string_view s_;
    std::size_t pos_ = 0;
};

// The tokens MIFgettok reads from `text`, in order.
std::vector<std::string> mif_tokens(std::string_view text);

// One value of a parameter (Mif_Value_t). ngspice's union is kept as
// separate members; an integer-vector element read by MIFmParam lands in
// bvalue and a boolean-vector element in ivalue (mifmpara.c:224-231), which
// alias in the C union, so both members carry the value for vectors.
struct AValue {
    bool bvalue = false;
    int ivalue = 0;
    double rvalue = 0.0;
    double imag = 0.0;
    std::string svalue;
};

// Mif_Param_Data_t: is_null is true until the .model card or the default
// gives the parameter a value.
struct AParam {
    bool is_null = true;
    int size = 0;
    std::vector<AValue> element;
};

// A .model card of a code model after MIFgetMod: the parameters given on the
// card (others stay null until apply_param_defaults, as MIFsetup leaves them
// until setup).
struct AModel {
    std::string name;  // the model name as the A card names it
    std::string type;  // the code model ("d_nand")
    const CodeModelSpec* spec = nullptr;
    std::vector<AParam> params;  // spec->params order
    // The TEMPER expressions of the card by parameter index, in card order.
    std::vector<std::pair<int, std::string>> temperature_expressions;
    // Text ngspice attaches to the .model card ("MIF: unrecognized
    // parameter (x) - ignored", mifgetmod.c:221-226), and the limit
    // messages MIFmParam prints on stderr (mifmpara.c:56-92). Neither stops
    // the run in ngspice 47.
    std::vector<std::string> card_messages;
    std::vector<std::string> limit_messages;
};

// Mif_Port_Data_t, the parts the parser fills (mif_inp2.c MIFget_port).
struct APort {
    PortType type = PortType::Voltage;
    std::string type_str;   // "v", "vd", "d", ...
    bool invert = false;    // leading '~' (digital and user-defined only)
    bool is_null = false;
    std::string pos_node;   // analog: first node; digital: the event node
    std::string neg_node;   // analog: "0" for single-ended types
    std::string vsource;    // %vnam: the voltage source instance
};

// Mif_Conn_Data_t: one connection of the code model, scalar or vector.
struct AConn {
    bool is_null = true;
    int size = 0;
    std::vector<APort> port;
};

// One A card after MIF_INP2A.
struct AInstance {
    std::string name;   // the instance name (first token)
    std::string model;  // the model name (last token)
    std::vector<AConn> conn;  // spec->ports order
    bool analog = false;        // some port is analog
    bool event_driven = false;  // some port is digital or user-defined
    int line_number = 0;
};

// An A-card error with ngspice 47's message text (the LITERR text of
// mif_inp2.c, or the MIFgetMod message).
class ACardError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The instance name and the model name of an A card (the first and the
// last MIFgettok token, MIF_INP2A mif_inp2.c:206-221). The model is empty
// when the card has only a name ("Missing model on A type device").
struct AHead {
    std::string name;
    std::string model;
};
AHead read_a_head(std::string_view card_text);

// MIFgetMod's parameter reading (mifgetmod.c:166-260) over the text of a
// .model card for `spec`: the card's parameters, then the consistency checks
// (null not allowed, no default). Throws ACardError with 47's message.
AModel read_a_model(std::string_view model_card_text, const std::string& model_name,
                    const CodeModelSpec& spec);

// MIF_INP2A's connection processing and checks (mif_inp2.c:249-500) for an A
// card bound to `model`. Throws ACardError with 47's message.
AInstance read_a_instance(std::string_view card_text, const AModel& model);

// MIFsetup's defaulting (mifsetup.c:138-218): every parameter still null
// gets its size (the largest size of the referenced connection over
// `instances`, else the default count raised to the lower bound) and the
// ifspec default values, the last default repeating; the cmpp value
// (rvalue_cmpp) is the one ngspice compiles.
void apply_param_defaults(AModel& model, const std::vector<const AInstance*>& instances);

// Code models ngspice 47 provides (every src/xspice/icm/*/*/ifspec.ifs) that
// have no table in neospice. A card naming one of them is valid ngspice
// input that neospice cannot build.
bool is_ngspice_code_model(std::string_view type);

// The interface tables of spice2poly and of the analog code models
// (xspice/icm/analog, xspice/icm/xtradev), generated into
// xspice_lowered_specs.cpp by tools/ifspec_to_cpp.py --set lowered, whether
// neospice translates the model or not (devices/xspice_analog/models.def).
// Null for any other name.
const CodeModelSpec* find_lowered_code_model(std::string_view type);
extern const CodeModelSpec* const kLoweredCodeModelSpecs[];
extern const std::size_t kLoweredCodeModelSpecCount;

}  // namespace neospice::xspice
