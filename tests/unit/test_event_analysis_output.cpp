// Outputs of the event analyses (phase 6 task 6.12; plan D7, D10, U1):
//
//   - event_result_json writes real and int values as the trace patch's
//     tr_value_raw does (hex-float string, integer), so a real history
//     equals the golden `history` record bit for bit;
//   - make_event_result fills the job's statistics and messages;
//   - analysis_events / eprint_events / Simulator::eprint pick the event
//     results of .dc, .ac and .noise as well as .op and transient;
//   - the raw .dc and AC plots of an event circuit are the ngspice_vectors
//     columns only (no event column);
//   - the CLI's --eprint against the ngspice 47 `eprint` goldens.
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "event/eprint.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"
#include "output/raw_writer.hpp"

#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;
namespace fs = std::filesystem;

namespace {

const std::string kMs = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/";

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string scratch(const std::string& name) {
    const fs::path dir = fs::path(::testing::TempDir()) / "event_analysis_output";
    fs::create_directories(dir);
    return (dir / name).string();
}

// -------------------------------------------------- a programmatic kernel

class FnModel final : public EventModel {
public:
    std::function<void(CallContext&)> fn;
    void call(CallContext& ctx) const override {
        if (fn) fn(ctx);
    }
};

struct Net {
    NodeTypeRegistry types;
    EventKernel k{types};
    std::deque<MifInstance> insts;
    std::deque<FnModel> models;

    // One instance with a digital input connection `in` and a digital output
    // connection `out`, one port each.
    MifInstance& add(const std::string& name, const std::string& in, const std::string& out,
                     std::function<void(CallContext&)> fn) {
        models.emplace_back();
        models.back().fn = std::move(fn);
        insts.emplace_back();
        MifInstance& inst = insts.back();
        inst.name = name;
        inst.model = &models.back();
        inst.event_driven = true;
        for (auto [cname, node, is_in] : {std::tuple{"in", in, true}, std::tuple{"out", out, false}}) {
            MifConnData conn;
            conn.name = cname;
            conn.is_null = false;
            conn.is_input = is_in;
            conn.is_output = !is_in;
            conn.size = 1;
            MifPortData port;
            port.type = MifPortType::Digital;
            port.pos_node_str = node;
            conn.port.push_back(port);
            inst.conn.push_back(std::move(conn));
        }
        for (int c = 0; c < 2; ++c)
            EXPECT_EQ(k.register_terminal(inst, inst.conn[static_cast<std::size_t>(c)].port[0].pos_node_str,
                                          "d", c, 0),
                      "");
        return inst;
    }
};

// ---------------------------------------------------- history goldens

// The EventResult of one golden `history` record, with typed values: a
// digital value as its text, a real value from its "%a" string, an int value
// from its integer (the forms tr_value_raw writes).
EventResult from_history(const et::Value& rec) {
    EventResult result;
    result.analysis = rec["analysis"].str();
    result.rc = static_cast<int>(rec["rc"].integer());
    for (const et::Value& node : rec["nodes"].array()) {
        EventNodeResult n;
        n.index = static_cast<int>(node["node"].integer());
        n.name = node["name"].str();
        n.type = node["type"].str();
        auto typed = [&](const et::Value& v, std::string& text, EventValue& value) {
            if (n.type == "d")
                text = v.str();
            else if (n.type == "real")
                value.real = v.real();
            else if (n.type == "int")
                value.integer = static_cast<int>(v.integer());
        };
        for (const et::Value& e : node["entries"].array()) {
            EventPoint p;
            p.time = e["step"].real();
            p.op = e["op"].boolean();
            typed(e["val"], p.text, p.value);
            if (e.has("drv")) {
                for (const et::Value& d : e["drv"].array()) {
                    std::string text;
                    EventValue value{};
                    typed(d, text, value);
                    if (n.type == "d") p.drivers.push_back(text);
                    p.driver_values.push_back(value);
                }
            }
            n.points.push_back(p);
        }
        result.nodes.push_back(std::move(n));
    }
    return result;
}

std::vector<std::string> history_lines(const std::string& path) {
    std::vector<std::string> out;
    FILE* pipe = popen(("gzip -dc '" + path + "'").c_str(), "r");
    if (!pipe) return out;
    std::string line;
    char buf[4096];
    while (std::fgets(buf, sizeof buf, pipe)) {
        line += buf;
        if (!line.empty() && line.back() == '\n') {
            out.push_back(line);
            line.clear();
        }
    }
    pclose(pipe);
    return out;
}

}  // namespace

// ------------------------------------------------- event_result_json values

TEST(EventAnalysisOutput, JsonWritesRealAndIntAsTheTracePatch) {
    EventResult r;
    r.analysis = "dc";
    EventNodeResult real;
    real.name = "r1";
    real.type = "real";
    real.index = 0;
    EventPoint p;
    p.time = 0.5;
    p.value.real = 1.5;
    p.text = "   1.500000e+00";  // print_val: never written to the JSON
    real.points.push_back(p);
    p.value.real = -0.1;
    p.driver_values = {EventValue{{}, 0.25, 0}, EventValue{{}, -2.0, 0}};
    p.drivers = {"   2.500000e-01", "  -2.000000e+00"};
    real.points.push_back(p);
    r.nodes.push_back(real);
    EventNodeResult in;
    in.name = "i1";
    in.type = "int";
    in.index = 1;
    EventPoint q;
    q.op = true;
    q.value.integer = -7;
    in.points.push_back(q);
    r.nodes.push_back(in);
    EventNodeResult other;
    other.name = "u";
    other.type = "mytype";
    other.index = 2;
    other.points.push_back(EventPoint{});
    r.nodes.push_back(other);

    char neg[64];
    std::snprintf(neg, sizeof neg, "%a", -0.1);
    EXPECT_EQ(event_result_json(r),
              std::string("{\"r\":\"history\",\"analysis\":\"dc\",\"rc\":0,\"nodes\":["
                          "{\"node\":0,\"name\":\"r1\",\"type\":\"real\",\"entries\":["
                          "{\"step\":\"0x1p-1\",\"op\":false,\"val\":\"0x1.8p+0\"},"
                          "{\"step\":\"0x1p-1\",\"op\":false,\"val\":\"") +
                  neg +
                  "\",\"drv\":[\"0x1p-2\",\"-0x1p+1\"]}]},"
                  "{\"node\":1,\"name\":\"i1\",\"type\":\"int\",\"entries\":["
                  "{\"step\":\"0x0p+0\",\"op\":true,\"val\":-7}]},"
                  "{\"node\":2,\"name\":\"u\",\"type\":\"mytype\",\"entries\":["
                  "{\"step\":\"0x0p+0\",\"op\":false,\"val\":{\"udn\":\"mytype\"}}]}]}\n");
}

TEST(EventAnalysisOutput, JsonEqualsEveryRealModelHistoryGolden) {
    // Every history record of tests/circuits/mixed_signal/models/real, read
    // into typed values and written back, equals the record without its
    // counter "n" byte for byte.
    const std::regex counter(",\"n\":[0-9]+");
    int records = 0, real_nodes = 0;
    for (const auto& entry : fs::directory_iterator(kMs + "models/real/goldens")) {
        const std::string path = entry.path().string();
        if (path.size() < 17 || path.substr(path.size() - 17) != ".history.jsonl.gz") continue;
        for (const std::string& line : history_lines(path)) {
            const et::Value rec = et::Value::parse(line);
            const EventResult result = from_history(rec);
            for (const auto& n : result.nodes) real_nodes += n.type == "real";
            EXPECT_EQ(event_result_json(result), std::regex_replace(line, counter, "", std::regex_constants::format_first_only))
                << path;
            ++records;
        }
    }
    EXPECT_GT(records, 20);
    EXPECT_GT(real_nodes, 20);
}

// ------------------------------------------------- statistics and messages

TEST(EventAnalysisOutput, MakeEventResultKeepsStatisticsAndMessages) {
    // a1 writes MESSAGE on its output port in the operating point; EVTadd_msg
    // keeps it with op = TRUE (evtload.c:440-490), and the statistics are the
    // job's (evtop.c, evtload.c:315-316).
    Net n;
    n.add("a1", "x", "y", [](CallContext& c) {
        c.output_digital(1, 0) = Digital{DigitalState::One, DigitalStrength::Strong};
        c.output_delay(1, 0) = 1.0;
        c.message(1, 0, "hello");
    });
    n.add("a2", "y", "z", [](CallContext& c) {
        c.output_digital(1, 0) = Digital{DigitalState::Zero, DigitalStrength::Strong};
        c.output_delay(1, 0) = 1.0;
    });
    ASSERT_EQ(n.k.init(), 0);

    // Before a job: no messages, zero statistics.
    EventResult before = make_event_result(n.k, "dcop");
    EXPECT_TRUE(before.messages.empty());
    EXPECT_EQ(before.statistics.op_load_calls, 0);

    ASSERT_EQ(n.k.setup("op"), 0);
    n.k.host().mode = ckt_mode::kDcOp | ckt_mode::kInitJct;
    n.k.op_mark_first_call();
    ASSERT_EQ(n.k.iterate(), 0);
    n.k.op_save(true, 0.0);
    n.k.statistics().op_alternations = 3;
    n.k.statistics().tran_time_backups = 9;

    EventResult r = make_event_result(n.k, "dcop");
    const EventKernel::Statistics& st = n.k.statistics();
    EXPECT_EQ(r.statistics.op_alternations, 3);
    EXPECT_EQ(r.statistics.op_load_calls, st.op_load_calls);
    EXPECT_GT(r.statistics.op_load_calls, 0);
    EXPECT_EQ(r.statistics.op_event_passes, st.op_event_passes);
    EXPECT_EQ(r.statistics.tran_load_calls, st.tran_load_calls);
    EXPECT_EQ(r.statistics.tran_time_backups, 9);

    ASSERT_FALSE(r.messages.empty());
    const EventMessage& m = r.messages.front();
    const EventKernel::PortInfo& port = n.k.port_info(m.port_index);
    EXPECT_EQ(m.node, "y");
    EXPECT_EQ(m.node, port.node_name);
    EXPECT_EQ(m.instance, "a1");
    EXPECT_EQ(m.connection, "out");
    EXPECT_EQ(m.port, port.port_num);
    EXPECT_TRUE(m.op);
    EXPECT_EQ(m.text, "hello");
    for (const EventMessage& msg : r.messages) EXPECT_EQ(msg.instance, "a1");

    // The JSON form does not carry them.
    EXPECT_EQ(event_result_json(r).find("hello"), std::string::npos);

    // eprint prints the port description and the message.
    const std::string out = format_eprint(r, {"y", "z"}, -1).out;
    char header[128];
    std::snprintf(header, sizeof header, "Node: y   Inst: a1   Conn: out   Port: %d\n\nDCOP            hello\n",
                  port.port_num);
    EXPECT_NE(out.find(header), std::string::npos) << out;
    EXPECT_NE(out.find("DCOP                1s    0s\n"), std::string::npos) << out;
}

// --------------------------------------------- results of the new analyses

namespace {
EventResult named(const std::string& analysis, const char* value) {
    EventResult e;
    e.analysis = analysis;
    EventNodeResult n;
    n.name = "d";
    n.type = "d";
    EventPoint p;
    p.op = analysis != "dc" && analysis != "tran";
    p.text = value;
    n.points.push_back(p);
    e.nodes.push_back(n);
    return e;
}
}  // namespace

TEST(EventAnalysisOutput, AnalysisEventsIncludeDcAcAndNoise) {
    SimulationResult sim;
    DCSweepResult dc;
    dc.events = named("dc", "1s");
    ACResult ac;
    ac.events = named("ac", "0s");
    DCResult op;
    op.events = named("dcop", "Us");
    NoiseResult noise;
    noise.events = named("noise", "1z");
    sim.earlier_analyses.push_back(ac);
    sim.earlier_analyses.push_back(dc);
    sim.earlier_analyses.push_back(op);
    sim.analysis = noise;
    const auto all = analysis_events(sim);
    ASSERT_EQ(all.size(), 4u);
    EXPECT_EQ(all[0]->analysis, "ac");
    EXPECT_EQ(all[1]->analysis, "dc");
    EXPECT_EQ(all[2]->analysis, "dcop");
    EXPECT_EQ(all[3]->analysis, "noise");
    ASSERT_NE(eprint_events(sim), nullptr);
    EXPECT_EQ(eprint_events(sim)->analysis, "noise");

    // eprint prints only the last analysis' data (ngspice resets the event
    // data per job): the noise operating point's DCOP row.
    Simulator s;
    const EprintText text = s.eprint(sim, {"d"});
    EXPECT_EQ(text.rc, 0);
    EXPECT_NE(text.out.find("\nDCOP                1z\n"), std::string::npos) << text.out;

    // An analysis without event results in between does not count.
    sim.analysis = TFResult{};
    EXPECT_EQ(eprint_events(sim)->analysis, "dcop");

    // No event results: every node is "not an event node" (an analog circuit
    // has no event node list, evtprint.c:321-357).
    SimulationResult analog;
    analog.analysis = DCResult{};
    EXPECT_EQ(eprint_events(analog), nullptr);
    EXPECT_EQ(s.eprint(analog, {"x"}).err, "ERROR - Node x is not an event node.\n");
}

TEST(EventAnalysisOutput, NumdgtFollowsTheSetVariable) {
    // frontend/options.c:355-363: CP_NUM as is, CP_REAL rounded; -1 unset.
    Simulator s;
    EXPECT_EQ(s.numdgt(), -1);
    s.set_command("numdgt=4");
    EXPECT_EQ(s.numdgt(), 4);
    s.set_command("numdgt=5.6");
    EXPECT_EQ(s.numdgt(), 6);
    Simulator d;
    d.define_variable("numdgt=4");  // -D: a string, not a number
    EXPECT_EQ(d.numdgt(), -1);

    SimulationResult sim;
    DCSweepResult dc;
    dc.events = named("dc", "1s");
    dc.events->nodes[0].points[0].time = 0.25;
    sim.analysis = dc;
    s.set_command("numdgt=3");
    EXPECT_NE(s.eprint(sim, {"d"}).out.find("\n2.500e-01    1s\n"), std::string::npos);
}

// ------------------------------------------------------------- raw files

TEST(EventAnalysisOutput, RawDcSweepAndAcHaveNoEventColumn) {
    // An event circuit's .dc and AC plots: the scale, then the
    // ngspice_vectors columns only (event nodes are not raw columns, phase 3
    // D6); the event results do not add any.
    DCSweepResult dc;
    dc.sweep_var = "v-sweep";
    dc.sweep_values = {0.0, 1.0};
    dc.ngspice_columns = true;
    dc.columns.push_back({"x", false, {0.5, 0.25}});
    dc.columns.push_back({"auto_dac3#branch_1_0", true, {1e-3, 2e-3}});
    dc.events = named("dc", "1s");
    const std::string dc_path = scratch("dc.raw");
    write_raw(dc_path, dc, "t");
    const std::string dc_text = read_file(dc_path);
    EXPECT_NE(dc_text.find("No. Variables: 3\nNo. Points: 2\nVariables:\n"
                           "\t0\tv-sweep\tsweep\n\t1\tv(x)\tvoltage\n\t2\ti(auto_dac3)\tcurrent\n"
                           "Binary:\n"),
              std::string::npos)
        << dc_text.substr(0, 400);
    EXPECT_EQ(dc_text.find("v(d)"), std::string::npos);

    ACResult ac;
    ac.frequency = {1.0, 10.0};
    ac.ngspice_columns = true;
    ac.columns.push_back({"y", false, {{1.0, 0.5}, {0.25, -0.5}}});
    ac.events = named("ac", "0s");
    const std::string ac_path = scratch("ac.raw");
    write_raw(ac_path, ac, "t");
    const std::string ac_text = read_file(ac_path);
    EXPECT_NE(ac_text.find("No. Variables: 2\nNo. Points: 2\nVariables:\n"
                           "\t0\tfrequency\tfrequency\tgrid=3\n\t1\tv(y)\tvoltage\nBinary:\n"),
              std::string::npos)
        << ac_text.substr(0, 400);
    EXPECT_EQ(ac_text.find("v(d)"), std::string::npos);
}

// ------------------------------------------------------- CLI end to end

#ifdef NEOSPICE_CLI_PATH
namespace {

struct CliRun {
    int status = -1;
    std::string out;
    std::string err;
};

CliRun run_cli(const std::string& args, const std::string& tag) {
    const std::string out_path = scratch(tag + ".out");
    const std::string err_path = scratch(tag + ".err");
    const std::string cmd = std::string(NEOSPICE_CLI_PATH) + " " + args + " >'" + out_path +
                            "' 2>'" + err_path + "'";
    CliRun r;
    r.status = std::system(cmd.c_str());
    r.out = read_file(out_path);
    r.err = read_file(err_path);
    return r;
}

// compare_digital_reference.eprint_span.
std::string eprint_span(const std::string& text) {
    const std::size_t i = text.find("\n**** Results Data ****\n");
    if (i == std::string::npos) return "";
    const std::size_t k = text.find("Transient analysis timestep backups:", i);
    if (k == std::string::npos) return text.substr(i);
    std::size_t end = text.find('\n', k);
    if (end == std::string::npos) return text.substr(i);
    end += 1;
    if (text.compare(end, 2, "\n\n") == 0) end += 2;
    return text.substr(i, end - i);
}

// The eprint golden a case is compared with: the warm one (warm-up
// transient first, plan D3) when it exists, else the cold one.
std::string golden_span(const std::string& set, const std::string& id) {
    const std::string base = kMs + "analyses/" + set + "/goldens/" + id;
    const std::string warm = read_file(base + ".warm.eprint.stdout");
    return eprint_span(warm.empty() ? read_file(base + ".eprint.stdout") : warm);
}

// The analysis refusal of a tree without the event driver of that analysis
// (tasks 6.10, 6.11), which this test waits for.
bool refused(const CliRun& r) {
    return r.err.find("of a circuit with XSPICE event-driven instances is not supported yet") !=
           std::string::npos;
}

void expect_cli_eprint(const std::string& deck, const std::string& set, const std::string& id,
                       const std::string& nodes, bool needs_driver) {
    const CliRun r = run_cli("'" + deck + "' -o '" + scratch(id + ".raw") +
                                 "' -D ngbehavior=psa --eprint " + nodes,
                             id);
    if (needs_driver && refused(r)) GTEST_SKIP() << id << ": analysis refused (waits for 6.10/6.11)";
    const std::string golden = golden_span(set, id);
    ASSERT_FALSE(golden.empty()) << id;
    EXPECT_EQ(eprint_span(r.out), golden) << id << "\nstderr:\n" << r.err;
}

}  // namespace

TEST(EventAnalysisOutputCli, EprintOperatingPoint) {
    expect_cli_eprint(kMs + "dc/startup_feedback_gates.cir", "eprint", "eprint_op_phase3", "q,qb",
                      false);
}

TEST(EventAnalysisOutputCli, EprintTransient) {
    expect_cli_eprint(kMs + "tran/hysteresis.cir", "eprint", "eprint_tran_phase3", "din", false);
}

TEST(EventAnalysisOutputCli, EprintDcSweep) {
    expect_cli_eprint(kMs + "analyses/dc/dc_nested.cir", "eprint", "eprint_dc_nested_single", "d",
                      true);
}

TEST(EventAnalysisOutputCli, EprintDcSweepAfterFailure) {
    // ngspice prints the partial history of the failed sweep; the exit status
    // stays the run's (1).
    const std::string id = "eprint_dc_maxopalter_failed";
    const CliRun r = run_cli("'" + kMs + "analyses/dc/dc_maxopalter.cir' -o '" +
                                 scratch(id + ".raw") + "' -D ngbehavior=psa --eprint db",
                             id);
    if (refused(r)) GTEST_SKIP() << "analysis refused (waits for 6.10)";
    EXPECT_NE(r.status, 0);
    EXPECT_EQ(eprint_span(r.out), golden_span("eprint", id)) << r.err;
}

TEST(EventAnalysisOutputCli, EprintAc) {
    expect_cli_eprint(kMs + "analyses/ac/ac_adc_dac_loop.cir", "eprint", "eprint_ac_loop", "db,d",
                      true);
}

TEST(EventAnalysisOutputCli, EprintErrorsKeepTheExitStatus) {
    // evtprint.c:146-167: the error goes to stderr, nothing to stdout, and
    // the run's status is unchanged (the golden exit status is 0).
    const std::string deck = kMs + "dc/startup_feedback_gates.cir";
    const CliRun bad = run_cli("'" + deck + "' -o '" + scratch("bad.raw") +
                                   "' -D ngbehavior=psa --eprint q,nosuchnode",
                               "bad");
    EXPECT_EQ(bad.status, 0);
    EXPECT_EQ(eprint_span(bad.out), "");
    EXPECT_NE(bad.err.find("ERROR - Node nosuchnode is not an event node.\n"), std::string::npos)
        << bad.err;
    std::string many = "q";
    for (int i = 0; i < 93; ++i) many += ",q";
    const CliRun lim = run_cli("'" + deck + "' -o '" + scratch("lim.raw") +
                                   "' -D ngbehavior=psa --eprint " + many,
                               "lim");
    EXPECT_EQ(lim.status, 0);
    EXPECT_NE(lim.err.find("ERROR - eprint currently limited to 93 arguments\n"), std::string::npos);
    // numdgt through --set.
    const CliRun prec = run_cli("'" + deck + "' -o '" + scratch("prec.raw") +
                                    "' -D ngbehavior=psa --set numdgt=3 --eprint q",
                                "prec");
    EXPECT_NE(prec.out.find("\nDCOP                0s\n"), std::string::npos) << prec.out;
}

TEST(EventAnalysisOutputCli, EventsWritesOneLinePerAnalysisWithRealValues) {
    // --events of a real-node deck equals the golden history (real values
    // as hex floats), without the record counter.
    const std::string deck = kMs + "models/real/real_gain_op.cir";
    const std::string events = scratch("real_gain_op.events.jsonl");
    std::remove(events.c_str());
    const CliRun r = run_cli("'" + deck + "' -o '" + scratch("real_gain_op.raw") +
                                 "' -D ngbehavior=psa --events '" + events + "'",
                             "real_gain_op");
    ASSERT_EQ(r.status, 0) << r.err;
    const std::regex counter(",\"n\":[0-9]+");
    std::string golden;
    for (const std::string& line :
         history_lines(kMs + "models/real/goldens/real_gain_op.history.jsonl.gz"))
        golden += std::regex_replace(line, counter, "", std::regex_constants::format_first_only);
    EXPECT_EQ(read_file(events), golden);
}
#endif
