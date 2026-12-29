// The elaboration of parsed XSPICE A cards (event/elaborate.hpp): the event
// tables, auto-bridging and the XSPICE options, checked against the ngspice
// 47 goldens of tests/circuits/mixed_signal/dc (deck, trace and raw file of
// each fixture, made with the checksum-pinned ngspice 47 reference).
//
// Per fixture that ngspice 47 runs to the operating point:
//   - the kernel's node, instance and output tables equal the trace's
//     "node", "inst" and "output" records (EVT registration order, which
//     includes the generated bridges), and its counts the "analysis" record;
//   - the event-node history after the .op equals the "history" record;
//   - every analog vector of the raw file, in order, is within ngspice's
//     own tolerance (reltol 1e-3 with vntol / abstol) of the golden.
// A fixture that ngspice 47 stops (exit status 1) must stop here too.
// The plain-gate $d_hi fixtures are a proven ngspice 47 defect (design
// section 4.6): neospice must give the result of the defect-free
// equivalent (dhi_tied_nand3: the output is logic 0).
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "core/sim_status.hpp"
#include "event/elaborate.hpp"
#include "event/kernel.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"
#include "parser/front_end_variables.hpp"
#include "parser/netlist_parser.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace {

const std::string kDir = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/dc/";

struct RawOp {
    std::vector<std::string> names;
    std::vector<double> values;
};

RawOp read_raw(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    RawOp out;
    std::size_t pos = text.find("No. Variables:");
    const int nvars = std::atoi(text.c_str() + pos + 14);
    pos = text.find("No. Points:");
    const int npoints = std::atoi(text.c_str() + pos + 11);
    pos = text.find("Variables:\n", pos);
    std::istringstream vars(text.substr(pos + 11));
    for (int i = 0; i < nvars; ++i) {
        std::string line;
        std::getline(vars, line);
        std::istringstream ls(line);
        int idx;
        std::string name;
        ls >> idx >> name;
        out.names.push_back(name);
    }
    if (npoints < 1) return out;
    pos = text.find("Binary:\n");
    out.values.resize(static_cast<std::size_t>(nvars));
    std::memcpy(out.values.data(), text.data() + pos + 8,
                static_cast<std::size_t>(nvars) * sizeof(double));
    return out;
}

// The invocation of a golden: -D variables and the .spiceinit `set` lines.
struct Invocation {
    std::vector<std::string> defines;
    std::vector<std::string> sets;
    int exit_status = 0;
};

Invocation read_invocation(const std::string& name) {
    std::ifstream f(kDir + "goldens/" + name + ".invocation.json");
    std::stringstream ss;
    ss << f.rdbuf();
    const et::Value v = et::Value::parse(ss.str());
    Invocation inv;
    const auto& args = v["args"].array();
    for (std::size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i].str() == "-D") inv.defines.push_back(args[i + 1].str());
    if (!v["spiceinit"].is_null()) {
        std::istringstream lines(v["spiceinit"].str());
        std::string line;
        while (std::getline(lines, line))
            if (line.rfind("set ", 0) == 0) inv.sets.push_back(line.substr(4));
    }
    inv.exit_status = static_cast<int>(v["exit_status"].integer());
    return inv;
}

const std::set<std::string> kDhiDefect = {"dhi_plain_nand3", "dhi_array_nanda",
                                          "continuation_dhi"};

class DcFixture : public ::testing::TestWithParam<std::string> {};

TEST_P(DcFixture, MatchesNgspice47) {
    const std::string name = GetParam();
    const Invocation inv = read_invocation(name);
    Simulator sim;
    for (const auto& d : inv.defines) sim.define_variable(d);
    for (const auto& s : inv.sets) sim.set_command(s);

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    bool failed = false;
    std::string failure;
    Circuit ckt;
    DCResult result;
    try {
        ckt = sim.load(kDir + name + ".cir");
        result = solve_dc(ckt);
    } catch (const std::exception& e) {
        failed = true;
        failure = e.what();
    }
    testing::internal::GetCapturedStdout();
    testing::internal::GetCapturedStderr();
    if (inv.exit_status != 0) {
        EXPECT_TRUE(failed) << name << ": ngspice 47 stops with exit " << inv.exit_status;
        return;
    }
    ASSERT_FALSE(failed) << name << ": " << failure;

    const std::string trace_path = kDir + "goldens/" + name + ".trace.jsonl.gz";
    if (!std::filesystem::exists(trace_path)) {
        // No event instance: ngspice 47 writes no event trace.
        EXPECT_FALSE(ckt.has_event_instances()) << name;
        return;
    }
    const std::vector<et::Record> trace = et::read_trace(trace_path);
    if (trace.empty()) {
        EXPECT_FALSE(ckt.has_event_instances()) << name;
        return;
    }
    ASSERT_TRUE(ckt.has_event_instances()) << name;
    const EventKernel& k = *ckt.event_kernel();

    if (kDhiDefect.count(name)) {
        // The defect-free result: the gate reads its $d_hi input as 1, so
        // the NAND of 1, 1 and 1 is 0 (dhi_tied_nand3 in ngspice 47).
        const char* out = name == "dhi_array_nanda" ? "z" : "y";
        const int node = k.find_node(out);
        ASSERT_GE(node, 0);
        const auto history = k.node_history(node);
        ASSERT_FALSE(history.empty());
        EXPECT_EQ(digital_to_string(history.back().value.digital), "0s") << name;
        EXPECT_NEAR(result.voltage(out), 0.0, 1e-9) << name;
        return;
    }

    // The tables of the trace.
    std::vector<const et::Record*> nodes, insts, outputs;
    for (const et::Record& r : trace) {
        if (r.type() == "node") nodes.push_back(&r);
        if (r.type() == "inst") insts.push_back(&r);
        if (r.type() == "output") outputs.push_back(&r);
        if (r.type() == "analysis") {
            EXPECT_EQ(k.counts().num_insts, r["num_insts"].integer()) << name;
            EXPECT_EQ(k.counts().num_nodes, r["num_nodes"].integer()) << name;
            EXPECT_EQ(k.counts().num_outputs, r["num_outputs"].integer()) << name;
            EXPECT_EQ(k.counts().num_ports, r["num_ports"].integer()) << name;
            EXPECT_EQ(k.counts().num_hybrids, r["num_hybrids"].integer()) << name;
            EXPECT_EQ(k.limits().max_event_passes, r["max_event_passes"].integer()) << name;
            EXPECT_EQ(k.limits().max_op_alternations, r["max_op_alternations"].integer()) << name;
            EXPECT_EQ(k.options().op_alternate, r["op_alternate"].boolean()) << name;
        }
    }
    ASSERT_EQ(static_cast<int>(nodes.size()), k.counts().num_nodes) << name;
    for (const et::Record* r : nodes) {
        const auto& n = k.node_info(static_cast<int>((*r)["node"].integer()));
        EXPECT_EQ(n.name, (*r)["name"].str()) << name;
        EXPECT_EQ(n.num_outputs, (*r)["num_outputs"].integer()) << name << " " << n.name;
        EXPECT_EQ(n.num_insts, (*r)["num_insts"].integer()) << name << " " << n.name;
        EXPECT_EQ(n.invert, (*r)["invert"].boolean()) << name << " " << n.name;
    }
    ASSERT_EQ(static_cast<int>(insts.size()), k.counts().num_insts) << name;
    for (const et::Record* r : insts) {
        const MifInstance& inst = k.instance(static_cast<int>((*r)["inst"].integer()));
        EXPECT_EQ(inst.name, (*r)["name"].str()) << name;
        EXPECT_EQ(inst.analog, (*r)["analog"].boolean()) << name << " " << inst.name;
    }
    ASSERT_EQ(static_cast<int>(outputs.size()), k.counts().num_outputs) << name;
    for (const et::Record* r : outputs) {
        const auto& o = k.output_info(static_cast<int>((*r)["out"].integer()));
        EXPECT_EQ(o.node_index, (*r)["node"].integer()) << name;
        EXPECT_EQ(o.inst_index, (*r)["inst"].integer()) << name;
    }

    // The event history after the .op.
    const std::vector<et::Record> hist =
        et::read_trace(kDir + "goldens/" + name + ".history.jsonl.gz");
    ASSERT_FALSE(hist.empty()) << name;
    const auto& hnodes = hist.back()["nodes"].array();
    ASSERT_EQ(static_cast<int>(hnodes.size()), k.counts().num_nodes) << name;
    for (const et::Value& node : hnodes) {
        const int idx = static_cast<int>(node["node"].integer());
        const auto ours = k.node_history(idx);
        const auto& entries = node["entries"].array();
        ASSERT_EQ(ours.size(), entries.size()) << name << " " << node["name"].str();
        for (std::size_t i = 0; i < entries.size(); ++i)
            EXPECT_EQ(digital_to_string(ours[i].value.digital), entries[i]["val"].str())
                << name << " " << node["name"].str();
    }

    // The analog vectors in raw-file order.
    const RawOp golden = read_raw(kDir + "goldens/" + name + ".raw");
    ASSERT_TRUE(result.ngspice_columns) << name;
    ASSERT_EQ(result.columns.size(), golden.names.size()) << name;
    for (std::size_t i = 0; i < golden.names.size(); ++i) {
        const double g = golden.values[i];
        const double o = result.columns[i].value;
        const bool current = golden.names[i].rfind("i(", 0) == 0;
        EXPECT_LE(std::fabs(g - o), 1e-3 * std::max(std::fabs(g), std::fabs(o)) +
                                        (current ? 1e-12 : 1e-6))
            << name << " " << golden.names[i] << " golden " << g << " ours " << o;
    }
}

const std::vector<std::string> kFixtures = {
    "continuation_dhi",        "dhi_aoi_repeated",        "dhi_array_nanda",
    "dhilo_compound_ao",       "dhilo_compound_oa",       "dhilo_dff_pre_hi_clr_hi",
    "dhilo_dff_pre_lo_clr_hi", "dhi_logicexp",            "dhi_plain_nand3",
    "dhi_tied_nand3",          "dlo_plain_nand3",         "event_node_zero",
    "maxopalter_not_reached",  "maxopalter_reached",      "noopalter",
    "op_d_srff",               "op_d_tff",
    "probe_alli_event",        "ps_numeric_dash_D",       "ps_numeric_spiceinit",
    "startup_contention",      "startup_feedback_gates",  "startup_inverted_input",
    "startup_undriven_input",  "tmodel_outside_bound",    "tmodel_outside_missing",
    "tmodel_outside_unused",   "two_auto_dacs",           "xonly_optional",
    "xonly_plain"};

INSTANTIATE_TEST_SUITE_P(MixedSignalDc, DcFixture, ::testing::ValuesIn(kFixtures),
                         [](const ::testing::TestParamInfo<std::string>& i) { return i.param; });

// ------------------------------------------------------------ auto-bridge

Circuit parse_text(const std::string& text, const std::vector<std::string>& sets = {}) {
    NetlistParser p;
    FrontEndVariables vars;
    for (const auto& s : sets) apply_set_assignment(vars, s);
    p.set_variables(vars);
    return p.parse(text);
}

const AutoBridgeDeck& bridge_deck(const Circuit& c) {
    static const AutoBridgeDeck empty;
    return c.event_elaboration() ? c.event_elaboration()->auto_bridge : empty;
}

// Evtcheck_nodes (evtcheck_nodes.c:684-817): the bridge of each mixed node
// in node order, one setup card per bridge, the device cards flushed in
// bridge-list order (newest first), numbered by the card counter.
TEST(AutoBridge, CardsNamesAndOrder) {
    const Circuit c = parse_text(
        "t\nva a 0 5\nvb b 0 5\nr1 y 0 1k\nr2 z 0 1k\n"
        "a1 [a b] y n1\na2 [a b] z n1\n.model n1 d_nand\n.op\n.end\n");
    const auto& d = bridge_deck(c);
    const std::vector<std::string> want = {
        "999990000: * Auto-bridge sub-deck.",
        "999990001: .model auto_adc adc_bridge(in_low = '3.3/2' in_high = '3.3/2')",
        "999990002: .model auto_dac dac_bridge(out_low = 0 out_high = 3.3)",
        "999990003: auto_dac3 [ y z ] [ y z ] auto_dac",
        "999990004: auto_adc4 [ a b ] [ a b ] auto_adc"};
    EXPECT_EQ(d.listing, want);
    ASSERT_NE(c.event_kernel(), nullptr);
    EXPECT_EQ(c.event_kernel()->counts().num_insts, 4);
}

// A held card longer than the 256-byte buffer is flushed first
// (evtcheck_nodes.c:765-772): node names that do not fit go to a new card.
TEST(AutoBridge, LongCardIsFlushed) {
    std::string deck = "t\n";
    std::string ins;
    for (int i = 0; i < 12; ++i) {
        const std::string n = "node_with_a_rather_long_name_" + std::to_string(i);
        deck += "v" + std::to_string(i) + " " + n + " 0 5\n";
        ins += n + " ";
    }
    deck += "a1 [" + ins + "] y n1\n.model n1 d_and\n.op\n.end\n";
    const Circuit c = parse_text(deck);
    const auto& d = bridge_deck(c);
    // 12 names of 30 or 31 characters: 8 fit in 256 bytes with separators.
    ASSERT_EQ(d.cards.size(), 4u);
    EXPECT_EQ(d.cards[2].rfind("auto_adc2 [ node_with_a_rather_long_name_0 ", 0), 0u) << d.cards[2];
    EXPECT_NE(d.cards[2].find("node_with_a_rather_long_name_7 ]"), std::string::npos) << d.cards[2];
    EXPECT_EQ(d.cards[3].rfind("auto_adc3 [ node_with_a_rather_long_name_8 ", 0), 0u) << d.cards[3];
}

// The vcc of a bridge outside subcircuits is the global .param vcc
// (evtcheck_nodes.c:556-569).
TEST(AutoBridge, GlobalVccParameter) {
    const Circuit c = parse_text(
        "t\n.param vcc=5\nva a 0 5\nr1 y 0 1k\na1 [a a] y n1\n.model n1 d_nand\n.op\n.end\n");
    const auto& d = bridge_deck(c);
    ASSERT_GE(d.cards.size(), 3u);
    EXPECT_EQ(d.cards[1], ".model auto_adc adc_bridge(in_low = '5/2' in_high = '5/2')");
    EXPECT_EQ(d.cards[2], ".model auto_dac dac_bridge(out_low = 0 out_high = 5)");
}

// auto_bridge = 0 makes a mixed node an error (evtcheck_nodes.c:722-728).
TEST(AutoBridge, SwitchedOff) {
    try {
        (void)parse_text("t\nva a 0 5\nr1 y 0 1k\na1 [a a] y n1\n.model n1 d_nand\n.op\n.end\n",
                         {"auto_bridge=0"});
        FAIL() << "expected an error";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find(
                      "Auto bridging is switched off but node a is mixed-type."),
                  std::string::npos)
            << e.what();
    }
}

// A user bridge from the variable auto_bridge_d_in (a CP_LIST of setup card,
// device format and an optional card maximum). The card is parsed as any
// card, so its name must start with 'a'.
TEST(AutoBridge, VariableBridge) {
    NetlistParser p;
    FrontEndVariables vars;
    apply_set_assignment(
        vars, "auto_bridge_d_in=( \".model my_adc adc_bridge(in_low = %g in_high = %g)\" "
              "\"amy%d [ %s ] [ %s ] my_adc\" 1 )");
    p.set_variables(vars);
    const Circuit c = p.parse(
        "t\nva a 0 5\nvb b 0 5\nr1 y 0 1k\na1 [a b] y n1\n.model n1 d_nand\n.op\n.end\n");
    const auto& d = bridge_deck(c);
    ASSERT_EQ(d.cards.size(), 6u);
    EXPECT_EQ(d.cards[1], ".model my_adc adc_bridge(in_low = 3.3 in_high = 3.3)");
    EXPECT_EQ(d.cards[2], "amy2 [ a ] [ a ] my_adc");
    EXPECT_EQ(d.cards[3], ".model auto_dac dac_bridge(out_low = 0 out_high = 3.3)");
    EXPECT_EQ(d.cards[4], "auto_dac4 [ y ] [ y ] auto_dac");
    EXPECT_EQ(d.cards[5], "amy5 [ b ] [ b ] my_adc");
    ASSERT_NE(c.event_kernel(), nullptr);
    EXPECT_EQ(c.event_kernel()->counts().num_insts, 4);
}

// A real node that an analog node of the same name also touches. ngspice 47
// has no default real bridge: only the variable auto_bridge_real_in names one,
// otherwise find_bridge returns NULL (evtcheck_nodes.c:602-653,727-736).
struct RealNodeNet {
    NodeTypeRegistry types;
    EventKernel kernel{types};
    MifInstance inst;

    RealNodeNet() {
        inst.name = "a1";
        MifConnData conn;
        conn.is_null = false;
        conn.is_input = true;
        conn.size = 1;
        MifPortData port;
        port.type = MifPortType::UserDefined;
        port.pos_node_str = "r";
        conn.port.push_back(port);
        inst.conn.push_back(std::move(conn));
        inst.event_driven = true;
        EXPECT_EQ(kernel.register_terminal(inst, "r", "real", 0, 0), "");
    }

    AutoBridgeDeck bridges(const FrontEndLookup& vars) {
        AutoBridgeContext ctx;
        ctx.vars = &vars;
        ctx.analog_node_exists = [](const std::string& n) { return n == "r"; };
        ctx.real_param = [](const std::string&) { return std::optional<double>(); };
        ctx.string_param = [](const std::string&) { return std::optional<std::string>(); };
        ctx.file_exists = [](const std::string&) { return false; };
        ctx.model_of = [](const MifInstance&) -> const xspice::AModel* { return nullptr; };
        return generate_auto_bridges(kernel, ctx);
    }
};

TEST(AutoBridge, RealNodeRegistersWithTheRealType) {
    RealNodeNet n;
    ASSERT_EQ(n.kernel.counts().num_nodes, 1);
    EXPECT_EQ(n.kernel.node_info(0).udn_index, 2);
    EXPECT_EQ(n.types.type(n.kernel.node_info(0).udn_index).name(), "real");
}

TEST(AutoBridge, MixedRealNodeWithoutVariableFails) {
    RealNodeNet n;
    const AutoBridgeDeck d = n.bridges(FrontEndLookup());
    EXPECT_EQ(d.error, "Can not insert bridge for mixed-type node r");
    EXPECT_TRUE(d.cards.empty());
}

TEST(AutoBridge, MixedRealNodeWithVariableGetsTheNamedBridge) {
    RealNodeNet n;
    FrontEndVariables vars;
    apply_set_assignment(
        vars, "auto_bridge_real_in=( \".model my_r2v real_to_v(gain = 1)\" "
              "\"amy_r2v%d [ %s ] [ %s ] my_r2v\" )");
    const AutoBridgeDeck d = n.bridges(FrontEndLookup(vars, FrontEndVariables()));
    EXPECT_EQ(d.error, "");
    ASSERT_EQ(d.cards.size(), 3u);
    EXPECT_EQ(d.cards[0], "* Auto-bridge sub-deck.");
    EXPECT_EQ(d.cards[1], ".model my_r2v real_to_v(gain = 1)");
    EXPECT_EQ(d.cards[2], "amy_r2v2 [ r ] [ r ] my_r2v");
}

// No ngspice 47 model allows an int port (mif_inp2.c:753-768).
TEST(EventElaborate, IntPortIsInvalid) {
    try {
        (void)parse_text("t\na1 d enb %int r m1\n.model m1 d_to_real\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("Port type int is invalid"), std::string::npos)
            << e.what();
    }
}

// A deck without event A cards builds no event side.
TEST(AutoBridge, AnalogDeckIsUntouched) {
    const Circuit c = parse_text("t\nva a 0 5\nr1 a 0 1k\n.options xtrtol=3 maxopalter=2\n.op\n.end\n");
    EXPECT_FALSE(c.has_event_instances());
    EXPECT_EQ(c.event_elaboration(), nullptr);
    EXPECT_FALSE(c.options.event_options_active);
    EXPECT_EQ(c.options.trtol, 7.0);
}

// ------------------------------------------------------------ options

// cp_getvar over `set` then .options words (variable.c:680-768).
TEST(EventOptions, FrontEndLookup) {
    const FrontEndVariables options = options_card_variables(
        {{".options", "xtrtol=2", "auto_bridge=3", "xtrtol=4"},
         {".option", "xtrtol=5", "no_auto_bridge_family", "digital_delay_type=1.7"}});
    FrontEndVariables set_vars;
    apply_set_assignment(set_vars, "auto_bridge=0");
    const FrontEndLookup vars(set_vars, options);
    EXPECT_EQ(vars.get_num("xtrtol"), 4);           // last word of the first card
    EXPECT_EQ(vars.get_num("auto_bridge"), 0);      // `set` first
    EXPECT_TRUE(vars.get_bool("no_auto_bridge_family"));
    EXPECT_FALSE(vars.get_bool("xtrtol"));          // a number is not a boolean
    EXPECT_EQ(vars.get_num("digital_delay_type"), 1);  // a real truncated
    EXPECT_EQ(vars.get_string("xtrtol"), "4");      // a number as "%d"
    EXPECT_FALSE(vars.get_num("missing").has_value());
}

// The XSPICE .options (cktsopt.c:210-243) and xtrtol (cktdojob.c:81-90).
TEST(EventOptions, OptionsReachTheEventCircuit) {
    const Circuit c = parse_text(
        "t\nva a 0 5\nr1 y 0 1k\na1 [a a] y n1\n.model n1 d_nand\n"
        ".options maxopalter=4.6 maxevtiter=7 noopalter convstep=0.5 convabsstep=0.2 "
        "ramptime=1n autopartial xtrtol=3\n.op\n.end\n");
    ASSERT_TRUE(c.has_event_instances());
    EXPECT_EQ(c.options.maxopalter, 5);
    EXPECT_EQ(c.options.maxevtiter, 7);
    EXPECT_TRUE(c.options.noopalter);
    EXPECT_TRUE(c.options.autopartial);
    EXPECT_DOUBLE_EQ(c.options.ramptime, 1e-9);
    EXPECT_TRUE(c.options.event_options_active);
    EXPECT_EQ(c.options.xtrtol, 3);
    EXPECT_EQ(c.options.trtol, 3.0);
    const auto& e = *c.event_elaboration();
    EXPECT_TRUE(e.conv_limit.enabled);
    EXPECT_DOUBLE_EQ(e.conv_limit.step, 0.5);
    EXPECT_DOUBLE_EQ(e.conv_limit.abs_step, 0.2);
}

// Without xtrtol, trtol becomes 1 for a circuit with A devices.
TEST(EventOptions, TrtolReducedToOne) {
    const Circuit c = parse_text(
        "t\nva a 0 5\nr1 y 0 1k\na1 [a a] y n1\n.model n1 d_nand\n.op\n.end\n");
    EXPECT_EQ(c.options.trtol, 1.0);
}

// digital_delay_type reaches the kernel (cm_getvar CP_NUM, dlmain.c:597-614).
TEST(EventOptions, DigitalDelayType) {
    const Circuit c = parse_text(
        "t\nva a 0 5\nr1 y 0 1k\na1 [a a] y n1\n.model n1 d_nand\n.op\n.end\n",
        {"digital_delay_type=2"});
    ASSERT_NE(c.event_kernel(), nullptr);
    EXPECT_TRUE(c.event_kernel()->options().has_digital_delay_type);
    EXPECT_EQ(c.event_kernel()->options().digital_delay_type, 2);
}

// NIiter's singular-matrix warning (niiter.c:127-140) names the current
// equation as ngspice 47 does, six times at most. ngspice 47 on this deck
// prints "Warning: singular matrix:  check node ab#branch_1_0" six times
// (the DAC output in parallel with va).
TEST(EventElaborate, SingularMatrixWarningNamesTheEquation) {
    Circuit c = parse_text(
        "t\nva a 0 1\nvb b 0 5\nab [b] [a] dac1\n.model dac1 dac_bridge\n.op\n.end\n");
    try {
        (void)solve_dc(c);
        FAIL() << "expected a failure";
    } catch (const SimulationError& e) {
        int n = 0;
        for (const std::string& w : e.status().warnings) {
            if (w.rfind("Warning: singular matrix:", 0) != 0) continue;
            EXPECT_EQ(w, "Warning: singular matrix:  check node ab#branch_1_0");
            ++n;
        }
        EXPECT_EQ(n, 6);
    }
}

// translate_inst_name (subckt.c:1131-1143): "a." before each name group.
TEST(EventElaborate, MifInstanceName) {
    EXPECT_EQ(mif_instance_name("a1", 0), "a1");
    EXPECT_EQ(mif_instance_name("x1.au1", 3), "a.x1.au1");
    EXPECT_EQ(mif_instance_name("x1.xb.a1", 6), "a.x1.xb.a1");
    EXPECT_EQ(mif_instance_name("x1.xb.a1", 6, {3}), "a.x1.a.xb.a1");
    EXPECT_EQ(mif_instance_name("x1.x2.x3.x4.a1", 12, {9}), "a.x1.x2.x3.a.x4.a1");
}

// The MIF names of A cards in nested subcircuit calls, as ngspice 47 names
// them (doit and translate_inst_name, frontend/subckt.c). A call of a
// .subckt defined in the calling body is expanded before that body, a call
// of a top-level .subckt after it, so the names group differently. Expected
// names: ngspice 47 `listing expand` of this deck (abr4 of x6 is cut to
// a.x6.x5.x2.x3.a.x4.ab in the device table, in full in the listing).
TEST(EventElaborate, MifInstanceNamesOfNestedCalls) {
    const char* deck =
        "* A-card names: s1, s2 and b top-level, c nested in s1, e nested in b\n"
        ".model adcb adc_bridge(in_low=0.4 in_high=0.6)\n"
        ".subckt b a\n"
        ".subckt e a\n"
        "abr4 [a] [d4] adcb\n"
        ".ends\n"
        "x4 a e\n"
        "abr3 [a] [d3] adcb\n"
        ".ends\n"
        ".subckt s1 a\n"
        ".subckt c a\n"
        "x3 a b\n"
        "abrc [a] [dc] adcb\n"
        ".ends\n"
        "x2 a c\n"
        "abr1 [a] [d1] adcb\n"
        ".ends\n"
        ".subckt s2 a\n"
        "x5 a s1\n"
        ".ends\n"
        "x1 n s1\n"
        "x6 n s2\n"
        "v0 n 0 1\n"
        ".op\n"
        ".end\n";
    Simulator sim;
    const Circuit ckt = sim.parse(deck);
    const EventKernel* kernel = ckt.event_kernel();
    ASSERT_NE(kernel, nullptr);
    std::set<std::string> names;
    for (int i = 0; i < kernel->counts().num_insts; ++i) names.insert(kernel->instance(i).name);
    const std::set<std::string> expected = {
        "a.x1.abr1",          "a.x1.a.x2.abrc",          "a.x1.x2.x3.abr3",
        "a.x1.x2.x3.a.x4.abr4", "a.x6.x5.abr1",          "a.x6.x5.a.x2.abrc",
        "a.x6.x5.x2.x3.abr3", "a.x6.x5.x2.x3.a.x4.abr4"};
    EXPECT_EQ(names, expected);
}

}  // namespace
