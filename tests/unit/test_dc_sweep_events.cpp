// The XSPICE event DC sweep driver (solve_dc_sweep_events, plan decisions D1,
// D2, D4, D7) against the ngspice 47 event-trace goldens of the `.dc`
// fixtures (tests/circuits/mixed_signal/analyses/{dc,defects}, task 6.4 and
// 6.3).
//
// Each deck runs through the real path (Simulator::load with -D
// ngbehavior=psa, Simulator::run, solve_dc_sweep's dispatch) with an
// EventTraceWriter attached; the records of the `dc` analysis are compared
// with the golden's.
//
// The oracle is the warm golden (plan D3): the cold ngspice 47 run calls
// only the first hybrid from the third point on (evtcall_hybrids.c:79-83, a
// reference defect); neospice calls every hybrid outside transient, as the
// warm run (a `tran 1n 2n` first in the same process) does. The warm run
// starts its sweep with the g_mif_info.breakpoint.current the transient
// left, so the `bp_current` field of its `hybrids` records is not compared;
// `called` and `num_hybrids` are.
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/dc.hpp"
#include "core/sim_status.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/trace_writer.hpp"
#include "framework/evt_trace.hpp"
#include "framework/trace_text.hpp"
#include "output/raw_writer.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <ostream>
#include <string>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
namespace et = neospice::test::evt_trace;
using neospice::DCSweepResult;
using neospice::Simulator;

namespace {

const std::string kMs = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/analyses/";

fs::path scratch(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / "neospice_test_dc_sweep_events";
    fs::create_directories(dir);
    return dir / name;
}

struct DeckRun {
    DCSweepResult sweep;
    bool failed = false;
    std::string error;
    std::vector<std::string> warnings;
};

// Loads `deck` with -D ngbehavior=psa and runs its `.dc`; the trace goes to
// `trace_path` when it is not empty. With `no_throw` a failed sweep returns
// its partial result.
DeckRun run_deck(const std::string& deck, const std::string& trace_path = {},
                 bool no_throw = false) {
    DeckRun out;
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(deck);
    ckt.options.no_throw = no_throw;
    std::unique_ptr<neospice::event::EventTraceWriter> writer;
    if (!trace_path.empty()) {
        writer = std::make_unique<neospice::event::EventTraceWriter>(trace_path);
        EXPECT_TRUE(writer->ok());
        ckt.event_kernel()->set_trace_sink(writer.get());
    }
    try {
        auto result = sim.run(ckt);
        if (auto* sw = std::get_if<DCSweepResult>(&result.analysis)) out.sweep = *sw;
    } catch (const neospice::SimulationError& e) {
        out.failed = true;
        out.error = e.what();
        out.warnings = e.status().warnings;
    }
    if (writer) {
        ckt.event_kernel()->set_trace_sink(nullptr);
        EXPECT_TRUE(writer->close());
    }
    return out;
}

// A record as compact JSON without "n" and "noncon" (CKTnoncon sums every
// analog device), and without the warm run's leftover breakpoint in
// `hybrids` (see the file comment).
std::string record_text(const et::Record& r) {
    std::string s = "{";
    bool first = true;
    for (const auto& [k, v] : r.v.members()) {
        if (k == "n" || k == "noncon") continue;
        if (r.type() == "hybrids" && k == "bp_current") continue;
        if (!first) s += ",";
        first = false;
        s += "\"" + k + "\":" + v.dump();
    }
    return s + "}";
}

// The records of the first `dc` analysis: from its `analysis` record up to
// and including its `history` record.
std::vector<et::Record> dc_section(const std::vector<et::Record>& recs) {
    std::vector<et::Record> out;
    bool in = false;
    for (const et::Record& r : recs) {
        if (r.type() == "analysis") {
            if (in) break;
            in = r["name"].str() == "dc";
        }
        if (!in) continue;
        out.push_back(r);
        if (r.type() == "history") break;
    }
    return out;
}

std::vector<std::string> texts(const std::vector<et::Record>& recs, bool driver_only) {
    std::vector<std::string> out;
    for (const et::Record& r : recs) {
        const std::string& t = r.type();
        if (driver_only && t != "dc_point" && t != "dc_niiter" && t != "dc_evtop" &&
            t != "op_begin" && t != "op_alter" && t != "hybrids")
            continue;
        out.push_back(record_text(r));
    }
    return out;
}

// Empty when the sequences match; otherwise the first difference.
std::string first_difference(const std::vector<std::string>& g,
                             const std::vector<std::string>& n) {
    for (std::size_t i = 0; i < g.size() && i < n.size(); ++i)
        if (!neospice::testing::trace_text_matches(g[i], n[i]))
            return "record " + std::to_string(i) + ":\n  golden " + g[i] + "\n  neo    " + n[i];
    if (g.size() != n.size())
        return "record counts differ: golden " + std::to_string(g.size()) + ", neo " +
               std::to_string(n.size());
    return {};
}

std::string entry_text(const et::Value& e) {
    return e["step"].str() + "/" + (e["op"].boolean() ? "op" : "-") + "/" + e["val"].dump();
}

std::string hex(double d) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%a", d);
    return buf;
}

const et::Record* history_of(const std::vector<et::Record>& section) {
    for (const et::Record& r : section)
        if (r.type() == "history") return &r;
    return nullptr;
}

struct TraceCase {
    const char* set;   // directory under analyses/
    const char* id;
};
void PrintTo(const TraceCase& c, std::ostream* os) { *os << c.set << "/" << c.id; }

std::string deck_path(const TraceCase& c) { return kMs + c.set + "/" + c.id + ".cir"; }
std::string warm_trace(const TraceCase& c) {
    return kMs + c.set + "/goldens/" + c.id + ".warm.trace.jsonl.gz";
}

}  // namespace

// ------------------------------------------------- the per-point sequence
//
// dc_vsweep: the first point (EVTop with first_call) and a point whose
// hybrid call changes an output (EVTop with first_call false, point 5).
// dc_nested: inner restarts (first_time at points 0, 5 and 10).
// dc_newton_recover: an NIiter failure (rc 103) recovered by EVTop.
class DcSweepEventsTrace : public ::testing::TestWithParam<TraceCase> {};

TEST_P(DcSweepEventsTrace, DriverRecordsMatchTheWarmGolden) {
    const TraceCase c = GetParam();
    const fs::path trace = scratch(std::string(c.id) + ".trace.jsonl");
    const DeckRun run = run_deck(deck_path(c), trace.string());
    ASSERT_FALSE(run.failed) << run.error;
    const auto golden = dc_section(et::read_trace(warm_trace(c)));
    const auto neo = dc_section(et::read_trace(trace.string()));
    ASSERT_FALSE(golden.empty());
    ASSERT_FALSE(neo.empty());
    // dc_point, dc_niiter, dc_evtop and the EVTop records around them.
    EXPECT_EQ(first_difference(texts(golden, true), texts(neo, true)), "");
}

TEST_P(DcSweepEventsTrace, EveryRecordMatchesTheWarmGolden) {
    const TraceCase c = GetParam();
    const fs::path trace = scratch(std::string(c.id) + ".full.trace.jsonl");
    const DeckRun run = run_deck(deck_path(c), trace.string());
    ASSERT_FALSE(run.failed) << run.error;
    const auto golden = dc_section(et::read_trace(warm_trace(c)));
    const auto neo = dc_section(et::read_trace(trace.string()));
    EXPECT_EQ(first_difference(texts(golden, false), texts(neo, false)), "");
}

INSTANTIATE_TEST_SUITE_P(Goldens, DcSweepEventsTrace,
                         ::testing::Values(TraceCase{"dc", "dc_vsweep"},
                                           TraceCase{"dc", "dc_nested"},
                                           TraceCase{"dc", "dc_newton_recover"}),
                         [](const auto& info) { return std::string(info.param.id); });

// ------------------------------------------------------ event results (D7)

// The history of DCSweepResult::events equals the golden's history record
// (values, op flags, order and steps, bit for bit), and every entry carries
// the sweep point whose EVTop_save appended it.
TEST(DcSweepEvents, NestedSweepHistoryAndSweepPoints) {
    const TraceCase c{"dc", "dc_nested"};
    const DeckRun run = run_deck(deck_path(c));
    ASSERT_FALSE(run.failed) << run.error;
    ASSERT_TRUE(run.sweep.events.has_value());
    const neospice::event::EventResult& ev = *run.sweep.events;
    EXPECT_EQ(ev.analysis, "dc");
    EXPECT_EQ(ev.rc, 0);
    const auto golden = dc_section(et::read_trace(warm_trace(c)));
    const et::Record* h = history_of(golden);
    ASSERT_NE(h, nullptr);
    const auto& gnodes = (*h)["nodes"].array();
    ASSERT_EQ(ev.nodes.size(), gnodes.size());
    ASSERT_EQ(run.sweep.sweep_values.size(), 15u);
    for (std::size_t k = 0; k < gnodes.size(); ++k) {
        const auto& gentries = gnodes[k]["entries"].array();
        const auto& points = ev.nodes[k].points;
        ASSERT_EQ(points.size(), gentries.size()) << ev.nodes[k].name;
        int last_point = -1;
        for (std::size_t j = 0; j < points.size(); ++j) {
            EXPECT_EQ(hex(points[j].time), hex(gentries[j]["step"].real()));
            EXPECT_EQ(points[j].op, gentries[j]["op"].boolean());
            EXPECT_EQ("\"" + points[j].text + "\"", gentries[j]["val"].dump());
            // The step label is the inner sweep value of the point.
            ASSERT_GE(points[j].sweep_point, 0);
            ASSERT_LT(points[j].sweep_point, 15);
            EXPECT_EQ(points[j].time, run.sweep.sweep_values[points[j].sweep_point]);
            EXPECT_GT(points[j].sweep_point, last_point);
            last_point = points[j].sweep_point;
        }
    }
}

// Plan D3: the deck whose cold ngspice 47 run freezes d2 (hybrid truncation)
// gives the warm run's history: both bridges switch at 0.5 V.
TEST(DcSweepEvents, TruncationDeckHistoryEqualsTheWarmGolden) {
    const TraceCase c{"defects", "hybrid_trunc_pos"};
    const DeckRun run = run_deck(deck_path(c));
    ASSERT_FALSE(run.failed) << run.error;
    ASSERT_TRUE(run.sweep.events.has_value());
    const auto golden = dc_section(et::read_trace(warm_trace(c)));
    const et::Record* h = history_of(golden);
    ASSERT_NE(h, nullptr);
    const auto& gnodes = (*h)["nodes"].array();
    const auto& nodes = run.sweep.events->nodes;
    ASSERT_EQ(nodes.size(), gnodes.size());
    for (std::size_t k = 0; k < gnodes.size(); ++k) {
        std::vector<std::string> g, n;
        for (const auto& e : gnodes[k]["entries"].array()) g.push_back(entry_text(e));
        for (const auto& p : nodes[k].points)
            n.push_back(hex(p.time) + "/" + (p.op ? "op" : "-") + "/\"" + p.text + "\"");
        EXPECT_EQ(n, g) << nodes[k].name;
    }
    // d2 switches as d1 does (the cold run leaves it at 0s).
    ASSERT_EQ(nodes[1].points.size(), 2u);
    EXPECT_EQ(nodes[1].points[1].text, "1s");
    EXPECT_EQ(nodes[1].points[1].time, 0.5);
}

// Plan D4: in a resistance sweep every event entry is labelled with the
// swept resistance (RESresist of the instance), where ngspice 47 reads the
// model's tce (0 here). Values and order are the golden's.
TEST(DcSweepEvents, ResistanceSweepLabelsAreTheResistance) {
    const TraceCase c{"dc", "dc_rsweep"};
    const DeckRun run = run_deck(deck_path(c));
    ASSERT_FALSE(run.failed) << run.error;
    ASSERT_TRUE(run.sweep.events.has_value());
    ASSERT_EQ(run.sweep.sweep_values, (std::vector<double>{500, 1000, 1500, 2000}));
    const auto golden = dc_section(et::read_trace(warm_trace(c)));
    const et::Record* h = history_of(golden);
    ASSERT_NE(h, nullptr);
    const auto& gnodes = (*h)["nodes"].array();
    const auto& nodes = run.sweep.events->nodes;
    ASSERT_EQ(nodes.size(), gnodes.size());
    for (std::size_t k = 0; k < gnodes.size(); ++k) {
        const auto& gentries = gnodes[k]["entries"].array();
        ASSERT_EQ(nodes[k].points.size(), gentries.size());
        for (std::size_t j = 0; j < gentries.size(); ++j) {
            const auto& p = nodes[k].points[j];
            EXPECT_EQ("\"" + p.text + "\"", gentries[j]["val"].dump());
            EXPECT_EQ(gentries[j]["step"].real(), 0.0);  // the model's tce
            ASSERT_GE(p.sweep_point, 0);
            EXPECT_EQ(p.time, run.sweep.sweep_values[p.sweep_point]);
            EXPECT_GE(p.time, 500.0);
        }
    }
    // The divider crosses 1.1 V between 1000 and 1500 ohm.
    EXPECT_EQ(nodes[0].points.back().time, 1500.0);
}

// A temperature sweep labels entries with CKTtemp - CONSTCtoK
// (dctrcurv.c:331-333).
TEST(DcSweepEvents, TemperatureSweepLabelsAreCelsius) {
    const TraceCase c{"dc", "dc_tempsweep"};
    const DeckRun run = run_deck(deck_path(c));
    ASSERT_FALSE(run.failed) << run.error;
    ASSERT_TRUE(run.sweep.events.has_value());
    const auto golden = dc_section(et::read_trace(warm_trace(c)));
    const et::Record* h = history_of(golden);
    ASSERT_NE(h, nullptr);
    const auto& gnodes = (*h)["nodes"].array();
    const auto& nodes = run.sweep.events->nodes;
    ASSERT_EQ(nodes.size(), gnodes.size());
    for (std::size_t k = 0; k < gnodes.size(); ++k) {
        std::vector<std::string> g, n;
        for (const auto& e : gnodes[k]["entries"].array()) g.push_back(entry_text(e));
        for (const auto& p : nodes[k].points)
            n.push_back(hex(p.time) + "/" + (p.op ? "op" : "-") + "/\"" + p.text + "\"");
        EXPECT_EQ(n, g) << nodes[k].name;
    }
}

// Plan D2 items 6 and 8: the alternation count accumulates over the sweep
// and maxopalter ends it at the second inner restart with E_ITERLIM; the
// analysis fails with ngspice's message, and with no_throw the partial
// result holds the completed points and the history up to the failure.
TEST(DcSweepEvents, CumulativeMaxopalterFailsTheSweep) {
    const TraceCase c{"dc", "dc_maxopalter"};
    const DeckRun failed = run_deck(deck_path(c));
    ASSERT_TRUE(failed.failed);
    EXPECT_NE(failed.error.find("iteration limit reached"), std::string::npos) << failed.error;
    bool warned = false;
    for (const std::string& w : failed.warnings)
        if (w.find("Too many analog/event-driven solution alternations") != std::string::npos)
            warned = true;
    EXPECT_TRUE(warned);

    const DeckRun partial = run_deck(deck_path(c), {}, true);
    ASSERT_FALSE(partial.failed) << partial.error;
    EXPECT_FALSE(partial.sweep.status.converged);
    EXPECT_EQ(partial.sweep.sweep_values.size(), 10u);
    ASSERT_TRUE(partial.sweep.events.has_value());
    EXPECT_EQ(partial.sweep.events->rc, 103);
    const auto golden = dc_section(
        et::read_trace(kMs + "dc/goldens/dc_maxopalter.trace.jsonl.gz"));
    const et::Record* h = history_of(golden);
    ASSERT_NE(h, nullptr);
    EXPECT_EQ((*h)["rc"].integer(), 103);
    const auto& gnodes = (*h)["nodes"].array();
    const auto& nodes = partial.sweep.events->nodes;
    ASSERT_EQ(nodes.size(), gnodes.size());
    for (std::size_t k = 0; k < gnodes.size(); ++k) {
        std::vector<std::string> g, n;
        for (const auto& e : gnodes[k]["entries"].array()) g.push_back(entry_text(e));
        for (const auto& p : nodes[k].points)
            n.push_back(hex(p.time) + "/" + (p.op ? "op" : "-") + "/\"" + p.text + "\"");
        EXPECT_EQ(n, g) << nodes[k].name;
    }
}

// An analog-only sweep takes the analog driver: no event result.
TEST(DcSweepEvents, AnalogOnlySweepHasNoEventResult) {
    Simulator sim;
    auto ckt = sim.parse("divider\nv1 in 0 1\nr1 in out 1k\nr2 out 0 1k\n.dc v1 0 1 0.5\n.end\n");
    auto result = sim.run(ckt);
    auto* sw = std::get_if<DCSweepResult>(&result.analysis);
    ASSERT_NE(sw, nullptr);
    EXPECT_FALSE(sw->events.has_value());
    EXPECT_FALSE(sw->ngspice_columns);
    ASSERT_EQ(sw->sweep_values.size(), 3u);
    EXPECT_DOUBLE_EQ(sw->voltage("out")[2], 0.5);
}

// ------------------------------------------------------------- raw output

namespace {

// The "Variables:" lines of the first plot of a raw file (index, label and
// type, tab separated), as written.
std::vector<std::string> raw_variables(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<std::string> out;
    std::string line;
    bool in_vars = false;
    while (std::getline(in, line)) {
        if (line.rfind("Binary:", 0) == 0 || line.rfind("Values:", 0) == 0) break;
        if (in_vars) out.push_back(line);
        if (line.rfind("Variables:", 0) == 0) in_vars = true;
    }
    return out;
}

}  // namespace

// The scale of an event circuit's DC sweep plot is ngspice 47's scale vector
// (dctrcurv.c:183-192) labelled as outitf.c labels it (guess_type,
// :954-1041): v(v-sweep) voltage, i(i-sweep) current, temp-sweep and
// res-sweep with their own type names. Every variable line equals the
// golden raw's: this also checks the column list (ngspice_vectors).
class DcSweepEventsRaw : public ::testing::TestWithParam<TraceCase> {};

TEST_P(DcSweepEventsRaw, VariablesEqualTheGoldenRaw) {
    const TraceCase c = GetParam();
    const DeckRun run = run_deck(deck_path(c));
    ASSERT_FALSE(run.failed) << run.error;
    const fs::path raw = scratch(std::string(c.id) + ".raw");
    neospice::write_raw(raw.string(), run.sweep, "t");
    const auto golden = raw_variables(kMs + c.set + "/goldens/" + c.id + ".raw");
    ASSERT_FALSE(golden.empty());
    EXPECT_EQ(raw_variables(raw.string()), golden);
}

// dc_newton_recover has two voltage-mode B sources: their current equations
// (ASRCsetup, before the hybrid's branch) are vectors i(b2), i(b1) of the
// plot, between the node voltages and i(a3).
INSTANTIATE_TEST_SUITE_P(Goldens, DcSweepEventsRaw,
                         ::testing::Values(TraceCase{"dc", "dc_vsweep"},
                                           TraceCase{"dc", "dc_isweep"},
                                           TraceCase{"dc", "dc_tempsweep"},
                                           TraceCase{"dc", "dc_rsweep"},
                                           TraceCase{"dc", "dc_newton_recover"}),
                         [](const auto& info) { return std::string(info.param.id); });

// The operating point of an event circuit with voltage-mode B sources lists
// their branch currents too (ngspice_vectors), in ngspice 47's order
// (checked against the reference CLI on this deck as an .op).
TEST(DcSweepEvents, OperatingPointColumnsIncludeBehavioralSourceBranches) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.parse(
        "b-source branches\n"
        "iin 0 a dc 0\n"
        "ra a ma 1k\n"
        "b1 ma 0 v=tanh(100*v(b))\n"
        "rb b mb 1k\n"
        "b2 mb 0 v=-tanh(100*v(a))\n"
        "rl a 0 100k\n"
        "rl2 b 0 100k\n"
        "a1 [a] [d] adc1\n"
        ".model adc1 adc_bridge (in_low=0.5 in_high=0.5)\n"
        "a2 d db inv1\n"
        ".model inv1 d_inverter (rise_delay=1n fall_delay=1n)\n"
        "a3 [db] [y] dac1\n"
        ".model dac1 dac_bridge (out_low=0 out_high=1)\n"
        "ry y 0 1k\n"
        ".op\n.end\n");
    auto result = sim.run(ckt);
    auto* dc = std::get_if<neospice::DCResult>(&result.analysis);
    ASSERT_NE(dc, nullptr);
    std::vector<std::string> names;
    for (const auto& col : dc->columns) names.push_back(col.name);
    EXPECT_EQ(names, (std::vector<std::string>{"a", "ma", "b", "mb", "y", "b2#branch",
                                               "b1#branch", "a3#branch_1_0"}));
}

// An analog-only sweep keeps the analog writer's scale label (the source
// name): its raw file does not change.
TEST(DcSweepEvents, AnalogOnlySweepKeepsItsScaleLabel) {
    Simulator sim;
    auto ckt = sim.parse("divider\nv1 in 0 1\nr1 in out 1k\nr2 out 0 1k\n.dc v1 0 1 0.5\n.end\n");
    auto result = sim.run(ckt);
    auto* sw = std::get_if<DCSweepResult>(&result.analysis);
    ASSERT_NE(sw, nullptr);
    const fs::path raw = scratch("analog_only.raw");
    neospice::write_raw(raw.string(), *sw, "t");
    const auto vars = raw_variables(raw.string());
    ASSERT_FALSE(vars.empty());
    EXPECT_EQ(vars[0], "\t0\tv1\tsweep");
}
