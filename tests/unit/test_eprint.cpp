// eprint (event/eprint.hpp; phase 6 plan D10): EVTprint and print_data of
// xspice/evt/evtprint.c, checked against the ngspice 47 `eprint` goldens of
// tests/circuits/mixed_signal/analyses/eprint (task 6.4).
//
// Each golden case is rebuilt by hand: the node histories come from the same
// case's `history` record (the trace patch writes the job's node lists, the
// lists eprint walks) and the statistics from the golden text, so the test
// checks the layout and the step merge, byte for byte, independent of the
// analysis drivers. The `.dc` case has non-monotonic steps (a nested sweep
// restarts its inner labels), the transient case has many merged rows.
#include <gtest/gtest.h>

#include "event/eprint.hpp"
#include "event/event_result.hpp"
#include "framework/evt_trace.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace {

const std::string kGoldens =
    std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/analyses/eprint/goldens/";

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// compare_digital_reference.eprint_span: from "\n**** Results Data ****\n"
// through the "\n\n" after the last statistics line; "" when absent.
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

int stat_after(const std::string& span, const std::string& label) {
    const std::size_t at = span.find(label);
    EXPECT_NE(at, std::string::npos) << label;
    return at == std::string::npos ? -1 : std::stoi(span.substr(at + label.size()));
}

EventStatistics statistics_of(const std::string& span) {
    EventStatistics st;
    st.op_alternations = stat_after(span, "Operating point analog/event alternations:");
    st.op_load_calls = stat_after(span, "Operating point load calls:");
    st.op_event_passes = stat_after(span, "Operating point event passes:");
    st.tran_load_calls = stat_after(span, "Transient analysis load calls:");
    st.tran_time_backups = stat_after(span, "Transient analysis timestep backups:");
    return st;
}

// The EventResult of the last `history` record of a golden history file
// (the job eprint prints: the last analysis of the run).
EventResult result_from_history(const std::string& path) {
    const std::vector<et::Record> records = et::read_trace(path);
    const et::Record* last = nullptr;
    for (const et::Record& r : records)
        if (r.type() == "history") last = &r;
    EventResult result;
    if (!last) {
        ADD_FAILURE() << "no history record in " << path;
        return result;
    }
    result.analysis = (*last)["analysis"].str();
    result.rc = static_cast<int>((*last)["rc"].integer());
    for (const et::Value& node : (*last)["nodes"].array()) {
        EventNodeResult n;
        n.index = static_cast<int>(node["node"].integer());
        n.name = node["name"].str();
        n.type = node["type"].str();
        for (const et::Value& e : node["entries"].array()) {
            EventPoint p;
            p.time = e["step"].real();
            p.op = e["op"].boolean();
            p.text = e["val"].str();
            n.points.push_back(p);
        }
        result.nodes.push_back(std::move(n));
    }
    return result;
}

// One golden case: the eprint text of the case's history and statistics
// equals the golden span byte for byte.
void expect_golden(const std::string& id, const std::vector<std::string>& nodes) {
    const std::string golden = eprint_span(read_file(kGoldens + id + ".eprint.stdout"));
    ASSERT_FALSE(golden.empty()) << id;
    EventResult result = result_from_history(kGoldens + id + ".history.jsonl.gz");
    result.statistics = statistics_of(golden);
    const EprintText text = format_eprint(result, nodes, -1);
    EXPECT_EQ(text.rc, 0);
    EXPECT_EQ(text.err, "");
    EXPECT_EQ(text.out, golden) << id;
}

EventResult one_node(const std::string& name, std::vector<std::pair<double, const char*>> pts,
                     bool op_first = false) {
    EventResult r;
    r.analysis = "dc";
    EventNodeResult n;
    n.name = name;
    n.type = "d";
    for (std::size_t i = 0; i < pts.size(); ++i) {
        EventPoint p;
        p.time = pts[i].first;
        p.op = op_first && i == 0;
        p.text = pts[i].second;
        n.points.push_back(p);
    }
    r.nodes.push_back(n);
    return r;
}

}  // namespace

// ---------------------------------------------------------------- goldens

TEST(Eprint, OperatingPointGolden) {
    // `.op` (EVTop_save with op = TRUE): one DCOP row (evtprint.c:384-385).
    expect_golden("eprint_op_phase3", {"q", "qb"});
}

TEST(Eprint, DcSweepGoldenNonMonotonicSteps) {
    // Nested sweep: the inner labels restart (0, 2, 0, 1); one node prints
    // every entry as its own row (evtprint.c:221-245).
    expect_golden("eprint_dc_nested_single", {"d"});
}

TEST(Eprint, DcSweepGoldenTwoNodesInArgumentOrder) {
    expect_golden("eprint_dc_threshold_reverse", {"db", "d"});
}

TEST(Eprint, DcSweepGoldenAfterFailedAnalysis) {
    // The partial history of a sweep stopped by maxopalter.
    expect_golden("eprint_dc_maxopalter_failed", {"db"});
}

TEST(Eprint, AcAndNoiseGoldens) {
    expect_golden("eprint_ac_loop", {"db", "d"});
    expect_golden("eprint_noise_dac", {"dd"});
}

TEST(Eprint, TransientGolden) {
    // The transient result is built by hand from the golden's rows: the
    // trace's `history` record of a batch (-r) run holds only the entries
    // kept at the end of the run, while eprint prints the whole list.
    const std::string id = "eprint_tran_phase3";
    const std::string golden = eprint_span(read_file(kGoldens + id + ".eprint.stdout"));
    ASSERT_FALSE(golden.empty());
    EventResult r;
    r.analysis = "tran";
    EventNodeResult din;
    din.name = "din";
    din.type = "d";
    std::istringstream rows(golden.substr(golden.find("din\n\n\n") + 6));
    for (std::string line; std::getline(rows, line) && !line.empty();) {
        EventPoint p;
        p.time = std::stod(line.substr(0, line.find(' ')));
        p.text = line.substr(line.rfind(' ') + 1);
        din.points.push_back(p);
    }
    ASSERT_GT(din.points.size(), 5u);
    r.nodes.push_back(din);
    r.statistics = statistics_of(golden);
    const EprintText text = format_eprint(r, {"din"}, -1);
    EXPECT_EQ(text.out, golden);
}

TEST(Eprint, NinetyThreeArgumentsAccepted) {
    std::vector<std::string> nodes(93, "d");
    expect_golden("eprint_93_args", nodes);
}

// ----------------------------------------------------------------- errors

TEST(Eprint, NinetyFourArgumentsRefused) {
    // evtprint.c:146-149, to cp_err; nothing on stdout.
    const std::string golden_err = read_file(kGoldens + "eprint_94_args.eprint.stderr");
    EventResult r = one_node("d", {{0.0, "0s"}});
    const EprintText text = format_eprint(r, std::vector<std::string>(94, "d"), -1);
    EXPECT_EQ(text.rc, 1);
    EXPECT_EQ(text.out, "");
    EXPECT_EQ(text.err, "ERROR - eprint currently limited to 93 arguments\n");
    EXPECT_NE(golden_err.find(text.err), std::string::npos);
    EXPECT_EQ(eprint_span(read_file(kGoldens + "eprint_94_args.eprint.stdout")), "");
}

TEST(Eprint, NonEventNodeRefused) {
    // evtprint.c:163-167: the first argument that is not an event node stops
    // the command before anything is printed, even after a valid one.
    EventResult r = one_node("d", {{0.0, "0s"}});
    for (const char* id : {"eprint_nonevent_node", "eprint_mixed_nonevent"}) {
        const std::vector<std::string> nodes =
            std::string(id) == "eprint_nonevent_node" ? std::vector<std::string>{"x"}
                                                      : std::vector<std::string>{"d", "x"};
        const EprintText text = format_eprint(r, nodes, -1);
        EXPECT_EQ(text.rc, 1);
        EXPECT_EQ(text.out, "");
        EXPECT_EQ(text.err, "ERROR - Node x is not an event node.\n");
        EXPECT_EQ(read_file(kGoldens + id + std::string(".eprint.stderr")), text.err) << id;
    }
    const EprintText unknown = format_eprint(r, {"nosuchnode"}, -1);
    EXPECT_EQ(unknown.err, read_file(kGoldens + "eprint_unknown_node.eprint.stderr"));
    // Names are compared exactly (strcmp, evtprint.c:338).
    EXPECT_EQ(format_eprint(r, {"D"}, -1).err, "ERROR - Node D is not an event node.\n");
    // An analog-only circuit has no event node at all.
    EXPECT_EQ(format_eprint(EventResult{}, {"d"}, -1).err,
              "ERROR - Node d is not an event node.\n");
}

TEST(Eprint, UsageAndNoData) {
    EventResult r = one_node("d", {{0.0, "0s"}});
    const EprintText usage = format_eprint(r, {}, -1);
    EXPECT_EQ(usage.out, "Usage: eprint <node1> <node2> ...\n");  // printf, evtprint.c:142
    EXPECT_EQ(usage.err, "");
    EXPECT_EQ(usage.rc, 1);
    const EprintText none = format_eprint(r, {"d"}, -1, /*has_data=*/false);
    EXPECT_EQ(none.err, "ERROR - No node data: simulation not yet run?\n");
    EXPECT_EQ(none.out, "");
    // The node check comes first (evtprint.c:163-175).
    EXPECT_EQ(format_eprint(r, {"x"}, -1, false).err, "ERROR - Node x is not an event node.\n");
}

// ------------------------------------------------------------ the format

TEST(Eprint, StepMergeAndPrecision) {
    // Two nodes with different steps: each row is the minimum next step; a
    // node keeps its last value on rows where it has no entry
    // (evtprint.c:221-245). numdgt sets the precision (evtprint.c:379-388).
    EventResult r = one_node("a", {{0.0, "0s"}, {2e-9, "1s"}, {5e-9, "0s"}});
    EventNodeResult b;
    b.name = "b";
    b.type = "d";
    for (auto [t, v] : std::vector<std::pair<double, const char*>>{{0.0, "Uz"}, {3e-9, "1r"}}) {
        EventPoint p;
        p.time = t;
        p.text = v;
        b.points.push_back(p);
    }
    r.nodes.push_back(b);
    r.statistics = {1, 2, 3, 4, 5};
    const std::string body =
        "\n**** Results Data ****\n\nTime or Step\nb\na\n\n\n"
        "%s    Uz    0s\n%s    Uz    1s\n%s    1r    1s\n%s    1r    0s\n\n\n"
        "\n**** Messages ****\n\n"
        "\n**** Statistics ****\n\n"
        "Operating point analog/event alternations:  1\n"
        "Operating point load calls:                 2\n"
        "Operating point event passes:               3\n"
        "Transient analysis load calls:              4\n"
        "Transient analysis timestep backups:        5\n\n\n";
    auto expected = [&](const char* fmt, int preci) {
        char s[4][64];
        const double steps[4] = {0.0, 2e-9, 3e-9, 5e-9};
        for (int i = 0; i < 4; ++i) std::snprintf(s[i], sizeof s[i], fmt, preci, steps[i]);
        std::vector<char> buf(body.size() + 256);
        std::snprintf(buf.data(), buf.size(), body.c_str(), s[0], s[1], s[2], s[3]);
        return std::string(buf.data());
    };
    EXPECT_EQ(format_eprint(r, {"b", "a"}, -1).out, expected("%.*e", 9));
    EXPECT_EQ(format_eprint(r, {"b", "a"}, 0).out, expected("%.*e", 9));
    EXPECT_EQ(format_eprint(r, {"b", "a"}, 4).out, expected("%.*e", 4));
    EXPECT_EQ(eprint_precision(-1), 9);
    EXPECT_EQ(eprint_precision(3), 3);
}

TEST(Eprint, DcopRowWhenAnyFirstEntryIsOperatingPoint) {
    // dcop is set by any argument whose first entry has op = TRUE; the
    // first row then prints DCOP regardless of the other steps
    // (evtprint.c:198-203, 384-385).
    EventResult r = one_node("a", {{0.0, "1s"}, {1e-9, "0s"}}, /*op_first=*/true);
    const std::string out = format_eprint(r, {"a"}, -1).out;
    EXPECT_NE(out.find("\n\nDCOP                1s\n1.000000000e-09    0s\n\n\n"), std::string::npos)
        << out;
}

TEST(Eprint, RealAndIntValuesPrintTheirTypeText) {
    // print_val "all" of the real (%15.6e) and int (%8d) types
    // (icm/xtraevt/real/udnfunc.c:166, int/udnfunc.c:165): the EventPoint text.
    EventResult r;
    EventNodeResult n;
    n.name = "r";
    n.type = "real";
    EventPoint p;
    p.text = "   1.500000e+00";
    n.points.push_back(p);
    r.nodes.push_back(n);
    const std::string out = format_eprint(r, {"r"}, -1).out;
    EXPECT_NE(out.find("\n0.000000000e+00       1.500000e+00\n"), std::string::npos) << out;
}

TEST(Eprint, MessagesGroupedByPort) {
    // evtprint.c:251-281: per port with messages, its description, then one
    // line per message: "DCOP            " or "%-16.9e", the text.
    EventResult r = one_node("d", {{0.0, "0s"}});
    EventMessage m1;
    m1.port_index = 1;
    m1.node = "d";
    m1.instance = "a1";
    m1.connection = "out";
    m1.port = 0;
    m1.op = true;
    m1.text = "first";
    EventMessage m2 = m1;
    m2.op = false;
    m2.step = 2.5e-9;
    m2.text = "second";
    EventMessage m3 = m1;
    m3.port_index = 3;
    m3.instance = "a2";
    m3.connection = "y";
    m3.port = 2;
    m3.text = "third";
    r.messages = {m1, m2, m3};
    const std::string out = format_eprint(r, {"d"}, -1).out;
    EXPECT_NE(out.find("\n**** Messages ****\n\n"
                       "Node: d   Inst: a1   Conn: out   Port: 0\n\n"
                       "DCOP            first\n"
                       "2.500000000e-09 second\n\n\n"
                       "Node: d   Inst: a2   Conn: y   Port: 2\n\n"
                       "DCOP            third\n\n\n"
                       "\n**** Statistics ****\n\n"),
              std::string::npos)
        << out;
}
