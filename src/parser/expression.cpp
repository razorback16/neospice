#include "parser/expression.hpp"
#include "parser/tokenizer.hpp"
#include "core/types.hpp"
#include "core/timestep.hpp"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <stdexcept>
#include <unordered_set>
#include <vector>
#include <algorithm>

namespace neospice {

namespace {

thread_local std::mt19937 tls_rng{std::random_device{}()};
thread_local std::normal_distribution<double> tls_normal{0.0, 1.0};
thread_local std::uniform_real_distribution<double> tls_uniform{-1.0, 1.0};

thread_local NumparamMode tls_numparam_mode{};

thread_local std::uint64_t tls_draws = 0;
double gauss0() { ++tls_draws; return tls_normal(tls_rng); }
double uniform_minus1_plus1() { ++tls_draws; return tls_uniform(tls_rng); }

// End of the number token that starts at `start` (a digit or '.'): the
// mantissa, its exponent and the scale suffix letters, so "1.5e-3", "1n" and
// "2meg" are each one token. ngspice 47 reads a number and its suffix as one
// token before any name is looked up: numparam fetchnumber (xpressn.c) swallows
// the unit letters after sscanf, and inp_modify_exp (inpcom.c) skips the
// letters after INPevaluate. The suffix letters are therefore never a
// parameter name.
size_t number_token_end(const std::string& text, size_t start) {
    size_t pos = start;
    while (pos < text.size()) {
        const char ch = text[pos];
        if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '.') {
            ++pos;
        } else if ((ch == '+' || ch == '-') && pos > start &&
                   (text[pos - 1] == 'e' || text[pos - 1] == 'E')) {
            ++pos;
        } else {
            break;
        }
    }
    return pos;
}

// A number token starts here: a digit, or a '.' before a digit. A '.' before
// a letter belongs to a dotted hierarchical name such as x1.r2.
bool number_token_starts(const std::string& text, size_t pos) {
    const auto digit = [&](size_t i) {
        return i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]));
    };
    return digit(pos) || (pos < text.size() && text[pos] == '.' && digit(pos + 1));
}

// ---------------------------------------------------------------------------
// Recursive-descent expression parser
// ---------------------------------------------------------------------------
// Grammar (lowest to highest precedence), following ngspice 47 numparam
// formula() and fetchoperator() (frontend/numparam/xpressn.c):
//   ternary        : logical_or [ '?' ternary ':' ternary ]
//   logical_or     : logical_and ( '|' logical_and )*
//   logical_and    : equality ( '&' equality )*
//   equality       : relational ( ('==' | '!=') relational )*
//   relational     : additive ( ('<' | '<=' | '>' | '>=') additive )*
//   additive       : [ '+' | '-' ] multiplicative ( ('+' | '-') multiplicative )*
//                    (the leading sign only at the start of a formula)
//   multiplicative : power ( ('*' | '/') power )*
//   power          : unary ( ('^' | '**') unary )*   (left-associative)
//   unary          : ('+' | '-' | '~') unary | primary
//   primary        : '(' ternary ')'
//                  | number
//                  | identifier '(' arg_list ')'    -- function call
//                  | identifier                      -- parameter lookup
//
// numparam has no XOR operator: fetchoperator() maps '**' to '^', and both
// are power at precedence level 2, above '*' and '/' (level 3). formula()
// reduces every pending operator of the same or lower level before it
// pushes the next one, so 2^3^2 is (2^3)^2 = 64. A '-' at the start of a
// formula is the level-4 binary minus against an empty accumulator, so
// -2^2 is 0-(2^2) = -4. A '-' after a binary operator negates the number
// that follows it before any operator runs, so 2*-3^2 is 2*((-3)^2) = 18.

class ExprParser {
public:
    // numparam_comma_groups: a parenthesised comma group is numparam's.
    // numparam_functions: function calls and '^' follow numparam
    // (xpressn.c) instead of the behavioral-source parser.
    ExprParser(const std::string& expr,
               const std::unordered_map<std::string, double>& params,
               bool numparam_comma_groups = true,
               bool numparam_functions = true)
        : expr_(expr), params_(params), pos_(0),
          numparam_comma_groups_(numparam_comma_groups),
          numparam_functions_(numparam_functions),
          mode_(tls_numparam_mode) {}

    double parse() {
        skip_ws();
        double result = parse_ternary();
        skip_ws();
        if (pos_ < expr_.size()) {
            throw ParseError("Unexpected character in expression: '" +
                             std::string(1, expr_[pos_]) + "'");
        }
        return result;
    }

    // Parse one complete top-level expression and leave the rest unread,
    // as ngspice's INPgetTree grammar does (see eval_temperature_expression).
    double parse_prefix() {
        skip_ws();
        return parse_ternary();
    }

private:
    const std::string& expr_;
    const std::unordered_map<std::string, double>& params_;
    size_t pos_;
    bool numparam_comma_groups_;
    bool numparam_functions_;
    NumparamMode mode_;

    void skip_ws() {
        while (pos_ < expr_.size() && std::isspace(static_cast<unsigned char>(expr_[pos_])))
            ++pos_;
    }

    char peek() {
        skip_ws();
        return pos_ < expr_.size() ? expr_[pos_] : '\0';
    }

    // cond '?' a ':' b. ngspice 47 numparam fetchoperator() gives '?' level 9
    // and ':' level 8, above OR (7), so the condition is a whole logical_or
    // expression; formula() then selects a when cond != 0 and b otherwise.
    // A conditional in the else operand chains to the right:
    // a ? b : c ? d : e is a ? b : (c ? d : e) (xpressn.c formula(), the
    // first-of-triple 'x' operator).
    double parse_ternary() {
        double cond = parse_logical_or();
        if (peek() != '?') return cond;
        ++pos_;
        double then_val = parse_ternary();
        if (peek() != ':')
            throw ParseError("Expected ':' after '?' in expression");
        ++pos_;
        double else_val = parse_ternary();
        return cond != 0.0 ? then_val : else_val;
    }

    double parse_logical_or() {
        double left = parse_logical_and();
        while (peek() == '|') {
            ++pos_;
            if (pos_ < expr_.size() && expr_[pos_] == '|') ++pos_;  // '||' (xpressn.c)
            double right = parse_logical_and();
            left = (left != 0.0 || right != 0.0) ? 1.0 : 0.0;
        }
        return left;
    }

    double parse_logical_and() {
        double left = parse_equality();
        while (peek() == '&') {
            ++pos_;
            if (pos_ < expr_.size() && expr_[pos_] == '&') ++pos_;  // '&&' (xpressn.c)
            double right = parse_equality();
            left = (left != 0.0 && right != 0.0) ? 1.0 : 0.0;
        }
        return left;
    }

    double parse_equality() {
        double left = parse_relational();
        while (true) {
            skip_ws();
            if (pos_ + 1 < expr_.size()) {
                if (expr_[pos_] == '=' && expr_[pos_ + 1] == '=') {
                    pos_ += 2;
                    left = (left == parse_relational()) ? 1.0 : 0.0;
                } else if (expr_[pos_] == '!' && expr_[pos_ + 1] == '=') {
                    pos_ += 2;
                    left = (left != parse_relational()) ? 1.0 : 0.0;
                } else break;
            } else break;
        }
        return left;
    }

    double parse_relational() {
        double left = parse_additive();
        while (true) {
            skip_ws();
            if (pos_ < expr_.size()) {
                if (expr_[pos_] == '<') {
                    if (pos_ + 1 < expr_.size() && expr_[pos_ + 1] == '=') {
                        pos_ += 2;
                        left = (left <= parse_additive()) ? 1.0 : 0.0;
                    } else {
                        ++pos_;
                        left = (left < parse_additive()) ? 1.0 : 0.0;
                    }
                } else if (expr_[pos_] == '>') {
                    if (pos_ + 1 < expr_.size() && expr_[pos_ + 1] == '=') {
                        pos_ += 2;
                        left = (left >= parse_additive()) ? 1.0 : 0.0;
                    } else {
                        ++pos_;
                        left = (left > parse_additive()) ? 1.0 : 0.0;
                    }
                } else break;
            } else break;
        }
        return left;
    }

    // True when pos_ is at the start of a formula: the start of the text,
    // or just after '(' or ',' (numparam evaluates each parenthesised
    // sub-formula and each function argument with its own formula() call).
    bool at_formula_start() const {
        size_t i = pos_;
        while (i > 0 && std::isspace(static_cast<unsigned char>(expr_[i - 1]))) --i;
        return i == 0 || expr_[i - 1] == '(' || expr_[i - 1] == ',';
    }

    double parse_additive() {
        // A sign that opens a formula is formula()'s level-4 binary operator
        // applied to the zero accumulator, so it covers the whole
        // multiplicative term that follows: -2^2 is -(2^2).
        double left;
        const bool start = at_formula_start();
        char c0 = peek();
        if (start && c0 == '-') { ++pos_; left = -parse_multiplicative(); }
        else if (start && c0 == '+') { ++pos_; left = parse_multiplicative(); }
        else left = parse_multiplicative();
        while (true) {
            char c = peek();
            if (c == '+') { ++pos_; left += parse_multiplicative(); }
            else if (c == '-') { ++pos_; left -= parse_multiplicative(); }
            else break;
        }
        return left;
    }

    double parse_multiplicative() {
        double left = parse_power();
        while (true) {
            char c = peek();
            if (c == '*') {
                // Peek ahead for '**' — if so, stop (handled by parse_power)
                if (pos_ + 1 < expr_.size() && expr_[pos_ + 1] == '*') break;
                ++pos_;
                left *= parse_power();
            } else if (c == '/') {
                ++pos_;
                left /= parse_power();
            } else {
                break;
            }
        }
        return left;
    }

    // '^' and '**' are one left-associative operator: a^b^c == (a^b)^c.
    // operate() (xpressn.c) evaluates it as pow(fabs(x), y) outside the
    // HSPICE and LTspice compatibility modes.
    double power_operator(double x, double y) const {
        if (numparam_functions_ && mode_.hspice) {
            if (x < 0) return std::pow(x, std::round(y));
            if (x == 0) return 0.0;
            return std::pow(x, y);
        }
        if (numparam_functions_ && mode_.ltspice) {
            if (x >= 0) return std::pow(x, y);
            // An exponent within 10 ULPs of an integer is rounded so that pow
            // does not fail; any other exponent of a negative base is 0.
            if (almost_equal_ulps(std::nearbyint(y), y, 10))
                return std::pow(x, std::round(y));
            return 0.0;
        }
        return std::pow(std::fabs(x), y);
    }

    double parse_power() {
        double base = parse_unary();
        while (true) {
            skip_ws();
            if (pos_ < expr_.size() && expr_[pos_] == '^') {
                pos_ += 1;
            } else if (pos_ + 1 < expr_.size() && expr_[pos_] == '*' &&
                       expr_[pos_ + 1] == '*') {
                pos_ += 2;
            } else {
                break;
            }
            base = power_operator(base, parse_unary());
        }
        return base;
    }

    double parse_unary() {
        char c = peek();
        if (c == '+') { ++pos_; return parse_unary(); }
        if (c == '-') { ++pos_; return -parse_unary(); }
        if (c == '~') { ++pos_; return parse_unary() != 0.0 ? 0.0 : 1.0; }
        return parse_primary();
    }

    // Parse a comma-separated argument list and return the values.
    // Assumes we are positioned after the opening '('.
    std::vector<double> parse_arg_list() {
        std::vector<double> args;
        skip_ws();
        if (peek() == ')') {
            ++pos_;  // empty arg list
            return args;
        }
        args.push_back(parse_ternary());
        while (true) {
            skip_ws();
            if (peek() == ',') {
                ++pos_;
                args.push_back(parse_ternary());
            } else {
                break;
            }
        }
        skip_ws();
        if (peek() != ')') {
            throw ParseError("Missing closing parenthesis in function call");
        }
        ++pos_;
        return args;
    }

    // A call under numparam's function table. formula() (xpressn.c) reads the
    // comma-separated arguments into v (first), w (second of three) and u
    // (last): v starts at 1 and w at 0, so f(u) is f(1, 0, u) and f(v, u) is
    // f(v, 0, u); mathfunction(f, v, u) then ignores w. A fourth argument is a
    // syntax error.
    double call_numparam_function(const std::string& name,
                                  const std::vector<double>& args) {
        std::string lname = name;
        std::transform(lname.begin(), lname.end(), lname.begin(), ::tolower);
        if (args.empty())
            throw ParseError("Expression err: function " + name + " has no argument");
        if (args.size() > 3) throw ParseError("Syntax error: letter [,]");

        // ngspice 47 pspice_compat() (inpcompat.c) adds .func macros for these
        // names; inp_expand_macros_in_deck expands them in .param lines, and a
        // call with another argument count is fatal ("parameter mismatch for
        // function call"). Without the macros they are no numparam function:
        // fetchnumentry reports the name as an undefined parameter.
        const auto macro = [&](size_t arity) {
            if (args.size() != arity)
                throw ParseError("parameter mismatch for function call: " + name);
        };
        if (mode_.pspice_macros) {
            if (lname == "limit") {
                macro(3);
                // .func limit(x, a, b) { ternary_fcn(a > b, max(min(x, a), b),
                //                                    max(min(x, b), a)) }
                const double x = args[0], a = args[1], b = args[2];
                return a > b ? std::max(std::min(x, a), b)
                             : std::max(std::min(x, b), a);
            }
            if (lname == "pwr") {  // .func pwr(x, a) { pow(x, a) }
                macro(2);
                return std::pow(args[0], args[1]);
            }
            if (lname == "pwrs") {
                // 47 defines .func pwrs(x, a) { sgn(x) * pow(x, a) }, a proven
                // defect (tools/ngspice47_corpus_defects.json); the PSpice
                // definition is kept, as for the behavioral-source pwrs.
                macro(2);
                return std::copysign(std::pow(std::abs(args[0]), args[1]), args[0]);
            }
            if (lname == "stp") {  // .func stp(x) { u(x) }, and no u() exists
                macro(1);
                throw ParseError("Undefined parameter [u]");
            }
            if (lname == "if") {  // .func if(a, b, c) { ternary_fcn(a, b, c) }
                macro(3);
                return args[0] != 0.0 ? args[1] : args[2];
            }
            if (lname == "int") {  // .func int(x) { sgn(x)*floor(abs(x)) }
                macro(1);
                return std::trunc(args[0]);
            }
        }

        const double u = args.back();
        const double v = args.size() >= 2 ? args[0] : 1.0;
        const double w = args.size() == 3 ? args[1] : 0.0;
        if (lname == "sqr") return u * u;
        if (lname == "sqrt") return std::sqrt(u);
        if (lname == "sin") return std::sin(u);
        if (lname == "cos") return std::cos(u);
        if (lname == "exp") return std::exp(u);
        if (lname == "ln" || lname == "log") return std::log(u);
        if (lname == "arctan" || lname == "atan") return std::atan(u);
        if (lname == "abs") return std::fabs(u);
        if (lname == "pow") return std::pow(v, u);
        if (lname == "pwr") return std::pow(std::fabs(v), u);
        if (lname == "max") return u > v ? u : v;
        if (lname == "min") return u < v ? u : v;
        if (lname == "int") return std::trunc(u);
        if (lname == "nint") return std::nearbyint(u);
        if (lname == "log10") return std::log10(u);
        if (lname == "sinh") return std::sinh(u);
        if (lname == "cosh") return std::cosh(u);
        if (lname == "tanh") return std::tanh(u);
        if (lname == "sgn") return u > 0 ? 1.0 : (u == 0 ? 0.0 : -1.0);
        if (lname == "ceil") return std::ceil(u);
        if (lname == "floor") return std::floor(u);
        if (lname == "asin") return std::asin(u);
        if (lname == "acos") return std::acos(u);
        if (lname == "asinh") return std::asinh(u);
        if (lname == "acosh") return std::acosh(u);
        if (lname == "atanh") return std::atanh(u);
        if (lname == "tan") return std::tan(u);
        if (lname == "ternary_fcn") return v != 0.0 ? w : u;
        if (lname == "limit") {
            // limit(nominal, abs_variation) = nominal +- abs_variation, the
            // sign taken from drand().
            return v + (uniform_minus1_plus1() > 0 ? u : -u);
        }
        if (lname == "gauss" || lname == "agauss") {
            // Its gauss()/agauss() return the nominal value when the
            // variation or sigma is not positive, so GAUSS(0.01) is exactly 1.
            const double nominal = v, variation = w, sigma = u;
            if (variation <= 0.0 || sigma <= 0.0) return nominal;
            double stdvar = lname == "gauss" ? nominal * variation / sigma
                                             : variation / sigma;
            return nominal + stdvar * gauss0();
        }
        if (lname == "unif") return v * (1.0 + u * uniform_minus1_plus1());
        if (lname == "aunif") return v + u * uniform_minus1_plus1();
        // pwrs, stp, if, atan2, table and every other name is no numparam
        // function.
        throw ParseError("Undefined parameter [" + lname + "]");
    }

    double call_function(const std::string& name, const std::vector<double>& args) {
        if (numparam_functions_) return call_numparam_function(name, args);
        auto require = [&](size_t n) {
            if (args.size() != n)
                throw ParseError("Function " + name + " requires " +
                                 std::to_string(n) + " argument(s)");
        };
        // Normalise to lower-case for matching
        std::string lname = name;
        std::transform(lname.begin(), lname.end(), lname.begin(), ::tolower);

        if (lname == "sqrt")   { require(1); return std::sqrt(args[0]); }
        if (lname == "abs")    { require(1); return std::abs(args[0]); }
        if (lname == "log")    { require(1); return std::log(args[0]); }
        // ngspice maps BOTH `ln` and `log` to natural log (PTlog); see
        // spicelib/parser/inpptree.c. Keep them identical here.
        if (lname == "ln")     { require(1); return std::log(args[0]); }
        if (lname == "log10")  { require(1); return std::log10(args[0]); }
        if (lname == "exp")    { require(1); return std::exp(args[0]); }
        if (lname == "sin")    { require(1); return std::sin(args[0]); }
        if (lname == "cos")    { require(1); return std::cos(args[0]); }
        if (lname == "min")    { require(2); return std::min(args[0], args[1]); }
        if (lname == "max")    { require(2); return std::max(args[0], args[1]); }
        if (lname == "pow")    { require(2); return std::pow(args[0], args[1]); }
        if (lname == "if") {
            if (args.size() != 3)
                throw ParseError("Function if() requires 3 arguments");
            // SPICE convention varies; we use cond > 0 as true.
            return (args[0] > 0.0) ? args[1] : args[2];
        }
        if (lname == "gauss" || lname == "agauss") {
            // ngspice 47 numparam formula() (xpressn.c) starts the operands
            // at v=1, w=0 and fills them from the comma-separated arguments:
            // f(u) is f(1,0,u), f(v,u) is f(v,0,u). Its gauss()/agauss()
            // return the nominal value when the variation or sigma is not
            // positive, so GAUSS(0.01) is exactly 1.
            if (args.empty() || args.size() > 3)
                throw ParseError("Function " + name + " requires 1 to 3 argument(s)");
            double nominal = 1.0, variation = 0.0, sigma = args.back();
            if (args.size() >= 2) nominal = args[0];
            if (args.size() == 3) variation = args[1];
            if (variation <= 0.0 || sigma <= 0.0) return nominal;
            double stdvar = lname == "gauss" ? nominal * variation / sigma
                                             : variation / sigma;
            return nominal + stdvar * gauss0();
        }
        if (lname == "unif") {
            require(2);
            double nominal = args[0], rel_var = args[1];
            return nominal * (1.0 + rel_var * uniform_minus1_plus1());
        }
        if (lname == "aunif") {
            require(2);
            double nominal = args[0], abs_var = args[1];
            return nominal + abs_var * uniform_minus1_plus1();
        }
        // PSpice functions
        if (lname == "limit") {
            if (args.size() != 3)
                throw ParseError("Function limit() requires 3 arguments");
            // ngspice 47 pspice_compat() (frontend/inpcompat.c) defines
            //   .func limit(x, a, b) { ternary_fcn(a > b, max(min(x, a), b),
            //                                      max(min(x, b), a)) }
            // and expands it in .param lines too, so either bound order
            // clamps. This is the same rule as the ASRC LIMIT node.
            const double x = args[0], a = args[1], b = args[2];
            return a > b ? std::max(std::min(x, a), b)
                         : std::max(std::min(x, b), a);
        }
        if (lname == "stp") { require(1); return args[0] > 0.0 ? 1.0 : 0.0; }
        if (lname == "pwr") { require(2); return std::pow(std::abs(args[0]), args[1]); }
        if (lname == "pwrs") {
            require(2);
            return std::copysign(std::pow(std::abs(args[0]), args[1]), args[0]);
        }
        if (lname == "sgn") {
            require(1);
            return (args[0] > 0.0) ? 1.0 : (args[0] < 0.0 ? -1.0 : 0.0);
        }
        if (lname == "atan2") { require(2); return std::atan2(args[0], args[1]); }
        if (lname == "tan") { require(1); return std::tan(args[0]); }
        if (lname == "asin") { require(1); return std::asin(args[0]); }
        if (lname == "acos") { require(1); return std::acos(args[0]); }
        if (lname == "atan") { require(1); return std::atan(args[0]); }
        if (lname == "sinh") { require(1); return std::sinh(args[0]); }
        if (lname == "cosh") { require(1); return std::cosh(args[0]); }
        if (lname == "tanh") { require(1); return std::tanh(args[0]); }
        if (lname == "table") {
            if (args.size() < 3 || (args.size() - 1) % 2 != 0)
                throw ParseError("Function table() requires odd number of args >= 3");
            double x = args[0];
            // Build pairs and do linear interpolation with endpoint clamping
            size_t n = (args.size() - 1) / 2;
            if (x <= args[1]) return args[2];
            if (x >= args[args.size() - 2]) return args[args.size() - 1];
            for (size_t i = 0; i < n - 1; ++i) {
                double x0 = args[1 + 2*i], y0 = args[2 + 2*i];
                double x1 = args[1 + 2*(i+1)], y1 = args[2 + 2*(i+1)];
                if (x >= x0 && x <= x1) {
                    double t = (x - x0) / (x1 - x0);
                    return y0 + t * (y1 - y0);
                }
            }
            return args[args.size() - 1]; // fallback
        }
        throw ParseError("Unknown function: " + name);
    }

    double parse_primary() {
        skip_ws();
        if (pos_ >= expr_.size()) {
            throw ParseError("Unexpected end of expression");
        }

        char c = expr_[pos_];

        // Parenthesized sub-expression
        if (c == '(') {
            ++pos_;
            double val = parse_ternary();
            skip_ws();
            // numparam formula() (xpressn.c) splits a parenthesised group at
            // its first and last top-level commas and evaluates each part
            // with its own formula() call; without a function name the group
            // is the last part, so (1,2) is 2 and (0, 13, 0) is 0. A middle
            // part that still holds a comma, as in (1,2,3,4), is a syntax
            // error. The B-source grammar of TEMPER expressions has no such
            // group.
            for (int commas = 0; numparam_comma_groups_ && peek() == ','; ++commas) {
                if (commas == 2) throw ParseError("Syntax error: letter [,]");
                ++pos_;
                val = parse_ternary();
                skip_ws();
            }
            if (pos_ >= expr_.size() || expr_[pos_] != ')') {
                throw ParseError("Missing closing parenthesis");
            }
            ++pos_;
            return val;
        }

        // Number (digit or '.')
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
            size_t start = pos_;
            pos_ = number_token_end(expr_, start);
            std::string numstr = expr_.substr(start, pos_ - start);
            return parse_numparam_number(numstr);
        }

        // Identifier: parameter name or function call
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t start = pos_;
            while (pos_ < expr_.size() &&
                   (std::isalnum(static_cast<unsigned char>(expr_[pos_])) || expr_[pos_] == '_'))
                ++pos_;
            std::string name = expr_.substr(start, pos_ - start);

            skip_ws();
            // Check for function call
            if (pos_ < expr_.size() && expr_[pos_] == '(') {
                ++pos_;  // consume '('
                auto args = parse_arg_list();
                return call_function(name, args);
            }

            // Parameter lookup — SPICE is case-insensitive; normalise to lowercase
            std::string lname = name;
            std::transform(lname.begin(), lname.end(), lname.begin(), ::tolower);
            auto it = params_.find(lname);
            if (it == params_.end()) {
                // Built-in constants. ngspice's .param/B-source evaluator
                // (inpptree.c) predefines exactly `e` and `pi`; a user param of
                // the same name takes precedence (handled by the lookup above).
                if (lname == "pi") return M_PI;
                if (lname == "e")  return M_E;
                // numparam fetchnumentry() (ngspice 47 xpressn.c) fails the
                // deck on an undefined name. Substituting a value would run a
                // different circuit from the one the netlist describes.
                throw ParseError("Undefined parameter [" + lname + "]");
            }
            return it->second;
        }

        throw ParseError("Unexpected character in expression: '" +
                         std::string(1, c) + "'");
    }
};

// ---------------------------------------------------------------------------
// Dependency scanner — collects identifiers referenced in an expression
// that are NOT function names.
// ---------------------------------------------------------------------------
const std::unordered_set<std::string> kBuiltinFunctions = {
    "sqrt", "abs", "log", "log10", "exp", "sin", "cos",
    "min", "max", "pow", "if",
    "gauss", "agauss", "unif", "aunif",
    "limit", "stp", "pwr", "pwrs", "sgn", "atan2",
    "tan", "asin", "acos", "atan",
    "sinh", "cosh", "tanh", "table",
    "sqr", "ln", "arctan", "int", "nint", "ceil", "floor", "asinh", "acosh",
    "atanh", "ternary_fcn"
};

// ---------------------------------------------------------------------------
// Normalize brace grouping in an expression string.
//
// In SPICE, `{expr}` is a grouped sub-expression, exactly equivalent to
// `(expr)`, and braces may be NESTED — vendor MOSFET temperature formulas write
// e.g. VTO={2.1*{-0.0016*TEMP+1.04}}. The expression lexer only understands
// parentheses, so map every brace to the equivalent paren. (This previously
// stripped only the outermost pair; any inner `{` then aborted evaluation with
// "Unexpected character", and the parameter silently fell back to a wrong
// default — e.g. a MOSFET VTO collapsing toward 0 and conducting in cut-off.
// Regression: Expression.NestedBraces.)
std::string strip_braces(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '{') out.push_back('(');
        else if (c == '}') out.push_back(')');
        else out.push_back(c);
    }
    return out;
}

/// Return the set of parameter names referenced in `expr`.
std::unordered_set<std::string> scan_dependencies(const std::string& expr) {
    std::unordered_set<std::string> deps;
    size_t pos = 0;
    while (pos < expr.size()) {
        char c = expr[pos];
        // A number carries its scale suffix ("1.25u"); the suffix letters are
        // not a parameter reference even when a parameter has that name.
        // numparam's fetchnumber() (xpressn.c) reads them the same way.
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
            pos = number_token_end(expr, pos);
            continue;
        }
        // Skip whitespace and non-identifier chars
        if (!(std::isalpha(static_cast<unsigned char>(c)) || c == '_')) {
            ++pos;
            continue;
        }
        // Collect identifier
        size_t start = pos;
        while (pos < expr.size() &&
               (std::isalnum(static_cast<unsigned char>(expr[pos])) || expr[pos] == '_'))
            ++pos;
        std::string name = expr.substr(start, pos - start);
        // Skip whitespace after identifier
        size_t tmp = pos;
        while (tmp < expr.size() && std::isspace(static_cast<unsigned char>(expr[tmp]))) ++tmp;
        // If followed by '(' it's a function call — not a parameter reference
        if (tmp < expr.size() && expr[tmp] == '(') {
            pos = tmp;
            continue;
        }
        // Not a builtin function name used without '(' — add as dependency (lowercase for SPICE)
        std::string lname = name;
        std::transform(lname.begin(), lname.end(), lname.begin(), ::tolower);
        if (kBuiltinFunctions.find(lname) == kBuiltinFunctions.end()) {
            deps.insert(lname);
        }
    }
    return deps;
}

} // anonymous namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

namespace {

// .FUNC names that can reach themselves through calls in their bodies.
// Expanding such a function never terminates (ngspice recurses without
// bound on the same input), so expansion rejects it instead.
std::unordered_set<std::string> recursive_funcs(
        const std::unordered_map<std::string, FuncDef>& func_defs) {
    std::unordered_map<std::string, std::vector<std::string>> calls;
    for (const auto& [name, def] : func_defs) {
        auto& out = calls[name];
        const std::string& b = def.body;
        for (size_t i = 0; i < b.size();) {
            const auto c = static_cast<unsigned char>(b[i]);
            if (!(std::isalpha(c) || c == '_')) { ++i; continue; }
            size_t start = i;
            while (i < b.size() && (std::isalnum(static_cast<unsigned char>(b[i])) || b[i] == '_')) ++i;
            size_t j = i;
            while (j < b.size() && std::isspace(static_cast<unsigned char>(b[j]))) ++j;
            if (j >= b.size() || b[j] != '(') continue;
            std::string id = b.substr(start, i - start);
            std::transform(id.begin(), id.end(), id.begin(), ::tolower);
            if (func_defs.count(id)) out.push_back(std::move(id));
        }
    }
    // Iterative DFS with colors; every function on a cycle is recursive.
    std::unordered_map<std::string, int> color;  // 0 new, 1 on stack, 2 done
    std::unordered_set<std::string> recursive;
    for (const auto& [root, unused] : func_defs) {
        if (color[root]) continue;
        std::vector<std::pair<std::string, size_t>> stack{{root, 0}};
        color[root] = 1;
        while (!stack.empty()) {
            auto& [node, next] = stack.back();
            const auto& edges = calls[node];
            if (next == edges.size()) {
                color[node] = 2;
                stack.pop_back();
                continue;
            }
            const std::string callee = edges[next++];
            if (color[callee] == 1) {
                for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
                    recursive.insert(it->first);
                    if (it->first == callee) break;
                }
            } else if (color[callee] == 0) {
                color[callee] = 1;
                stack.emplace_back(callee, 0);
            }
        }
    }
    return recursive;
}

// Inlining stops with an error beyond this size, or once the characters
// moved by replacements exceed the work budget (each replacement shifts the
// rest of the string). Real vendor libraries stay far below both; exponential
// or recursive definitions reach them quickly.
constexpr size_t kMaxExpandedFuncChars = 16u << 20;
constexpr size_t kMaxExpansionWork = size_t(1) << 31;
// Replacements in one expression before recursion is checked.
constexpr size_t kRecursionCheckAfter = 256;

} // namespace

std::string expand_funcs(const std::string& expr,
                         const std::unordered_map<std::string, FuncDef>& func_defs) {
    if (func_defs.empty()) return expr;
    size_t replacements = 0, work = 0;
    bool recursion_checked = false;
    std::unordered_set<std::string> recursive;

    // Work on a lowercase copy for matching, but substitute in the original
    std::string result = expr;

    // Iterate until no more expansions happen (handles nested func calls).
    // Each pass strips one nesting level, so deeply-chained .FUNC definitions
    // (e.g. a -> b -> c -> ... 11+ deep in vendor MOSFET models) need more than
    // a handful of passes; the loop terminates early via the `expanded` flag.
    for (int pass = 0; pass < 64; ++pass) {
        bool expanded = false;
        for (const auto& [fname, fdef] : func_defs) {
            size_t pos = 0;
            // Build a lowercase version for case-insensitive matching
            std::string result_lower;
            result_lower.resize(result.size());
            std::transform(result.begin(), result.end(), result_lower.begin(), ::tolower);

            while ((pos = result_lower.find(fname, pos)) != std::string::npos) {
                // Ensure word boundary before the match
                if (pos > 0 && (std::isalnum(static_cast<unsigned char>(result[pos - 1])) ||
                                result[pos - 1] == '_')) {
                    pos += fname.size();
                    continue;
                }
                size_t after = pos + fname.size();
                // Ensure word boundary after the match (should be '(' or whitespace then '(')
                size_t paren_pos = after;
                while (paren_pos < result.size() && std::isspace(static_cast<unsigned char>(result[paren_pos])))
                    ++paren_pos;
                if (paren_pos >= result.size() || result[paren_pos] != '(') {
                    pos = after;
                    continue;
                }

                // Found func_name( — parse arguments respecting nested parens
                int depth = 1;
                size_t p = paren_pos + 1;
                std::vector<std::string> call_args;
                size_t arg_start = p;
                while (p < result.size() && depth > 0) {
                    if (result[p] == '(') ++depth;
                    else if (result[p] == ')') {
                        --depth;
                        if (depth == 0) break;
                    } else if (result[p] == ',' && depth == 1) {
                        call_args.push_back(result.substr(arg_start, p - arg_start));
                        arg_start = p + 1;
                    }
                    ++p;
                }
                if (depth != 0) {
                    // Unmatched parenthesis — skip
                    pos = p;
                    continue;
                }
                call_args.push_back(result.substr(arg_start, p - arg_start));

                if (call_args.size() != fdef.args.size()) {
                    pos = p + 1;
                    continue;
                }

                // Build the substituted body with a SINGLE simultaneous pass
                // over identifiers. Doing per-formal sequential passes is
                // unhygienic: substituting one formal arg's text (e.g. g ->
                // (V(g,s))) inserts characters (here, 's') that a later formal
                // pass would wrongly capture, corrupting the expression. We
                // instead scan the body once, and whenever an identifier
                // matches a formal parameter name, emit that formal's actual
                // argument verbatim (never re-scanning inserted argument text).
                const std::string& body = fdef.body;
                // Prepare trimmed, parenthesized replacements for each formal.
                std::unordered_map<std::string, std::string> arg_map;
                for (size_t i = 0; i < fdef.args.size(); ++i) {
                    std::string arg_val = call_args[i];
                    while (!arg_val.empty() && std::isspace(static_cast<unsigned char>(arg_val.front())))
                        arg_val.erase(0, 1);
                    while (!arg_val.empty() && std::isspace(static_cast<unsigned char>(arg_val.back())))
                        arg_val.pop_back();
                    arg_map[fdef.args[i]] = "(" + arg_val + ")";
                }
                std::string sub_body;
                sub_body.reserve(body.size() * 2);
                size_t bp = 0;
                while (bp < body.size()) {
                    char c = body[bp];
                    // ngspice 47 search_func_arg (inpcom.c) replaces a formal
                    // only after an operator, a space, ',' or '=', so the
                    // suffix of "5n" is not the formal n.
                    if (number_token_starts(body, bp)) {
                        const size_t end = number_token_end(body, bp);
                        sub_body.append(body, bp, end - bp);
                        bp = end;
                    } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                        size_t id_start = bp;
                        while (bp < body.size() &&
                               (std::isalnum(static_cast<unsigned char>(body[bp])) ||
                                body[bp] == '_'))
                            ++bp;
                        std::string ident = body.substr(id_start, bp - id_start);
                        std::string ident_lower = ident;
                        std::transform(ident_lower.begin(), ident_lower.end(),
                                       ident_lower.begin(), ::tolower);
                        auto it = arg_map.find(ident_lower);
                        if (it != arg_map.end()) {
                            sub_body += it->second;
                        } else {
                            sub_body += ident;
                        }
                    } else {
                        sub_body += c;
                        ++bp;
                    }
                }

                // Replace the function call in result with parenthesized expanded body
                size_t call_len = (p + 1) - pos;
                if (++replacements > kRecursionCheckAfter) {
                    if (!recursion_checked) {
                        recursive = recursive_funcs(func_defs);
                        recursion_checked = true;
                    }
                    if (recursive.count(fname))
                        throw ParseError("Recursive .FUNC definition: " + fname);
                }
                std::string expanded_str = "(" + sub_body + ")";
                if (result.size() - call_len + expanded_str.size() > kMaxExpandedFuncChars)
                    throw ParseError(".FUNC expansion exceeds 16 MiB: " + fname);
                work += result.size();
                if (work > kMaxExpansionWork)
                    throw ParseError(".FUNC expansion too large: " + fname);
                result.replace(pos, call_len, expanded_str);
                expanded = true;
                // Rebuild the lowercase view (result changed) and continue
                // scanning for further occurrences of THIS function from the
                // same position. Restarting from scratch after every single
                // replacement makes a self-referential / heavily-reused .FUNC
                // chain (e.g. vendor MOSFET models where one helper is invoked
                // dozens of times) blow up combinatorially: each pass would
                // expand only one occurrence per function, needing an
                // unbounded number of passes. Re-scanning in place keeps the
                // total work proportional to the (large but finite) fully
                // expanded string. pos is left unchanged so nested calls
                // introduced by this body are expanded too.
                std::string expanded_lower = expanded_str;
                std::transform(expanded_lower.begin(), expanded_lower.end(),
                               expanded_lower.begin(), ::tolower);
                result_lower.replace(pos, call_len, expanded_lower);
            }
        }
        if (!expanded) return result;
    }
    // Still expanding after every pass: report recursion as an error rather
    // than return a partially expanded expression.
    if (!recursion_checked) recursive = recursive_funcs(func_defs);
    if (!recursive.empty())
        throw ParseError("Recursive .FUNC definition: " + *recursive.begin());
    return result;
}

double eval_expression_unchecked(const std::string& expr,
                                 const std::unordered_map<std::string, double>& params) {
    std::string e = strip_braces(expr);
    ExprParser parser(e, params);
    return parser.parse();
}

namespace {
[[noreturn]] void throw_nonfinite_value(double value) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%g", value);
    throw ParseError(std::string("unknown parameter (") + buf + ")");
}
}  // namespace

double eval_expression(const std::string& expr,
                       const std::unordered_map<std::string, double>& params) {
    const double value = eval_expression_unchecked(expr, params);
    if (!std::isfinite(value)) throw_nonfinite_value(value);
    return value;
}

double eval_measure_expression(const std::string& expr,
                               const std::unordered_map<std::string, double>& params) {
    std::string e = strip_braces(expr);
    ExprParser parser(e, params, true, false);
    return parser.parse();
}

void set_numparam_mode(const NumparamMode& mode) { tls_numparam_mode = mode; }
NumparamMode numparam_mode() { return tls_numparam_mode; }

double eval_temperature_expression(const std::string& expr,
                                   const std::unordered_map<std::string, double>& params) {
    // The value token's outer braces delimit the expression (numparam braces);
    // they do not group it. Remove one enclosing pair when it spans the token.
    std::string body = expr;
    size_t first = body.find_first_not_of(" \t");
    size_t last = body.find_last_not_of(" \t");
    if (first != std::string::npos && body[first] == '{' && body[last] == '}') {
        int depth = 0;
        size_t close = std::string::npos;
        for (size_t i = first; i <= last; ++i) {
            if (body[i] == '{') ++depth;
            else if (body[i] == '}' && --depth == 0) { close = i; break; }
        }
        if (close == last) body = body.substr(first + 1, last - first - 1);
    }
    std::string e = strip_braces(body);
    ExprParser parser(e, params, false, false);
    return parser.parse_prefix();
}

bool has_temperature_identifier(const std::string& expression) {
    for (size_t i = 0; i < expression.size();) {
        const auto c = static_cast<unsigned char>(expression[i]);
        if (std::isalnum(c) || c == '_' || c == '.') {
            const size_t start = i++;
            while (i < expression.size()) {
                const auto next = static_cast<unsigned char>(expression[i]);
                if (!std::isalnum(next) && next != '_' && next != '.') break;
                ++i;
            }
            std::string name = expression.substr(start, i - start);
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char value) { return std::tolower(value); });
            if (name == "temp" || name == "temper") return true;
        } else {
            ++i;
        }
    }
    return false;
}

std::string canonical_temperature_expression(const std::string& expression) {
    std::string result;
    for (size_t i = 0; i < expression.size();) {
        const auto c = static_cast<unsigned char>(expression[i]);
        if (std::isalnum(c) || c == '_' || c == '.') {
            const size_t start = i++;
            while (i < expression.size()) {
                const auto next = static_cast<unsigned char>(expression[i]);
                if (!std::isalnum(next) && next != '_' && next != '.') break;
                ++i;
            }
            const auto token = expression.substr(start, i - start);
            std::string lower = token;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char value) { return std::tolower(value); });
            result += lower == "temp" ? "temper" : token;
        } else {
            result += expression[i++];
        }
    }
    return result;
}

// ngspice 47 numparam reads a .param value as one formula. A single pair of
// braces around the whole value is the numparam delimiter; any other brace
// inside the formula fails with "Syntax error: letter [{]" (xpressn.c
// formula(), which has no case for '{'). Element values are different: there
// inpcom.c rewrites nested braces before numparam sees them.
bool numparam_value_has_inner_brace(const std::string& value) {
    const size_t first = value.find_first_not_of(" \t");
    if (first == std::string::npos) return false;
    const size_t last = value.find_last_not_of(" \t");
    size_t begin = first, end = last + 1;
    if (value[first] == '{') {
        int depth = 0;
        size_t close = std::string::npos;
        for (size_t i = first; i <= last; ++i) {
            if (value[i] == '{') ++depth;
            else if (value[i] == '}' && --depth == 0) { close = i; break; }
        }
        if (close == last) { begin = first + 1; end = last; }
    }
    for (size_t i = begin; i < end; ++i)
        if (value[i] == '{' || value[i] == '}') return true;
    return false;
}

std::unordered_map<std::string, double> resolve_params(
    const std::vector<std::pair<std::string, std::string>>& raw_params,
    const std::unordered_map<std::string, double>* base)
{
    std::unordered_set<std::string> brace_errors;
    // Index by name for fast lookup — lowercase keys for case-insensitive SPICE semantics
    std::unordered_map<std::string, std::string> expr_of;
    expr_of.reserve(raw_params.size());
    // Keep original order for stable topological sort
    std::vector<std::string> names;
    names.reserve(raw_params.size());
    for (const auto& kv : raw_params) {
        std::string lkey = kv.first;
        std::transform(lkey.begin(), lkey.end(), lkey.begin(), ::tolower);
        if (expr_of.count(lkey) == 0) {
            names.push_back(lkey);
        }
        // Last definition wins (matches SPICE semantics where later .param overrides earlier)
        expr_of[lkey] = strip_braces(kv.second);
        if (numparam_value_has_inner_brace(kv.second)) brace_errors.insert(lkey);
        else brace_errors.erase(lkey);
    }

    // Build adjacency list (who does each param depend on?)
    std::unordered_map<std::string, std::unordered_set<std::string>> deps_of;
    for (const auto& name : names) {
        auto raw_deps = scan_dependencies(expr_of.at(name));
        // Only keep deps that are themselves declared params
        std::unordered_set<std::string> filtered;
        for (const auto& d : raw_deps) {
            if (expr_of.count(d)) filtered.insert(d);
        }
        deps_of[name] = std::move(filtered);
    }

    // Kahn's algorithm for topological sort
    // Build in-degree map and adjacency (reverse: who needs this param)
    std::unordered_map<std::string, int> in_degree;
    std::unordered_map<std::string, std::vector<std::string>> dependents;  // param -> [params that depend on it]
    for (const auto& name : names) {
        if (!in_degree.count(name)) in_degree[name] = 0;
        for (const auto& dep : deps_of.at(name)) {
            in_degree[name]++;  // this param depends on dep => dep must come first
            dependents[dep].push_back(name);
        }
    }

    // Start with params that have no dependencies
    std::vector<std::string> queue;
    for (const auto& name : names) {
        if (in_degree.at(name) == 0) queue.push_back(name);
    }

    std::vector<std::string> order;
    order.reserve(names.size());
    size_t qi = 0;
    while (qi < queue.size()) {
        const std::string& cur = queue[qi++];
        order.push_back(cur);
        if (dependents.count(cur)) {
            for (const auto& dep_name : dependents.at(cur)) {
                if (--in_degree[dep_name] == 0) {
                    queue.push_back(dep_name);
                }
            }
        }
    }

    // A parameter that cannot be evaluated (circular, undefined reference,
    // syntax error) is left undefined rather than given a value. ngspice 47
    // stops on it; neospice stops only when something the circuit uses refers
    // to it, at which point the reference fails as an undefined parameter
    // (docs/source-compatibility.md, "Input errors").
    if (order.size() != names.size()) {
        std::unordered_set<std::string> ordered(order.begin(), order.end());
        for (const auto& name : names)
            if (!ordered.count(name))
                fprintf(stderr, "Warning: .param '%s' has a circular definition — left undefined\n",
                        name.c_str());
    }

    // Evaluate in topological order. Names that are not in raw_params are
    // looked up in `base` (the enclosing scope).
    std::unordered_map<std::string, double> resolved;
    if (base) resolved = *base;
    resolved.reserve(resolved.size() + names.size());
    // A name defined here replaces the enclosing scope's entry, so one left
    // undefined (circular) does not fall back to the outer value.
    if (base && order.size() != names.size()) {
        std::unordered_set<std::string> ordered(order.begin(), order.end());
        for (const auto& name : names)
            if (!ordered.count(name)) resolved.erase(name);
    }
    for (const auto& name : order) {
        try {
            if (brace_errors.count(name)) throw ParseError("Syntax error: letter [{]");
            ExprParser parser(expr_of.at(name), resolved);
            resolved[name] = parser.parse();
        } catch (const ParseError& e) {
            resolved.erase(name);
            fprintf(stderr, "Warning: .param '%s' cannot be evaluated (%s) — left undefined\n",
                    name.c_str(), e.what());
        }
    }

    return resolved;
}

double parse_numparam_number(const std::string& text) {
    // ngspice 47 frontend/numparam/xpressn.c fetchnumber() and parseunit().
    const char* s = text.c_str();
    const char* digits = (*s == '+' || *s == '-') ? s + 1 : s;
    if (!std::isdigit(static_cast<unsigned char>(*digits)) && *digits != '.')
        throw ParseError("Invalid number: " + text);
    char* end = nullptr;
    double u = std::strtod(s, &end);
    if (end == s) throw ParseError("Invalid number: " + text);
    switch (std::toupper(static_cast<unsigned char>(*end))) {
    case 'T': u *= 1e12; break;
    case 'G': u *= 1e9; break;
    case 'K': u *= 1e3; break;
    case 'M': {
        const bool meg =
            std::toupper(static_cast<unsigned char>(end[1])) == 'E' &&
            std::toupper(static_cast<unsigned char>(end[2])) == 'G';
        u *= meg ? 1e6 : 1e-3;
        break;
    }
    case 'U': u *= 1e-6; break;
    case 'N': u *= 1e-9; break;
    case 'P': u *= 1e-12; break;
    case 'F': u *= 1e-15; break;
    case 'A': u *= 1e-18; break;
    default: break;
    }
    return u;
}

std::string format_numparam_value(double value) {
    if (!std::isfinite(value)) throw_nonfinite_value(value);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.15e", value);
    return buf;
}

std::string subst_param_names(
    const std::string& expr,
    const std::unordered_map<std::string, double>& params) {
    std::string result;
    result.reserve(expr.size());
    size_t i = 0;
    while (i < expr.size()) {
        // A number keeps its scale suffix: "N*1n" with a parameter n is N
        // times 1e-9, not N times 1 followed by n's value.
        if (number_token_starts(expr, i)) {
            const size_t end = number_token_end(expr, i);
            result.append(expr, i, end - i);
            i = end;
        } else if (std::isalpha(static_cast<unsigned char>(expr[i])) || expr[i] == '_') {
            size_t start = i;
            while (i < expr.size() &&
                   (std::isalnum(static_cast<unsigned char>(expr[i])) || expr[i] == '_'))
                ++i;
            std::string name = expr.substr(start, i - start);
            // Function call? (identifier followed by '(') — leave alone.
            size_t tmp = i;
            while (tmp < expr.size() && std::isspace(static_cast<unsigned char>(expr[tmp]))) ++tmp;
            if (tmp < expr.size() && expr[tmp] == '(') {
                result += name;
                continue;
            }
            // Component of a dotted hierarchical name? — leave intact.
            bool dotted = (i < expr.size() && expr[i] == '.') ||
                          (start > 0 && expr[start - 1] == '.');
            if (dotted) {
                result += name;
                continue;
            }
            std::string lname;
            lname.reserve(name.size());
            for (char c : name) lname += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            auto it = params.find(lname);
            if (it != params.end()) {
                result += format_numparam_value(it->second);
            } else {
                result += name;
            }
        } else {
            result += expr[i];
            ++i;
        }
    }
    return result;
}

std::string subst_params_outside_probes(
    const std::string& expr, const std::unordered_map<std::string, double>& params) {
    std::string out;
    std::string segment;
    std::size_t i = 0;
    while (i < expr.size()) {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(expr[i])));
        const bool after_identifier =
            i > 0 && (std::isalnum(static_cast<unsigned char>(expr[i - 1])) || expr[i - 1] == '_');
        if ((c == 'v' || c == 'i') && i + 1 < expr.size() && expr[i + 1] == '(' &&
            !after_identifier) {
            out += subst_param_names(segment, params);
            segment.clear();
            const std::size_t close = expr.find(')', i);
            const std::size_t end = close == std::string::npos ? expr.size() : close + 1;
            out.append(expr, i, end - i);
            i = end;
            continue;
        }
        segment += expr[i++];
    }
    out += subst_param_names(segment, params);
    return out;
}

std::uint64_t expression_rng_draws() { return tls_draws; }

void seed_expression_rng(std::uint64_t seed) {
    std::seed_seq words{static_cast<uint32_t>(seed), static_cast<uint32_t>(seed >> 32)};
    tls_rng.seed(words);
    tls_normal.reset();
    tls_uniform.reset();
}

} // namespace neospice
