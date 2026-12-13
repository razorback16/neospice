// The PSpice U-device translation stage of NetlistParser::prepare()
// (src/parser/udevice_stage.hpp): position, ps per-file versus psa whole-deck
// processing, the outcomes the later stages see, ps_udevice_exit, typed
// front-end variables, and the translate-stage dump. Expectations are ngspice
// 47 output: the .expected files of tests/circuits/mixed_signal/udevices/
// (see its README) and the DC fixture goldens.

#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "parser/front_end_variables.hpp"
#include "parser/netlist_parser.hpp"
#include "parser/udevice_stage.hpp"
#include "udevices_test_support.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>

namespace {

namespace fs = std::filesystem;
namespace ud = neospice::udevices;
using namespace udevices_test;
using neospice::ControlledExitError;
using neospice::NetlistParser;
using neospice::ParseError;
using neospice::PreparedNetlist;
using neospice::UnsupportedInputError;

const fs::path kBase = fs::path(TEST_CIRCUITS_DIR) / "mixed_signal";

void psa(NetlistParser& p) {
    p.set_force_pspice_compat(true);
    p.set_force_ps_mode(true);
    p.set_force_a_mode(true);
}

void ps_only(NetlistParser& p) {
    p.set_force_pspice_compat(true);
    p.set_force_ps_mode(true);
    p.set_force_a_mode(false);
}

// prepare_file() with its stdout captured (the stage prints the translator's
// messages as ngspice does).
PreparedNetlist prepare_quiet(NetlistParser& parser, const fs::path& deck) {
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    try {
        PreparedNetlist p = parser.prepare_file(deck.string());
        testing::internal::GetCapturedStdout();
        testing::internal::GetCapturedStderr();
        return p;
    } catch (...) {
        testing::internal::GetCapturedStdout();
        testing::internal::GetCapturedStderr();
        throw;
    }
}

std::vector<std::string> trans_out_of(const std::vector<std::string>& out) {
    std::vector<std::string> t;
    for (const auto& l : out)
        if (l.rfind("TRANS_OUT", 0) == 0) t.push_back(l.substr(11));
    return t;
}

std::vector<std::string> dump_lines(const neospice::UdeviceStageRecord& record) {
    std::vector<std::string> lines;
    std::istringstream in(neospice::format_translate_stage(record));
    std::string l;
    while (std::getline(in, l)) lines.push_back(l.substr(11));  // "TRANS_OUT  "
    return lines;
}

void expect_blocks(const std::vector<std::string>& want_lines,
                   const std::vector<std::string>& got_lines, const std::set<std::string>& skip,
                   const std::string& what) {
    std::vector<Block> want, got;
    for (auto& b : split_blocks(want_lines))
        if (!skip.count(b.name)) want.push_back(b);
    for (auto& b : split_blocks(got_lines))
        if (!skip.count(b.name)) got.push_back(b);
    ASSERT_EQ(want.size(), got.size()) << what;
    for (std::size_t i = 0; i < want.size(); ++i) {
        EXPECT_EQ(want[i].name, got[i].name) << what;
        ASSERT_EQ(want[i].lines.size(), got[i].lines.size()) << what << " " << want[i].name;
        for (std::size_t j = 0; j < want[i].lines.size(); ++j)
            EXPECT_TRUE(same_tokens(want[i].lines[j], got[i].lines[j]))
                << what << " " << want[i].name << " line " << j << "\n  ngspice:  "
                << want[i].lines[j] << "\n  neospice: " << got[i].lines[j];
    }
}

// ---------------------------------------------------------------------------
// Every dedicated deck through the production front end (tokenizer, include
// resolution, prepare()) in ngbehavior=psa.
// ---------------------------------------------------------------------------

struct StageCase {
    std::string deck, expected, name;
};

std::vector<StageCase> stage_cases() {
    std::vector<StageCase> cases;
    auto add_dir = [&](const fs::path& decks, const fs::path& expected, const std::string& prefix) {
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(decks))
            if (e.path().extension() == ".cir") files.push_back(e.path());
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            const fs::path exp = expected / (f.stem().string() + ".expected");
            if (fs::exists(exp)) cases.push_back({f.string(), exp.string(), prefix + f.stem().string()});
        }
    };
    add_dir(kBase / "udevices", kBase / "udevices", "");
    add_dir(kBase / "dc", kBase / "udevices" / "dc_expected", "dc_");
    return cases;
}

class UdeviceStageDeck : public ::testing::TestWithParam<StageCase> {};

TEST_P(UdeviceStageDeck, TranslatesLikeNgspice47Psa) {
    const StageCase& c = GetParam();
    const Expected exp = read_expected(c.expected);
    NetlistParser parser;
    psa(parser);
    parser.set_variables(exp.variables);
    bool fatal = false;
    for (const auto& l : exp.err)
        if (l.rfind("ERROR: fatal error in ngspice", 0) == 0 && exp.variables.count("ps_udevice_exit"))
            fatal = true;
    if (fatal) {
        try {
            prepare_quiet(parser, c.deck);
            FAIL() << "ps_udevice_exit must end the run";
        } catch (const ControlledExitError& e) {
            EXPECT_EQ(e.status(), exp.exit_status);
        }
        return;
    }
    const PreparedNetlist prepared = prepare_quiet(parser, c.deck);
    const auto& rec = prepared.udevice_stage;
    ASSERT_TRUE(rec.ran);
    EXPECT_TRUE(rec.whole_deck);
    // The dump is the uncorrected translation, in the TRANS_OUT form,
    // LOGICEXP and PINDLY subcircuits included.
    expect_blocks(trans_out_of(exp.out), dump_lines(rec), {}, "dump");
    // And the messages are the translator's, in order.
    std::vector<std::string> got_out, got_err;
    filtered_messages(rec.messages, got_out, got_err);
    // TRANS_OUT is printed only with ps_ports_and_pins & 2, which the
    // expected runs set.
    ASSERT_EQ(exp.out.size(), got_out.size());
    for (std::size_t i = 0; i < exp.out.size(); ++i)
        EXPECT_TRUE(same_tokens(exp.out[i], got_out[i])) << exp.out[i] << " | " << got_out[i];
}

INSTANTIATE_TEST_SUITE_P(Decks, UdeviceStageDeck, ::testing::ValuesIn(stage_cases()),
                         [](const ::testing::TestParamInfo<StageCase>& info) {
                             std::string n = info.param.name;
                             for (char& ch : n)
                                 if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
                             return n;
                         });

// ---------------------------------------------------------------------------
// ps: per included file, nested files again with their includer, top level
// never; psa: the whole deck once. Expected output from ngspice 47
// (udevices/stage_ps/in.{ps,psa}.expected).
// ---------------------------------------------------------------------------

void check_mode(bool a, const std::string& expected_name) {
    const fs::path dir = kBase / "udevices" / "stage_ps";
    const Expected exp = read_expected((dir / expected_name).string());
    NetlistParser parser;
    if (a) psa(parser);
    else ps_only(parser);
    parser.set_variables(exp.variables);
    const PreparedNetlist prepared = prepare_quiet(parser, dir / "in.cir");
    const auto& rec = prepared.udevice_stage;
    EXPECT_EQ(rec.whole_deck, a);
    expect_blocks(trans_out_of(exp.out), dump_lines(rec), {}, expected_name);
    std::vector<std::string> got_out, got_err;
    filtered_messages(rec.messages, got_out, got_err);
    ASSERT_EQ(exp.out.size(), got_out.size()) << expected_name;
    for (std::size_t i = 0; i < exp.out.size(); ++i)
        EXPECT_TRUE(same_tokens(exp.out[i], got_out[i])) << exp.out[i] << " | " << got_out[i];

    // New cards carry the line number and source file of their .subckt
    // line; an X card passed through unchanged keeps its own line.
    for (const auto& t : rec.translated) {
        ASSERT_FALSE(t.lines.empty());
        const auto& header = t.lines.front();
        for (const auto& l : t.lines) {
            if (l.tokens[0].rfind(".ends", 0) == 0) continue;
            if (l.tokens[0] == "x0") EXPECT_GT(l.line_number, header.line_number) << t.name;
            else EXPECT_EQ(l.line_number, header.line_number) << t.name;
            EXPECT_EQ(l.source_file, header.source_file) << t.name;
            EXPECT_EQ(l.library_text, header.library_text) << t.name;
        }
        const auto& file = prepared.source_files.at(static_cast<std::size_t>(header.source_file));
        if (t.name == "innerg") EXPECT_NE(file.path.find("inner.lib"), std::string::npos);
        if (t.name == "outerg" || t.name == "wrapx")
            EXPECT_NE(file.path.find("outer.lib"), std::string::npos);
        if (t.name == "topg") EXPECT_EQ(header.source_file, 0);
    }

    // The X-only wrapx lost its optional: section, so x1 instantiates
    // (ngspice 47 lists r.x1.x0.r1).
    neospice::Circuit ckt = parser.parse_prepared(prepared);
    EXPECT_NE(ckt.find_device_ptr("x1.x0.r1"), nullptr);
}

TEST(UdeviceStage, PsTranslatesEachIncludedFileAndNestedFilesTwice) { check_mode(false, "in.ps.expected"); }

TEST(UdeviceStage, PsaTranslatesTheWholeDeckOnce) { check_mode(true, "in.psa.expected"); }

TEST(UdeviceStage, NotRunWithoutPspiceCompatibility) {
    NetlistParser parser;
    parser.set_force_pspice_compat(false);
    parser.set_force_ps_mode(false);
    const auto prepared = prepare_quiet(parser, kBase / "udevices" / "stage_ps" / "in.cir");
    EXPECT_FALSE(prepared.udevice_stage.ran);
    EXPECT_TRUE(prepared.udevice_stage.translated.empty());
}

// ---------------------------------------------------------------------------
// X-only subcircuits: regenerated with optional: removed in psa; the X card
// keeps its tokens; a deck that failed on optional: now runs and matches
// ngspice 47 (dc/goldens/xonly_optional.raw).
// ---------------------------------------------------------------------------

std::vector<double> golden_op_values(const fs::path& raw, std::size_t n) {
    std::ifstream in(raw, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<double> v(n);
    std::memcpy(v.data(), data.data() + data.size() - n * sizeof(double), n * sizeof(double));
    return v;
}

TEST(UdeviceStage, XOnlyOptionalDeckRunsAndMatchesNgspice47) {
    neospice::Simulator sim;
    sim.set_ngbehavior("psa");
    testing::internal::CaptureStdout();
    auto ckt = sim.load((kBase / "dc" / "xonly_optional.cir").string());
    auto result = sim.run_dc(ckt);
    testing::internal::GetCapturedStdout();
    ASSERT_TRUE(result.status.converged);
    const auto want = golden_op_values(kBase / "dc" / "goldens" / "xonly_optional.raw", 3);
    EXPECT_NEAR(result.node_voltages.at("v(a)"), want[0], 1e-15);
    EXPECT_NEAR(result.node_voltages.at("v(b)"), want[1], 1e-15);
    EXPECT_NEAR(result.branch_currents.at("i(va)"), want[2], 1e-18);
}

TEST(UdeviceStage, XOnlyPlainHeaderKeepsTokens) {
    NetlistParser parser;
    psa(parser);
    const auto prepared = prepare_quiet(parser, kBase / "dc" / "xonly_plain.cir");
    ASSERT_EQ(prepared.udevice_stage.translated.size(), 1u);
    NetlistParser plain;  // the same deck without the stage
    plain.set_force_pspice_compat(false);
    plain.set_force_ps_mode(false);
    const auto reference = prepare_quiet(plain, kBase / "dc" / "xonly_plain.cir");
    for (const auto& [name, def] : reference.subcircuit_defs) {
        const auto it = prepared.subcircuit_defs.find(name);
        ASSERT_NE(it, prepared.subcircuit_defs.end()) << name;
        ASSERT_EQ(def.body.size(), it->second.body.size()) << name;
        for (std::size_t i = 0; i < def.body.size(); ++i)
            EXPECT_EQ(def.body[i].tokens, it->second.body[i].tokens) << name;
        EXPECT_EQ(def.ports, it->second.ports) << name;
    }
}

TEST(UdeviceStage, XOnlyOptionalAtTopLevelInPsStillFails) {
    // ngspice 47 with ngbehavior=ps does not process the top-level deck, so
    // the optional: section stays and the instance fails ("Too few
    // parameters for subcircuit type "wrap"").
    NetlistParser parser;
    ps_only(parser);
    testing::internal::CaptureStdout();
    EXPECT_THROW(parser.parse_file((kBase / "dc" / "xonly_optional.cir").string()), ParseError);
    testing::internal::GetCapturedStdout();
}

// ---------------------------------------------------------------------------
// Outcome 3 (timing model outside the subcircuit) and the A-card stop.
// ---------------------------------------------------------------------------

std::string parse_error(NetlistParser& parser, const fs::path& deck, std::string* out = nullptr) {
    testing::internal::CaptureStdout();
    std::string message;
    try {
        (void)parser.parse_file(deck.string());
    } catch (const std::exception& e) {
        message = e.what();
    }
    const std::string o = testing::internal::GetCapturedStdout();
    if (out) *out = o;
    return message;
}

TEST(UdeviceStage, TimingModelOutsideMissingFailsBindingLikeNgspice47) {
    NetlistParser parser;
    psa(parser);
    std::string out;
    const std::string message = parse_error(parser, kBase / "dc" / "tmodel_outside_missing.cir", &out);
    EXPECT_NE(out.find("WARNING unable to find tmodel d0_ff for d_au1_dff d_dff"), std::string::npos);
    EXPECT_NE(message.find("unable to find definition of model 'd_au1_dff'"), std::string::npos)
        << message;
}

TEST(UdeviceStage, TranslatedACardStopsWithEventSimulationNotAvailable) {
    NetlistParser parser;
    psa(parser);
    const std::string message = parse_error(parser, kBase / "dc" / "tmodel_outside_bound.cir");
    EXPECT_NE(message.find("event simulation is not yet available"), std::string::npos) << message;
    const std::string plain = parse_error(parser, kBase / "dc" / "dhi_plain_nand3.cir");
    EXPECT_NE(plain.find("event simulation is not yet available"), std::string::npos) << plain;
}

TEST(UdeviceStage, TimingModelOutsideUnusedRunsAnalogOnly) {
    neospice::Simulator sim;
    sim.set_ngbehavior("psa");
    testing::internal::CaptureStdout();
    auto ckt = sim.load((kBase / "dc" / "tmodel_outside_unused.cir").string());
    const std::string out = testing::internal::GetCapturedStdout();
    EXPECT_NE(out.find("WARNING unable to find tmodel d0_ff for d_au1_dff d_dff"), std::string::npos);
    EXPECT_TRUE(sim.run_dc(ckt).status.converged);
}

// Untranslated subcircuits keep their U cards and reach the existing
// diagnostics when used.
TEST(UdeviceStage, UntranslatedSubcircuitReachesTheDigitalPrimitiveDiagnostic) {
    const std::string deck =
        "untranslated\n"
        ".subckt unsup a b y\n"
        "u2 ram(2,2) dpwr dgnd a b y d0_gate io_std\n"
        ".ends unsup\n"
        "x1 1 2 3 unsup\n"
        "v1 1 0 1\n"
        ".op\n"
        ".end\n";
    NetlistParser parser;
    psa(parser);
    testing::internal::CaptureStdout();
    std::string message;
    try {
        (void)parser.parse(deck);
    } catch (const ParseError& e) {
        message = e.what();
    }
    testing::internal::GetCapturedStdout();
    EXPECT_NE(message.find("digital primitive"), std::string::npos) << message;
}

// ---------------------------------------------------------------------------
// ps_udevice_exit and typed variables.
// ---------------------------------------------------------------------------

TEST(UdeviceStage, UdeviceExitEndsTheRunWithNgspiceMessage) {
    neospice::Simulator sim;
    sim.set_ngbehavior("psa");
    sim.set_command("ps_udevice_exit=1");  // .spiceinit `set ps_udevice_exit=1`
    testing::internal::CaptureStderr();
    testing::internal::CaptureStdout();
    int status = 0;
    try {
        (void)sim.load((kBase / "udevices" / "driver_exit.cir").string());
    } catch (const ControlledExitError& e) {
        status = e.status();
    }
    testing::internal::GetCapturedStdout();
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_EQ(status, 1);
    EXPECT_NE(err.find("ERROR U* device syntax error"), std::string::npos) << err;
    EXPECT_NE(err.find("\nERROR: fatal error in ngspice, exit(1)\n"), std::string::npos) << err;
}

TEST(UdeviceStage, DashDStringDoesNotSetNumericOption) {
    // -D ps_udevice_exit=1 is a string: the numeric option keeps its default
    // (dc fixture ps_numeric_dash_D shows the same for ps_global_tmodels).
    neospice::Simulator sim;
    sim.define_variable("ngbehavior=psa");
    sim.define_variable("ps_udevice_exit=1");
    testing::internal::CaptureStderr();
    testing::internal::CaptureStdout();
    EXPECT_NO_THROW((void)sim.load((kBase / "udevices" / "driver_exit.cir").string()));
    testing::internal::GetCapturedStdout();
    testing::internal::GetCapturedStderr();
}

TEST(UdeviceStage, NumericGlobalTmodelsFromSetButNotFromDashD) {
    const fs::path deck = kBase / "dc" / "ps_numeric_spiceinit.cir";
    {
        NetlistParser parser;
        psa(parser);
        neospice::FrontEndVariables vars;
        neospice::apply_set_assignment(vars, "ps_global_tmodels=1");
        parser.set_variables(vars);
        std::string out;
        const std::string message = parse_error(parser, deck, &out);
        EXPECT_NE(out.find("NOTE using global models hash table search"), std::string::npos) << out;
        // The model is found, so the deck stops only at the event engine.
        EXPECT_NE(message.find("event simulation is not yet available"), std::string::npos)
            << message;
    }
    {
        NetlistParser parser;
        psa(parser);
        neospice::FrontEndVariables vars;
        neospice::apply_define_option(vars, "ps_global_tmodels=1");
        parser.set_variables(vars);
        const std::string message = parse_error(parser, deck);
        EXPECT_NE(message.find("unable to find definition of model"), std::string::npos) << message;
    }
}

TEST(FrontEndVariables, SetTypesValuesLikeCpSetparse) {
    using T = neospice::FrontEndVariable::Type;
    EXPECT_EQ(neospice::set_command_value("2").type, T::Num);
    EXPECT_EQ(neospice::set_command_value("2").num, 2);
    EXPECT_EQ(neospice::set_command_value("1k").num, 1000);
    EXPECT_EQ(neospice::set_command_value("1.5").type, T::Real);
    EXPECT_EQ(neospice::set_command_value("2.0").type, T::Num);  // integral value
    EXPECT_EQ(neospice::set_command_value("psa").type, T::String);
    EXPECT_EQ(neospice::set_command_value("\"7\"").type, T::String);
    neospice::FrontEndVariables vars;
    neospice::apply_define_option(vars, "ps_ports_and_pins=2");
    EXPECT_EQ(vars.at("ps_ports_and_pins").type, T::String);
    neospice::apply_define_option(vars, "flag");
    EXPECT_EQ(vars.at("flag").type, T::Bool);
    int n = 0;
    EXPECT_FALSE(ud::get_numeric_variable(vars, "ps_ports_and_pins", n));
    neospice::apply_set_assignment(vars, "ps_ports_and_pins=2");
    EXPECT_TRUE(ud::get_numeric_variable(vars, "ps_ports_and_pins", n));
    EXPECT_EQ(n, 2);
}

// ---------------------------------------------------------------------------
// A `$D_HI` continuation line, end to end through the production tokenizer.
// ---------------------------------------------------------------------------

TEST(UdeviceStage, ContinuationDhiSurvivesTokenizerAndTranslation) {
    NetlistParser parser;
    psa(parser);
    const auto prepared = prepare_quiet(parser, kBase / "dc" / "continuation_dhi.cir");
    const auto lines = dump_lines(prepared.udevice_stage);
    ASSERT_GE(lines.size(), 2u);
    EXPECT_TRUE(same_tokens(lines[1], "au1 [ a b $d_hi ] y d_au1_nand")) << lines[1];
}

}  // namespace
