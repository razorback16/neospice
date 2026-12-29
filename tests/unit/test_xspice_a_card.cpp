// A-card grammar (ngspice 47 xspice/mif/mif_inp2.c, mifgetmod.c,
// mifgetvalue.c, mifmpara.c, mifsetup.c defaults) and the parser binding of
// A cards to the code-model tables.
#include <gtest/gtest.h>
#include "event/kernel.hpp"

#include "api/neospice.hpp"
#include "core/types.hpp"
#include "event/models/registry.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include "parser/netlist_parser.hpp"
#include "parser/xspice_a_card.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::xspice;

namespace {

const CodeModelSpec& spec_of(const char* name) {
    const auto r = event::models::find_code_model(name);
    EXPECT_NE(r.spec, nullptr) << name;
    return *r.spec;
}

AModel model(const char* type, const std::string& params = "", const char* name = "m1") {
    return read_a_model(".model " + std::string(name) + " " + type + "(" + params + ")", name,
                        spec_of(type));
}

std::string error_of(const std::string& card, const AModel& m) {
    try {
        read_a_instance(card, m);
    } catch (const ACardError& e) {
        return e.what();
    }
    return "";
}

}  // namespace

TEST(XspiceACardTokens, MifGettokSplitsSpecialCharacters) {
    // MIFgettok (mifutil.c:62-135): '(' ')' ',' '=' separate, [ ] < > ~ %
    // are tokens of their own, quotes are dropped.
    EXPECT_EQ(mif_tokens("a1 [a ~b] %vd(c,d) null <1 2> m"),
              (std::vector<std::string>{"a1", "[", "a", "~", "b", "]", "%", "vd", "c", "d",
                                        "null", "<", "1", "2", ">", "m"}));
    EXPECT_EQ(mif_tokens("a1 \"x y\" m"), (std::vector<std::string>{"a1", "x y", "m"}));
    EXPECT_EQ(mif_tokens("a1 %vnam(v1) m"),
              (std::vector<std::string>{"a1", "%", "vnam", "v1", "m"}));
    EXPECT_EQ(mif_tokens("a1 [a b]y m"),
              (std::vector<std::string>{"a1", "[", "a", "b", "]", "y", "m"}));
}

TEST(XspiceACardTokens, TokenTypes) {
    MifTokenReader r("[ ] < > % ~ null nulls x");
    EXPECT_EQ(r.get_token().type, MifTokenType::LArray);
    EXPECT_EQ(r.get_token().type, MifTokenType::RArray);
    EXPECT_EQ(r.get_token().type, MifTokenType::LComplex);
    EXPECT_EQ(r.get_token().type, MifTokenType::RComplex);
    EXPECT_EQ(r.get_token().type, MifTokenType::Percent);
    EXPECT_EQ(r.get_token().type, MifTokenType::Tilde);
    EXPECT_EQ(r.get_token().type, MifTokenType::Null);
    EXPECT_EQ(r.get_token().type, MifTokenType::String);
    EXPECT_EQ(r.get_token().type, MifTokenType::String);
    EXPECT_TRUE(r.at_end());
    EXPECT_EQ(r.get_token().type, MifTokenType::None);
}

TEST(XspiceACardModel, ReadsTypedParametersAndKeepsOthersNull) {
    AModel m = model("d_nand", "inertial_delay=true rise_delay=300ns fall_delay=1.0e-12");
    ASSERT_EQ(m.params.size(), 5u);
    EXPECT_FALSE(m.params[0].is_null);
    EXPECT_DOUBLE_EQ(m.params[0].element[0].rvalue, 300e-9);
    EXPECT_DOUBLE_EQ(m.params[1].element[0].rvalue, 1e-12);
    EXPECT_TRUE(m.params[2].is_null);  // input_load: defaulted at setup
    EXPECT_TRUE(m.params[3].is_null);  // family: string, no default
    EXPECT_TRUE(m.params[4].element[0].bvalue);
    EXPECT_TRUE(m.card_messages.empty());
}

TEST(XspiceACardModel, UnrecognizedParameterIsACardMessage) {
    AModel m = model("d_nand", "bogus=1 rise_delay=1n");
    // The value of an unknown keyword is read as the next keyword, as
    // MIFgetMod's INPgetTok loop does (mifgetmod.c:166-226).
    ASSERT_EQ(m.card_messages.size(), 2u);
    EXPECT_EQ(m.card_messages[0], "MIF: unrecognized parameter (bogus) - ignored");
    EXPECT_EQ(m.card_messages[1], "MIF: unrecognized parameter (1) - ignored");
    EXPECT_DOUBLE_EQ(m.params[0].element[0].rvalue, 1e-9);
}

TEST(XspiceACardModel, BadValuesStopWithMifMessages) {
    auto err = [](const char* type, const std::string& params) -> std::string {
        try {
            model(type, params);
        } catch (const ACardError& e) {
            return e.what();
        }
        return "";
    };
    EXPECT_EQ(err("d_nand", "inertial_delay=maybe"), "MIF-ERROR - model: m1 - Bad boolean value");
    EXPECT_EQ(err("d_nand", "rise_delay=fast"), "MIF-ERROR - model: m1 - Bad real value");
    EXPECT_EQ(err("d_nand", "rise_delay="), "MIF-ERROR - model: m1 - Unexpected end of model card");
}

TEST(XspiceACardModel, LimitClipsWithMessage) {
    // rise_delay has the lower limit 1e-12 (d_nand ifspec.ifs).
    AModel m = model("d_nand", "rise_delay=1e-15");
    EXPECT_DOUBLE_EQ(m.params[0].element[0].rvalue, 1e-12);
    ASSERT_EQ(m.limit_messages.size(), 1u);
    EXPECT_EQ(m.limit_messages[0],
              "Value 1e-15 below limit 1e-12 for parameter 'rise_delay' of model 'm1'.");
}

TEST(XspiceACardModel, DefaultsUseCmppValues) {
    AModel m = model("d_nand");
    AInstance a = read_a_instance("a1 [x y] z m1", m);
    apply_param_defaults(m, {&a});
    EXPECT_EQ(m.params[0].size, 1);
    EXPECT_DOUBLE_EQ(m.params[0].element[0].rvalue, 1e-9);
    EXPECT_TRUE(m.params[3].element[0].svalue.empty());  // family: no default
}

TEST(XspiceACardInstance, VectorScalarAndInversion) {
    AModel m = model("d_nand");
    AInstance a = read_a_instance("a.x1.a_1 [ x1.a ~ b ] y x1:m1", m);
    EXPECT_EQ(a.name, "a.x1.a_1");
    EXPECT_EQ(a.model, "x1:m1");
    ASSERT_EQ(a.conn.size(), 2u);
    EXPECT_EQ(a.conn[0].size, 2);
    EXPECT_EQ(a.conn[0].port[0].pos_node, "x1.a");
    EXPECT_FALSE(a.conn[0].port[0].invert);
    EXPECT_EQ(a.conn[0].port[1].pos_node, "b");
    EXPECT_TRUE(a.conn[0].port[1].invert);
    EXPECT_EQ(a.conn[0].port[1].type, PortType::Digital);
    EXPECT_EQ(a.conn[0].port[1].type_str, "d");
    EXPECT_EQ(a.conn[1].size, 1);
    EXPECT_EQ(a.conn[1].port[0].pos_node, "y");
    EXPECT_TRUE(a.event_driven);
    EXPECT_FALSE(a.analog);
}

TEST(XspiceACardInstance, AnalogPortTypesAndNullConnections) {
    AModel m = model("adc_bridge");
    AInstance a = read_a_instance("a1 [%vd(p n) %v q] [d1 d2] m1", m);
    ASSERT_EQ(a.conn[0].size, 2);
    EXPECT_EQ(a.conn[0].port[0].type, PortType::DiffVoltage);
    EXPECT_EQ(a.conn[0].port[0].pos_node, "p");
    EXPECT_EQ(a.conn[0].port[0].neg_node, "n");
    EXPECT_EQ(a.conn[0].port[1].type, PortType::Voltage);
    EXPECT_EQ(a.conn[0].port[1].neg_node, "0");
    EXPECT_TRUE(a.analog);
    EXPECT_TRUE(a.event_driven);

    AModel t = model("d_tristate");
    AInstance b = read_a_instance("a2 in en out m1", t);
    EXPECT_EQ(b.conn.size(), 3u);
    AModel ff = model("d_dff");
    AInstance c = read_a_instance("a3 d clk null null q null m1", ff);
    EXPECT_TRUE(c.conn[2].is_null);
    EXPECT_TRUE(c.conn[3].is_null);
    EXPECT_FALSE(c.conn[4].is_null);
    EXPECT_TRUE(c.conn[5].is_null);
    // Trailing null connections may be left out.
    AInstance d = read_a_instance("a4 d clk null null q m1", ff);
    EXPECT_TRUE(d.conn[5].is_null);
}

TEST(XspiceACardInstance, ErrorsCarryMifInp2Messages) {
    AModel nand = model("d_nand");
    EXPECT_EQ(error_of("a1 [a b] y z m1", nand),
              "Too many connections -- expecting model name but encountered other tokens.");
    EXPECT_EQ(error_of("a1 [a b m1", nand), "Missing ] in array connection");
    EXPECT_EQ(error_of("a1 a y m1", nand), "Missing [, an array connection was expected");
    EXPECT_EQ(error_of("a1 [a b] [y] m1", nand), "ERROR - Scalar connection expected, [ found");
    EXPECT_EQ(error_of("a1 [a b] m1", nand),
              "Encountered end of line before all required connections were found.");
    EXPECT_EQ(error_of("a1 [] y m1", nand), "Array connection must have at least one port");
    EXPECT_EQ(error_of("a1 [a b] null m1", nand), "NULL connection found where not allowed");
    EXPECT_EQ(error_of("a1 [a null] y m1", nand), "NULL connection found where not allowed");
    EXPECT_EQ(error_of("a1 [a b] %v y m1", nand), "Port type v is invalid");
    EXPECT_EQ(error_of("a1 [a [b]] y m1", nand),
              "ERROR - Unexpected [ - Arrays of arrays not allowed");
    EXPECT_EQ(error_of("a1 [a] y m1", nand), "Too few ports in connection");
    AModel adc = model("adc_bridge");
    EXPECT_EQ(error_of("a1 [~a] [d] m1", adc), "ERROR - Tilde not allowed on analog nodes");
    EXPECT_EQ(error_of("a1 [%vd a] [d] m1", adc), "ERROR - Expected node identifier");
}

TEST(XspiceACardParser, MissingModelDefinitionStops) {
    NetlistParser p;
    try {
        p.parse("t\nv1 a 0 1\na1 [a a] y nomodel\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("unable to find definition of model"),
                  std::string::npos)
            << e.what();
    }
}

TEST(XspiceACardParser, GrammarErrorStopsBeforeTheEngineRefusal) {
    NetlistParser p;
    try {
        p.parse("t\nv1 a 0 1\na1 [a a] y z m\n.model m d_nand\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        FAIL() << "grammar error expected, got: " << e.what();
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("Too many connections -- expecting model name"),
                  std::string::npos)
            << e.what();
    }
}

TEST(XspiceACardParser, DigitalInstanceIsElaboratedAfterEveryCardBinds) {
    NetlistParser p;
    // Every A card binds before the event side is built: the bind error of
    // a later A card stops the deck, as ngspice 47 reports every card error
    // before it runs.
    try {
        p.parse("t\nv1 a 0 1\na1 [a a] y m\n.model m d_nand\na2 [a a] y2 nomodel\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        FAIL() << "the later bind error comes first, got: " << e.what();
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("unable to find definition of model"),
                  std::string::npos)
            << e.what();
    }
    // A translated code model is elaborated: the circuit has event
    // instances (the d_nand and the auto-bridge ADC of node a).
    Circuit c = p.parse("t\nv1 a 0 1\na1 [a a] y m\n.model m d_nand\n.op\n.end\n");
    EXPECT_TRUE(c.has_event_instances());
    ASSERT_NE(c.event_kernel(), nullptr);
    EXPECT_EQ(c.event_kernel()->counts().num_insts, 2);
    // An untranslated one stops the deck once every card is parsed.
    try {
        p.parse("t\nv1 a 0 1\na1 a y m\n.model m table2d\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("does not implement the code model 'table2d'"),
                  std::string::npos)
            << e.what();
    }
}

TEST(XspiceACardParser, UntranslatedCodeModelIsNamed) {
    NetlistParser p;
    try {
        p.parse("t\nv1 a 0 1\na1 a b g\n.model g table2d\nr1 b 0 1k\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("code model 'table2d'"), std::string::npos) << e.what();
        EXPECT_NE(std::string(e.what()).find("does not implement the code model"), std::string::npos) << e.what();
    }
}

TEST(XspiceACardParser, InvalidModelTypeForADevice) {
    NetlistParser p;
    try {
        p.parse("t\nv1 a 0 1\na1 a b dmod\n.model dmod d(is=1e-14)\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        FAIL() << e.what();
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("Invalid model type for A type device"),
                  std::string::npos)
            << e.what();
    }
}

// ---------------------------------------------------------------------------
// Expansion of A cards (ngspice 47 frontend/subckt.c translate(), 'a' case at
// :1258-1332, devmodtranslate at :1914-2015) seen through the `listing
// expand` dump. The expected texts follow the ngspice 47 expand goldens
// (docs/evidence/corpus/2026-12-digital-reference): nested instance names
// a.x1.a.xb.a2, nested model names x1:xb:m.
// ---------------------------------------------------------------------------
namespace {

std::string expand_listing(const std::string& name, const std::string& deck) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_acard_expand_" + name + ".cir");
    {
        std::ofstream f(path);
        f << deck;
    }
    Simulator sim;
    std::string out;
    try {
        out = sim.dump_stage(path.string(), Simulator::FrontEndStage::Expand);
    } catch (...) {
        std::filesystem::remove(path);
        throw;
    }
    std::filesystem::remove(path);
    return out;
}

std::string expand_error(const std::string& name, const std::string& deck) {
    try {
        expand_listing(name, deck);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

}  // namespace

TEST(XspiceACardExpand, VectorsInversionTypesNullAndVnam) {
    const std::string out = expand_listing("vec", R"(a-card expansion
.subckt inner p q r
ab1 [%d p ~q] r bm
.model bm d_and(rise_delay=1n)
aa1 %vnam vs1 %vd(p q) gm
.model gm gain(gain=2)
vs1 r 0 0
.ends inner
.subckt outer a b c
xb a b c inner
a1 [a ~b null] c m
.model m d_nand(rise_delay = 300ns fall_delay=2n)
.ends outer
x1 n1 n2 n3 outer
v1 n1 0 1
r2 n2 0 1k
r3 n3 0 1k
.op
.end
)");
    // Nodes: formals become actuals, '~' '[' ']' stay, a %type and its
    // letters are one token, the %vnam source is an instance name, null is
    // global, and the model of the body is renamed x1:xb:<model>.
    EXPECT_NE(out.find("a.x1.a.xb.ab1 [ %d n1 ~ n2 ] n3 x1:xb:bm\n"), std::string::npos) << out;
    EXPECT_NE(out.find(".model x1:xb:bm d_and(rise_delay=1n)\n"), std::string::npos) << out;
    EXPECT_NE(out.find("a.x1.a.xb.aa1 %vnam v.x1.v.xb.vs1 %vd n1 n2 x1:xb:gm\n"),
              std::string::npos)
        << out;
    EXPECT_NE(out.find("v.x1.v.xb.vs1 n3 0 0\n"), std::string::npos) << out;
    EXPECT_NE(out.find("a.x1.a1 [ n1 ~ n2 null ] n3 x1:m\n"), std::string::npos) << out;
    // inp_remove_ws: no white space around '='.
    EXPECT_NE(out.find(".model x1:m d_nand(rise_delay=300ns fall_delay=2n)\n"),
              std::string::npos)
        << out;
}

TEST(XspiceACardExpand, InternalNodeAndTopLevelModel) {
    const std::string out = expand_listing("internal", R"(t
.subckt s a y
a1 [a a] mid m
a2 mid y m
.ends s
.model m d_nand
x1 in out s
v1 in 0 1
r1 out 0 1k
.op
.end
)");
    // An internal node gets the instance prefix; a model of the top level
    // keeps its name.
    EXPECT_NE(out.find("a.x1.a1 [ in in ] x1.mid m\n"), std::string::npos) << out;
    EXPECT_NE(out.find("a.x1.a2 x1.mid out m\n"), std::string::npos) << out;
}

TEST(XspiceACardExpand, UnusedModelIsNotListed) {
    const std::string out = expand_listing("unused", R"(t
.subckt s a y
a1 a y m
.model m d_inverter
.model unused d_buffer
.ends s
x1 in out s
v1 in 0 1
r1 out 0 1k
.op
.end
)");
    // inp_rem_unused_models: a .model that no card names is removed.
    EXPECT_NE(out.find(".model x1:m d_inverter"), std::string::npos) << out;
    EXPECT_EQ(out.find("unused"), std::string::npos) << out;
}

TEST(XspiceACardExpand, OptionalKeywordCountsAsAFormalOfAnUntranslatedBody) {
    // ngspice 47 removes the OPTIONAL: section only when it translates the
    // U devices of the body; otherwise "optional:" is one more formal node,
    // and the call of 74ls589 in the corpus fails "Too few parameters". This
    // deck has no ngbehavior=psa, so the translator does not run (ngspice 47
    // -b gives the same message).
    const std::string err = expand_error("optional", R"(t
.subckt dig a y optional: dpwr=$g_dpwr dgnd=$g_dgnd
u1 inv dpwr dgnd a y d0_gate io_std
.ends dig
x1 in out dig
v1 in 0 1
r1 out 0 1k
.op
.end
)");
    EXPECT_NE(err.find("Too few parameters for subcircuit type \"dig\" (instance: x1)"),
              std::string::npos)
        << err;
}

TEST(XspiceACardExpand, ShortBodyCallIsAnUnknownSubcircuit) {
    // translate() reads as many nodes as the called subcircuit has formals
    // (numnodes, subckt.c:1672-1692): with too few nodes the subcircuit name
    // is renamed as a node and the call fails as an unknown subcircuit.
    const std::string err = expand_error("short", R"(t
.subckt leaf a b c d
r1 a b 1k
r2 c d 1k
.ends leaf
.subckt top p q r
x1 p q r leaf
.ends top
x1 n1 n2 n3 top
v1 n1 0 1
.op
.end
)");
    EXPECT_NE(err.find("Error: unknown subckt: x1.x1 n1 n2 n3 x1.leaf"), std::string::npos)
        << err;
}

TEST(XspiceACardExpand, CodeModelValueThatDoesNotEvaluateStops) {
    // inp_fix_param_values braces state_file=count16.txt, and numparam cannot
    // evaluate {count16.txt}: ngspice 47 stops with "Cannot compute
    // substitute" (54hcxx.lib 54hc393).
    const std::string err = expand_error("numparam", R"(t
.subckt cnt clk q
a1 [q] clk [q] m
.model m d_state(state_file=count16.txt reset_delay=29n)
.ends cnt
x1 c q cnt
v1 c 0 1
.op
.end
)");
    EXPECT_NE(err.find("Cannot compute substitute"), std::string::npos) << err;
}

// ---------------------------------------------------------------------------
// A direct A card of an analog code model that the parser already builds for
// a compatibility translation (pwl for E/G TABLE, xfer for E/G FREQ) uses
// that device, and the deck matches ngspice 47.
// ---------------------------------------------------------------------------
namespace {

std::string direct_deck(const char* name) {
    return std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/xspice_direct/" + name;
}

}  // namespace

TEST(XspiceACardDirect, PwlDcSweepMatchesNgspice47) {
    const auto path = direct_deck("pwl_dc.cir");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis), {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}

TEST(XspiceACardDirect, PwlTransientMatchesNgspice47) {
    const auto path = direct_deck("pwl_tran.cir");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);
    EXPECT_EQ(actual.time.size(), expected.time.size());
    const auto cmp = compare_transient(expected, actual, {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

TEST(XspiceACardDirect, XferAcMatchesNgspice47) {
    const auto path = direct_deck("xfer_ac.cir");
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_ac(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-6, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}

TEST(XspiceACardDirect, UnsupportedPortTypeIsNamed) {
    NetlistParser p;
    try {
        p.parse("t\nv1 a 0 1\nr0 a 0 1k\na1 %i(a) b m\n.model m pwl(x_array=[0 1] "
                "y_array=[0 1])\nr1 b 0 1k\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("code model 'pwl'"), std::string::npos) << e.what();
        EXPECT_NE(std::string(e.what()).find("'%i'"), std::string::npos) << e.what();
    }
}
