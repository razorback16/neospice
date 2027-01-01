#pragma once
#include <string>
#include <cstdint>
#include <unordered_map>
#include <vector>
#include <utility>

namespace neospice {

/// Reset the current thread's expression RNG and cached distribution state.
void seed_expression_rng(std::uint64_t seed);
/// How many random numbers this thread has drawn for expressions.
std::uint64_t expression_rng_draws();

/// A user-defined .func definition: name, formal parameters, and body.
struct FuncDef {
    std::vector<std::string> args;  // formal parameter names (lowercase)
    std::string body;               // expression body (without braces)
};

/// Parse a `.func` definition from its token list (tokens[0] == ".func")
/// into the func_defs map. Joins tokens 1..end to reconstruct the signature
/// and body, so it works for both single-line and continuation forms.
void parse_func_def(const std::vector<std::string>& tokens,
                    std::unordered_map<std::string, FuncDef>& func_defs);

/// Expand user-defined function calls in an expression string.
/// Performs textual substitution: replaces `fname(arg1, arg2)` with the
/// function body, substituting formal parameters with actual arguments.
/// Handles nested calls (up to 10 expansion passes).
std::string expand_funcs(const std::string& expr,
                         const std::unordered_map<std::string, FuncDef>& func_defs);

/// Evaluate a single arithmetic expression string.
/// The expression may be surrounded by braces: {expr} — braces are stripped.
/// An identifier that is neither a parameter in `params` nor a predefined
/// constant (pi, e) throws ParseError("Undefined parameter [name]"), as
/// ngspice 47 numparam does; no value is ever substituted for it.
///
/// A value that is NaN or infinite is an error here, as when ngspice 47
/// numparam writes it into a card ("unknown parameter (-nan)"): sqrt(-4),
/// log(0), 1/0 and pow(-2, 1.5) fail where the value is used.
double eval_expression(const std::string& expr,
                       const std::unordered_map<std::string, double>& params);

/// eval_expression for a value that numparam keeps as a number without
/// writing it into a card (an X-card parameter, an .if condition), where a
/// non-finite value is no error until it is used.
double eval_expression_unchecked(const std::string& expr,
                                 const std::unordered_map<std::string, double>& params);

/// Evaluate a `.meas ... param=` expression with the previous measures as the
/// parameters. It keeps the behavioral-source function table (pwrs, stp, if,
/// atan2 and table exist), not numparam's.
double eval_measure_expression(const std::string& expr,
                               const std::unordered_map<std::string, double>& params);

/// The `ngbehavior` modes that change numparam. `pspice_macros`: the
/// pspice_compat() .func macros (limit, pwr, pwrs, stp, if, int) are in the
/// deck, which holds for `ps` with `a` and for `ps` with any file read through
/// .include or .lib. `ltspice` and `hspice` select the `^` rules of
/// xpressn.c operate(). The mode is per thread and set by each parse.
struct NumparamMode {
    bool pspice_macros = false;
    bool ltspice = false;
    bool hspice = false;
};
void set_numparam_mode(const NumparamMode& mode);
NumparamMode numparam_mode();

/// Evaluate a deferred model-card TEMPER expression as ngspice 47 does.
/// inp_parse_temper (inp.c) hands the text inside the value's braces to the
/// B-source parser INPgetTree. Its grammar ends with `expression: exp
/// { YYACCEPT; }`, and bison's default reduction accepts as soon as a token
/// cannot extend the top-level expression, so trailing text at the top level
/// is ignored without a message: {-1.9(-0.0012*TEMP+1.03)} is -1.9. Text left
/// inside an open parenthesis or function call is still an error. Unknown
/// identifiers are errors.
double eval_temperature_expression(const std::string& expr,
                                   const std::unordered_map<std::string, double>& params);

/// True for a complete TEMP/TEMPER identifier, not a substring of another name.
bool has_temperature_identifier(const std::string& expression);
std::string canonical_temperature_expression(const std::string& expression);

/// A value numparam has evaluated, as the text it splices back into the card:
/// xpressn.c double_to_string writes "% 23.15e". The device parser reads that
/// text with INPevaluate, so its digits decide the double the device gets
/// ("1.200000000000000e-08" is 1.2e-08; the shortest "1.2e-08" is
/// 12 * 1e-9 = 1.2000000000000002e-08).
std::string format_numparam_value(double value);

/// A number literal as numparam reads it: xpressn.c fetchnumber() scans the
/// value with sscanf "%lG" and multiplies it by parseunit() of the next
/// character (T G K MEG M U N P F A; "mil" is M, 1e-3). This differs from the
/// device parser's INPevaluate, which accumulates the decimal digits and
/// applies pow(10, exponent): "0.0083472" is 0.0083472 here and
/// 0.008347199999999999 there.
double parse_numparam_number(const std::string& text);

/// Substitute bare parameter identifiers in an expression string with their
/// numeric values, preserving expression structure. Identifiers followed by
/// '(' are treated as function calls and left alone; identifiers that are a
/// component of a dotted hierarchical name (adjacent to '.') are also left
/// intact (they are scoped device/node names, never params). Used to resolve
/// params inside behavioral E/G/B VALUE expressions while keeping arithmetic
/// (e.g. `{1.63m - IEE}` -> `{1.63m - 1.000000000000000e-05}`) foldable downstream.
std::string subst_param_names(
    const std::string& expr,
    const std::unordered_map<std::string, double>& params);

/// subst_param_names on a behavioral expression outside its v(...) and i(...)
/// probes. Node and device names in a probe are not parameters: ngspice 47
/// inp_modify_exp (inpcom.c) copies a probe through its first ')'.
std::string subst_params_outside_probes(
    const std::string& expr,
    const std::unordered_map<std::string, double>& params);

/// True when a .param value has a brace other than one pair enclosing the
/// whole value. ngspice 47 numparam rejects it ("Syntax error: letter [{]").
bool numparam_value_has_inner_brace(const std::string& value);

/// Resolve a list of (name, expression) parameter pairs in dependency order.
/// Handles forward references. Names not in raw_params are looked up in
/// `base` when given; the result then also holds base's entries. A parameter
/// that is circular, refers to an undefined name or has a numparam syntax
/// error is reported on stderr and left out of the result, so any later use
/// of it fails as an undefined parameter.
std::unordered_map<std::string, double> resolve_params(
    const std::vector<std::pair<std::string, std::string>>& raw_params,
    const std::unordered_map<std::string, double>* base = nullptr);

} // namespace neospice
