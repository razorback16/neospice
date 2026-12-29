// Input errors in used text are fatal, as in ngspice 47.
//
// ngspice 47 stops the run on a missing include, unbalanced .subckt/.ends,
// an unknown subcircuit, a wrong X connection count, an undefined numparam
// parameter, an unknown instance parameter and a shorted voltage branch.
// neospice used to warn and simulate the circuit with the card repaired,
// defaulted to 0 or dropped. Each class below has a deck that ngspice 47
// rejects (run through the ngspice 47 CLI, because several of these errors
// call controlled_exit(), which detaches the shared library) and that
// neospice must reject before any analysis, plus a valid companion deck that
// both simulators must solve to the same operating point.
//
// Defects in library text that the circuit does not instantiate are a
// deliberate, documented difference (docs/source-compatibility.md, "Input
// errors"): neospice still simulates such a circuit.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "core/types.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

using namespace neospice;

namespace {

std::filesystem::path deck_dir() {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_input_errors_" + std::to_string(::getpid()));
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

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    return write_file(name + "_" + std::to_string(counter++) + ".cir", text);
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

// The batch output of the ngspice 47 CLI for one deck.
std::string ngspice47_batch(const std::string& path) {
    static const bool is_47 = run_cli("-v").find("ngspice-47") != std::string::npos;
    EXPECT_TRUE(is_47) << "the ngspice on PATH must be the pinned ngspice 47 CLI";
    return run_cli("-b " + path);
}

// ngspice 47 rejects the deck (no operating point is printed) with `reason`
// in its output, and neospice rejects it with ParseError mentioning `ours`.
void expect_both_reject(const std::string& name, const std::string& text,
                        const std::string& reason, const std::string& ours) {
    const auto path = write_deck(name, text);
    const std::string ng = ngspice47_batch(path);
    EXPECT_NE(ng.find(reason), std::string::npos) << "ngspice 47 output:\n" << ng;
    EXPECT_EQ(ng.find("Node                                  Voltage"), std::string::npos)
        << "ngspice 47 produced an operating point:\n" << ng;
    Simulator sim;
    try {
        auto ckt = sim.load(path);
        ADD_FAILURE() << name << ": neospice accepted a deck ngspice 47 rejects";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find(ours), std::string::npos) << e.what();
    }
}

void expect_op_matches(const DCResult& expected, const std::string& path) {
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

// Both simulators solve the deck to the same operating point.
void expect_both_match(const std::string& name, const std::string& text) {
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    expect_op_matches(expected, path);
}

// neospice solves `defective` to ngspice 47's operating point for `clean`,
// the same circuit without the unused defective library text.
void expect_unused_defect_tolerated(const std::string& name, const std::string& defective,
                                    const std::string& clean) {
    const auto clean_path = write_deck(name + "_clean", clean);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(clean_path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    expect_op_matches(expected, write_deck(name, defective));
}

const char* kDivider = R"(.subckt div a b
R1 a b 1k
R2 b 0 3k
.ends
)";

} // namespace

TEST(InputErrorParity, MissingInclude) {
    expect_both_reject("missing_include", R"(missing include
.include does_not_exist_47.inc
V1 n1 0 1
R1 n1 0 1k
.op
.end
)", "Could not find include file", "Could not find include file");
    write_file("present_47.inc", "R2 n1 0 3k\n");
    expect_both_match("present_include", R"(present include
.include present_47.inc
V1 n1 0 1
R1 n1 0 1k
.op
.end
)");
}

// The corpus case TL2575ADJ: a subcircuit that probes its diode with
// i(D6) and includes a file that is missing. The generated sense source
// does not hide the missing include; with the file present, both solve.
TEST(InputErrorParity, MissingIncludeInSubcircuitWithCurrentProbe) {
    const std::string deck = R"(diode probe in a subcircuit with an include
V1 in 0 3
X1 in out probe
Rl out 0 1k
.subckt probe a y
D6 a m D
R6 m 0 2k
B2 y 0 v=i(D6)*1k
.inc INCLUDE
.ends probe
.op
.end
)";
    const auto with = [&](const std::string& file) {
        std::string text = deck;
        text.replace(text.find("INCLUDE"), 7, file);
        return text;
    };
    expect_both_reject("probe_missing_include", with("missing_standard_47.dio"),
                       "Could not find include file", "Could not find include file");
    write_file("standard_47.dio", ".model D D\n");
    expect_both_match("probe_present_include", with("standard_47.dio"));
}

TEST(InputErrorParity, UnbalancedSubcktEnds) {
    expect_both_reject("extra_ends", std::string("extra .ends\n") + kDivider + R"(.ends
V1 n1 0 1
X1 n1 n2 div
.op
.end
)", "Mismatch of .subckt ... .ends", "Mismatch of .subckt ... .ends");
    expect_both_reject("unclosed_subckt", R"(unclosed .subckt
.subckt div a b
R1 a b 1k
V1 n1 0 1
X1 n1 n2 div
.op
.end
)", "Mismatch of .subckt ... .ends", "Mismatch of .subckt ... .ends");
    // An early .ends leaves the rest of the definition at top level, where
    // every circuit including the text would simulate it (Ltc_Old_Big.lib).
    write_file("early_ends_47.lib", R"(.subckt amp a b
R1 a b 1k
.ends
X9 a b div
.ends amp
)" + std::string(kDivider));
    expect_both_reject("early_ends", R"(early .ends
.include early_ends_47.lib
V1 n1 0 1
X1 n1 n2 div
.op
.end
)", "Mismatch of .subckt ... .ends", "lies outside every .subckt");
    expect_both_match("balanced_subckt", std::string("balanced\n") + kDivider + R"(V1 n1 0 1
X1 n1 n2 div
.op
.end
)");
}

TEST(InputErrorParity, SubcircuitInstances) {
    expect_both_reject("unknown_subckt", R"(unknown subckt
V1 n1 0 1
R1 n1 0 1k
X1 n1 0 nosuch
.op
.end
)", "unknown subckt", "unknown subckt");
    expect_both_reject("too_many_nodes", std::string("too many nodes\n") + kDivider + R"(V1 n1 0 1
X1 n1 n2 n3 div
R3 n3 0 1k
.op
.end
)", "Too many parameters for subcircuit type", "Too many parameters for subcircuit type");
    expect_both_reject("too_few_nodes", std::string("too few nodes\n") + kDivider + R"(V1 n1 0 1
R3 n1 0 1k
X1 n1 div
.op
.end
)", "Too few parameters for subcircuit type", "Too few parameters for subcircuit type");
}

TEST(InputErrorParity, UndefinedParameters) {
    expect_both_reject("undefined_top", R"(undefined parameter
V1 n1 0 1
R1 n1 0 {rx}
.op
.end
)", "Undefined parameter [rx]", "Undefined parameter [rx]");
    expect_both_reject("undefined_in_subckt", R"(undefined parameter in a subcircuit
.subckt load a
R1 a 0 {rx*2}
.ends
V1 n1 0 1
X1 n1 load
.op
.end
)", "Undefined parameter [rx]", "Undefined parameter [rx]");
    expect_both_reject("undefined_source_value", R"(undefined source value
V1 n1 0 {vx}
R1 n1 0 1k
.op
.end
)", "Undefined parameter [vx]", "Undefined parameter [vx]");
    expect_both_reject("undefined_instance_param", R"(undefined X parameter
.subckt load a r=1k
R1 a 0 {r}
.ends
V1 n1 0 1
X1 n1 load r={rx}
.op
.end
)", "Undefined parameter [rx]", "Undefined parameter [rx]");
    // numparam rejects a brace inside a .param formula.
    expect_both_reject("inner_brace_param", R"(brace inside a .param value
.param a=1k
.param b=2*{a}
V1 n1 0 1
R1 n1 0 {b}
.op
.end
)", "Syntax error: letter [{]", "Undefined parameter [b]");
    // A subcircuit default may refer to a top-level parameter. neospice used
    // to resolve it without the top-level scope and run R1 with 0 ohm.
    expect_both_match("default_uses_global", R"(subcircuit default refers to a global
.param rglob=2k
.param b={2*rglob}
.subckt load a r={rglob*2}
R1 a 0 {r}
.ends
V1 n1 0 1
X1 n1 load
R2 n1 0 {b}
.op
.end
)");
}

// T cards: INP2T reads the keywords through INPdevParse and TRApTable
// (tra.c). TRAparam takes an IC vector of one to four values, else
// E_BADPARM; TRAsetup fails when Z0 is not given. (A negative Z0 is accepted:
// Tra47Test.TransientFromOperatingPointAndNegativeZ0.)
TEST(InputErrorParity, TransmissionLineCards) {
    expect_both_reject("t_unknown", R"(T with foo
V1 in 0 1
R1 in a 50
T1 a 0 b 0 Z0=50 TD=1n foo=1
R2 b 0 50
.op
.end
)", "unknown parameter (foo)", "unknown parameter (foo)");
    expect_both_reject("t_ic5", R"(T with five initial conditions
V1 in 0 1
R1 in a 50
T1 a 0 b 0 Z0=50 TD=1n IC=1,2,3,4,5
R2 b 0 50
.op
.end
)", "no such parameter on this device or parameter is missing",
        "no such parameter on this device or parameter is missing");
    expect_both_reject("t_noz0", R"(T without z0
V1 in 0 1
R1 in a 50
T1 a 0 b 0 TD=1n
R2 b 0 50
.op
.end
)", "transmission line z0 must be given", "transmission line z0 must be given");
}

TEST(InputErrorParity, UnknownInstanceParameters) {
    expect_both_reject("l_rser", R"(L with rser
V1 n1 0 1
R1 n1 n2 1k
L1 n2 0 1u rser=1
.op
.end
)", "unknown parameter (rser)", "unknown parameter (rser)");
    expect_both_reject("c_rser", R"(C with rser
V1 n1 0 1
R1 n1 n2 1k
C1 n2 0 1u rser=1
.op
.end
)", "unknown parameter (rser)", "unknown parameter (rser)");
    expect_both_reject("r_foo", R"(R with foo
V1 n1 0 1
R1 n1 0 1k foo=1
.op
.end
)", "unknown parameter (foo)", "unknown parameter (foo)");
    // The AC resistance is the instance parameter AC (respar.c); RAC is not a
    // resistor parameter in ngspice 47.
    expect_both_reject("r_rac", R"(R with rac
V1 n1 0 1
R1 n1 0 1k rac=500
.op
.end
)", "unknown parameter (rac)", "unknown parameter (rac)");
    expect_both_reject("d_thermal", R"(diode thermal=1
V1 n1 0 1
R1 n1 n2 1k
D1 n2 0 dm thermal=1
.model dm d is=1e-14
.op
.end
)", "unknown parameter (1)", "unknown parameter (1)");
    expect_both_reject("d_foo", R"(diode foo=1
V1 n1 0 1
R1 n1 n2 1k
D1 n2 0 dm foo=1
.model dm d is=1e-14
.op
.end
)", "unknown parameter (foo)", "unknown parameter (foo)");
    expect_both_reject("j_foo", R"(jfet foo=1
V1 n1 0 5
R1 n1 n2 1k
J1 n2 0 0 jm foo=1
.model jm njf vto=-2
.op
.end
)", "unknown parameter (foo)", "unknown parameter (foo)");
    expect_both_match("known_instance_parameters", R"(known instance parameters
V1 n1 0 1
R1 n1 n2 1k tc1=1m m=2
L1 n2 n3 1u m=2
C1 n3 0 1u ic=0
R2 n3 0 2k
D1 n3 0 dm area=2
.model dm d is=1e-14
J1 n2 0 0 jm area=1
.model jm njf vto=-2
.op
.end
)");
}

TEST(InputErrorParity, BehavioralSourceErrors) {
    expect_both_reject("b_rpar", R"(B with LTspice Rpar
V1 n1 0 1
R1 n1 n2 1k
B1 n2 0 I=V(n2)*1m Rpar=1k
.op
.end
)", "Undefined parameter [rpar]", "B element expression error");
    expect_both_reject("b_undefined", R"(B undefined identifier
V1 n1 0 1
R1 n1 n2 1k
B1 n2 0 I=V(n2)*gx
.op
.end
)", "Undefined parameter [gx]", "Undefined parameter [gx]");
    expect_both_reject("b_absdelay", R"(B unsupported function
V1 n1 0 1
R1 n1 n2 1k
B1 n2 0 V=absdelay(V(n1),1n)
.op
.end
)", "no such function 'absdelay'", "unknown function 'absdelay'");
    expect_both_match("b_valid", R"(B valid
V1 n1 0 1
R1 n1 n2 1k
B1 n2 0 I=V(n2)*1m
.op
.end
)");
    // INPevaluate reads a non-number as 0 and leaves it in the line, so
    // INPdevParse then takes abc as a parameter name (asrc.c ASRCpTable).
    expect_both_reject("b_m_word", R"(B with m=abc
V1 n1 0 1
R1 n1 n2 1k
B1 n2 0 I=V(n2)*1m m=abc
.op
.end
)", "unknown parameter (abc)", "unknown parameter (abc)");
    // A parameter before the expression leaves the first '=' to tc1, and the
    // expression then names v (inp_bsource_compat, inp_modify_exp).
    expect_both_reject("b_param_first", R"(B with tc1 first
V1 n1 0 1
R1 n1 n2 1k
B1 n2 0 tc1=0.01 I=V(n2)*1m
.op
.end
)", "Undefined parameter [i]", "B element requires V={expr} or I={expr}");
    expect_both_match("b_instance_parameters", R"(B instance parameters
V1 n1 0 1
R1 n1 n2 1k
B1 n2 0 I=V(n2)*1m m=3 reciprocm=1 tc1=0.02 reciproctc=1 dtemp=4
B2 n3 0 V=2*V(n1) M=2 tc2=1e-4 temp=40
R2 n3 0 1k
.op
.end
)");
}

// ngspice 47 inp_compat (inpcom.c:6838-6846, 6915-6923) lowers an R card
// whose value names v(, i(, temper, hertz or time, and every C card holding
// "q=", to a B source network, and stops the run when the card has no {...}
// equation. In a definition the circuit does not instantiate the card is
// commented out first (comment_out_unused_subckt_models) and does no harm.
TEST(InputErrorParity, MalformedBehavioralPassives) {
    expect_both_reject("r_unbraced_v", R"(resistor equation without braces
V1 a 0 1
R1 a 0 1k*v(a)
.op
.end
)", "mal formed resistor instance", "mal formed resistor instance");
    expect_both_reject("c_unbraced_q", R"(charge without braces
V1 a 0 1
R1 a b 1k
C1 b 0 Q=1e-9
.op
.end
)", "mal formed capacitor instance", "mal formed capacitor instance");
    expect_both_match("unused_malformed_passive", R"(unused malformed behavioral passives
.subckt bad a b
R1 a b 1k*v(a)
C1 a b Q=1e-9
.ends
V1 a 0 1
R1 a b {1k*(1+v(a))}
R2 b 0 1k
C1 b 0 Q={1n*v(b)}
.op
.end
)");
}

TEST(InputErrorParity, ShortedVoltageBranches) {
    expect_both_reject("v_short", R"(shorted V
V1 n1 0 1
R1 n1 0 1k
V2 n1 n1 1
.op
.end
)", "instance v2 is a shorted VSRC", "instance v2 is a shorted VSRC");
    expect_both_reject("e_short", R"(shorted E
V1 n1 0 1
R1 n1 0 1k
E1 n1 n1 n1 0 2
.op
.end
)", "instance e1 is a shorted VCVS", "instance e1 is a shorted VCVS");
    expect_both_reject("h_short", R"(shorted H
V1 n1 0 1
R1 n1 0 1k
H1 n1 n1 V1 2
.op
.end
)", "instance h1 is a shorted CCVS", "instance h1 is a shorted CCVS");
    expect_both_reject("b_short", R"(shorted B
V1 n1 0 1
R1 n1 0 1k
B1 n1 n1 V=1
.op
.end
)", "instance b1 is a shorted ASRC", "instance b1 is a shorted ASRC");
}

// The deliberate difference: defects in library text the circuit does not
// instantiate are tolerated. ngspice 47 already tolerates these card errors
// in an uninstantiated definition, so this deck matches 47 directly.
TEST(InputErrorParity, UnusedDefinitionErrorsMatchNgspice47) {
    expect_both_match("unused_definition", R"(unused definition with errors
.subckt bad a b
R1 a b {rnope}
L1 a b 1u rser=1
X9 a b nosuch
.ends
V1 n1 0 1
R1 n1 0 1k
.op
.end
)");
}

// ngspice 47 rejects any deck with a missing include or an unbalanced
// .subckt/.ends, even inside a definition the circuit never instantiates.
// neospice simulates the circuit, which is the clean circuit; instantiating
// the defective definition is still an error.
TEST(InputErrorParity, UnusedLibraryStructureDefectsTolerated) {
    write_file("unused_defects_47.lib", std::string(kDivider) + R"(.subckt unused_inc a b
.include does_not_exist_unused_47.inc
R1 a b 1k
.ends
.subckt truncated a b
R1 a b 1k
.ends
.ends truncated
.subckt open a b
R1 a b 1k
)");
    const std::string clean = std::string("unused library defects\n") + kDivider + R"(V1 n1 0 1
X1 n1 n2 div
.op
.end
)";
    expect_unused_defect_tolerated("unused_library_defects", R"(unused library defects
.include unused_defects_47.lib
V1 n1 0 1
X1 n1 n2 div
.op
.end
)", clean);
    const auto rejected = ngspice47_batch(write_deck("unused_library_defects_47", R"(unused library defects
.include unused_defects_47.lib
V1 n1 0 1
X1 n1 n2 div
.op
.end
)"));
    EXPECT_NE(rejected.find("Could not find include file"), std::string::npos) << rejected;

    for (const char* used : {"unused_inc", "truncated", "open"}) {
        const auto path = write_deck(std::string("used_") + used,
                                     std::string("used defective definition\n"
                                                 ".include unused_defects_47.lib\n"
                                                 "V1 n1 0 1\nX1 n1 n2 ") +
                                         used + "\nR9 n2 0 1k\n.op\n.end\n");
        Simulator sim;
        EXPECT_THROW(sim.load(path), ParseError) << used;
    }
}

// Text at the top level of an included file that cannot be built as a card:
// vendor-library prose without a '*', ASCII-art pin diagrams, DOS end-of-file
// bytes. ngspice 47 rejects the whole deck for each of these lines wherever
// it is. neospice rejects it in the deck itself and in an instantiated
// subcircuit body, as 47 does. At the top level of an included file it is
// library text the circuit does not use: neospice warns, ignores the card and
// solves the circuit to 47's operating point for the deck without the line.
namespace {
struct LibraryTextCase {
    const char* name;
    const char* line;
    const char* ng_in_deck;  // ngspice 47 message when the deck holds the line
    const char* ng_in_body;  // ngspice 47 message when an instantiated body holds it
    const char* ours;        // neospice parse error in both places
};

const LibraryTextCase kLibraryTextCases[] = {
    // burrbn.lib / maxim.lib pin diagrams
    {"ascii_art", "                 |  |   |  |     |", "unknown device type",
     "unknown device type", "unknown device type '|'"},
    // LTC_ampliop.lib: DOS end-of-file bytes after the last model
    {"dos_eof", "\x1a\x1a\x1a\x1a", "unknown device type", "unknown device type",
     "unknown device type"},
    // vishay.lib line 1
    {"t_prose", "This file contain the following P-spice models", "unknown parameter (p)",
     "unknown parameter (p)", "unknown parameter (p)"},
    // onsemi.lib: a comment wrapped onto its own line
    {"s_short", "subcircuit", "Unable to find definition of model", "too few nodes",
     "S element requires name"},
    // elantec.lib
    {"o_short", "ohms.", "Unable to find definition of model", "too few nodes",
     "O element requires name"},
    // fairchild_NMOS.lib
    {"b_prose", " BSS123 ELECTRICAL MODEL (SOT-23 Single N-Ch DMOS)", "mal formed B source instance",
     "mal formed B source instance", "B element requires V={expr} or I={expr}"},
    // OpAmp_ST.lib: the tail of a wrapped comment
    {"e_short", "es.", "bad syntax of line", "bad syntax of line", "bad syntax of line"},
    // motorsen.lib / msensor.lib
    {"v_short", "   voltage.", "Not enough parameters for v source",
     "Not enough parameters for v source", "VSource requires name"},
    // Cree_Shottky.lib: a pasted simulator message (resolved after all cards)
    {"w_prose", "Warning: Multiple definitions of model \"x\" Type: Diode",
     "Unable to find definition of model model", "Unable to find definition of model model",
     "W element references unknown model 'model'"},
    {"s_prose", "Some switch text here and more words", "Unable to find definition of model more",
     "Unable to find definition of model more", "S element references unknown model 'more'"},
    {"k_prose", "Keep in mind the coupling", "unknown parameter (coupling)",
     "unknown parameter (coupling)", "invalid coupling coefficient"},
    {"r_prose", "Rated values at the time zero", "mal formed resistor instance",
     "mal formed resistor instance", "mal formed resistor instance"},
    {"y_prose", "Your model here", "model name is not found", "too few nodes",
     "model name is not found"},
    {"p_prose", "please see the note", "Unable to find definition of model note",
     "Unable to find definition of model note", "Unable to find definition of model note"},
};

// ngspice 47 produced no operating point for the deck.
void expect_ngspice47_rejects(const std::string& path) {
    const std::string ng = ngspice47_batch(path);
    EXPECT_EQ(ng.find("Node                                  Voltage"), std::string::npos)
        << "ngspice 47 produced an operating point:\n" << ng;
}
} // namespace

TEST(InputErrorParity, TopLevelLibraryTextTolerated) {
    const std::string divider = ".subckt div a b\nR1 a b 1k\nR2 b 0 3k\n.ends\n";
    const std::string clean =
        "library text\n" + divider + "V1 n1 0 1\nX1 n1 n2 div\nR9 n2 0 1k\n.op\n.end\n";
    for (const auto& c : kLibraryTextCases) {
        SCOPED_TRACE(c.name);
        const std::string lib = std::string("lib_text_") + c.name + "_47.lib";
        write_file(lib, std::string("* vendor library\n") + c.line + "\n" + divider);
        const std::string defective = "library text\n.include " + lib +
                                      "\nV1 n1 0 1\nX1 n1 n2 div\nR9 n2 0 1k\n.op\n.end\n";
        // The deliberate difference: 47 stops on the unused library text.
        expect_ngspice47_rejects(write_deck(std::string("lib_text_47_") + c.name, defective));
        expect_unused_defect_tolerated(std::string("lib_text_") + c.name, defective, clean);

        // The same line in the deck itself is used input: fatal, as in 47.
        expect_both_reject(std::string("deck_text_") + c.name,
                           std::string("deck text\n") + c.line +
                               "\nV1 n1 0 1\nR1 n1 n2 1k\nR2 n2 0 3k\n.op\n.end\n",
                           c.ng_in_deck, c.ours);
        // In the body of an instantiated subcircuit, also from an included
        // file, it is used input too.
        expect_both_reject(std::string("body_text_") + c.name,
                           std::string("body text\n.subckt div a b\n") + c.line +
                               "\nR1 a b 1k\nR2 b 0 3k\n.ends\nV1 n1 0 1\nX1 n1 n2 div\n.op\n.end\n",
                           c.ng_in_body, c.ours);
        const std::string body_lib = std::string("lib_body_") + c.name + "_47.lib";
        write_file(body_lib, std::string(".subckt div a b\n") + c.line +
                                 "\nR1 a b 1k\nR2 b 0 3k\n.ends\n");
        expect_both_reject(std::string("lib_body_text_") + c.name,
                           "body text\n.include " + body_lib +
                               "\nV1 n1 0 1\nX1 n1 n2 div\n.op\n.end\n",
                           c.ng_in_body, c.ours);
    }

    // A .lib section is included text as well.
    write_file("lib_text_section_47.lib", std::string(".lib typ\n") + "This file contain models\n" +
                                              divider + ".endl typ\n");
    const std::string section = "library text\n.lib lib_text_section_47.lib typ\n"
                                "V1 n1 0 1\nX1 n1 n2 div\nR9 n2 0 1k\n.op\n.end\n";
    expect_ngspice47_rejects(write_deck("lib_text_section_47", section));
    expect_unused_defect_tolerated("lib_text_section", section, clean);
}

// A card neospice cannot simulate is never ignored, because ngspice 47 may
// build it: here a URC line whose model has a TEMPER expression, at the top
// level of an included file. 47 solves this deck; neospice rejects it rather
// than drop the device.
TEST(InputErrorParity, UnsupportedLibraryCardStaysFatal) {
    write_file("lib_urc_47.lib", ".subckt div a b\nR1 a b 1k\nR2 b 0 3k\n.ends\n"
                                 "U1 n2 0 0 urcm l=1u\n.model urcm urc rperl={1000+0*temper}\n");
    const auto path = write_deck("lib_urc", "unsupported library card\n.include lib_urc_47.lib\n"
                                            "V1 n1 0 1\nX1 n1 n2 div\n.op\n.end\n");
    EXPECT_NE(ngspice47_batch(path).find("Node                                  Voltage"),
              std::string::npos);
    Simulator sim;
    try {
        auto ckt = sim.load(path);
        ADD_FAILURE() << "neospice dropped a URC card ngspice 47 builds";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("temperature expressions on URC models"), std::string::npos) << e.what();
    }
}

// ngspice 47 inp_read strips a UTF-8 byte order mark from the start of every
// line it reads, in the main deck and in every included file.
TEST(InputErrorParity, Utf8ByteOrderMark) {
    const std::string bom = "\xEF\xBB\xBF";
    write_file("bom_lib_47.lib", bom + "* library with a BOM\n.subckt bomdiv a b\nR1 a b 1k\nR2 b 0 3k\n.ends\n");
    expect_both_match("bom_include", "bom include\n.include bom_lib_47.lib\nV1 n1 0 1\nX1 n1 n2 bomdiv\n.op\n.end\n");
    // BOM directly on a .subckt card (first line of the library).
    write_file("bom_lib2_47.lib", bom + ".subckt bomdiv2 a b\nR1 a b 1k\nR2 b 0 3k\n.ends\n");
    expect_both_match("bom_include_card", "bom include card\n.include bom_lib2_47.lib\nV1 n1 0 1\nX1 n1 n2 bomdiv2\n.op\n.end\n");
    // BOM on the main deck's title line.
    expect_both_match("bom_main", bom + "bom main deck\nV1 n1 0 1\nR1 n1 n2 1k\nR2 n2 0 3k\n.op\n.end\n");
}

// vsrcpar.c and isrcpar.c return E_BADPARM for a PULSE, SIN, EXP, PWL, SFFM
// or AM vector with fewer than two values. neospice used to take the missing
// values as omitted and simulate the card.
TEST(InputErrorParity, SourceWaveformsNeedTwoValues) {
    for (const std::string kind : {"PULSE", "SIN", "EXP", "PWL", "SFFM", "AM"}) {
        for (const std::string device : {"V1 n1 0 ", "I1 0 n1 "}) {
            expect_both_reject(kind, "short " + kind + "\n" + device + kind +
                                         "(1)\nR1 n1 0 1k\n.op\n.end\n",
                               "no such parameter on this device or parameter is missing",
                               "needs at least two values");
        }
    }
    expect_both_match("two_values", R"(two waveform values
V1 n1 0 SIN(1 2)
I1 0 n2 PULSE(1m 2m)
R1 n1 0 1k
R2 n2 0 1k
.op
.end
)");
}

// The ngspice 47 CLI reads EXTERNAL as an unknown parameter; the shared
// library needs a host callback for it.
TEST(InputErrorParity, ExternalSourceIsRejected) {
    expect_both_reject("v_external", "external V\nV1 n1 0 external\nR1 n1 0 1k\n.op\n.end\n",
                       "unknown parameter (external)", "EXTERNAL is not supported");
    expect_both_reject("i_external", "external I\nI1 0 n1 external\nR1 n1 0 1k\n.op\n.end\n",
                       "unknown parameter (external)", "EXTERNAL is not supported");
}

// restemp.c computes RESconduct = m / (resist * factor * scale) with no guard,
// so a temperature factor of exactly zero gives an infinite conductance and
// the operating point fails ("Transient op failed, timestep too small").
// neospice used to clamp that resistance to 1 mOhm and solve the circuit.
TEST(InputErrorParity, ResistorZeroTemperatureFactorFailsOp) {
    const auto path = write_deck("res_zero_factor", R"(zero temperature factor
V1 n1 0 DC 1
R1 n1 n2 1k tc1=-1
R2 n2 0 1k
.options temp=28 tnom=27
.op
.end
)");
    const std::string ng = ngspice47_batch(path);
    EXPECT_NE(ng.find("The operating point could not be simulated successfully"),
              std::string::npos) << ng;
    EXPECT_EQ(ng.find("Node                                  Voltage"), std::string::npos) << ng;
    Simulator sim;
    auto ckt = sim.load(path);
    try {
        const auto actual = sim.run_dc(ckt);
        EXPECT_FALSE(actual.status.converged);
    } catch (const std::exception& e) {
        EXPECT_NE(std::string(e.what()).find("failed to converge"), std::string::npos) << e.what();
    }

    // The same deck with a nonzero factor solves to 47's operating point.
    expect_both_match("res_nonzero_factor", R"(nonzero temperature factor
V1 n1 0 DC 1
R1 n1 n2 1k tc1=-0.5
R2 n2 0 1k
.options temp=28 tnom=27
.op
.end
)");
}

// ngspice 47 inp_change_quotes (inpcom.c) turns each pair of single quotes on
// a card into '{' and '}' before numparam runs, so 'expr' is {expr} in a
// .param value, a B source expression, an element value and a waveform
// argument.
TEST(InputErrorParity, QuotedExpressionsAreBraced) {
    expect_both_match("quoted_param", R"(quoted .param values
.param r='2*3' q = 'r + 1'
V1 n1 0 1
R1 n1 n2 {r}
R2 n2 0 'q'
R3 n2 0 'r * 2 + 1'
.op
.end
)");
    expect_both_match("quoted_b_source", R"(quoted B expression
.param g=3
V1 n1 0 1
B1 n2 0 V='g*v(n1) + 1'
R1 n2 0 1k
B2 n3 0 I='v(n1)/4'
R2 n3 0 1k
.op
.end
)");
}

TEST(InputErrorParity, QuotedSourceArgumentsInSubcircuit) {
    const auto path = write_deck("quoted_pulse", R"(quoted pulse arguments in a subcircuit
.subckt tsw in1 in2 t1=1n t2=2n on=0
.param ron=1m roff=10Meg
.param tr=1u tf=1u
S1 in1 in2 ctl 0 tsw
.model tsw sw vt=1 vh=0.02 ron='ron' roff='roff'
.if(on==0)
Vsw ctl 0 DC 0.0 PULSE(0 2 't1' 'tr' 'tf' 't2 - t1' 10000)
.else
Vsw ctl 0 DC 0.0 PULSE(2 0 't1' 'tr' 'tf' 't2 - t1' 10000)
.endif
.ends
V1 n1 0 1
R1 n1 n2 1
R2 n2 0 1
R3 n2 n22 1
Xswitch n22 0 tsw t1=1m t2=2m on=0
.tran 100u 3m
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto cmp = compare_transient(expected, std::get<TransientResult>(run.analysis),
                                       {1e-6, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.voltages.size() + expected.currents.size(), cmp.signals.size());
}

// INPgetTok/INPgetUTok (inpgtok.c) treat '(' ')' ',' as separators, so
// DC(0.18), DC (0.18), (0.18) and AC(1,90) read as DC 0.18, 0.18 and AC 1 90.
TEST(InputErrorParity, SourceCardParenthesesAreSeparators) {
    expect_both_match("source_paren_values", R"(parenthesized source values
V1 n1 0 DC(0.18)
V2 n2 0 (0.25)
V3 n3 0 DC (0.5)
V4 n4 0 dc(1) AC(1,90)
V5 n5 0 DC(2) AC (1 45)
I1 0 n6 DC(1m)
I2 0 n7 (2m)
I3 0 n8 DC (3m) AC(1)
V6 n9 0 DC 1 PULSE(0 1 0 1n 1n 5n 10n)
R1 n1 0 1k
R2 n2 0 1k
R3 n3 0 1k
R4 n4 0 1k
R5 n5 0 1k
R6 n6 0 1k
R7 n7 0 1k
R8 n8 0 1k
R9 n9 0 1k
.op
.end
)");
}

// INPdevParse (inpdpar.c:125-133): a token on a V or I card that is not a
// parameter keyword stops the deck with "unknown parameter". A bare number is
// the leading DC value only as the first token; one after "DC x" is unknown.
// Numbers after a waveform call join its vector, and every keyword of the
// device tables is accepted.
TEST(InputErrorParity, SourceCardUnknownTokenIsRejected) {
    const auto card = [](const std::string& source) {
        return "source card\n" + source + "\nR1 7 0 1k\n.op\n.end\n";
    };
    const char* rejected[] = {
        "V1 7 0 DC 0.18 foo",
        "V1 7 0 DC 0.18 0.5",
        "V1 7 0 5 foo",
        "V1 7 0 foo",
        "V1 7 0 PULSE(0 1 0 1n 1n 5n 10n) foo",
        "V1 7 0 DC 1 AC 1 2 3",
        "V1 7 0 DC 1 SINFOO(0 1 1k)",
        "V1 7 0 DC 1 M 2",
        "I1 7 0 DC 1 foo",
        "I1 7 0 1 2 3",
        "I1 7 0 DC 1 V 2",
    };
    int n = 0;
    for (const char* source : rejected) {
        const auto path = write_deck("source_unknown_" + std::to_string(n++), card(source));
        const std::string ng = ngspice47_batch(path);
        EXPECT_NE(ng.find("Error on line 2"), std::string::npos) << source << "\n" << ng;
        Simulator sim;
        try {
            auto ckt = sim.load(path);
            ADD_FAILURE() << source << ": neospice accepted a card ngspice 47 rejects";
        } catch (const ParseError& e) {
            EXPECT_NE(std::string(e.what()).find("unknown parameter"), std::string::npos)
                << source << ": " << e.what();
        }
    }
    expect_both_match("source_known_keywords", R"(source keywords
V1 n1 0 DC 1 AC 1 0
V2 n2 0 DC 1 ACMAG 2 ACPHASE 3 R 0 TD 1
V3 n3 0 PULSE(0 1 0 1n 1n 5n 10n) 5 AC 1
V4 n4 0 SINE(0 1 1k)
V5 n5 0 DC 1 DISTOF1 1 DISTOF2 1 0
V6 n6 0 DC 1 Z0 50 PHASE 0
V7 n7 0 PWL(0 0 1 1) R=0 TD=1
V8 n8 0 DC 1 FILE x
V9 n9 0 5 DC 2
I1 0 n10 DC 1 M 2 R 1 TD 1
I2 0 n11 DC 1 C 2
I3 0 n12 DC 1 DISTOF1 1
R1 n1 0 1k
R2 n2 0 1k
R3 n3 0 1k
R4 n4 0 1k
R5 n5 0 1k
R6 n6 0 1k
R7 n7 0 1k
R8 n8 0 1k
R9 n9 0 1k
R10 n10 0 1k
R11 n11 0 1k
R12 n12 0 1k
.op
.end
)");
}

// VSRC_R / ISRC_R (vsrcpar.c:128-166, isrcpar.c:130-168) check R against the
// latest waveform vector of any kind (not only PWL): R >= the entry at
// order-2, or R equal to no even-index entry, fails the card.
TEST(InputErrorParity, SourceRepeatIsCheckedAgainstAnyWaveformVector) {
    const auto card = [](const std::string& source) {
        return "source card\n" + source + "\nR1 7 0 1k\n.op\n.end\n";
    };
    const char* rejected[] = {
        "V1 7 0 SIN(0 1 1k) R=1 TD=2",
        "V1 7 0 SIN(0 1) R=0",
        "V1 7 0 SIN(0 1 1k) R=1k",
        "V1 7 0 SIN(0 1 1k 1m) R=1m",
        "V1 7 0 PULSE(0 1 0 1n 1n 5n 10n) R=10n",
        "V1 7 0 PULSE(0 1 0 1n 1n 5n 10n) R=1",
        "V1 7 0 PWL(0 0 1 1) R=0.5",
        "V1 7 0 PWL(0 0 1 1) R=1",
        "V1 7 0 PWL(0 0 1 1) R=1 PWL(0 0 2 2)",
        "V1 7 0 SIN(0 1 1k 1m) R=0 R=3",
        "I1 7 0 SIN(0 1 1k) R=1",
    };
    int n = 0;
    for (const char* source : rejected) {
        const auto path = write_deck("source_repeat_" + std::to_string(n++), card(source));
        const std::string ng = ngspice47_batch(path);
        EXPECT_NE(ng.find("repeat start time value"), std::string::npos) << source << "\n" << ng;
        Simulator sim;
        try {
            sim.load(path);
            ADD_FAILURE() << source << ": neospice accepted a card ngspice 47 rejects";
        } catch (const ParseError& e) {
            EXPECT_NE(std::string(e.what()).find("repeat start time value"), std::string::npos)
                << source << ": " << e.what();
        }
    }
    expect_both_match("source_repeat_ignored", R"(R that 47 does not apply
V1 n1 0 SIN(0 1 1k) R=0 TD=2
V2 n2 0 SIN(0 1 1k) R=-1
V3 n3 0 PULSE(0 1 0 1n 1n 5n 10n) R=0
V4 n4 0 DC 5 R=1
V5 n5 0 PWL(0 0 1 1) R=0 SIN(0 1 1k) 
V6 n6 0 SIN(0 1 1k) R
V7 n7 0 PWL(0 0 1 1) R=0 R=-1
I1 0 n8 SIN(0 1 1k) R=0
R1 n1 0 1k
R2 n2 0 1k
R3 n3 0 1k
R4 n4 0 1k
R5 n5 0 1k
R6 n6 0 1k
R7 n7 0 1k
R8 n8 0 1k
.op
.end
)");
}

// INPgetValue (inpgval.c:33-35) ignores the failure of INPevaluate for an
// IF_REAL parameter: a keyword at the end of the card, or followed by a token
// that is not a number, gets the value 0 and the token is read as the next
// parameter.
TEST(InputErrorParity, SourceRealKeywordWithoutValueIsZero) {
    expect_both_match("source_keyword_zero_op", R"(keyword without a value
V2 n2 0 DC 5 DC
V3 n3 0 DC 5 DC AC 1
I1 0 n4 DC 5 M
I2 0 n5 DC 5 C
I3 0 n6 DC 5 M M 2
I4 0 n7 DC 5 C 2 C
R2 n2 0 1k
R3 n3 0 1k
R4 n4 0 1k
R5 n5 0 1k
R6 n6 0 1k
R7 n7 0 1k
.op
.end
)");
    const auto ac_path = write_deck("source_keyword_zero_ac", R"(keyword without a value
V1 n1 0 DC 1 ACMAG
V2 n2 0 DC 1 AC 2 ACPHASE
V3 n3 0 AC 1 ACMAG AC 1
V4 n4 0 AC 2 3 ACMAG 5 ACPHASE
I1 0 n5 AC 3 M
I2 0 n6 AC 3 M 2
R1 n1 0 1k
R2 n2 0 1k
R3 n3 0 1k
R4 n4 0 1k
R5 n5 0 1k
R6 n6 0 1k
.ac lin 1 1k 1k
.end
)");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(ac_path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(ac_path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());

    // R and TD read as 0 as well (a later TD replaces an earlier one; the
    // second PWL replaces the vector and keeps R).
    const auto tran_path = write_deck("source_keyword_zero_tran", R"(keyword without a value
V1 n1 0 PWL(0 0 1m 1 2m 0) TD=0.5m TD R=0
V2 n2 0 PWL(0 0 1m 1) R=0 PWL(0 0 2m 2)
V3 n3 0 PWL(0 0 1m 1 2m 0) R=1m TD R
R1 n1 0 1k
R2 n2 0 1k
R3 n3 0 1k
.tran 20u 6m
.end
)");
    const auto texpected = ngspice.run_transient(tran_path);
    ASSERT_FALSE(texpected.time.empty()) << ngspice.diagnostics();
    Simulator tsim;
    auto tckt = tsim.load(tran_path);
    const auto trun = tsim.run(tckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(trun.analysis));
    const auto tcmp =
        compare_transient(texpected, std::get<TransientResult>(trun.analysis), {1e-6, 1e-9});
    EXPECT_TRUE(tcmp.passed) << tcmp.worst_signal << ": " << tcmp.worst_error;
    EXPECT_FALSE(tcmp.signals.empty());
}

// INP2R (inp2r.c), INP2C (inp2c.c), INP2L (inp2l.c): a model token that names
// a defined model of another type fails the card with "incorrect model type".
// With ".model" in the card text inp_dodeck only warns and the instance is
// not made (its nodes exist); otherwise the run stops.
TEST(InputErrorParity, WrongModelTypeOnPassiveCard) {
    // Library text missing a newline: the .MODEL lands on the R2 card.
    expect_both_match("r_wrong_model_warned", R"(R2 glued to .model
.model DX D(IS=1e-14)
V1 n1 0 5
R1 n1 n2 1k
R2 n2 0 1k.model DX D(M=0.5)
R3 n2 n3 1k
R4 n3 0 2k
.op
.end
)");
    expect_both_match("c_wrong_model_warned", R"(C glued to .model
.model DX D(IS=1e-14)
V1 n1 0 5
R1 n1 n2 1k
R2 n2 0 1k
C1 n2 0 1u.model DX D(M=0.5)
.op
.end
)");
    expect_both_match("l_wrong_model_warned", R"(L glued to .model
.model DX D(IS=1e-14)
V1 n1 0 5
R1 n1 n2 1k
R2 n2 0 1k
L1 n2 0 1u.model DX D(M=0.5)
.op
.end
)");
    expect_both_reject("r_wrong_model", R"(R names a diode model
.model DX D(IS=1e-14)
V1 n1 0 5
R1 n1 n2 1k
R2 n2 0 1k DX
.op
.end
)", "incorrect model type for resistor", "incorrect model type for resistor");
    expect_both_reject("c_wrong_model", R"(C names a diode model
.model DX D(IS=1e-14)
V1 n1 0 5
R1 n1 n2 1k
C1 n2 0 DX 1u
.op
.end
)", "incorrect model type", "incorrect model type");
    expect_both_reject("l_wrong_model", R"(L names a diode model
.model DX D(IS=1e-14)
V1 n1 0 5
R1 n1 n2 1k
L1 n2 0 DX 1u
.op
.end
)", "incorrect model type", "incorrect model type");
}

// The INP2x device parsers read node names with INPgetNetTok (inpgtok.c:
// 150-232): '(' ')' ',' '=' before a name are skipped and ')' ',' '=' end it,
// so "(x)" is node x, "(0)" is ground, "y)" is y and "net_(analog)" is the node
// net_(analog. A subcircuit body reads its nodes with gettok_node (subckt.c
// translate), so "(a)" there is a; an X actual keeps its text (settrans uses
// gettok) and the body card that receives it cuts it as INPgetNetTok does.
// The node names must agree, not only the values: a node that 47 merges with
// another must not stay a separate node.
TEST(InputErrorParity, DeviceNodeTokensReadAsInpGetNetTok) {
    const auto check = [](const std::string& name, const std::string& text,
                          const std::string& must_have) {
        const auto path = write_deck(name, text);
        NgspiceRunner ngspice;
        const auto expected = ngspice.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
        Simulator sim;
        auto ckt = sim.load(path);
        const auto actual = sim.run_dc(ckt);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        std::string exp_names, act_names;
        for (const auto& [n, v] : expected.node_voltages) exp_names += n + " ";
        for (const auto& [n, v] : actual.node_voltages) act_names += n + " ";
        EXPECT_EQ(exp_names, act_names);
        EXPECT_NE(exp_names.find(must_have), std::string::npos) << exp_names;
    };
    check("net_tok_top", R"(node tokens on top-level device cards
V1 in 0 1
R1 in net_(analog) 1k
R_(analog) net_(analog) 0 100k
R2 in (x) 1k
R3 x 0 1k
R4 in (y 2k
R5 y) 0 2k
C1 (x) 0 1p
L1 x (z) 1u
R6 z (0) 3k
E1 (e1) (0) (x) 0 2
R7 e1 0 1k
G1 (0) g1 (x) (0) 1m
R8 g1 0 1k
B1 (bo) (0) v=v(x)*2
RB bo 0 1k
J1 (in) (x) (0) jm
.model jm njf
H1 h1 (0) V1 1
RH h1 0 1k
S1 (s1) (0) (in) (0) sm
.model sm sw vt=0.5
RS s1 in 1k
W1 (w1) (0) V1 wm
.model wm csw it=1m
RW w1 in 1k
.op
.end
)", "net_(analog");
    check("net_tok_subckt", R"(node tokens in a subcircuit
.subckt s1 p q (analog)
R1 p q 1k
R3 (a) b 1k
R4 b 0 1k
E1 (eo) (0) (p) (q) 2
RE eo 0 1k
G1 0 go p (q) 1m
RG go 0 1k
.ends
V1 in 0 1
R1 in net_(analog) 1k
X1 net_(analog) 0 net2_(analog) s1
R_(analog) net2_(analog) 0 100k
.op
.end
)", "net2_(analog");
}

namespace {
// Both simulators solve the deck to the same operating point with the same
// node and branch names.
void expect_same_names_and_op(const std::string& name, const std::string& text) {
    SCOPED_TRACE(name);
    const auto path = write_deck(name, text);
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    std::string exp_names, act_names;
    for (const auto& [n, v] : expected.node_voltages) exp_names += n + " ";
    for (const auto& [n, v] : expected.branch_currents) exp_names += n + " ";
    for (const auto& [n, v] : actual.node_voltages) act_names += n + " ";
    for (const auto& [n, v] : actual.branch_currents) act_names += n + " ";
    EXPECT_EQ(exp_names, act_names);
}

// ngspice 47 runs the deck or not (`runs`), and neospice refuses it as
// unsupported input.
void expect_refused_as_unsupported(const std::string& name, const std::string& text,
                                   bool runs) {
    SCOPED_TRACE(name);
    const auto path = write_deck(name, text);
    const std::string ng = ngspice47_batch(path);
    EXPECT_EQ(ng.find("Node                                  Voltage") != std::string::npos, runs)
        << "ngspice 47 output:\n" << ng;
    Simulator sim;
    try {
        sim.load(path);
        ADD_FAILURE() << name << ": neospice accepted the deck";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("ngspice 47"), std::string::npos) << e.what();
    } catch (const ParseError& e) {
        ADD_FAILURE() << name << ": not an UnsupportedInputError: " << e.what();
    }
}
} // namespace

// The INP2x parsers read the instance name and the nodes with INPgetNetTok
// over the card text (inpgtok.c:150-232), not over white-space tokens: "a,b"
// is the nodes a and b, a token of separators only is skipped, and the
// fields after it move ("R1,a in 2k" is R1 from a to in; "V1 in 0,2" is a 2 V
// source). A linear F/H control and the K inductors are read the same way
// (INPgetValue IF_INSTANCE, inpgval.c:91); a POLY card by MIFgettok
// (enhtrans.c two2three_translate), which also splits "a,0".
TEST(InputErrorParity, TopLevelCardFieldsReadAsInpGetNetTok) {
    expect_same_names_and_op("head_fields", R"(separators in top-level card fields
V1 a,b 1
R1 a 0 1k
R2 b,0 2k
R3 b c,,, 3k
R4 c 0 4k
Rn,d c 2k
Rd d ,,, 0 1k
V2 in 0,2
V3 in2,0,dc,3
R5 in in2 1k
I1 0,e 1m
R6 e 0 1k
C1 e,0 1p
L1 e,f 1u
R7 f 0 2k
E1 g,0 in,0 2
R8 g 0 1k
G1 h,0,in,0 1m
R9 h 0 1k
F1 k,0 V2 2
R10 k 0 1k
H1 m,0,V2,3
R11 m 0 1k
B1 n,0 v=2*v(in)
R12 n 0 1k
F2 o,0 poly(1) V2 0 2
R13 o 0 1k
L2 p,0 1u
R14 in p 1k
L3 q 0 1u
R15 q 0 1k
K1 L2,L3 0.5
.op
.end
)");
}

// The front end of 47 finds the model of a card by white-space fields
// (inp_rem_unused_models, inpcom.c:9552; get_model_name, inpcom.c:2973) and
// comments out a .model no card names that way. When a name or node token of
// a model card holds several INPgetNetTok fields, whether 47 still finds the
// model depends on the other cards: "D1 c,0 dmod" runs when D2 also names
// dmod, and "M1 k,l,0,0 mmod" fails ("could not find a valid modelname") when
// no other card does. neospice reads such a card when another card names the
// model and refuses it otherwise. A POLY keyword that 47 does not see
// (enhtrans.c count_tokens reads "E_(1)" as two fields) is refused too.
TEST(InputErrorParity, ModelCardFieldsWithSeparators) {
    expect_same_names_and_op("d_shared", R"(diode with separators, model shared
V1 in 0 1
R1 in c 1k
D1 c,0 dmod
D2 c 0 dmod
.model dmod d is=1e-14
.op
.end
)");
    expect_same_names_and_op("m_shared", R"(mosfet with separators, model shared
V1 in 0 2
R10 in k 1k
R11 in l 1k
M1 k,l,0,0 mmod w=1u l=1u
M2 k l 0 0 mmod w=2u l=1u
.model mmod nmos level=1 vto=0.5 kp=1e-4
.op
.end
)");
    expect_same_names_and_op("w_shared", R"(switch with paren groups, model shared
.model sw CSW(Ron=1 Roff=1meg It=1m Ih=0.2m)
V1 a 0 5
R1 a c 1k
Wt c 0 Vt sw
Rp a p 1k
Wp (p,0) (Vt) sw
Vt a t 0
Rt t 0 1k
.op
.end
)");
    expect_refused_as_unsupported("q_alone", R"(bjt with separators
V1 in 0 2
R6 in e 1k
R7 in f 100k
Q1 e,f,0 qmod
.model qmod npn bf=100
.op
.end
)", true);
    expect_refused_as_unsupported("m_alone", R"(mosfet with separators
V1 in 0 2
R10 in k 1k
R11 in l 1k
M1 k,l,0,0 mmod w=1u l=1u
.model mmod nmos level=1 vto=0.5 kp=1e-4
.op
.end
)", false);
    // "p" is a prefix of "poly", but a card of 6 MIFgettok fields is not
    // translated (enhtrans.c needs_translating), so this is a linear VCVS.
    expect_same_names_and_op("e_control_p", R"(control node named p
V1 p 0 1
E1 out 0 p 0 2
R1 out 0 1k
.op
.end
)");
    expect_refused_as_unsupported("e_name_poly", R"(poly keyword 47 does not see
V1 in 0 1
E_(1) q 0 in 0 2
R1 q 0 1k
.op
.end
)", false);
}

// The instance name is the first INPgetNetTok field: "V_(a)" is the source
// v_(a (vector i(v_(a)), and an F, H or W control "Vs(x)" names vs(x. In a
// subcircuit body translate() reads the name of an ordinary card with
// gettok_node (subckt.c:1445), so "V_(p) q 1" there is the source v_ from p
// to q, and "V_(a) p q 1" leaves "q" as an unknown parameter.
TEST(InputErrorParity, InstanceNamesReadAsNgspice47Does) {
    expect_same_names_and_op("paren_names", R"(instance names with parentheses
V_(a) a 0 1
R1 a b 1k
Vs(x) b 0 0
F1 c 0 Vs(x) 2
R2 c 0 1k
H1 d 0 vs(x 3
R3 d 0 1k
Rq(z) d e 1k
Re e 0 1k
W1 w 0 V_(a) wmod
Rw a w 1k
.model wmod csw it=-1m ron=1 roff=1meg
L(1) a f 1u
Rf f 0 1k
L2 g 0 1u
Rg g 0 1k
K1 L(1) L2 0.5
.op
.end
)");
    expect_same_names_and_op("body_name", R"(body instance name read by gettok_node
.subckt sb p q
V_(p) q 1
R1 p 0 1k
.ends
X1 n1 0 sb
R9 n1 0 1k
.op
.end
)");
    expect_both_reject("body_name_shift", R"(body instance name shifts the fields
.subckt sb p q
V_(a) p q 1
.ends
X1 n1 0 sb
R9 n1 0 1k
.op
.end
)", "unknown parameter (q)", "unknown parameter (q)");
}

// INPpas3 (inppas3.c:47-165) reads .nodeset and .ic after every device card:
// INPgetTok "v", the node by INPgetNetTok and the value by INPevaluate, so
// "v( q )" and "v(q) 0.2" are read, and "v(net_(x))" is the node net_(x. A
// node no card names gets a warning and no node is made. A value that is not
// a number is braced and evaluated by numparam. Another item is a syntax
// error that stops the run.
TEST(InputErrorParity, NodesetAndIcReadAsInpPas3) {
    const char* latch = R"(V1 vdd 0 5
B1 q 0 V=2.5*(1-tanh(20*(v(qb)-2.5)))
B2 qb 0 V=2.5*(1-tanh(20*(v(q)-2.5)))
R1 q 0 1k
R2 qb 0 1k
)";
    expect_same_names_and_op("nodeset_spaces", std::string("latch nodeset\n") + latch +
                                                   ".nodeset v(q)= 4.5 v(zz)=1 v( qb ) 0.2\n"
                                                   ".op\n.end\n");
    expect_same_names_and_op("nodeset_two_cards", std::string("latch nodeset\n") + latch +
                                                      ".nodeset v(q)=0.4\n"
                                                      ".nodeset v(qb)=4.5\n.op\n.end\n");
    expect_same_names_and_op("nodeset_names", R"(nodeset names no node
V1 in 0 1
R1 in a 1k
R2 a 0 1k
Rp net_(x) 0 1k
Rq net_(x) a 1k
.nodeset v(a)=0.3 V(net_(x))=0.1 v(zz)=1
.ic v(yy)=0.2
.op
.end
)");
    expect_both_reject("ic_syntax", R"(ic syntax error
V1 in 0 1
R1 in a 1k
C1 a 0 1u
.ic a=0.2
.op
.end
)", ".ic syntax error", ".ic syntax error");
    // inp_fix_param_values (inpcom.c:4922) braces a value that is not a
    // number, so "v(a)=v(b)=0.7" is "v(a)={v(b)=0.7}", which numparam
    // cannot evaluate.
    expect_both_reject("ic_value_braced", R"(ic value braced by inp_fix_param_values
V1 in 0 1
R1 in a 1k
C1 a 0 1u
R2 in b 1k
C2 b 0 1u
.ic v(a)=v(b)=0.7
.op
.end
)", "Undefined parameter", "Undefined parameter");

    // .ic without UIC holds the node at its value in the initial operating
    // point; in a subcircuit body translate() (subckt.c:1231-1246) gives the
    // node in v(...) the instance prefix or the actual node.
    const auto tran = [](const std::string& name, const std::string& text) {
        SCOPED_TRACE(name);
        const auto path = write_deck(name, text);
        NgspiceRunner ngspice;
        const auto expected = ngspice.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    };
    tran("ic_top", R"(ic read as inppas3
V1 in 0 1
R1 in a 1k
C1 a 0 1u
R2 in b 1k
C2 b 0 1u
.ic v( a ) = 0.3 v(zz)=1 v(b) 0.7
.tran 0.1m 2m
.end
)");
    tran("ic_param", R"(ic value is a parameter
.param vinit=0.3
V1 in 0 1
R1 in a 1k
C1 a 0 1u
R2 in b 1k
C2 b 0 1u
.ic v(a) = vinit v(b)={vinit*2}
.tran 0.1m 2m
.end
)");
    tran("ic_body_param", R"(ic value is a subcircuit parameter
.subckt rcp p q params: v0=0.4
R1 p q 1k
C1 q 0 1u
.ic v(q)=v0
.ends
V1 in 0 1
R0 in m 1k
X1 m n rcp v0=0.15
.tran 0.1m 2m
.end
)");
    tran("ic_body", R"(ic in a subcircuit body
.subckt rc p q
R1 p q 1k
C1 q 0 1u
.ic v(q)=0.5 v(p)=0.9
.ends
V1 in 0 1
R0 in m 1k
X1 m n rc
.tran 0.1m 2m
.end
)");
}

// translate() (subckt.c) copies the value text of a V or I card in a body,
// so "IB 7 10 DC 50UA" keeps its DC keyword when the body has ".MODEL DC D".
TEST(InputErrorParity, BodySourceKeywordNamesNoModel) {
    expect_same_names_and_op("dc_keyword_model", R"(dc keyword beside a model named dc
.subckt clamp a b
IB a b DC 50UA
R1 a b 10k
D1 b a DC
.MODEL DC D
.ends
V1 in 0 1
R0 in m 1k
X1 m 0 clamp
.op
.end
)");
}

// ngspice 47 INPdomodel (inpdomod.c) selects the BSIM3, BSIM4 and HiSIM_HV
// implementation by the prefix of the model's VERSION text.
namespace {
std::string mos_version_deck(const std::string& model, const std::string& use_model = "nm") {
    return "version probe\nVdd d 0 1\nVg g 0 1.2\nR1 d 0 1e6\nM1 d g 0 0 " + use_model +
           " W=10u L=1u\n" + model + "\n.op\n.end\n";
}

// 47 simulates the deck (a device neospice lacks), and neospice refuses it as
// unsupported input naming `device`.
void expect_47_runs_neospice_unsupported(const std::string& name, const std::string& text,
                                         const std::string& device) {
    const auto path = write_deck(name, text);
    const std::string ng = ngspice47_batch(path);
    EXPECT_NE(ng.find("Node                                  Voltage"), std::string::npos)
        << "ngspice 47 output:\n" << ng;
    Simulator sim;
    try {
        sim.load(path);
        ADD_FAILURE() << name << ": neospice accepted " << device;
    } catch (const UnsupportedInputError& e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("Unsupported model VERSION"), std::string::npos) << what;
        EXPECT_NE(what.find(device), std::string::npos) << what;
    } catch (const ParseError& e) {
        ADD_FAILURE() << name << ": not an UnsupportedInputError: " << e.what();
    }
}
} // namespace

TEST(InputErrorParity, HisimhvUnknownVersionIsFatalWhenUsed) {
    for (const std::string version : {"3.0", "1", "2.3", "1.0"}) {
        SCOPED_TRACE("VERSION=" + version);
        expect_both_reject("hv_version",
                           mos_version_deck(".model nm NMOS level=73 version=" + version),
                           "could not find a valid modelname",
                           "Device type HiSIMHV version " + version + " not available in this binary");
    }
}

TEST(InputErrorParity, HisimhvUnknownVersionIgnoredWhenUnused) {
    expect_both_match("hv_version_unused",
                      "unused hv\nV1 a 0 1\nR1 a 0 1k\n"
                      ".model hvm NMOS level=73 version=3.0\n.op\n.end\n");
}

TEST(InputErrorParity, Bsim3UnknownVersionIsFatalWhenUsed) {
    expect_both_reject("b3_version", mos_version_deck(".model nm NMOS level=49 version=3.4"),
                       "could not find a valid modelname",
                       "Device type BSIM3 version 3.4 not available in this binary");
    expect_both_reject("b4_version", mos_version_deck(".model nm NMOS level=14 version=4.9"),
                       "could not find a valid modelname",
                       "Device type BSIM4 version 4.9 not available in this binary");
}

// inpdomod.c:271-289 tests the prefixes 3.0, 3.1, 3.2 and then "default" or
// 3.3 in turn, and the last match wins.
TEST(InputErrorParity, Bsim3v0AndV1VersionsMatchNgspice47) {
    for (const std::string version : {"3.0", "3.0.0", "3.00", "3.0a"}) {
        SCOPED_TRACE("VERSION=" + version);
        expect_both_match("b3v0", mos_version_deck(".model nm NMOS level=49 version=" + version));
    }
    expect_both_match("b3v0_l8", mos_version_deck(".model nm NMOS level=8 version=3.0"));
    for (const std::string version : {"3.1", "3.1.0", "3.10", "3.1a"}) {
        SCOPED_TRACE("VERSION=" + version);
        expect_both_match("b3v1", mos_version_deck(".model nm NMOS level=49 version=" + version));
    }
    expect_both_match("b3v1_l8", mos_version_deck(".model nm NMOS level=8 version=3.1"));
}

TEST(InputErrorParity, Bsim4v6VersionsMatchNgspice47) {
    for (const std::string version : {"4.6", "4.6.2", "4.6.5", "4.60"}) {
        SCOPED_TRACE("VERSION=" + version);
        expect_both_match("b4v6", mos_version_deck(".model nm NMOS level=14 version=" + version));
    }
    expect_both_match("b4v6_l54", mos_version_deck(".model nm NMOS level=54 version=4.6"));
}

// b4v6.c has no WNFLAG instance parameter (4.7 added it).
TEST(InputErrorParity, Bsim4v6HasNoWnflagInstanceParameter) {
    const std::string deck = "wnflag probe\nVd d 0 1\nVg g 0 1\n"
                             "M1 d g 0 0 nm W=1u L=100n wnflag=1\n";
    expect_both_reject("b4v6_wnflag", deck + ".model nm NMOS level=14 version=4.6\n.op\n.end\n",
                       "unknown parameter (wnflag)", "unknown parameter (wnflag)");
    expect_both_match("b4v7_wnflag", deck + ".model nm NMOS level=14 version=4.7\n.op\n.end\n");
}

TEST(InputErrorParity, Bsim4v5VersionsMatchNgspice47) {
    for (const std::string version : {"4.0", "4.3", "4.5", "4.5.0"}) {
        SCOPED_TRACE("VERSION=" + version);
        expect_both_match("b4v5", mos_version_deck(".model nm NMOS level=14 version=" + version));
    }
    expect_both_match("b4v5_l54", mos_version_deck(".model nm NMOS level=54 version=4.5"));
}

// b4v5temp.c, b4v6temp.c, b4v7temp.c and b4temp.c end the run when the parameter check is
// fatal. The operating point's retries must not skip the check that failed.
TEST(InputErrorParity, Bsim4FatalParameterStopsTheRun) {
    for (const std::string version : {"4.5", "4.6", "4.7", "4.8"}) {
        SCOPED_TRACE("VERSION=" + version);
        const auto path = write_deck(
            "b4_fatal", mos_version_deck(".model nm NMOS level=14 vsat=-1 version=" + version));
        const std::string ng = ngspice47_batch(path);
        EXPECT_NE(ng.find("Fatal: Vsat at current temperature"), std::string::npos) << ng;
        EXPECT_EQ(ng.find("Node                                  Voltage"), std::string::npos)
            << ng;
        Simulator sim;
        auto ckt = sim.load(path);
        EXPECT_ANY_THROW(sim.run_dc(ckt));
    }
}

// inpdomod.c:297-314: VERSION default, an absent VERSION and 4.8.x select
// BSIM4 (4.8.3), whose instance table (b4.c) has mult_i, mult_q and mult_fn;
// 4.7 selects BSIM4v7, which has none of them.
TEST(InputErrorParity, Bsim4MultiplierParametersFollowTheSelectedVersion) {
    const std::string instance =
        "mult probe\nVdd d 0 1\nVg g 0 1.2\nR1 d 0 1e6\n"
        "M1 d g 0 0 nm W=10u L=1u mult_i=1.2 mult_q=0.8 mult_fn=2\n";
    for (const std::string card : {".model nm NMOS level=14",
                                   ".model nm NMOS level=14 version=\"default\"",
                                   ".model nm NMOS level=14 version=4.8.0",
                                   ".model nm NMOS level=54 version=4.8.3"}) {
        SCOPED_TRACE(card);
        expect_both_match("b4_mult", instance + card + "\n.op\n.end\n");
    }
    expect_both_reject("b4v7_mult", instance + ".model nm NMOS level=14 version=4.7\n.op\n.end\n",
                       "unknown parameter (mult_i)", "unknown parameter (mult_i)");
}

TEST(InputErrorParity, UnusedUnsupportedVersionIsTolerated) {
    expect_both_match("b4v5_unused",
                      "unused b4v5\nV1 a 0 1\nR1 a 0 1k\n"
                      ".model nm NMOS level=14 version=4.5\n"
                      ".model n3 NMOS level=49 version=3.0\n.op\n.end\n");
}

// inp2m.c model_numnodes: only the SOI models take seven terminals.
TEST(InputErrorParity, SevenTerminalMosfetNeedsAnSoiModel) {
    expect_both_reject("mos7_bsim4", R"(seven terminals on bsim4
.model nm nmos level=14
Vd d 0 1
Vg g 0 1
M1 d g 0 0 0 0 0 nm w=1u l=1u
.op
.end
)", "too many nodes connected to instance", "too many nodes connected to instance");
    expect_both_match("mos7_bsimsoi", R"(seven terminals on bsimsoi
.model nm nmos level=10 soimod=0 shmod=1 rth0=5
Vd d 0 1
Vg g 0 1
Rt t 0 1meg
M1 d g 0 0 0 0 t nm w=1u l=1u
.op
.end
)");
}

// inp2m.c model_numnodes: the B3SOI devices take up to seven terminals, as
// B4SOI does. tnodeout is an instance flag of B3SOIPD only (b3soipd.c;
// b3soifd.c and b3soidd.c have no such parameter), and a flag takes no value.
// The operating points leave out the device-internal nodes (m1#body), which
// neospice does not report.
TEST(InputErrorParity, B3soiTerminalsAndFlags) {
    const auto match = [](const std::string& name, const std::string& text) {
        const auto path = write_deck(name, text);
        NgspiceRunner ngspice;
        auto expected = ngspice.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
        std::erase_if(expected.node_voltages,
                      [](const auto& item) { return item.first.find('#') != std::string::npos; });
        Simulator sim;
        auto ckt = sim.load(path);
        const auto actual = sim.run_dc(ckt);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_dc(expected, actual, {1e-9, 1e-12});
        EXPECT_TRUE(cmp.passed) << name << ": " << cmp.worst_signal << ": " << cmp.worst_error;
    };
    for (const int level : {57, 55, 56}) {
        SCOPED_TRACE(level);
        const std::string model = ".model nm nmos level=" + std::to_string(level) + " shmod=1 rth0=5\n";
        const std::string head = "b3soi terminals\nVd d 0 1\nVg g 0 1\nV5 n5 0 0.1\nV6 n6 0 0\nV7 n7 0 -0.1\n";
        for (const char* nodes : {"", " n5", " n5 n6", " n5 n6 n7"})
            match("b3soi_nodes", head + "M1 d g 0 0" + nodes + " nm w=1u l=1u\n" + model + ".op\n.end\n");
        // The instance tables have no temp, dtemp or delvto.
        for (const char* key : {"temp=50", "dtemp=5", "delvto=0.1"}) {
            const std::string name = std::string(key).substr(0, std::string(key).find('='));
            expect_both_reject("b3soi_no_" + name, head + "M1 d g 0 0 nm w=1u l=1u " + key + "\n" + model + ".op\n.end\n",
                               "unknown parameter (" + name + ")", "unknown parameter (" + name + ")");
        }
        // b3soi*par.c IC: one to five values.
        match("b3soi_ic5", head + "M1 d g 0 0 nm w=1u l=1u ic=1,1,0,0,0\n" + model + ".op\n.end\n");
        expect_both_reject("b3soi_ic6", head + "M1 d g 0 0 nm w=1u l=1u ic=1,1,0,0,0,0\n" + model + ".op\n.end\n",
                           "no such parameter on this device or parameter is missing",
                           "no such parameter on this device or parameter is missing");
        const std::string tied = head + "M1 d g 0 0 n5 n6 n7 nm w=1u l=1u tnodeout" + "\n" + model + ".op\n.end\n";
        if (level == 57) {
            match("b3soi_tnodeout", tied);
            expect_both_reject("b3soi_tnodeout_value",
                               head + "M1 d g 0 0 n5 n6 n7 nm w=1u l=1u tnodeout=1\n" + model + ".op\n.end\n",
                               "unknown parameter (1)", "unknown parameter (1)");
        } else {
            expect_both_reject("b3soi_no_tnodeout", tied, "unknown parameter (tnodeout)",
                               "unknown parameter (tnodeout)");
        }
    }
}

// tnodeout is an IF_FLAG (b4soi.c): INPgetValue takes no value for it, so
// INPdevParse reads "1" of tnodeout=1 as the next parameter and rejects it.
TEST(InputErrorParity, TnodeoutFlagTakesNoValue) {
    expect_both_reject("tnodeout_value", R"(tnodeout with a value
.model nm nmos level=10 soimod=0 shmod=1 rth0=5
Vd d 0 1
Vg g 0 1
Rt t 0 1meg
M1 d g 0 0 t nm w=1u l=1u tnodeout=1
.op
.end
)", "unknown parameter (1)", "unknown parameter (1)");
    expect_both_reject("tnodeout_bsim4", R"(tnodeout on bsim4
.model nm nmos level=14
Vd d 0 1
Vg g 0 1
M1 d g 0 0 nm w=1u l=1u tnodeout
.op
.end
)", "unknown parameter (tnodeout)", "unknown parameter (tnodeout)");
}

// vsrcpar.c:342-373: PORTNUM builds an RF port (vsrcset.c, vsrcload.c: z0
// resistor and port source, so the operating point changes) and PWR or FREQ
// replaces the waveform by the port source. neospice implements neither and
// refuses the card.
TEST(InputErrorParity, VoltageSourceRfPortParametersAreRefused) {
    const auto card = [](const std::string& source) {
        return "rf port\n" + source + "\nR1 n1 0 1k\n.op\n.end\n";
    };
    expect_refused_as_unsupported("rf_portnum", card("V1 n1 0 DC 1 PORTNUM 1"), true);
    expect_refused_as_unsupported("rf_portnum_z0", card("V1 n1 0 DC 1 PORTNUM=1 Z0=75"), true);
    expect_refused_as_unsupported("rf_pwr", card("V1 n1 0 DC 1 PWR 1m"), true);
    expect_refused_as_unsupported("rf_freq", card("V1 n1 0 SIN(0 1 1k) FREQ 1k"), true);
    // Z0 and PHASE alone are inert (no port, the waveform stays).
    expect_both_match("rf_z0_phase_inert", card("V1 n1 0 DC 1 Z0 75 PHASE 10"));
}

// ngspice 47 vsrcpar.c/isrcpar.c keep the PWL vector as given, odd or not,
// and vsrcload.c/vsrcacct.c (isrc likewise) read the end time (index n-2),
// the final value (n-1) and the repeat start (VSRCrBreakpt) by position, so
// the dangling last number of an odd vector is a time at the corner scan and a
// value at the end. A keyword assignment inside the parentheses ends the
// number vector like one after the ')'. neospice must give the same
// waveform, the same timepoints and the same acceptance.
TEST(InputErrorParity, PwlOddVectorAndKeywordInsideParentheses) {
    NgspiceRunner ngspice;
    const std::vector<std::pair<std::string, std::string>> decks = {
        {"odd_r_outside", "V1 a 0 pwl(0 0 1m 1 2m) r=0\nI1 0 b pwl(0 0 1m 1m 2m) r=0\n"},
        {"odd_r_inside", "V1 a 0 pwl(0 0 1m 1 2m r=0)\nI1 0 b pwl(0 0 1m 1m 2m r=0)\n"},
        {"odd_plain", "V1 a 0 pwl(0 0 1m 1 2m)\nI1 0 b pwl(0 0 1m 1m 2m)\n"},
        {"odd_td", "V1 a 0 pwl(0 0 1m 1 2m) td=0.5m\nI1 0 b pwl(0 0 1m 1m 2m) td=0.5m\n"},
        {"odd_seven", "V1 a 0 pwl(0 0 1m 1 2m 5 3m) td=0.2m\nI1 0 b pwl(0 0 1m 1m 2m 5m 3m)\n"},
        {"even_r_inside", "V1 a 0 pwl(0 0 1m 1 2m 0 3m 1 r=0)\nI1 0 b pwl(0 0 1m 1m 2m 0 3m 1m r=0)\n"},
        {"even_r_td_inside",
         "V1 a 0 pwl(0 0 1m 1 2m 0 3m 1 r=1m td=0.5m)\nI1 0 b pwl(0 0 1m 1m 2m 0 3m 1m r = 1m)\n"},
    };
    for (const auto& [name, sources] : decks) {
        SCOPED_TRACE(name);
        const auto path = write_deck("pwl_odd_" + name,
                                     "pwl odd vector\n" + sources +
                                         "R1 a 0 1k\nR2 b 0 1k\n.tran 100u 6m\n.end\n");
        const auto expected = ngspice.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
        Simulator sim;
        auto ckt = sim.load(path);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        ASSERT_EQ(actual.time.size(), expected.time.size());
        for (size_t k = 0; k < expected.time.size(); ++k)
            EXPECT_NEAR(actual.time[k], expected.time[k], 1e-12) << "point " << k;
        const auto cmp = compare_transient(expected, actual, {1e-6, 1e-9});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    }
}

// With an odd vector the end time is the last value (index n-2), so a repeat
// start must be below that value, as in vsrcpar.c/isrcpar.c.
TEST(InputErrorParity, PwlOddVectorRepeatStartChecksLastValue) {
    expect_both_reject("pwl_odd_r_value", R"(odd vector repeat start
V1 a 0 pwl(0 0 1m 1 2m 0 3m) r=1m
R1 a 0 1k
.op
.end
)", "must be smaller than final time point given",
                       "must be smaller than final time point given");
}

// The ngspice 47 reference build has no CIDER (config.h has no CIDER, so
// inpdomod.c has no numd, nbjt or numos branch) and no NDEV: a model of such a
// type, or of any unknown type, has no device type, and the instance that
// uses it fails. A D or J card also fails on a model of another real type.
// An unused model of those types only draws a warning.
TEST(InputErrorParity, ModelTypeTheBuildCannotInstantiate) {
    struct Case { const char* type; const char* card; const char* ours; };
    const Case cases[] = {
        {"numd level=1", "D1 2 0 dm", "incorrect model type"},
        {"numd level=2", "D1 2 0 dm", "incorrect model type"},
        {"nbjt level=1", "Q1 2 1 0 dm", "dm"},
        {"numos", "M1 2 1 0 0 dm", "dm"},
        {"ndev", "D1 2 0 dm", "incorrect model type"},
        {"foo", "D1 2 0 dm", "incorrect model type"},
        {"foo", "J1 2 1 0 dm", "incorrect model type"},
        {"nbjt", "D1 2 0 dm", "incorrect model type"},
        {"numd", "J1 2 1 0 dm", "incorrect model type"},
        {"pmos", "D1 2 0 dm", "incorrect model type"},
        {"npn", "D1 2 0 dm", "incorrect model type"},
        {"d", "J1 2 1 0 dm", "incorrect model type"},
        {"npn", "J1 2 1 0 dm", "incorrect model type"},
    };
    int n = 0;
    for (const auto& c : cases) {
        expect_both_reject("cider_type_" + std::to_string(n++),
            std::string("model type\nV1 1 0 1\nR1 1 2 1\nR2 2 0 1\n") + c.card +
                "\n.model dm " + c.type + "\n.op\n.end\n",
            "Simulation interrupted due to error!", c.ours);
    }
    const std::string clean = "model type\nV1 n1 0 1\nR1 n1 n2 1\nR2 n2 0 1\nD1 n2 0 dd\n"
                              ".model dd d\n.op\n.end\n";
    for (const char* type : {"numd level=1", "nbjt", "numos", "ndev", "foo"}) {
        expect_unused_defect_tolerated(
            std::string("unused_") + type[0] + std::to_string(n++),
            std::string("model type\nV1 n1 0 1\nR1 n1 n2 1\nR2 n2 0 1\nD1 n2 0 dd\n"
                        ".model dd d\n.model dm ") + type + "\n.op\n.end\n",
            clean);
    }
    expect_both_match("jfet_njf_ok", "jfet\nV1 n1 0 1\nR1 n1 n2 1k\nR2 n2 0 1k\nJ1 n2 n1 0 jm\n"
                                     ".model jm njf\n.op\n.end\n");
}
