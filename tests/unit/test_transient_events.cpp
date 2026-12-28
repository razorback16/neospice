// The production event transient (core/transient_events.cpp, ngspice 47
// DCtran with its XSPICE blocks) against the ngspice 47 event-trace goldens.
//
// Each deck is loaded and run through Simulator as the CLI does with
// `-D ngbehavior=psa` (the goldens' invocation), with an EventTraceWriter as
// the kernel's trace sink. Compared:
//   - every trace record from the first tran_plan to the end, field by field
//     and exactly (doubles as their "%a" text), except the record counter n
//     and the history record (neospice retains every node's history, the
//     batch golden only the last entry, design D5);
//   - TransientResult::events against tools/event_history.py's
//     reconstruction of the golden trace with save = true (task 3.9), and the
//     last entry of every node against the golden's history record;
//   - the refusal of a hybrid whose EVENT branch reads analog state (D4);
//   - identical results for parallel runs and for repeated runs of one
//     circuit.
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/sim_status.hpp"
#include "core/transient.hpp"
#include "core/types.hpp"
#include "devices/isource.hpp"
#include "devices/vsource.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/trace_writer.hpp"
#include "framework/evt_trace.hpp"
#include "framework/trace_text.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace et = neospice::test::evt_trace;
using neospice::Simulator;
using neospice::TransientResult;

namespace {

const std::string kMs = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/";

fs::path scratch(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / "neospice_test_transient_events";
    fs::create_directories(dir);
    return dir / name;
}

struct DeckRun {
    TransientResult tran;
    bool failed = false;
    std::string error;
};

// Loads `deck` with -D ngbehavior=psa and runs it; the trace goes to
// `trace_path` when it is not empty.
DeckRun run_deck(const std::string& deck, const std::string& trace_path = {}) {
    DeckRun out;
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(deck);
    std::unique_ptr<neospice::event::EventTraceWriter> writer;
    if (!trace_path.empty()) {
        writer = std::make_unique<neospice::event::EventTraceWriter>(trace_path);
        EXPECT_TRUE(writer->ok());
        ckt.event_kernel()->set_trace_sink(writer.get());
    }
    try {
        auto result = sim.run(ckt);
        if (auto* tr = std::get_if<TransientResult>(&result.analysis)) out.tran = *tr;
    } catch (const neospice::SimulationError& e) {
        out.failed = true;
        out.error = e.what();
    }
    if (writer) {
        ckt.event_kernel()->set_trace_sink(nullptr);
        EXPECT_TRUE(writer->close());
    }
    return out;
}

// A record as compact JSON without "n" (and without "noncon" when asked).
std::string record_text(const et::Record& r, bool noncon) {
    std::string s = "{";
    bool first = true;
    for (const auto& [k, v] : r.v.members()) {
        if (k == "n") continue;
        if (!noncon && k == "noncon") continue;
        if (!first) s += ",";
        first = false;
        s += "\"" + k + "\":" + v.dump();
    }
    return s + "}";
}

std::vector<std::string> tran_part(const std::vector<et::Record>& recs, bool noncon) {
    std::vector<std::string> out;
    bool in = false;
    for (const et::Record& r : recs) {
        if (r.type() == "tran_plan") in = true;
        if (!in || r.type() == "history") continue;
        out.push_back(record_text(r, noncon));
    }
    return out;
}

// Empty when every record from the first tran_plan matches; otherwise the
// first difference.
std::string compare_traces(const std::string& golden, const std::string& neo, bool noncon) {
    const std::vector<std::string> g = tran_part(et::read_trace(golden), noncon);
    const std::vector<std::string> n = tran_part(et::read_trace(neo), noncon);
    if (g.empty()) return "golden has no tran_plan";
    for (std::size_t i = 0; i < g.size() && i < n.size(); ++i)
        if (!neospice::testing::trace_text_matches(g[i], n[i]))
            return "record " + std::to_string(i) + " after the first tran_plan:\n  golden " +
                   g[i] + "\n  neo    " + n[i];
    if (g.size() != n.size())
        return "record counts differ: golden " + std::to_string(g.size()) + ", neo " +
               std::to_string(n.size());
    return {};
}

std::string entry_text(const et::Value& e) {
    return e["step"].str() + "/" + (e["op"].boolean() ? "op" : "-") + "/" + e["val"].dump();
}

}  // namespace

// ------------------------------------------------------------ trace goldens

struct TraceCase {
    const char* set;    // directory under mixed_signal/
    const char* deck;   // file name in it
    const char* golden; // golden stem
    bool noncon;        // compare analog_call noncon
    double tstart = 0;  // the deck's TSTART
};

class EventTransientTrace : public ::testing::TestWithParam<TraceCase> {};

TEST_P(EventTransientTrace, RecordsFromFirstTranPlanMatchGolden) {
    const TraceCase& c = GetParam();
    const std::string set = std::string(c.set);
    const std::string deck = kMs + set + "/" + c.deck;
    const std::string gdir = kMs + (set == "tran/examples" ? "tran" : set) + "/goldens/";
    const fs::path trace = scratch(std::string(c.golden) + ".trace.jsonl");
    fs::remove(trace);
    run_deck(deck, trace.string());
    const std::string diff =
        compare_traces(gdir + c.golden + ".trace.jsonl.gz", trace.string(), c.noncon);
    EXPECT_TRUE(diff.empty()) << c.golden << ": " << diff;
    fs::remove(trace);
}

// Every transient deck of trace_smoke and tran/ that neospice runs, every
// field compared. In rejected_steps and timestep_too_small a diode loads
// before the hybrids, so the analog_call records' CKTnoncon includes its
// DIOload increments (dioload.c:713-724; Device::last_load_noncon).
INSTANTIATE_TEST_SUITE_P(
    Goldens, EventTransientTrace,
    ::testing::Values(
        TraceCase{"trace_smoke", "xspice_inv_tran.cir", "xspice_inv_tran", true},
        TraceCase{"trace_smoke", "psa_inv_tran.cir", "psa_inv_tran", true},
        TraceCase{"trace_smoke", "xspice_dff_tran.cir", "xspice_dff_tran", true},
        TraceCase{"trace_smoke", "xspice_noopalter_tran.cir", "xspice_noopalter_tran", true},
        TraceCase{"tran", "async_set_reset.cir", "async_set_reset", true},
        TraceCase{"tran", "bidi_tran.cir", "bidi_tran", true},
        TraceCase{"tran", "contention.cir", "contention", true},
        TraceCase{"tran", "dac_ramp_breaks.cir", "dac_ramp_breaks", true},
        TraceCase{"tran", "feedback_divider.cir", "feedback_divider", true},
        TraceCase{"tran", "ff_ic.cir", "ff_ic", true},
        TraceCase{"tran", "gear_xtrtol.cir", "gear_xtrtol", true},
        TraceCase{"tran", "hysteresis.cir", "hysteresis", true},
        TraceCase{"tran", "inertial_cancel.cir", "inertial_cancel", true},
        TraceCase{"tran", "noopalter_delays.cir", "noopalter_delays", true},
        TraceCase{"tran", "op_then_tran.cir", "op_then_tran", true},
        TraceCase{"tran", "osc_breakpoints.cir", "osc_breakpoints", true},
        TraceCase{"tran", "osc_forced_zero_delay.cir", "osc_forced_zero_delay", true},
        TraceCase{"tran", "ramptime_long.cir", "ramptime_long", true},
        TraceCase{"tran", "ramptime_short.cir", "ramptime_short", true},
        TraceCase{"tran", "rejected_steps.cir", "rejected_steps", true},
        TraceCase{"tran", "simultaneous_edges.cir", "simultaneous_edges", true},
        TraceCase{"tran", "timestep_too_small.cir", "timestep_too_small", true},
        TraceCase{"tran", "tmax_large.cir", "tmax_large", true},
        TraceCase{"tran", "tmax_small.cir", "tmax_small", true},
        TraceCase{"tran", "tstart.cir", "tstart", true},
        TraceCase{"tran", "uic.cir", "uic", true},
        TraceCase{"tran", "zero_delay_param.cir", "zero_delay_param", true},
        TraceCase{"tran/examples", "digital_invert.deck", "digital_invert", true},
        TraceCase{"tran/examples", "digital_models.deck", "digital_models", true}),
    [](const ::testing::TestParamInfo<TraceCase>& info) { return std::string(info.param.golden); });

// ------------------------------------------------------------ event results

namespace {

// tools/event_history.py reconstruct(golden, save=True, init_time) as
// parsed JSON; init_time is the deck's TSTART (CKTinitTime).
bool reconstruct_golden(const std::string& golden, double init_time, et::Value& out) {
    char t[64];
    std::snprintf(t, sizeof t, "%.17g", init_time);
    const std::string cmd =
        "python3 -c \"import sys, json; sys.path.insert(0, sys.argv[1]); "
        "import event_history as eh; "
        "print(json.dumps(eh.reconstruct(eh.read_trace(sys.argv[2]), save=True, "
        "init_time=float(sys.argv[3]))))\" " +
        std::string(NEOSPICE_SOURCE_DIR) + "/tools " + golden + " " + t + " 2>&1";
    std::FILE* p = popen(cmd.c_str(), "r");
    if (!p) return false;
    std::string text;
    char buf[4096];
    std::size_t k;
    while ((k = std::fread(buf, 1, sizeof buf, p)) > 0) text.append(buf, k);
    if (pclose(p) != 0) return false;
    out = et::Value::parse(text);
    return true;
}

}  // namespace

class EventTransientResults : public ::testing::TestWithParam<TraceCase> {};

TEST_P(EventTransientResults, EventsEqualGoldenReconstructionAndHistory) {
    const TraceCase& c = GetParam();
    const std::string gdir = kMs + c.set + "/goldens/";
    const DeckRun run = run_deck(kMs + c.set + "/" + c.deck);
    ASSERT_FALSE(run.failed) << run.error;
    ASSERT_TRUE(run.tran.events.has_value());
    EXPECT_EQ(run.tran.events->analysis, "tran");
    EXPECT_EQ(run.tran.events->rc, 0);
    const et::Value neo = et::Value::parse(neospice::event::event_result_json(*run.tran.events));

    et::Value want;
    if (!reconstruct_golden(gdir + c.golden + ".trace.jsonl.gz", c.tstart, want))
        GTEST_SKIP() << "python3 tools/event_history.py not runnable";
    const auto& wn = want["nodes"].array();
    const auto& nn = neo["nodes"].array();
    ASSERT_EQ(wn.size(), nn.size());
    for (std::size_t i = 0; i < wn.size(); ++i) {
        EXPECT_EQ(wn[i]["name"].str(), nn[i]["name"].str());
        const auto& we = wn[i]["entries"].array();
        const auto& ne = nn[i]["entries"].array();
        ASSERT_EQ(we.size(), ne.size()) << wn[i]["name"].str();
        for (std::size_t j = 0; j < we.size(); ++j)
            EXPECT_EQ(entry_text(we[j]), entry_text(ne[j])) << wn[i]["name"].str() << " " << j;
    }

    // The golden history record (save = false): the last entry of each node.
    const auto hist = et::read_trace(gdir + c.golden + ".history.jsonl.gz");
    const et::Record* h = nullptr;
    for (const et::Record& r : hist)
        if (r.type() == "history" && r["analysis"].str() == "tran") h = &r;
    ASSERT_NE(h, nullptr);
    const auto& hn = (*h)["nodes"].array();
    ASSERT_EQ(hn.size(), nn.size());
    for (std::size_t i = 0; i < hn.size(); ++i) {
        const auto& he = hn[i]["entries"].array();
        const auto& ne = nn[i]["entries"].array();
        ASSERT_FALSE(he.empty());
        ASSERT_FALSE(ne.empty());
        EXPECT_EQ(entry_text(he.back()), entry_text(ne.back())) << hn[i]["name"].str();
    }
}

INSTANTIATE_TEST_SUITE_P(
    Goldens, EventTransientResults,
    ::testing::Values(
        TraceCase{"trace_smoke", "xspice_inv_tran.cir", "xspice_inv_tran", true},
        TraceCase{"trace_smoke", "xspice_dff_tran.cir", "xspice_dff_tran", true},
        TraceCase{"tran", "contention.cir", "contention", true},
        TraceCase{"tran", "feedback_divider.cir", "feedback_divider", true},
        TraceCase{"tran", "inertial_cancel.cir", "inertial_cancel", true},
        TraceCase{"tran", "tstart.cir", "tstart", true, 40e-9},
        TraceCase{"tran", "uic.cir", "uic", true}),
    [](const ::testing::TestParamInfo<TraceCase>& info) { return std::string(info.param.golden); });

// ------------------------------------------------------------ refusal (D4)

namespace {

// A code model that delegates to another but declares that its EVENT branch
// reads analog state.
class ReadsAnalogState final : public neospice::event::EventModel {
public:
    explicit ReadsAnalogState(const neospice::event::EventModel* inner) : inner_(inner) {}
    void call(neospice::event::CallContext& ctx) const override { inner_->call(ctx); }
    bool event_reads_analog_state(const neospice::event::MifInstance&) const override {
        return true;
    }

private:
    const neospice::event::EventModel* inner_;
};

}  // namespace

TEST(EventTransient, RefusesHybridWhoseEventCallReadsAnalogState) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "trace_smoke/xspice_inv_tran.cir");
    ASSERT_NE(ckt.event_kernel(), nullptr);
    ASSERT_FALSE(ckt.event_kernel()->hybrids().empty());
    neospice::event::MifInstance* h = ckt.event_kernel()->hybrids().front();
    ReadsAnalogState model(h->model);
    h->model = &model;
    try {
        (void)sim.run(ckt);
        FAIL() << "expected the event transient to refuse the hybrid";
    } catch (const neospice::UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find(h->name), std::string::npos) << e.what();
        EXPECT_NE(std::string(e.what()).find("analog state"), std::string::npos) << e.what();
    }
}

// ------------------------------------------------------------ concurrency

namespace {

std::string fingerprint(const TransientResult& r) {
    std::ostringstream s;
    s.precision(17);
    s << r.time.size() << ";";
    for (double t : r.time) s << t << ",";
    for (const auto& c : r.columns) {
        s << c.name << ":";
        for (double v : c.values) s << v << ",";
    }
    if (r.events) s << neospice::event::event_result_json(*r.events);
    return s.str();
}

std::string read_file(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

TransientResult run_text(const std::string& text) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.parse(text);
    auto result = sim.run(ckt);
    return std::get<TransientResult>(result.analysis);
}

}  // namespace

TEST(EventTransient, ParallelRunsGiveSerialResults) {
    const std::string base = read_file(kMs + "trace_smoke/xspice_inv_tran.cir");
    // A second parameterization of the same deck: another source amplitude.
    std::string other = base;
    const std::size_t at = other.find("pulse(0 3.3");
    ASSERT_NE(at, std::string::npos);
    other.replace(at, 11, "pulse(0 2.9");
    const std::vector<std::string> decks = {base, other, base, other};

    std::vector<std::string> serial;
    for (const std::string& d : decks) serial.push_back(fingerprint(run_text(d)));
    EXPECT_EQ(serial[0], serial[2]);
    EXPECT_NE(serial[0], serial[1]);

    std::vector<std::string> parallel(decks.size());
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < decks.size(); ++i)
        threads.emplace_back([&, i] { parallel[i] = fingerprint(run_text(decks[i])); });
    for (std::thread& t : threads) t.join();
    for (std::size_t i = 0; i < decks.size(); ++i) EXPECT_EQ(parallel[i], serial[i]) << i;
}

TEST(EventTransient, RepeatedRunsOfOneCircuitAreIdentical) {
    // EVTsetup per job (cktdojob.c:188-205) resets the event state.
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "trace_smoke/xspice_dff_tran.cir");
    auto first = sim.run(ckt);
    auto second = sim.run(ckt);
    const auto& a = std::get<TransientResult>(first.analysis);
    const auto& b = std::get<TransientResult>(second.analysis);
    EXPECT_FALSE(a.time.empty());
    EXPECT_EQ(fingerprint(a), fingerprint(b));
}

// ------------------------------------------------------------ results

TEST(EventTransient, ColumnsFollowTheGoldenVectorListAndTime) {
    const DeckRun run = run_deck(kMs + "trace_smoke/xspice_inv_tran.cir");
    ASSERT_FALSE(run.failed) << run.error;
    const TransientResult& r = run.tran;
    EXPECT_TRUE(r.ngspice_columns);
    ASSERT_FALSE(r.time.empty());
    EXPECT_EQ(r.time.front(), 0.0);
    // ngspice 47's transient plot: in, out, then va#branch and the dac's
    // auto branch (CKTnodes order).
    ASSERT_GE(r.columns.size(), 3u);
    EXPECT_EQ(r.columns[0].name, "in");
    EXPECT_FALSE(r.columns[0].current);
    for (const auto& c : r.columns) EXPECT_EQ(c.values.size(), r.time.size()) << c.name;
    // The analog maps are filled as for an analog transient.
    EXPECT_EQ(r.voltage("out").size(), r.time.size());
}

TEST(EventTransient, TimestepTooSmallKeepsAcceptedPointsAndEvents) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "tran/timestep_too_small.cir");
    ckt.options.no_throw = true;
    auto result = sim.run(ckt);
    const auto& r = std::get<TransientResult>(result.analysis);
    EXPECT_FALSE(r.status.converged);
    ASSERT_TRUE(r.events.has_value());
    EXPECT_EQ(r.events->rc, neospice::event::kErrTimestep);
    ASSERT_FALSE(r.time.empty());
    for (const auto& c : r.columns) EXPECT_EQ(c.values.size(), r.time.size()) << c.name;
}

TEST(EventTransient, OperatingPointFailureEndsWithTheHistory) {
    const fs::path trace = scratch("op_failure.trace.jsonl");
    fs::remove(trace);
    const DeckRun run = run_deck(kMs + "tran/op_failure.cir", trace.string());
    EXPECT_TRUE(run.failed);
    const auto recs = et::read_trace(trace.string());
    ASSERT_FALSE(recs.empty());
    EXPECT_EQ(recs.back().type(), "history");
    EXPECT_NE(recs.back()["rc"].integer(), 0);
    for (const et::Record& r : recs) EXPECT_NE(r.type(), "tran_plan");
    fs::remove(trace);
}

// ------------------------------------------------------------ OPtran in DCtran

namespace {

// The records of `recs` from the first marker optran_begin to the next
// optran_end (both included) of type `type` (every type when empty), as
// compact JSON without "n".
std::vector<std::string> optran_records(const std::vector<et::Record>& recs,
                                        const std::string& type) {
    std::vector<std::string> out;
    bool in = false;
    for (const et::Record& r : recs) {
        const bool marker = r.type() == "marker";
        if (marker && r["what"].str() == "optran_begin") in = true;
        if (in && (type.empty() || r.type() == type)) out.push_back(record_text(r, true));
        if (marker && r["what"].str() == "optran_end") break;
    }
    return out;
}

}  // namespace

// cp_init's 'optran 1 1 1 100n 10u 0' reads the step and the final time
// with INPevaluate (optran.c:155, 160): mantissa * 10^exponent. The event
// OPtran uses those values; the analog OPtran keeps the literals, one ulp off
// (docs/source-compatibility.md). A set value is used by both.
TEST(OptranDefaults, AreTheValuesInpevaluateGives) {
    neospice::SimOptions opts;
    EXPECT_EQ(opts.optran_step_for(true), 100 * 1e-9);
    EXPECT_EQ(opts.optran_final_for(true), 10 * 1e-6);
    // The final time as the op_failure golden records it (brk1 of optran_plan).
    EXPECT_EQ(opts.optran_final_for(true), 0x1.4f8b588e368fp-17);
    EXPECT_NE(opts.optran_step_for(true), 100e-9);
    EXPECT_EQ(opts.optran_step_for(false), 100e-9);
    EXPECT_EQ(opts.optran_final_for(false), 10e-6);
    opts.optran_step = 1e-9;
    opts.optran_final = 2e-6;
    for (bool event_circuit : {true, false}) {
        EXPECT_EQ(opts.optran_step_for(event_circuit), 1e-9);
        EXPECT_EQ(opts.optran_final_for(event_circuit), 2e-6);
    }
}

// VSRCaccept and ISRCaccept take the TR and TF defaults from CKTstep at every
// call (vsrcacct.c:58-63, isrcacct.c:62-67); OPtran sets CKTstep to its own
// step size (optran.c:363). The next-request time carries over.
TEST(SourceAccept, PulseDefaultsComeFromTheGivenStep) {
    neospice::PulseParams p;
    p.v1 = 0;
    p.v2 = 1;
    p.td = 0;
    p.nvals = 3;  // pulse(0 1 0): TR, TF, PW and PER defaulted
    const double tstep = 1e-9, tstop = 40e-9, op_step = 100 * 1e-9, min_break = 1e-15;

    neospice::VSource v("v1", 0, -1, 0.0);
    v.set_pulse(p);
    v.resolve_defaults(tstep, tstop);
    const auto at_op = v.accept_pulse_breakpoint(0.0, min_break, op_step);
    ASSERT_TRUE(at_op.has_value());
    EXPECT_EQ(*at_op, op_step);  // wait for the end of the rise, TR = opstepsize
    // VSRCbreak_time = op_step - min_break: a later accept at CKTtime = 0
    // (the transient's first) asks for nothing.
    EXPECT_FALSE(v.accept_pulse_breakpoint(0.0, min_break).has_value());

    neospice::VSource fresh("v2", 0, -1, 0.0);
    fresh.set_pulse(p);
    fresh.resolve_defaults(tstep, tstop);
    const auto at_tran = fresh.accept_pulse_breakpoint(0.0, min_break);
    ASSERT_TRUE(at_tran.has_value());
    EXPECT_EQ(*at_tran, tstep);

    neospice::ISource i("i1", 0, -1, 0.0);
    i.set_pulse(p);
    i.resolve_defaults(tstep, tstop);
    // ISRCaccept at a breakpoint, time 0 on the pulse start: TR + TD.
    const auto i_op = i.accept_pulse_breakpoint(0.0, min_break, true, op_step);
    ASSERT_TRUE(i_op.has_value());
    EXPECT_EQ(*i_op, op_step);
    const auto i_tran = i.accept_pulse_breakpoint(0.0, min_break, true);
    ASSERT_TRUE(i_tran.has_value());
    EXPECT_EQ(*i_tran, tstep);
    EXPECT_FALSE(i.accept_pulse_breakpoint(0.0, min_break, false, op_step).has_value());
}

namespace {

// An event circuit whose transient operating point comes from OPtran
// (noopiter, no gmin or source stepping: cktop.c:38-93), with an ISRC and a
// VSRC pulse delayed and a VSRC pulse whose TR defaults to CKTstep.
const char* kOptranDeck = R"(Event circuit whose transient operating point comes from OPtran
.options noopiter gminsteps=0 srcsteps=0
vclk clk 0 pulse(0 3.3 10n 1n 1n 9n 20n)
vramp rmp 0 pulse(0 1 0)
iclk 0 ic pulse(0 1m 5n 1n 1n 4n 20n)
ri ic 0 1k
rr rmp 0 1k
abr [clk] [dclk] adc1
.model adc1 adc_bridge (in_low=0.8 in_high=2.0)
ainv dclk dn inv1
.model inv1 d_inverter (rise_delay=1n fall_delay=1n)
adac [dn] [on] dac1
.model dac1 dac_bridge (out_low=0 out_high=1)
r3 on 0 1k
c1 on 0 1p
.tran 1n 40n
.end
)";

}  // namespace

// OPtran's CKTaccept (optran.c:449) runs ISRCaccept and VSRCaccept at
// CKTtime = 0 with CKTstep = opstepsize, at every accepted OPtran point, and
// CKTsetBreak puts the breakpoints into the transient's CKTbreaks. The
// expected records are those of the ngspice 47 trace CLI on this deck
// (third_party/ngspice47-trace, NGSPICE_EVT_TRACE): ISRC first (DEVices[]
// order), at the first point (CKTbreak = 1 from dctran.c:195) and again at
// the point a permanent OPtran breakpoint cut (optran.c:582-586).
TEST(EventTransient, OptranSourceBreakpointsGoToTheTransientTable) {
    const fs::path deck = scratch("optran_ok.cir");
    {
        std::ofstream out(deck);
        out << kOptranDeck;
    }
    const fs::path trace = scratch("optran_ok.trace.jsonl");
    fs::remove(trace);
    const DeckRun run = run_deck(deck.string(), trace.string());
    EXPECT_FALSE(run.failed) << run.error;
    const auto recs = et::read_trace(trace.string());
    const std::vector<std::string> expected = {
        R"({"r":"set_break","time":"0x1.5798ee2308c3ap-28","ckt_time":"0x0p+0","result":"insert","index":1,"brk0":"0x0p+0","brk1":"0x1.5798ee2308c3ap-28"})",
        R"({"r":"set_break","time":"0x1.ad7f29abcaf49p-24","ckt_time":"0x0p+0","result":"append","index":3,"brk0":"0x0p+0","brk1":"0x1.5798ee2308c3ap-28"})",
        R"({"r":"set_break","time":"0x1.5798ee2308c3ap-27","ckt_time":"0x0p+0","result":"insert","index":2,"brk0":"0x0p+0","brk1":"0x1.5798ee2308c3ap-28"})",
        R"({"r":"set_break","time":"0x1.5798ee2308c3ap-28","ckt_time":"0x0p+0","result":"skip","index":-1,"brk0":"0x0p+0","brk1":"0x1.5798ee2308c3ap-28"})",
    };
    EXPECT_EQ(optran_records(recs, "set_break"), expected);
    // The transient's time-0 CKTaccept asks for none of them again: the
    // first record after optran_end that changes the table is the clear of
    // the breakpoint at 0.
    bool after = false;
    for (const et::Record& r : recs) {
        if (r.type() == "marker" && r["what"].str() == "optran_end") after = true;
        else if (after && (r.type() == "set_break" || r.type() == "clr_break")) {
            EXPECT_EQ(record_text(r, true),
                      R"({"r":"clr_break","removed":"0x0p+0","ckt_time":"0x0p+0","brk0":"0x1.5798ee2308c3ap-28","brk1":"0x1.5798ee2308c3ap-27"})");
            break;
        }
    }
    EXPECT_TRUE(after);
    fs::remove(trace);
    fs::remove(deck);
}

// ngspice 47 prints "Error: Transient op failed, timestep too small" when
// OPtran fails (cktop.c:98-99), before DCtran's message (dctran.c:242-246);
// the OPtran's CKTaccept at time 0 sets the pulse delay as a breakpoint of
// the transient's table (the op_failure golden).
TEST(EventTransient, OperatingPointFailureReportsTheOptranFailure) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "tran/op_failure.cir");
    ckt.options.no_throw = true;
    const fs::path trace = scratch("op_failure_optran.trace.jsonl");
    fs::remove(trace);
    auto writer = std::make_unique<neospice::event::EventTraceWriter>(trace.string());
    ckt.event_kernel()->set_trace_sink(writer.get());
    auto result = sim.run(ckt);
    ckt.event_kernel()->set_trace_sink(nullptr);
    EXPECT_TRUE(writer->close());
    const auto& r = std::get<TransientResult>(result.analysis);
    EXPECT_FALSE(r.status.converged);
    const auto& w = r.status.warnings;
    const auto optran = std::find(w.begin(), w.end(),
                                  "Error: Transient op failed, timestep too small");
    const auto dctran = std::find(
        w.begin(), w.end(), "Error: Finding the operating point for transient simulation failed");
    ASSERT_NE(optran, w.end());
    ASSERT_NE(dctran, w.end());
    EXPECT_LT(optran - w.begin(), dctran - w.begin());

    const std::string golden = kMs + "tran/goldens/op_failure.trace.jsonl.gz";
    const auto g = optran_records(et::read_trace(golden), "set_break");
    const auto n = optran_records(et::read_trace(trace.string()), "set_break");
    ASSERT_EQ(g.size(), 1u);
    ASSERT_GE(n.size(), 1u);
    EXPECT_EQ(n.front(), g.front());

    // CKTop returns OPtran's E_TIMESTEP (cktop.c:93-104) and EVTop and DCtran
    // pass it on (evtop.c:136-144, dctran.c:242-246, 284-289).
    auto rcs = [](const std::vector<et::Record>& recs) {
        std::vector<std::string> out;
        for (const et::Record& rec : recs)
            if (rec.type() == "op_solve" || rec.type() == "op_alter" || rec.type() == "history")
                out.push_back(rec.type() + " " + std::to_string(rec["rc"].integer()));
        return out;
    };
    const std::vector<std::string> expected{"op_solve 106", "op_alter 106", "history 106"};
    EXPECT_EQ(rcs(et::read_trace(golden)), expected);
    EXPECT_EQ(rcs(et::read_trace(trace.string())), expected);
    // CKTop's record keeps the CKTmode the failed OPtran left
    // (MODETRAN|MODEINITTRAN, optran.c:714, 738), after the neospice-only
    // aids have failed too.
    auto op_solve = [](const std::vector<et::Record>& recs) {
        for (const et::Record& rec : recs)
            if (rec.type() == "op_solve") return record_text(rec, true);
        return std::string();
    };
    EXPECT_EQ(op_solve(et::read_trace(trace.string())), op_solve(et::read_trace(golden)));

    // The reference OPtran, record for record; CKTmode is MODETRAN |
    // MODEINITTRAN from its first event iteration (optran.c:415).
    const auto g_all = optran_records(et::read_trace(golden), "");
    const auto n_all = optran_records(et::read_trace(trace.string()), "");
    ASSERT_GT(g_all.size(), 2u);
    EXPECT_EQ(n_all.size(), g_all.size());
    for (std::size_t i = 0; i < std::min(g_all.size(), n_all.size()); ++i)
        if (n_all[i] != g_all[i]) {
            ADD_FAILURE() << "record " << i << "\n  golden:   " << g_all[i]
                          << "\n  neospice: " << n_all[i];
            break;
        }
    fs::remove(trace);
}

// The CLI message carries OPtran's errMsg, CKTtrouble(ckt, "Timestep too
// small") (optran.c:818), as doAnalyses prints it.
TEST(EventTransient, OperatingPointFailureThrowsTheTimestepMessage) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "tran/op_failure.cir");
    try {
        sim.run(ckt);
        FAIL() << "the operating point converged";
    } catch (const neospice::SimulationError& e) {
        EXPECT_STREQ(e.what(), "Transient operating point failed: Timestep too small");
    }
}

// MIFload's CKTstep and CKTfinalTime (mifload.c:211-214) come from the
// kernel's host state, which the transient and OPtran publish.
TEST(XspiceHybridLoad, StepAndFinalTimeComeFromTheHost) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "tran/op_failure.cir");
    ckt.event_kernel()->host().step = 3e-9;
    ckt.event_kernel()->host().final_time = 7e-6;
    int hybrids = 0;
    for (const auto& dev : ckt.devices()) {
        if (const auto* h = dynamic_cast<const neospice::XspiceHybridDevice*>(dev.get())) {
            const auto in = h->load_inputs();
            EXPECT_EQ(in.step, 3e-9);
            EXPECT_EQ(in.final_time, 7e-6);
            ++hybrids;
        }
    }
    EXPECT_EQ(hybrids, 2);
}

// ngspice 47 loads the devices again for each operating-point alternation of a
// uic transient, with the load vector in place of the node voltages, and loses
// the .ic charges (docs/source-compatibility.md, "Repeated uic load in event
// circuits"). The start must not depend on the number of alternations.
TEST(EventTransient, UicStartsJunctionsFromTheInitialConditions) {
    const auto first_v = [](const std::string& driver, const std::string& options) {
        Simulator sim;
        auto ckt = sim.parse("uic start\nv1 a 0 pulse(0 3.3 50p 10p 10p 60p 1n)\n" + driver +
                             "d1 g d dd1\nc1 d 0 1p\nr1 d 0 1k\n.model dd1 d(cjo=1p)\n"
                             ".ic v(d)=2.5 v(g)=0\n" + options +
                             ".tran 10p 0.2n 0 1p uic\n.end\n");
        return std::get<TransientResult>(sim.run(ckt).analysis).voltage("d").front();
    };
    const std::string bridge =
        "abr1 [a] [da] adc1\n.model adc1 adc_bridge(in_low=1 in_high=2)\n"
        "abr2 [da] [g] dac1\n.model dac1 dac_bridge(out_low=0 out_high=3.3 t_rise=1e-11 "
        "t_fall=1e-11)\n";
    const double alternating = first_v(bridge, "");
    EXPECT_EQ(alternating, first_v(bridge, ".options noopalter\n"));
    EXPECT_NEAR(alternating, first_v("vg g 0 0\n", ""), 1e-9);
    EXPECT_NEAR(alternating, 2.5, 1e-3);
}
