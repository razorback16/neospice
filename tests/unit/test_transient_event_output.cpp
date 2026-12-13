// Task 3.8: the output side of event transients. The production event
// transient (3.7) fills TransientResult::columns / ngspice_columns / events;
// these tests fill them by hand, with the variable lists of the ngspice 47
// transient goldens, and check what neospice does with them:
//   - the raw writer writes `time` and then the columns in order with the
//     labels of outitf.c (repeated labels stay separate columns), against the
//     header of tran/goldens/mixed_io_size.raw (two i(adac));
//   - an analog-only transient (ngspice_columns false) keeps the old layout;
//   - transient_events / analysis_events find the transient's EventResult,
//     whether it ran last or before another analysis, and `--events` writes
//     one JSON line per analysis in run order;
//   - `--event-trace` is refused for an analog-only circuit.
// The end-to-end test of an event transient through the CLI needs the
// production event transient (3.7) and is disabled until it exists.
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "event/event_result.hpp"
#include "output/raw_writer.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
namespace fs = std::filesystem;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

struct Raw {
    std::string plotname, flags;
    int nvars = 0, npoints = 0;
    std::vector<std::string> variables;  // "index<TAB>label<TAB>type" lines
    std::vector<double> data;            // row-major, npoints x nvars
};

Raw read_raw(const std::string& path) {
    const std::string text = slurp(path);
    Raw raw;
    std::istringstream in(text);
    std::string line;
    bool vars = false;
    std::size_t consumed = 0;
    while (std::getline(in, line)) {
        consumed += line.size() + 1;
        if (line == "Binary:") break;
        if (vars) raw.variables.push_back(line);
        else if (line.rfind("Plotname: ", 0) == 0) raw.plotname = line.substr(10);
        else if (line.rfind("Flags: ", 0) == 0) raw.flags = line.substr(7);
        else if (line.rfind("No. Variables: ", 0) == 0) raw.nvars = std::atoi(line.c_str() + 15);
        else if (line.rfind("No. Points: ", 0) == 0) raw.npoints = std::atoi(line.c_str() + 12);
        if (line == "Variables:") vars = true;
    }
    raw.data.resize(static_cast<std::size_t>(raw.nvars) * raw.npoints);
    std::memcpy(raw.data.data(), text.data() + consumed, raw.data.size() * sizeof(double));
    return raw;
}

// The header of a golden raw, as read_raw reads a neospice raw.
std::vector<std::string> golden_variables(const std::string& name) {
    return read_raw(std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/tran/goldens/" + name + ".raw")
        .variables;
}

fs::path scratch(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / "neospice_test_tran_event_output";
    fs::create_directories(dir);
    return dir / name;
}

// The vector list of mixed_io_size (tran/goldens/mixed_io_size.raw): five
// nodes, two source branches, a hybrid with one branch and a DAC with two
// outputs (both i(adac)).
TransientResult mixed_io_size_like() {
    TransientResult r;
    r.time = {0.0, 1e-9, 2.5e-9};
    const char* names[] = {"1", "2", "3", "4", "5", "v2#branch", "v1#branch",
                           "asum#branch_1_0", "adac#branch_2_0", "adac#branch_2_1"};
    int k = 0;
    for (const char* n : names) {
        TransientResult::Column c;
        c.name = n;
        c.current = std::strstr(n, "#branch") != nullptr;
        for (std::size_t i = 0; i < r.time.size(); ++i) c.values.push_back(100.0 * k + i);
        r.columns.push_back(std::move(c));
        ++k;
    }
    r.ngspice_columns = true;
    return r;
}

event::EventResult make_events(const std::string& analysis) {
    event::EventResult e;
    e.analysis = analysis;
    event::EventNodeResult n;
    n.name = "a";
    n.type = "d";
    event::EventPoint p;
    p.time = 1e-6;
    p.text = "1s";
    n.points.push_back(p);
    e.nodes.push_back(n);
    return e;
}

}  // namespace

TEST(TransientEventOutput, RawKeepsRepeatedLabelsInOrder) {
    TransientResult r = mixed_io_size_like();
    const fs::path path = scratch("columns.raw");
    write_raw(path.string(), r, "t");
    Raw raw = read_raw(path.string());

    EXPECT_EQ(raw.plotname, "Transient Analysis");
    EXPECT_EQ(raw.flags, "real");
    EXPECT_EQ(raw.nvars, 11);
    EXPECT_EQ(raw.npoints, 3);
    // Variable list identical to the golden's: indices, labels, types.
    EXPECT_EQ(raw.variables, golden_variables("mixed_io_size"));
    int adac = 0;
    for (const std::string& v : raw.variables)
        if (v.find("\ti(adac)\t") != std::string::npos) ++adac;
    EXPECT_EQ(adac, 2);

    // Time first, then every column in order, row by row.
    ASSERT_EQ(raw.data.size(), 33u);
    for (int pt = 0; pt < 3; ++pt) {
        EXPECT_EQ(raw.data[pt * 11], r.time[pt]);
        for (int c = 0; c < 10; ++c)
            EXPECT_EQ(raw.data[pt * 11 + 1 + c], r.columns[c].values[pt]) << pt << "," << c;
    }
    // The two DAC columns keep their own data.
    EXPECT_NE(raw.data[9], raw.data[10]);
}

TEST(TransientEventOutput, RawOfSimulationResultUsesColumns) {
    SimulationResult sim;
    sim.analysis = mixed_io_size_like();
    const fs::path path = scratch("sim.raw");
    write_raw(path.string(), sim, "t");
    EXPECT_EQ(read_raw(path.string()).variables, golden_variables("mixed_io_size"));
}

TEST(TransientEventOutput, RawWithColumnsAndNoPointsHasTheHeader) {
    TransientResult r = mixed_io_size_like();
    r.time.clear();
    for (auto& c : r.columns) c.values.clear();
    const fs::path path = scratch("empty.raw");
    write_raw(path.string(), r, "t");
    Raw raw = read_raw(path.string());
    EXPECT_EQ(raw.npoints, 0);
    EXPECT_EQ(raw.variables, golden_variables("mixed_io_size"));
}

TEST(TransientEventOutput, AnalogOnlyRawKeepsTheMapLayout) {
    TransientResult r;
    r.time = {0.0, 1.0};
    r.voltages["b"] = {1.0, 2.0};
    r.voltages["a"] = {3.0, 4.0};
    r.currents["v1"] = {5.0, 6.0};
    ASSERT_FALSE(r.ngspice_columns);
    const fs::path path = scratch("analog.raw");
    write_raw(path.string(), r, "t");
    Raw raw = read_raw(path.string());
    ASSERT_EQ(raw.nvars, 4);
    EXPECT_EQ(raw.variables[0], "\t0\ttime\ttime");
    EXPECT_EQ(raw.variables[1], "\t1\ta\tvoltage");
    EXPECT_EQ(raw.variables[2], "\t2\tb\tvoltage");
    EXPECT_EQ(raw.variables[3], "\t3\tv1\tcurrent");
    EXPECT_EQ(raw.data, (std::vector<double>{0, 3, 1, 5, 1, 4, 2, 6}));
}

TEST(TransientEventOutput, TransientEventsFindsTheTransient) {
    SimulationResult none;
    none.analysis = TransientResult{};
    EXPECT_EQ(transient_events(none), nullptr);
    EXPECT_TRUE(analysis_events(none).empty());

    TransientResult tr;
    tr.events = make_events("tran");
    SimulationResult last;
    last.analysis = tr;
    ASSERT_NE(transient_events(last), nullptr);
    EXPECT_EQ(transient_events(last)->analysis, "tran");
    EXPECT_EQ(operating_point_events(last), nullptr);

    // The transient ran before another analysis.
    SimulationResult earlier;
    earlier.earlier_analyses.push_back(tr);
    earlier.analysis = DCResult{};
    ASSERT_NE(transient_events(earlier), nullptr);
    EXPECT_EQ(transient_events(earlier)->analysis, "tran");
}

TEST(TransientEventOutput, AnalysisEventsAreInRunOrder) {
    DCResult op;
    op.events = make_events("dcop");
    TransientResult tr;
    tr.events = make_events("tran");
    SimulationResult sim;
    sim.earlier_analyses.push_back(op);
    sim.analysis = tr;
    auto all = analysis_events(sim);
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[0]->analysis, "dcop");
    EXPECT_EQ(all[1]->analysis, "tran");
    EXPECT_EQ(operating_point_events(sim)->analysis, "dcop");
    EXPECT_EQ(transient_events(sim)->analysis, "tran");
}

TEST(TransientEventOutput, EventsJsonRoundTrip) {
    event::EventResult e = make_events("tran");
    e.rc = 0;
    e.nodes[0].points[0].drivers = {"1s", "Uz"};
    e.nodes[0].points.push_back(e.nodes[0].points[0]);
    e.nodes[0].points[1].time = 2.5e-6;
    e.nodes[0].points[1].text = "0s";
    const std::string json = event::event_result_json(e);
    ASSERT_FALSE(json.empty());
    EXPECT_EQ(json.back(), '\n');
    EXPECT_EQ(std::count(json.begin(), json.end(), '\n'), 1);
    EXPECT_NE(json.find("\"analysis\":\"tran\""), std::string::npos);
    EXPECT_NE(json.find("\"val\":\"0s\""), std::string::npos);
    EXPECT_NE(json.find("\"drv\":[\"1s\",\"Uz\"]"), std::string::npos);
    // Steps are hex floats, so they round-trip exactly.
    char buf[64];
    std::snprintf(buf, sizeof buf, "%a", 2.5e-6);
    EXPECT_NE(json.find(std::string("\"step\":\"") + buf + "\""), std::string::npos);
}

#ifdef NEOSPICE_CLI_PATH
namespace {
int run_cli(const std::string& args, std::string& output) {
    const std::string cmd = std::string(NEOSPICE_CLI_PATH) + " " + args + " 2>&1";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return -1;
    char buf[512];
    output.clear();
    while (std::fgets(buf, sizeof buf, pipe)) output += buf;
    return pclose(pipe);
}
}  // namespace

TEST(TransientEventOutput, CliRefusesEventTraceForAnalogCircuit) {
    const fs::path deck = scratch("rc.cir");
    std::ofstream(deck) << "* rc\nv1 in 0 pulse(0 1 0 1n 1n 1u 2u)\nr1 in out 1k\n"
                           "c1 out 0 1n\n.tran 10n 2u\n.end\n";
    const fs::path trace = scratch("rc.trace.jsonl");
    fs::remove(trace);
    std::string out;
    int rc = run_cli(deck.string() + " -o " + scratch("rc.raw").string() +
                         " --event-trace " + trace.string(),
                     out);
    EXPECT_NE(rc, 0);
    EXPECT_NE(out.find("--event-trace"), std::string::npos) << out;
    EXPECT_NE(out.find("analog only"), std::string::npos) << out;
    EXPECT_FALSE(fs::exists(trace));
}

// Needs task 3.7 (the production event transient): the CLI run of
// trace_smoke/xspice_inv_tran must write a raw with the golden's variable list
// and the same Plotname/Flags, an --events file whose "analysis" is "tran", and
// an --event-trace file. The test is disabled until 3.7 merges.
TEST(TransientEventOutput, DISABLED_CliEventTransientEndToEnd) {
    const std::string dir = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/trace_smoke/";
    const fs::path raw = scratch("inv.raw"), events = scratch("inv.events.json"),
                   trace = scratch("inv.trace.jsonl");
    std::string out;
    ASSERT_EQ(run_cli(dir + "xspice_inv_tran.cir -D ngbehavior=psa -o " + raw.string() +
                          " --events " + events.string() + " --event-trace " + trace.string(),
                      out),
              0)
        << out;
    Raw got = read_raw(raw.string());
    Raw want = read_raw(dir + "goldens/xspice_inv_tran.raw");
    EXPECT_EQ(got.plotname, want.plotname);
    EXPECT_EQ(got.flags, want.flags);
    EXPECT_EQ(got.variables, want.variables);
    EXPECT_NE(slurp(events.string()).find("\"analysis\":\"tran\""), std::string::npos);
    EXPECT_GT(fs::file_size(trace), 0u);
}
#endif
