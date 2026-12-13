// Reader for the event-trace goldens written by the ngspice 47 reference
// build (scripts/ngspice47-evt-trace.patch, evttrace.c): one JSON object per
// line, key "r" is the record type, "n" the sequence number. Doubles are
// strings in C99 "%a" form; digital values are two-character strings.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace neospice::test::evt_trace {

// A parsed JSON value. Numbers keep their source text.
class Value {
public:
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Kind kind() const { return kind_; }
    bool is_null() const { return kind_ == Kind::Null; }
    bool boolean() const;
    long integer() const;            // Number
    const std::string& str() const;  // String or Number text
    // A "%a" hex-float string (or a JSON number) as a double.
    double real() const;
    const std::vector<Value>& array() const;
    bool has(std::string_view key) const;
    const Value& operator[](std::string_view key) const;  // throws if absent
    const std::vector<std::pair<std::string, Value>>& members() const;

    // Compact JSON text of the value (keys in source order).
    std::string dump() const;

    static Value parse(std::string_view text);

private:
    friend class Parser;
    Kind kind_ = Kind::Null;
    bool b_ = false;
    std::string s_;
    std::vector<Value> a_;
    std::vector<std::pair<std::string, Value>> o_;
};

// One trace record.
struct Record {
    Value v;
    const std::string& type() const { return v["r"].str(); }
    long seq() const { return v["n"].integer(); }
    const Value& operator[](std::string_view key) const { return v[key]; }
    bool has(std::string_view key) const { return v.has(key); }
};

// Reads a .jsonl or .jsonl.gz trace (gzip through `gzip -dc`). Throws
// std::runtime_error when the file cannot be read or a line does not parse.
std::vector<Record> read_trace(const std::string& path);

// Record kinds written only by the transient hooks of the trace patch (set_break,
// clr_break, temp_bkpt, perm_bkpt, trunc). Replays that do not drive breakpoints skip them.
bool is_transient_only_kind(std::string_view type);

// Record kinds written only by the `.dc`, AC and noise hooks of the trace patch (dc_point,
// dc_niiter, dc_evtop, ac_op, noise_op, ac_point, noise_point). Their `analysis` and
// `history` records are the ones of the other analyses with the names "dc", "ac", "noise".
bool is_analysis_kind(std::string_view type);

// Exact bit comparison of two "%a" strings via their double values.
bool same_double(const Value& a, const Value& b);

}  // namespace neospice::test::evt_trace
