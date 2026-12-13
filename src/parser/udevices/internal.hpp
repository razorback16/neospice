#pragma once

// Private helpers and instance structs of the U-device translator.

#include "parser/udevices/context.hpp"

#include <cstdarg>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace neospice::udevices::detail {

// --- C string helpers -------------------------------------------------------

// tprintf (misc/string.c): printf into a new string.
std::string tprintf(const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

// eq (strcmp == 0) and ciprefix (case-insensitive prefix).
inline bool eq(const std::string& a, const char* b) { return a == b; }
bool ciprefix(const char* prefix, const std::string& s);

bool isspace_c(char c);
// skip_ws / skip_non_ws (include/ngspice/stringskip.h:4-5) on an index.
std::size_t skip_ws(const std::string& s, std::size_t p);
std::size_t skip_non_ws(const std::string& s, std::size_t p);

// strtok over a private copy of a string. Each call skips leading delimiters,
// returns the token and consumes the one delimiter that ends it, as strtok
// writes '\0' over that delimiter.
class StrTok {
public:
    explicit StrTok(std::string s) : s_(std::move(s)) {}
    std::optional<std::string> next(const char* delims = " \t");

private:
    std::string s_;
    std::size_t pos_ = 0;
};

// --- Instance structs (udevices.c:117-195) -------------------------------

struct InstanceHdr {
    std::string instance_name;
    std::string instance_type;
    int num1 = -1;
    int num2 = -1;
};

struct GateInstance {
    InstanceHdr hdrp;
    int num_gates = 0;
    int width = 0;
    int num_ins = 0;
    std::vector<std::string> inputs;
    std::optional<std::string> enable;
    int num_outs = 0;
    std::vector<std::string> outputs;
    std::string tmodel;
};

struct CompoundInstance {
    InstanceHdr hdrp;
    int num_gates = 0;
    int width = 0;
    int num_ins = 0;
    std::vector<std::string> inputs;
    std::string output;
    std::string tmodel;
};

struct DffInstance {
    InstanceHdr hdrp;
    std::string prebar;
    std::string clrbar;
    std::string clk;
    int num_gates = 0;
    std::vector<std::string> d_in;
    std::vector<std::string> q_out;
    std::vector<std::string> qb_out;
    std::string tmodel;
};

struct JkffInstance {
    InstanceHdr hdrp;
    std::string prebar;
    std::string clrbar;
    std::string clkbar;
    int num_gates = 0;
    std::vector<std::string> j_in;
    std::vector<std::string> k_in;
    std::vector<std::string> q_out;
    std::vector<std::string> qb_out;
    std::string tmodel;
};

struct SrffInstance {
    InstanceHdr hdrp;
    std::string prebar;
    std::string clrbar;
    std::string gate;
    int num_gates = 0;
    std::vector<std::string> s_in;
    std::vector<std::string> r_in;
    std::vector<std::string> q_out;
    std::vector<std::string> qb_out;
    std::string tmodel;
};

struct DltchInstance {
    InstanceHdr hdrp;
    std::string prebar;
    std::string clrbar;
    std::string gate;
    int num_gates = 0;
    std::vector<std::string> d_in;
    std::vector<std::string> q_out;
    std::vector<std::string> qb_out;
    std::string tmodel;
};

// struct timing_data (udevices.c:216-229). A NULL char* is nullopt.
inline constexpr int EST_UNK = -1;
inline constexpr int EST_MIN = 0;
inline constexpr int EST_TYP = 1;
inline constexpr int EST_MAX = 2;
inline constexpr int EST_AVE = 3;

struct TimingData {
    std::optional<std::string> min;
    std::optional<std::string> typ;
    std::optional<std::string> max;
    std::optional<std::string> ave;
    int estimate = EST_UNK;
};

// --- Free functions of udevices.c that use no state ------------------------

// xspice_tab and find_xspice_for_delay (udevices.c:514-632). nullptr for NULL.
const char* find_xspice_for_delay(const std::string& itype);

// udevices.c:1256-1419
bool is_tristate_buf_array(const std::string& itype);
bool is_tristate_xor_array(const std::string& itype);
bool is_tristate_vector_array(const std::string& itype);
bool is_tristate_array(const std::string& itype);
bool is_buf_tristate(const std::string& itype);
bool is_xor_tristate(const std::string& itype);
bool is_vector_tristate(const std::string& itype);
bool is_tristate(const std::string& itype);
bool is_vector_gate_array(const std::string& itype);
bool is_buf_gate_array(const std::string& itype);
bool is_xor_gate_array(const std::string& itype);
bool is_gate_array(const std::string& itype);
bool is_vector_gate(const std::string& itype);
bool is_buf_gate(const std::string& itype);
bool is_xor_gate(const std::string& itype);
bool is_gate(const std::string& itype);
bool is_compound_gate(const std::string& itype);
bool has_vector_inputs(const std::string& itype);

// create_instance_header (udevices.c:1756-1803).
std::optional<InstanceHdr> create_instance_header(const std::string& line);

// skip_past_words (udevices.c:4119-4132): index into `start`.
std::size_t skip_past_words(const std::string& start, int count);

// udevices.c:2822-3017
void extract_model_param(const std::string& rem, const std::string& param_name,
                         std::string& buf);
TimingData create_min_typ_max(const std::string& prefix, const std::string& rem);
const std::string* get_estimate(const TimingData& tdp);
std::string get_zero_rise_fall();

// The .subckt line without its optional: section (udevices.c:853-877,
// inpcompat.c:524-545).
std::string remove_optional_section(const std::string& subckt_line);

// Xlator helpers (udevices.c:643-780).
XlateData create_xlate(const std::string& translated, const std::string& delays,
                       const std::string& utype, const std::string& xspice,
                       const std::string& tmodel, const std::string& mname);
inline XlateData create_xlate_translated(const std::string& translated) {
    return create_xlate(translated, "", "", "", "", "");
}
inline XlateData create_xlate_instance(const std::string& translated, const std::string& xspice,
                                       const std::string& tmodel, const std::string& mname) {
    return create_xlate(translated, "", "", xspice, tmodel, mname);
}
inline XlateData create_xlate_model(const std::string& delays, const std::string& utype,
                                    const std::string& xspice, const std::string& tmodel) {
    return create_xlate("", delays, utype, xspice, tmodel, "");
}
inline void add_xlator(Xlator& xp, XlateData x) { xp.items.push_back(std::move(x)); }
inline void append_xlator(Xlator& dest, const Xlator& src) {
    for (const auto& x : src.items) dest.items.push_back(x);
}
const XlateData* find_tmodel_in_xlator(const XlateData& x, const Xlator& xlp);

}  // namespace neospice::udevices::detail
