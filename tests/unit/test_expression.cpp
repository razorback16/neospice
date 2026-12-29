#include <gtest/gtest.h>
#include "parser/expression.hpp"
#include "core/types.hpp"
#include <cmath>
#include <unordered_map>
#include <vector>
#include <utility>

using namespace neospice;

// ============================================================
// Helpers
// ============================================================
static const std::unordered_map<std::string, double> NO_PARAMS;

static double eval(const std::string& expr,
                   const std::unordered_map<std::string, double>& params = NO_PARAMS) {
    return eval_expression(expr, params);
}

// ============================================================
// Basic arithmetic
// ============================================================
TEST(Expression, DoubledLogicalOperators) {
    // ngspice 47 numparam writes them doubled (xpressn.c).
    EXPECT_EQ(eval("1&&0"), 0.0);
    EXPECT_EQ(eval("2>1 && 3>2"), 1.0);
    EXPECT_EQ(eval("0 || 2"), 1.0);
    EXPECT_EQ(eval("0||0"), 0.0);
    EXPECT_EQ(eval("1 && 0 || 1"), 1.0);
}

TEST(Expression, Addition) {
    EXPECT_DOUBLE_EQ(eval("1 + 2"), 3.0);
    EXPECT_DOUBLE_EQ(eval("1.5 + 2.5"), 4.0);
}

TEST(Expression, Subtraction) {
    EXPECT_DOUBLE_EQ(eval("5 - 3"), 2.0);
    EXPECT_DOUBLE_EQ(eval("3 - 5"), -2.0);
}

TEST(Expression, Multiplication) {
    EXPECT_DOUBLE_EQ(eval("3 * 4"), 12.0);
    EXPECT_DOUBLE_EQ(eval("2.5 * 4"), 10.0);
}

TEST(Expression, Division) {
    EXPECT_DOUBLE_EQ(eval("10 / 4"), 2.5);
    EXPECT_DOUBLE_EQ(eval("1 / 3"), 1.0 / 3.0);
}

TEST(Expression, UnaryMinus) {
    EXPECT_DOUBLE_EQ(eval("-3"), -3.0);
    EXPECT_DOUBLE_EQ(eval("--3"), 3.0);
    EXPECT_DOUBLE_EQ(eval("2 * -3"), -6.0);
}

TEST(Expression, UnaryPlus) {
    EXPECT_DOUBLE_EQ(eval("+5"), 5.0);
}

TEST(Expression, Parentheses) {
    EXPECT_DOUBLE_EQ(eval("(2 + 3) * 4"), 20.0);
    EXPECT_DOUBLE_EQ(eval("2 * (3 + 4)"), 14.0);
    EXPECT_DOUBLE_EQ(eval("((2 + 3))"), 5.0);
}

TEST(Expression, MixedArithmetic) {
    EXPECT_DOUBLE_EQ(eval("2 + 3 * 4"), 14.0);
    EXPECT_DOUBLE_EQ(eval("10 - 2 * 3"), 4.0);
    EXPECT_DOUBLE_EQ(eval("10 / 2 + 3"), 8.0);
}

// ============================================================
// Exponentiation (**)
// ============================================================
TEST(Expression, Exponentiation) {
    EXPECT_DOUBLE_EQ(eval("2 ** 3"), 8.0);
    EXPECT_DOUBLE_EQ(eval("2 ** 10"), 1024.0);
    EXPECT_DOUBLE_EQ(eval("4 ** 0.5"), 2.0);
    EXPECT_DOUBLE_EQ(eval("9 ** 0.5"), 3.0);
}

TEST(Expression, ExponentiationLeftAssociative) {
    // ngspice 47 numparam formula() (xpressn.c) reduces a pending level-2
    // power before it pushes the next one: 2 ** 3 ** 2 is (2 ** 3) ** 2.
    EXPECT_DOUBLE_EQ(eval("2 ** 3 ** 2"), 64.0);
    EXPECT_DOUBLE_EQ(eval("2 ^ 3 ^ 2"), 64.0);
}

// numparam has no XOR operator. fetchoperator() maps '**' to '^', and
// operate() evaluates '^' as pow(fabs(x), y). Values checked against
// ngspice 47 in PSpice compatibility mode.
TEST(Expression, CaretIsNumparamPower) {
    EXPECT_DOUBLE_EQ(eval("12^2"), 144.0);
    EXPECT_DOUBLE_EQ(eval("2 ^ 2"), 4.0);
    EXPECT_DOUBLE_EQ(eval("2^-2"), 0.25);
    EXPECT_DOUBLE_EQ(eval("3*2^2"), 12.0);
    EXPECT_DOUBLE_EQ(eval("2^2*3"), 12.0);
    EXPECT_NEAR(eval("8^1/3"), 8.0 / 3.0, 1e-15);
    EXPECT_DOUBLE_EQ(eval("1+2*3^2-4"), 15.0);
    EXPECT_DOUBLE_EQ(eval("2^3>7"), 1.0);
    EXPECT_DOUBLE_EQ(eval("0^0"), 1.0);
    // pow(fabs(x), y): a negative base loses its sign.
    EXPECT_DOUBLE_EQ(eval("(-2)^3"), 8.0);
    EXPECT_DOUBLE_EQ(eval("(-8)^(1/3)"), 2.0);
    // A sign that opens a formula is the level-4 binary minus.
    EXPECT_DOUBLE_EQ(eval("-2^2"), -4.0);
    EXPECT_DOUBLE_EQ(eval("-2**2"), -4.0);
    EXPECT_DOUBLE_EQ(eval("- 2^2"), -4.0);
    EXPECT_NEAR(eval("-2^0.5"), -std::sqrt(2.0), 1e-15);
    EXPECT_DOUBLE_EQ(eval("1-2^2"), -3.0);
    // A '-' after a binary operator negates the number that follows it.
    EXPECT_DOUBLE_EQ(eval("2*-3^2"), 18.0);
    EXPECT_DOUBLE_EQ(eval("2+-3^2"), 11.0);
    EXPECT_DOUBLE_EQ(eval("(2)^-3^2"), 1.0 / 64.0);
    EXPECT_DOUBLE_EQ(eval("max(1,-2^2)"), 1.0);
}

TEST(Expression, CaretWithParameters) {
    std::unordered_map<std::string, double> p{
        {"vout", 12.0}, {"rl", 12.0}, {"vin", 9.9}, {"d", 0.5}, {"x", 3.0}};
    // smps_cb.lib BOOSTDCM: the baseline read VOUT^2 as XOR, so IA was 0
    // and the PWM switch resistor {VAC/IA} was infinite.
    EXPECT_NEAR(eval_expression("{-((VOUT^2)/RL/VIN)*D}", p),
                -(144.0 / 12.0 / 9.9) * 0.5, 1e-15);
    EXPECT_DOUBLE_EQ(eval_expression("x^2", p), 9.0);
    EXPECT_DOUBLE_EQ(eval_expression("-x^2", p), -9.0);
    EXPECT_DOUBLE_EQ(eval_expression("(-x)^3", p), 27.0);
    EXPECT_DOUBLE_EQ(eval_expression("2^(-x)", p), 0.125);
}

TEST(Expression, ExponentiationPrecedence) {
    // 2 * 3 ** 2 = 2 * 9 = 18 (** binds tighter than *)
    EXPECT_DOUBLE_EQ(eval("2 * 3 ** 2"), 18.0);
    // -2 ** 2: unary minus has lower precedence than **, so -(2**2) = -4
    EXPECT_DOUBLE_EQ(eval("-(2 ** 2)"), -4.0);
}

// ============================================================
// Built-in functions
// ============================================================
TEST(Expression, FuncSqrt) {
    EXPECT_NEAR(eval("sqrt(4)"), 2.0, 1e-12);
    EXPECT_NEAR(eval("sqrt(2)"), std::sqrt(2.0), 1e-12);
}

TEST(Expression, FuncAbs) {
    EXPECT_DOUBLE_EQ(eval("abs(-5)"), 5.0);
    EXPECT_DOUBLE_EQ(eval("abs(3.14)"), 3.14);
}

TEST(Expression, FuncLog) {
    EXPECT_NEAR(eval("log(1)"), 0.0, 1e-12);
    EXPECT_NEAR(eval("log(2.718281828459045)"), 1.0, 1e-10);
    EXPECT_NEAR(eval("exp(log(7))"), 7.0, 1e-10);
}

TEST(Expression, FuncLog10) {
    EXPECT_NEAR(eval("log10(100)"), 2.0, 1e-12);
    EXPECT_NEAR(eval("log10(1000)"), 3.0, 1e-12);
}

// ngspice maps BOTH `ln` and `log` to natural log (spicelib/parser/inpptree.c),
// so `ln` must be accepted by the .param/expression evaluator and equal `log`.
// (Bordodynovs MOV-07D.lib '.param n={ln(Vclamp/V1ma_nom)/ln(1000*iclc)}'
// previously failed to evaluate and defaulted n to 0.)
TEST(Expression, FuncLn) {
    EXPECT_NEAR(eval("ln(1)"), 0.0, 1e-12);
    EXPECT_NEAR(eval("ln(2.718281828459045)"), 1.0, 1e-10);
    EXPECT_NEAR(eval("ln(7)"), eval("log(7)"), 1e-12);
    EXPECT_NEAR(eval("ln(1000)/ln(10)"), 3.0, 1e-10);
}

TEST(Expression, FuncExp) {
    EXPECT_NEAR(eval("exp(0)"), 1.0, 1e-12);
    EXPECT_NEAR(eval("exp(1)"), std::exp(1.0), 1e-12);
}

TEST(Expression, FuncSin) {
    EXPECT_NEAR(eval("sin(0)"), 0.0, 1e-12);
    EXPECT_NEAR(eval("sin(3.141592653589793)"), 0.0, 1e-12);
}

TEST(Expression, FuncCos) {
    EXPECT_NEAR(eval("cos(0)"), 1.0, 1e-12);
    EXPECT_NEAR(eval("cos(3.141592653589793)"), -1.0, 1e-12);
}

TEST(Expression, FuncMin) {
    EXPECT_DOUBLE_EQ(eval("min(3, 5)"), 3.0);
    EXPECT_DOUBLE_EQ(eval("min(5, 3)"), 3.0);
    EXPECT_DOUBLE_EQ(eval("min(-1, 0)"), -1.0);
}

TEST(Expression, FuncMax) {
    EXPECT_DOUBLE_EQ(eval("max(3, 5)"), 5.0);
    EXPECT_DOUBLE_EQ(eval("max(5, 3)"), 5.0);
    EXPECT_DOUBLE_EQ(eval("max(-1, 0)"), 0.0);
}

TEST(Expression, FuncPow) {
    EXPECT_NEAR(eval("pow(2, 10)"), 1024.0, 1e-9);
    EXPECT_NEAR(eval("pow(4, 0.5)"), 2.0, 1e-12);
}

// ============================================================
// Conditional: if()
// ============================================================
// if() is the pspice_compat() macro ternary_fcn(a, b, c) of ngspice 47: the
// first branch whenever the condition is not zero. Without the PSpice macros
// it is no numparam function (compared with 47 in test_numparam_function_parity).
namespace {
struct ScopedMode {
    NumparamMode saved = numparam_mode();
    explicit ScopedMode(NumparamMode mode) { set_numparam_mode(mode); }
    ~ScopedMode() { set_numparam_mode(saved); }
};
struct PspiceMacros : ScopedMode {
    PspiceMacros() : ScopedMode({true, false, false}) {}
};
}  // namespace

TEST(Expression, IfTrue) {
    PspiceMacros macros;
    EXPECT_DOUBLE_EQ(eval("if(1, 10, 20)"), 10.0);
    EXPECT_DOUBLE_EQ(eval("if(0.5, 10, 20)"), 10.0);
    EXPECT_DOUBLE_EQ(eval("if(-1, 10, 20)"), 10.0);
}

TEST(Expression, IfFalse) {
    PspiceMacros macros;
    EXPECT_DOUBLE_EQ(eval("if(0, 10, 20)"), 20.0);
}

TEST(Expression, IfWithExpression) {
    PspiceMacros macros;
    std::unordered_map<std::string, double> p = {{"x", 5.0}};
    EXPECT_DOUBLE_EQ(eval("if(x, 1, -1)", p), 1.0);
    p["x"] = 0.0;
    EXPECT_DOUBLE_EQ(eval("if(x, 1, -1)", p), -1.0);
}

TEST(Expression, IfIsUndefinedWithoutPspiceMacros) {
    ScopedMode plain({false, false, false});
    EXPECT_THROW(eval("if(1, 10, 20)"), ParseError);
}

// ============================================================
// Brace stripping
// ============================================================
TEST(Expression, BraceStripping) {
    EXPECT_DOUBLE_EQ(eval("{2+3}"), 5.0);
    EXPECT_DOUBLE_EQ(eval("{10*2}"), 20.0);
    std::unordered_map<std::string, double> p = {{"r", 100.0}};
    EXPECT_DOUBLE_EQ(eval("{r * 2}", p), 200.0);
}

TEST(Expression, NoBraces) {
    EXPECT_DOUBLE_EQ(eval("2+3"), 5.0);
}

// Nested braces: in SPICE `{...}` is grouping, exactly like `(...)`, and may be
// nested. Vendor MOSFET models (e.g. fairchild_NMOS.lib) write temperature
// formulas like VTO={2.1*{-0.0016*TEMP+1.04}}. The inner brace must parse as a
// grouped sub-expression, not abort evaluation. Regression for the off-state
// MOSFET leakage where a failed VTO eval fell back to ~0 and turned the device on.
TEST(Expression, NestedBraces) {
    EXPECT_DOUBLE_EQ(eval("{2.1*{3+4}}"), 14.7);
    EXPECT_DOUBLE_EQ(eval("{2*{3*{4+1}}}"), 30.0);
    std::unordered_map<std::string, double> p = {{"temp", 27.0}};
    EXPECT_NEAR(eval("{2.1*{-0.0016*temp+1.04}}", p), 2.093280, 1e-6);
}

// Built-in constants pi and e, matching ngspice's .param/B-source evaluator
// (inpptree.c defines exactly these two). A user param of the same name takes
// precedence. Vendor models use them in temperature/geometry formulas
// (e.g. emic.sub: wo=2*pi*fo, S=pi*diametro*diametro/4).
TEST(Expression, BuiltinConstants) {
    EXPECT_NEAR(eval("pi"), M_PI, 1e-12);
    EXPECT_NEAR(eval("2*pi"), 2.0 * M_PI, 1e-12);
    EXPECT_NEAR(eval("e"), M_E, 1e-12);
    EXPECT_NEAR(eval("{pi*4}"), M_PI * 4.0, 1e-12);
    // User param overrides the constant.
    std::unordered_map<std::string, double> p = {{"pi", 7.0}};
    EXPECT_DOUBLE_EQ(eval("pi", p), 7.0);
}

// ============================================================
// SPICE number suffixes in expressions
// ============================================================
TEST(Expression, SpiceSuffixes) {
    EXPECT_DOUBLE_EQ(eval("1k"), 1e3);
    EXPECT_NEAR(eval("2.2meg"), 2.2e6, 1.0);
    EXPECT_DOUBLE_EQ(eval("100u"), 100e-6);
    EXPECT_DOUBLE_EQ(eval("47n"), 47e-9);
}

// ============================================================
// Parameter cross-reference
// ============================================================
TEST(Expression, ParamLookup) {
    std::unordered_map<std::string, double> p = {{"x", 3.0}, {"y", 4.0}};
    EXPECT_DOUBLE_EQ(eval("x + y", p), 7.0);
    EXPECT_DOUBLE_EQ(eval("x * y", p), 12.0);
}

TEST(Expression, ParamInFunction) {
    std::unordered_map<std::string, double> p = {{"r", 9.0}};
    EXPECT_NEAR(eval("sqrt(r)", p), 3.0, 1e-12);
}

TEST(Expression, UnknownParamThrows) {
    // ngspice 47 numparam: "Undefined parameter [unknown_param]".
    EXPECT_THROW(eval("unknown_param"), ParseError);
}

// ============================================================
// resolve_params: topological sort
// ============================================================
TEST(ResolveParams, SimpleForwardOrder) {
    std::vector<std::pair<std::string, std::string>> raw = {
        {"x", "1e-6"},
        {"y", "2*x"},
    };
    auto result = resolve_params(raw);
    EXPECT_NEAR(result.at("x"), 1e-6, 1e-20);
    EXPECT_NEAR(result.at("y"), 2e-6, 1e-20);
}

TEST(ResolveParams, BackwardReference) {
    // y defined before x — topological sort should fix this
    std::vector<std::pair<std::string, std::string>> raw = {
        {"y", "2*x"},
        {"x", "1e-6"},
    };
    auto result = resolve_params(raw);
    EXPECT_NEAR(result.at("x"), 1e-6, 1e-20);
    EXPECT_NEAR(result.at("y"), 2e-6, 1e-20);
}

TEST(ResolveParams, ChainedDependencies) {
    std::vector<std::pair<std::string, std::string>> raw = {
        {"a", "2"},
        {"b", "a * 3"},
        {"c", "b + a"},   // c = 6 + 2 = 8
    };
    auto result = resolve_params(raw);
    EXPECT_DOUBLE_EQ(result.at("a"), 2.0);
    EXPECT_DOUBLE_EQ(result.at("b"), 6.0);
    EXPECT_DOUBLE_EQ(result.at("c"), 8.0);
}

TEST(ResolveParams, BracedExpression) {
    std::vector<std::pair<std::string, std::string>> raw = {
        {"x", "1e-6"},
        {"y", "{2*x}"},
    };
    auto result = resolve_params(raw);
    EXPECT_NEAR(result.at("y"), 2e-6, 1e-20);
}

TEST(ResolveParams, CircularDependencyLeftUndefined) {
    std::vector<std::pair<std::string, std::string>> raw = {
        {"a", "b + 1"},
        {"b", "a + 1"},
        {"c", "2"},
    };
    auto result = resolve_params(raw);
    // No value is invented for a circular definition; any use of it fails.
    EXPECT_EQ(result.count("a"), 0u);
    EXPECT_EQ(result.count("b"), 0u);
    EXPECT_DOUBLE_EQ(result.at("c"), 2.0);
}

TEST(ResolveParams, SelfCircularLeftUndefined) {
    std::vector<std::pair<std::string, std::string>> raw = {
        {"a", "a + 1"},
    };
    auto result = resolve_params(raw);
    EXPECT_EQ(result.count("a"), 0u);
}

TEST(ResolveParams, InnerBraceLeftUndefined) {
    // ngspice 47 numparam: "Syntax error: letter [{]" for any brace other
    // than one pair around the whole value.
    std::vector<std::pair<std::string, std::string>> raw = {
        {"a", "1"},
        {"b", "2*{a}"},
        {"c", "{2*{a}}"},
        {"d", "{2*a}"},
    };
    auto result = resolve_params(raw);
    EXPECT_EQ(result.count("b"), 0u);
    EXPECT_EQ(result.count("c"), 0u);
    EXPECT_DOUBLE_EQ(result.at("d"), 2.0);
}

TEST(ResolveParams, EnclosingScopeLookup) {
    std::unordered_map<std::string, double> base = {{"g", 3.0}};
    std::vector<std::pair<std::string, std::string>> raw = {{"x", "{2*g}"}};
    auto result = resolve_params(raw, &base);
    EXPECT_DOUBLE_EQ(result.at("x"), 6.0);
}

TEST(ResolveParams, Literals) {
    std::vector<std::pair<std::string, std::string>> raw = {
        {"pi", "3.141592653589793"},
        {"e",  "2.718281828459045"},
    };
    auto result = resolve_params(raw);
    EXPECT_NEAR(result.at("pi"), 3.141592653589793, 1e-12);
    EXPECT_NEAR(result.at("e"),  2.718281828459045, 1e-12);
}

TEST(ResolveParams, MultipleRoots) {
    // Two independent params + one that depends on both
    std::vector<std::pair<std::string, std::string>> raw = {
        {"w", "l * 2"},
        {"l", "100n"},
        {"area", "w * l"},
    };
    auto result = resolve_params(raw);
    EXPECT_DOUBLE_EQ(result.at("l"), 100e-9);
    EXPECT_DOUBLE_EQ(result.at("w"), 200e-9);
    // area = w*l: use relative tolerance
    EXPECT_NEAR(result.at("area") / (200e-9 * 100e-9), 1.0, 1e-10);
}

// ============================================================
// PDK-style parameter chains
// ============================================================
TEST(ResolveParams, PDKStyleChain) {
    // Typical PDK model card parameters
    std::vector<std::pair<std::string, std::string>> raw = {
        {"toxe",  "1.8e-9"},
        {"epsox", "{3.9 * 8.854e-12}"},
        {"cox",   "{epsox / toxe}"},
    };
    auto result = resolve_params(raw);
    double toxe  = 1.8e-9;
    double epsox = 3.9 * 8.854e-12;
    double cox   = epsox / toxe;
    EXPECT_NEAR(result.at("toxe"),  toxe,  1e-20);
    // INPevaluate-style decimal accumulation can differ from a compiler
    // literal by two ulps; this is the ngspice-compatible result.
    EXPECT_NEAR(result.at("epsox"), epsox, 2e-26);
    EXPECT_NEAR(result.at("cox"),   cox,   1e3); // ~1.9 mF/m^2 range, use relative
    EXPECT_NEAR(result.at("cox") / cox, 1.0, 1e-10);
}

TEST(ResolveParams, PDKStyleWithFunctions) {
    // Parameters using built-in functions
    std::vector<std::pair<std::string, std::string>> raw = {
        {"vth0",  "0.4"},
        {"m0",    "1.0"},
        {"dvtoff", "{abs(vth0) * 0.5}"},
        {"kappa", "{sqrt(m0)}"},
    };
    auto result = resolve_params(raw);
    EXPECT_NEAR(result.at("dvtoff"), 0.2, 1e-12);
    EXPECT_NEAR(result.at("kappa"),  1.0, 1e-12);
}

TEST(ResolveParams, PDKStyleBackwardRef) {
    // cox defined before tox in the list — must still work
    std::vector<std::pair<std::string, std::string>> raw = {
        {"cox",  "{epsox / tox}"},
        {"epsox","3.45e-11"},
        {"tox",  "1.5e-9"},
    };
    auto result = resolve_params(raw);
    double expected_cox = 3.45e-11 / 1.5e-9;
    EXPECT_NEAR(result.at("cox") / expected_cox, 1.0, 1e-10);
}

// ============================================================
// Case-insensitive function names
// ============================================================
TEST(Expression, FuncCaseInsensitive) {
    // Function names should be accepted in any case
    EXPECT_NEAR(eval("SQRT(4)"), 2.0, 1e-12);
    EXPECT_NEAR(eval("Sqrt(4)"), 2.0, 1e-12);
}

// ============================================================
// Error cases
// ============================================================
TEST(Expression, MissingCloseParen) {
    EXPECT_THROW(eval("(2 + 3"), ParseError);
}

TEST(Expression, EmptyExpression) {
    // Empty expression after brace stripping should throw
    // Note: depends on how empty is handled — just verify no crash / throws
    EXPECT_THROW(eval("{}"), ParseError);
}

TEST(Expression, UnknownFunction) {
    EXPECT_THROW(eval("foo(1)"), ParseError);
}

// numparam reads any function's arguments as (v, w, u) = (first, second of
// three, last), v = 1 and w = 0 when absent: sqrt(1, 2) is sqrt(2) and min(1)
// is min(1, 1). An empty list, a fourth argument and a macro with the wrong
// argument count are errors.
TEST(Expression, WrongArgCount) {
    ScopedMode plain({false, false, false});
    EXPECT_DOUBLE_EQ(eval("sqrt(1, 4)"), 2.0);
    EXPECT_DOUBLE_EQ(eval("min(3)"), 1.0);
    EXPECT_THROW(eval("sqrt()"), ParseError);
    EXPECT_THROW(eval("pwr(1, 2, 3, 4)"), ParseError);
    PspiceMacros macros;
    EXPECT_THROW(eval("if(1, 2)"), ParseError);
}

// ============================================================
// .func expansion (expand_funcs)
// ============================================================

TEST(ExpandFuncs, BasicExpansion) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["square"] = FuncDef{{"x"}, "x*x"};
    EXPECT_EQ(expand_funcs("square(3)", fdefs), "((3)*(3))");
    // The expanded result should evaluate to 9
    EXPECT_DOUBLE_EQ(eval(expand_funcs("square(3)", fdefs)), 9.0);
}

// Found by fuzzing: a self-referential or mutually recursive .FUNC made
// expansion run forever. It is now a parse error.
TEST(ExpandFuncs, RecursionIsRejected) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["f"] = FuncDef{{"x"}, "1+f(x)"};
    EXPECT_THROW(expand_funcs("f(2)", fdefs), ParseError);

    std::unordered_map<std::string, FuncDef> mutual;
    mutual["a"] = FuncDef{{"x"}, "b(x)+1"};
    mutual["b"] = FuncDef{{"x"}, "2*a(x)"};
    EXPECT_THROW(expand_funcs("a(2)", mutual), ParseError);
}

TEST(ExpandFuncs, ExponentialExpansionIsBounded) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["f0"] = FuncDef{{"x"}, "x+x"};
    for (int k = 1; k < 40; ++k)
        fdefs["f" + std::to_string(k)] =
            FuncDef{{"x"}, "f" + std::to_string(k - 1) + "(x)*f" + std::to_string(k - 1) + "(x)"};
    EXPECT_THROW(expand_funcs("f39(1)", fdefs), ParseError);
    // A modest chain still expands normally.
    EXPECT_DOUBLE_EQ(eval(expand_funcs("f3(1)", fdefs)), 256.0);
}

TEST(ExpandFuncs, TwoArgFunction) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["myfunc"] = FuncDef{{"x", "y"}, "x*y+1"};
    std::string expanded = expand_funcs("myfunc(3, 4)", fdefs);
    EXPECT_DOUBLE_EQ(eval(expanded), 13.0);
}

TEST(ExpandFuncs, NestedFuncCalls) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["square"] = FuncDef{{"x"}, "x*x"};
    fdefs["double"] = FuncDef{{"x"}, "2*x"};
    // double(square(3)) = double(9) = 18
    std::string expanded = expand_funcs("double(square(3))", fdefs);
    EXPECT_DOUBLE_EQ(eval(expanded), 18.0);
}

TEST(ExpandFuncs, CaseInsensitive) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["square"] = FuncDef{{"x"}, "x*x"};
    // SQUARE should match square (case-insensitive)
    EXPECT_DOUBLE_EQ(eval(expand_funcs("SQUARE(5)", fdefs)), 25.0);
    EXPECT_DOUBLE_EQ(eval(expand_funcs("Square(4)", fdefs)), 16.0);
}

TEST(ExpandFuncs, NoExpansionWhenNoMatch) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["square"] = FuncDef{{"x"}, "x*x"};
    // "squares" should not match "square"
    EXPECT_EQ(expand_funcs("squares(3)", fdefs), "squares(3)");
    // "asquare" should not match "square"
    EXPECT_EQ(expand_funcs("asquare(3)", fdefs), "asquare(3)");
}

TEST(ExpandFuncs, WordBoundaryInBody) {
    std::unordered_map<std::string, FuncDef> fdefs;
    // param name "a" should not match "abs" in body
    fdefs["myfunc"] = FuncDef{{"a"}, "abs(a)"};
    std::string expanded = expand_funcs("myfunc(5)", fdefs);
    // Should expand to (abs((5))) not ((5)bs((5)))
    EXPECT_DOUBLE_EQ(eval(expanded), 5.0);
}

TEST(ExpandFuncs, EmptyFuncDefs) {
    std::unordered_map<std::string, FuncDef> fdefs;
    EXPECT_EQ(expand_funcs("1+2", fdefs), "1+2");
}

TEST(ExpandFuncs, ExpressionWithBraces) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["gain"] = FuncDef{{"x"}, "2*x"};
    // Test with braces around expression
    EXPECT_DOUBLE_EQ(eval(expand_funcs("{gain(5)}", fdefs)), 10.0);
}

TEST(ExpandFuncs, ArgPrecedence) {
    // Make sure parenthesization of args prevents precedence bugs
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["square"] = FuncDef{{"x"}, "x*x"};
    // square(1+2) should be (1+2)*(1+2) = 9, not 1+2*1+2 = 5
    EXPECT_DOUBLE_EQ(eval(expand_funcs("square(1+2)", fdefs)), 9.0);
}

TEST(ExpandFuncs, WrongArgCountSkipped) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["myfunc"] = FuncDef{{"x", "y"}, "x+y"};
    // Wrong number of args — should not expand
    std::string result = expand_funcs("myfunc(3)", fdefs);
    EXPECT_EQ(result, "myfunc(3)");
}

// Deeply-chained .FUNC definitions (vendor MOSFET models nest 11+ levels).
// Regression: the old 10-pass cap + one-expansion-per-pass left the deepest
// helper (e.g. `eg`) unexpanded -> "unknown function 'eg'".
TEST(ExpandFuncs, DeepNestedChain) {
    std::unordered_map<std::string, FuncDef> fdefs;
    // f1 -> f2 -> ... -> f12 (12 levels deep)
    for (int i = 1; i <= 11; ++i) {
        fdefs["f" + std::to_string(i)] =
            FuncDef{{"x"}, "f" + std::to_string(i + 1) + "(x)+1"};
    }
    fdefs["f12"] = FuncDef{{"x"}, "x*2"};
    std::string out = expand_funcs("f1(5)", fdefs);
    // No unexpanded fN( should remain.
    EXPECT_EQ(out.find("f1("), std::string::npos);
    EXPECT_EQ(out.find("f12("), std::string::npos);
    // 5*2 + 11 = 21
    EXPECT_DOUBLE_EQ(eval(out), 21.0);
}

// A heavily-reused helper that appears many times after expansion must still
// fully expand (combinatorial blow-up of occurrences).
TEST(ExpandFuncs, HeavilyReusedHelperExpandsFully) {
    std::unordered_map<std::string, FuncDef> fdefs;
    fdefs["leaf"] = FuncDef{{"x"}, "x+1"};
    // top calls leaf four times; expanding top then leaf must leave no leaf(.
    fdefs["top"] = FuncDef{{"x"}, "leaf(x)+leaf(x)+leaf(x)+leaf(x)"};
    std::string out = expand_funcs("top(0)", fdefs);
    EXPECT_EQ(out.find("leaf("), std::string::npos);
    EXPECT_DOUBLE_EQ(eval(out), 4.0);
}

// ============================================================
// subst_param_names — bare param substitution with guards
// ============================================================
// The value is written as numparam's double_to_string writes it ("%.15e").
TEST(SubstParamNames, BasicSubstitution) {
    std::unordered_map<std::string, double> p{{"iee", 1e-5}};
    EXPECT_EQ(subst_param_names("1.63m - IEE", p), "1.63m - 1.000000000000000e-05");
}

TEST(SubstParamNames, FunctionCallsLeftAlone) {
    std::unordered_map<std::string, double> p{{"v", 3.0}};
    // V(...) is a function call, not the param 'v'.
    EXPECT_EQ(subst_param_names("V(a) + 1", p), "V(a) + 1");
}

TEST(SubstParamNames, DottedHierarchicalNameProtected) {
    // 'x1' is a local param (=34) but must NOT be substituted inside a scoped
    // device name like x1.x1.v_sense3 — otherwise I() refs get mangled to
    // 34.34.v_sense3 and resolution fails.
    std::unordered_map<std::string, double> p{{"x1", 34.0}};
    EXPECT_EQ(subst_param_names("I(x1.x1.v_sense3)", p), "I(x1.x1.v_sense3)");
    // A bare, non-dotted x1 still substitutes.
    EXPECT_EQ(subst_param_names("x1 + 1", p), "3.400000000000000e+01 + 1");
}
