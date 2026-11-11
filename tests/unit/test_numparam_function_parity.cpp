// numparam math functions and the power operator, compared with ngspice 47.
//
// ngspice 47 evaluates a .param or {...} value with numparam (frontend/
// numparam/xpressn.c). Its function table is fixed (mathfunction()), it reads
// the arguments of any function as (v, w, u) = (first, second of three,
// last) with v = 1 and w = 0 when absent, and `^` is pow(fabs(x), y) except
// in the HSPICE and LTspice modes. The PSpice function macros of
// pspice_compat() (inpcompat.c: limit, pwr, pwrs, stp, if, int) exist only
// with `ps` and `a`, or with `ps` and a file read through .include or .lib.
// A value that is not finite fails where it is written into a card.
//
// Each deck runs through the ngspice 47 CLI (several of these errors call
// controlled_exit()) in one ngbehavior mode and through neospice with the same
// mode.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/types.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

using namespace neospice;

namespace {

std::filesystem::path deck_dir() {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_numparam_fn_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    return dir;
}

std::string write_file(const std::string& name, const std::string& text) {
    const auto path = deck_dir() / name;
    std::ofstream(path) << text;
    return path.string();
}

std::string run_cli(const std::string& args) {
    const std::string cmd = "ngspice " + args + " 2>&1";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    std::string out;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) out += buffer;
    pclose(pipe);
    return out;
}

// The node voltages of an operating-point raw file written by ngspice
// (binary, one point; the batch table prints only six digits).
std::map<std::string, double> raw_node_voltages(const std::string& raw_path) {
    std::map<std::string, double> nodes;
    std::ifstream in(raw_path, std::ios::binary);
    if (!in) return nodes;
    const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto binary = data.find("Binary:\n");
    const auto variables = data.find("Variables:\n");
    if (binary == std::string::npos || variables == std::string::npos) return nodes;
    std::istringstream header(data.substr(variables + 11, binary - variables - 11));
    std::string line;
    size_t index = 0;
    while (std::getline(header, line)) {
        std::istringstream row(line);
        size_t position;
        std::string name, kind;
        if (!(row >> position >> name >> kind)) continue;
        double value = 0;
        std::memcpy(&value, data.data() + binary + 8 + 8 * index, sizeof value);
        ++index;
        if (kind == "voltage") nodes[name.substr(2, name.size() - 3)] = value;  // v(x)
    }
    return nodes;
}

// ngspice 47's operating-point node voltages for the deck, empty when it
// rejects the deck. `output` receives the CLI output.
std::map<std::string, double> ngspice47_nodes(const std::string& mode, const std::string& path,
                                              std::string* output = nullptr) {
    const std::string raw = path + ".raw";
    std::filesystem::remove(raw);
    static const bool is_47 = run_cli("-v").find("ngspice-47") != std::string::npos;
    EXPECT_TRUE(is_47) << "the ngspice on PATH must be the pinned ngspice 47 CLI";
    const std::string out = run_cli((mode.empty() ? std::string() : "-D ngbehavior=" + mode + " ") +
                                    "-b -r " + raw + " " + path);
    if (output) *output = out;
    return raw_node_voltages(raw);
}

// neospice configured as `-D ngbehavior=<mode>` is by cli/main.cpp.
void configure(Simulator& sim, const std::string& mode) {
    if (mode.empty()) {
        sim.set_pspice_compat(false);
        return;
    }
    sim.set_pspice_compat(mode == "ps" || mode == "lt" || mode == "psa" ||
                          mode == "a" || mode == "all");
    sim.set_ps_mode(mode.find("ps") != std::string::npos);
    sim.set_ngbehavior_flags(mode.find('a') != std::string::npos,
                             mode.find("lt") != std::string::npos,
                             mode.find("hs") != std::string::npos);
}

// One source per expression, V(n<i>) = {expr}: both simulators give every
// node the same voltage.
void expect_values_match(const std::string& mode, const std::vector<std::string>& exprs,
                         const std::string& preamble = "") {
    std::string deck = "numparam functions\n" + preamble;
    for (size_t i = 0; i < exprs.size(); ++i)
        deck += "V" + std::to_string(i + 1) + " n" + std::to_string(i + 1) +
                " 0 {" + exprs[i] + "}\nR" + std::to_string(i + 1) + " n" +
                std::to_string(i + 1) + " 0 1k\n";
    deck += ".op\n.end\n";
    static int counter = 0;
    const auto path = write_file("values_" + std::to_string(counter++) + ".cir", deck);
    const auto ng = ngspice47_nodes(mode, path);
    ASSERT_EQ(ng.size(), exprs.size()) << "ngspice 47 rejected the deck";
    Simulator sim;
    configure(sim, mode);
    auto ckt = sim.load(path);
    const auto neo = sim.run_dc(ckt);
    ASSERT_TRUE(neo.status.converged);
    for (size_t i = 0; i < exprs.size(); ++i) {
        const std::string node = "n" + std::to_string(i + 1);
        const double expected = ng.at(node);
        const double actual = neo.node_voltages.at("v(" + node + ")");
        EXPECT_NEAR(actual, expected, 1e-9 * std::abs(expected) + 1e-12)
            << "[" << (mode.empty() ? "default" : mode) << "] " << exprs[i];
    }
}

// ngspice 47 rejects `expr` (no operating point, `reason` in its output) and
// neospice rejects the deck with a ParseError.
void expect_both_reject(const std::string& mode, const std::string& expr,
                        const std::string& reason) {
    static int counter = 0;
    const auto path = write_file(
        "reject_" + std::to_string(counter++) + ".cir",
        "numparam rejection\n.param p={" + expr + "}\nV1 a 0 {p}\nR1 a 0 1k\n.op\n.end\n");
    std::string ng;
    const auto solved = ngspice47_nodes(mode, path, &ng);
    const std::string label = "[" + (mode.empty() ? std::string("default") : mode) + "] " + expr;
    EXPECT_NE(ng.find(reason), std::string::npos) << label << "\nngspice 47 output:\n" << ng;
    EXPECT_TRUE(solved.empty()) << label << "\nngspice 47 solved the deck:\n" << ng;
    Simulator sim;
    configure(sim, mode);
    EXPECT_THROW(sim.load(path), ParseError) << label << ": neospice accepted the deck";
}

}  // namespace

// Outside every mode: numparam's own table, the pwr() = |x|^y rule, and the
// (v, w, u) argument fill (pwr(3) is pow(1, 3), sqrt(7, 16) is sqrt(16)).
TEST(NumparamFunctionParity, DefaultModeFunctionsAndArguments) {
    expect_values_match("", {
        "pwr(-2,3)", "pwr(-2,1.5)", "pwr(2,-1)", "pwr(-3,2)", "pwr(2,3,4)", "pwr(3)",
        "pow(-2,3)", "pow(-3,-2)", "pow(2,0.5)", "pow(2,3,4)", "pow(3)",
        "sgn(-3)", "sgn(0)", "sgn(0.25)", "sqr(-3)", "sqr(2,3)", "abs(-2.5)", "abs(-3,-4)",
        "int(-2.7)", "int(2.7)", "nint(2.5)", "nint(3.5)", "nint(-3.5)",
        "ceil(-2.5)", "ceil(2.1)", "floor(-2.5)", "floor(2.9)",
        "arctan(-1)", "atan(2)", "asinh(-1)", "acosh(2)", "atanh(0.5)", "atanh(-0.5)",
        "asin(-0.5)", "acos(-0.5)", "tan(-1)", "sinh(-1)", "cosh(-1)", "tanh(-1)",
        "exp(-2)", "ln(0.5)", "log(0.25)", "log10(0.01)", "sqrt(7,16)", "sqrt(7,8,16)",
        "max(3)", "min(3)", "max(-5,-6,-7)", "min(-5,-6,-7)", "max(-1,-2)", "min(-1,-2)",
        "ternary_fcn(-1,2,3)", "ternary_fcn(0.5,2,3)", "ternary_fcn(0,2,3)",
        "ternary_fcn(1,2)", "ternary_fcn(2)", "limit(5,0)", "limit(-5,0)",
        "gauss(2)", "gauss(-4,0.1)", "agauss(-4,0)", "unif(-3,0)", "aunif(-3,0)",
        "(-2)^3", "(-2)^1.5", "(-8)^(1/3)", "(-2)^-1", "2**-2", "0^0", "-2^2", "2^3^2",
    });
}

TEST(NumparamFunctionParity, PspiceFunctionMacrosAreAbsentOutsidePsa) {
    for (const char* name : {"pwrs(-2,3)", "pwrs(2,3)", "stp(1)", "stp(-1)", "if(1,2,3)",
                             "if(0,2,3)", "atan2(1,2)", "table(1,0,0,2,4)", "u(1)",
                             "uramp(2)"}) {
        const std::string expr = name;
        const std::string undefined = "Undefined parameter [" +
            expr.substr(0, expr.find('(')) + "]";
        expect_both_reject("", expr, undefined);
        expect_both_reject("ps", expr, undefined);
    }
}

TEST(NumparamFunctionParity, NonFiniteValuesFailWhereUsed) {
    for (const char* expr : {"sqrt(-4)", "log(-1)", "ln(0)", "log10(-1)", "log10(0)",
                             "asin(2)", "acos(-2)", "acosh(0.5)", "atanh(2)", "atanh(1)",
                             "pow(-2,1.5)", "pow(-8,1/3)", "pow(0,-1)", "pwr(0,-1)",
                             "1/0", "(0)/(0)", "exp(1000)", "cosh(1000)"}) {
        expect_both_reject("", expr, "unknown parameter");
        expect_both_reject("psa", expr, "unknown parameter");
    }
    // A fourth argument, and no argument at all, are syntax errors.
    expect_both_reject("", "pwr(2,3,4,5)", "Syntax error: letter [,]");
    expect_both_reject("", "sqrt()", "Error");
}

// An unused non-finite parameter is no error: numparam writes a value into a
// card only where it is used, and a parameter that is computed from it stays a
// number.
TEST(NumparamFunctionParity, UnusedNonFiniteParameterIsNotAnError) {
    const auto path = write_file("unused_nan.cir",
        "unused nan\n.param bad={sqrt(-4)}\n.param twice={bad*2}\n"
        ".param choice={bad > 0 ? 1 : 2}\nV1 a 0 {choice}\nR1 a 0 1k\n.op\n.end\n");
    const auto ng = ngspice47_nodes("", path);
    ASSERT_EQ(ng.count("a"), 1u);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto neo = sim.run_dc(ckt);
    ASSERT_TRUE(neo.status.converged);
    EXPECT_NEAR(neo.node_voltages.at("v(a)"), ng.at("a"), 1e-9);
}

// `ps` with `a` (the corpus mode) puts pspice_compat()'s .func macros in the
// deck: pwr(x, a) is pow(x, a), so a negative base keeps its sign, and every
// macro needs exactly its argument count.
TEST(NumparamFunctionParity, PsaPspiceMacros) {
    expect_values_match("psa", {
        "pwr(-2,3)", "pwr(2,-1)", "pwr(-3,2)", "pwr(-3,-1)", "pwr(0,2)", "pwr(1.5,2.5)",
        "if(-1,2,3)", "if(0.5,2,3)", "if(0,2,3)",
        "int(-2.7)", "int(2.7)", "int(-0.5)",
        "limit(5,3,1)", "limit(-5,1,3)", "limit(2,3,1)", "limit(-2,-3,-1)",
        "pow(-2,3)", "sgn(-4)", "pwr(-2,3)*pwr(-2,3)",
        "(-2)^1.5", "(-8)^(1/3)",
    });
    expect_values_match("ltpsa", {"pwr(-2,3)", "if(-1,2,3)", "(-2)^3", "(-2)^1.5"});
    for (const char* expr : {"pwr(3)", "pwr(2,3,4)", "limit(2)", "limit(5,2)",
                             "limit(1,2,3,4)", "if(1,2)", "int(1,2)"})
        expect_both_reject("psa", expr, "parameter mismatch for function call");
    expect_both_reject("psa", "pwr(-2,1.5)", "unknown parameter");
    expect_both_reject("psa", "stp(1)", "Undefined parameter [u]");
    expect_both_reject("psa", "atan2(1,2)", "Undefined parameter [atan2]");
    expect_both_reject("psa", "table(1,0,0,2,4)", "Undefined parameter [table]");
}

// Without `a`, `ps` adds the macros to each file read through .include or
// .lib, and they apply to the whole deck.
TEST(NumparamFunctionParity, PsMacrosFollowIncludedFiles) {
    write_file("numparam_fn_lib.inc", "* library text\n.param libparam=1\n");
    expect_values_match("ps", {"pwr(-2,3)", "if(0,2,3)", "limit(5,3,1)"},
                        ".include " + (deck_dir() / "numparam_fn_lib.inc").string() + "\n");
    expect_values_match("ps", {"pwr(-2,3)", "pwr(-2,1.5)", "pwr(3)", "limit(5,0)"});
    expect_both_reject("ps", "if(1,2,3)", "Undefined parameter [if]");
    expect_both_reject("a", "if(1,2,3)", "Undefined parameter [if]");
}

// The LTspice and HSPICE modes change `^` (xpressn.c operate()).
TEST(NumparamFunctionParity, LtspiceAndHspicePowerOperator) {
    const std::vector<std::string> powers = {
        "(-2)^3", "(-2)^1.5", "(-2)^-2", "(-8)^(1/3)", "(-2)^0.5", "(-2)^2.4",
        "(-2)^(3.0000000000000004)", "2^1.5", "0^0", "0^2", "0^-0.5", "(-2)**3",
        "(-2)**1.5", "2**-2", "-2^2", "2^3^2", "pwr(-2,3)", "pwr(-2,1.5)",
    };
    for (const char* mode : {"lt", "lta", "hs", "hsa"}) {
        std::vector<std::string> finite;
        for (const auto& e : powers)
            if (e != "0^-0.5") finite.push_back(e);
        expect_values_match(mode, finite);
    }
    // hs and ps exclude each other; ps wins.
    expect_values_match("hspsa", {"(-2)^1.5", "(-2)^3", "pwr(-2,3)"});
}

// 47's PSpice-mode pwrs is sgn(x) * pow(x, a), a proven defect
// (tools/ngspice47_corpus_defects.json): pwrs(-2, 3) is +8 there. neospice
// keeps the PSpice definition, -|x|^a, as the behavioral-source pwrs does
// (ParserPsaCompare.PwrsNegativeBaseIsPspiceNotNgspice47).
TEST(NumparamFunctionParity, PsaPwrsIsPspiceNotNgspice47) {
    const auto path = write_file("pwrs_param.cir",
        "pwrs param\nV1 a 0 {pwrs(-2,3)}\nV2 b 0 {pwrs(2,3)}\nV3 c 0 {pwrs(-4,1)}\n.op\n.end\n");
    const auto ng = ngspice47_nodes("psa", path);
    ASSERT_EQ(ng.size(), 3u);
    EXPECT_NEAR(ng.at("a"), 8.0, 1e-9);
    EXPECT_NEAR(ng.at("b"), 8.0, 1e-9);
    EXPECT_NEAR(ng.at("c"), 4.0, 1e-9);
    Simulator sim;
    configure(sim, "psa");
    auto ckt = sim.load(path);
    const auto neo = sim.run_dc(ckt);
    ASSERT_TRUE(neo.status.converged);
    EXPECT_NEAR(neo.node_voltages.at("v(a)"), -8.0, 1e-12);
    EXPECT_NEAR(neo.node_voltages.at("v(b)"), 8.0, 1e-12);
    EXPECT_NEAR(neo.node_voltages.at("v(c)"), -4.0, 1e-12);
}
