#include "evt_trace.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace neospice::test::evt_trace {

class Parser {
public:
    explicit Parser(std::string_view t) : t_(t) {}

    Value parse_all() {
        Value v = value();
        ws();
        if (p_ != t_.size()) fail("trailing text");
        return v;
    }

private:
    std::string_view t_;
    std::size_t p_ = 0;

    [[noreturn]] void fail(const char* what) const {
        throw std::runtime_error(std::string("evt_trace: JSON ") + what + " at offset " +
                                 std::to_string(p_));
    }
    void ws() {
        while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\r' || t_[p_] == '\n'))
            ++p_;
    }
    bool lit(const char* s) {
        std::size_t n = std::strlen(s);
        if (t_.substr(p_, n) == s) {
            p_ += n;
            return true;
        }
        return false;
    }
    std::string string() {
        if (t_[p_] != '"') fail("expected string");
        ++p_;
        std::string out;
        while (p_ < t_.size() && t_[p_] != '"') {
            char c = t_[p_++];
            if (c == '\\') {
                if (p_ >= t_.size()) fail("bad escape");
                char e = t_[p_++];
                switch (e) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    unsigned code = static_cast<unsigned>(
                        std::strtoul(std::string(t_.substr(p_, 4)).c_str(), nullptr, 16));
                    p_ += 4;
                    if (code < 0x80) {
                        out += static_cast<char>(code);
                    } else if (code < 0x800) {
                        out += static_cast<char>(0xC0 | (code >> 6));
                        out += static_cast<char>(0x80 | (code & 0x3F));
                    } else {
                        out += static_cast<char>(0xE0 | (code >> 12));
                        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (code & 0x3F));
                    }
                    break;
                }
                default: out += e; break;
                }
            } else {
                out += c;
            }
        }
        if (p_ >= t_.size()) fail("unterminated string");
        ++p_;
        return out;
    }
    Value value() {
        ws();
        if (p_ >= t_.size()) fail("unexpected end");
        Value v;
        char c = t_[p_];
        if (c == '{') {
            ++p_;
            v.kind_ = Value::Kind::Object;
            ws();
            if (t_[p_] == '}') {
                ++p_;
                return v;
            }
            for (;;) {
                ws();
                std::string key = string();
                ws();
                if (t_[p_] != ':') fail("expected ':'");
                ++p_;
                v.o_.emplace_back(std::move(key), value());
                ws();
                if (t_[p_] == ',') {
                    ++p_;
                    continue;
                }
                if (t_[p_] == '}') {
                    ++p_;
                    break;
                }
                fail("expected ',' or '}'");
            }
        } else if (c == '[') {
            ++p_;
            v.kind_ = Value::Kind::Array;
            ws();
            if (t_[p_] == ']') {
                ++p_;
                return v;
            }
            for (;;) {
                v.a_.push_back(value());
                ws();
                if (t_[p_] == ',') {
                    ++p_;
                    continue;
                }
                if (t_[p_] == ']') {
                    ++p_;
                    break;
                }
                fail("expected ',' or ']'");
            }
        } else if (c == '"') {
            v.kind_ = Value::Kind::String;
            v.s_ = string();
        } else if (lit("true")) {
            v.kind_ = Value::Kind::Bool;
            v.b_ = true;
        } else if (lit("false")) {
            v.kind_ = Value::Kind::Bool;
            v.b_ = false;
        } else if (lit("null")) {
            v.kind_ = Value::Kind::Null;
        } else {
            std::size_t start = p_;
            while (p_ < t_.size() && (std::strchr("+-0123456789.eE", t_[p_]) != nullptr)) ++p_;
            if (p_ == start) fail("unexpected character");
            v.kind_ = Value::Kind::Number;
            v.s_ = std::string(t_.substr(start, p_ - start));
        }
        return v;
    }
};

bool Value::boolean() const {
    if (kind_ != Kind::Bool) throw std::runtime_error("evt_trace: not a bool: " + dump());
    return b_;
}

long Value::integer() const {
    if (kind_ != Kind::Number) throw std::runtime_error("evt_trace: not a number: " + dump());
    return std::strtol(s_.c_str(), nullptr, 10);
}

const std::string& Value::str() const {
    if (kind_ != Kind::String && kind_ != Kind::Number)
        throw std::runtime_error("evt_trace: not a string: " + dump());
    return s_;
}

double Value::real() const {
    if (kind_ != Kind::String && kind_ != Kind::Number)
        throw std::runtime_error("evt_trace: not a double: " + dump());
    char* end = nullptr;
    double d = std::strtod(s_.c_str(), &end);
    if (end == s_.c_str()) throw std::runtime_error("evt_trace: bad double '" + s_ + "'");
    return d;
}

const std::vector<Value>& Value::array() const {
    if (kind_ != Kind::Array) throw std::runtime_error("evt_trace: not an array: " + dump());
    return a_;
}

bool Value::has(std::string_view key) const {
    for (const auto& m : o_)
        if (m.first == key) return true;
    return false;
}

const Value& Value::operator[](std::string_view key) const {
    for (const auto& m : o_)
        if (m.first == key) return m.second;
    if (kind_ != Kind::Object) throw std::runtime_error("evt_trace: not an object");
    throw std::runtime_error("evt_trace: missing key '" + std::string(key) + "' in " + dump());
}

const std::vector<std::pair<std::string, Value>>& Value::members() const { return o_; }

std::string Value::dump() const {
    switch (kind_) {
    case Kind::Null: return "null";
    case Kind::Bool: return b_ ? "true" : "false";
    case Kind::Number: return s_;
    case Kind::String: return "\"" + s_ + "\"";
    case Kind::Array: {
        std::string out = "[";
        for (std::size_t i = 0; i < a_.size(); ++i) {
            if (i) out += ",";
            out += a_[i].dump();
        }
        return out + "]";
    }
    case Kind::Object: {
        std::string out = "{";
        for (std::size_t i = 0; i < o_.size(); ++i) {
            if (i) out += ",";
            out += "\"" + o_[i].first + "\":" + o_[i].second.dump();
        }
        return out + "}";
    }
    }
    return {};
}

Value Value::parse(std::string_view text) { return Parser(text).parse_all(); }

std::vector<Record> read_trace(const std::string& path) {
    std::string text;
    bool gz = path.size() > 3 && path.compare(path.size() - 3, 3, ".gz") == 0;
    if (gz) {
        std::string cmd = "gzip -dc '" + path + "'";
        FILE* pipe = popen(cmd.c_str(), "r");
        if (!pipe) throw std::runtime_error("evt_trace: cannot run gzip for " + path);
        char buf[65536];
        std::size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, pipe)) > 0) text.append(buf, n);
        int rc = pclose(pipe);
        if (rc != 0) throw std::runtime_error("evt_trace: gzip failed for " + path);
    } else {
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error("evt_trace: cannot open " + path);
        std::ostringstream ss;
        ss << in.rdbuf();
        text = ss.str();
    }
    std::vector<Record> out;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string_view line(text.data() + start, end - start);
        if (!line.empty()) out.push_back(Record{Value::parse(line)});
        start = end + 1;
    }
    return out;
}

bool same_double(const Value& a, const Value& b) {
    if (a.is_null() || b.is_null()) return a.is_null() && b.is_null();
    double x = a.real();
    double y = b.real();
    return std::memcmp(&x, &y, sizeof x) == 0;
}

bool is_transient_only_kind(std::string_view type) {
    return type == "set_break" || type == "clr_break" || type == "temp_bkpt" ||
           type == "perm_bkpt" || type == "trunc";
}

bool is_analysis_kind(std::string_view type) {
    return type == "dc_point" || type == "dc_niiter" || type == "dc_evtop" ||
           type == "ac_op" || type == "noise_op" || type == "ac_point" ||
           type == "noise_point";
}

}  // namespace neospice::test::evt_trace
