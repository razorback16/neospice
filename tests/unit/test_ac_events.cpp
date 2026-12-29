// The event paths of AC and noise (task 6.11, plan decisions D3, D5, D6, U3):
//
//   - EventKernel::call_hybrids calls every hybrid outside transient (D3);
//     inside transient a hybrid that leaves the breakpoint before CKTtime
//     still ends the loop (evtcall_hybrids.c:62-86).
//   - event_small_signal_op against the ngspice 47 event-trace goldens of
//     tests/circuits/mixed_signal/analyses/{ac,noise}: every record from the
//     `analysis` record through the INITSMSIG CKTload (acan.c:118-148,
//     noisean.c:171-217), and the hybrids' small-signal MIFload against the
//     golden's per-frequency analog_call block.
//   - U3: an event operating point that fails stops AC and noise.
//   - A `hertz` B source next to an event instance stays refused (D5).
//   - The noise outputs of an event circuit against the golden raw (D6).
//   - XspiceHybridDevice::ac_stamp refuses an imaginary ac_gain (D5).
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/ac.hpp"
#include "core/ac_events.hpp"
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "core/noise.hpp"
#include "core/sim_status.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/models/ifspec_tables.hpp"
#include "event/trace_writer.hpp"
#include "framework/comparator.hpp"
#include "framework/evt_trace.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
namespace et = neospice::test::evt_trace;
using namespace neospice;

namespace {

const std::string kMs = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/";

// Records the hybrids records of a kernel (EVTcall_hybrids, trace patch hunk).
struct HybridsLog : event::EventTraceSink {
    struct Call {
        double time;
        int called;
        int num;
    };
    std::vector<Call> calls;
    void hybrids(const event::EventKernel& k, int called, int num,
                 const event::MifInstance*) override {
        calls.push_back({k.host().time, called, num});
    }
};

std::string node_value(const event::EventResult& r, const std::string& name) {
    const event::EventNodeResult* n = r.find(name);
    return n && n->final_point() ? n->final_point()->text : "?";
}

}  // namespace

// ----------------------------------------------------------------------- D3

// An .op that runs after a .dc sees CKTtime = the last sweep value
// (dctrcurv.c:369-378, cktdojob.c:134-137). breakpoint.current is 0 outside
// transient (mif/mif.c:52-59), so ngspice 47 calls only the first of the
// three hybrids
// (evtcall_hybrids.c:79-83). neospice calls all three (D3).
TEST(EventHybridCalls, OperatingPointAtPositiveHostTimeCallsEveryHybrid) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "analyses/defects/hybrid_trunc_op_only.cir");
    HybridsLog log;
    ckt.event_kernel()->set_trace_sink(&log);
    ckt.integrator_ctx.current_time = 1.0;
    ckt.event_kernel()->mif().breakpoint.current = 0.0;
    const DCResult dc = solve_dc(ckt);
    ckt.event_kernel()->set_trace_sink(nullptr);
    ASSERT_TRUE(dc.status.converged);
    ASSERT_FALSE(log.calls.empty());
    for (const auto& c : log.calls) {
        EXPECT_EQ(c.time, 1.0);
        EXPECT_EQ(c.num, 3);  // a1, a2 and adac
        EXPECT_EQ(c.called, 3);
    }
    ASSERT_TRUE(dc.events.has_value());
    EXPECT_EQ(node_value(*dc.events, "d1"), "1s");
    EXPECT_EQ(node_value(*dc.events, "d2"), "1s");
}

// The same kernel state under each job name: only "tran" stops the loop.
TEST(EventHybridCalls, OnlyTransientStopsAtTheRejectingHybrid) {
    for (const char* job : {"op", "dc", "ac", "noise", "tran"}) {
        SCOPED_TRACE(job);
        Simulator sim;
        sim.define_variable("ngbehavior=psa");
        auto ckt = sim.load(kMs + "analyses/defects/hybrid_trunc_op_only.cir");
        ASSERT_TRUE(solve_dc(ckt).status.converged);
        event::EventKernel& k = *ckt.event_kernel();
        ASSERT_EQ(k.setup(job), 0);
        HybridsLog log;
        k.set_trace_sink(&log);
        k.host().time = 1.0;
        // A breakpoint before CKTtime: what a rejecting instance leaves
        // (cm.c:419-447).
        k.mif().breakpoint.current = 0.5;
        k.call_hybrids();
        k.set_trace_sink(nullptr);
        ASSERT_EQ(log.calls.size(), 1u);
        EXPECT_EQ(log.calls[0].num, 3);
        EXPECT_EQ(log.calls[0].called, std::string(job) == "tran" ? 1 : 3);
    }
}

// ------------------------------------------------- D5: the operating point

namespace {

struct SmallSignalRun {
    std::optional<ACResult> ac;
    std::optional<NoiseResult> noise;
    std::string error;
};

// Runs `deck` as the CLI does with -D ngbehavior=psa, with an
// EventTraceWriter on `trace_path` when it is not empty.
SmallSignalRun run_small_signal(const std::string& deck, const std::string& trace_path = {}) {
    SmallSignalRun out;
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(deck);
    std::unique_ptr<event::EventTraceWriter> writer;
    if (!trace_path.empty()) {
        writer = std::make_unique<event::EventTraceWriter>(trace_path);
        EXPECT_TRUE(writer->ok());
        ckt.event_kernel()->set_trace_sink(writer.get());
    }
    try {
        auto result = sim.run(ckt);
        if (auto* a = std::get_if<ACResult>(&result.analysis)) out.ac = *a;
        if (auto* n = std::get_if<NoiseResult>(&result.analysis)) out.noise = *n;
    } catch (const std::exception& e) {
        out.error = e.what();
    }
    if (writer) {
        ckt.event_kernel()->set_trace_sink(nullptr);
        EXPECT_TRUE(writer->close());
    }
    return out;
}

// A record as compact JSON without "n".
std::string record_text(const et::Record& r) {
    std::string s = "{";
    bool first = true;
    for (const auto& [k, v] : r.v.members()) {
        if (k == "n") continue;
        if (!first) s += ",";
        first = false;
        s += "\"" + k + "\":" + v.dump();
    }
    return s + "}";
}

// The records of the small-signal analysis `job` of a trace:
//   op     every record after the analysis header (node, inst and output
//          records) through the MODEINITSMSIG CKTload: EVTop, ac_op /
//          noise_op, the history record and the analog_call records of
//          the CKTload (acan.c:118-148, noisean.c:171-218);
//   block  the analog_call records of the first frequency: the records
//          between the first and the second `<job>_point` of the golden;
//          neospice stamps once (D5) and writes no `<job>_point` record,
//          so its block is every record after `op`.
struct SmallSignalRecords {
    std::string analysis;
    std::vector<std::string> op;
    std::vector<std::string> block;
};

SmallSignalRecords small_signal_records(const std::vector<et::Record>& recs,
                                        const std::string& job) {
    SmallSignalRecords out;
    const std::string point = job + "_point";
    bool in = false;
    int points = 0;
    for (const et::Record& r : recs) {
        const std::string& t = r.type();
        if (t == "analysis") {
            in = r["name"].str() == job;
            if (in) {
                std::string a = record_text(r);
                out.analysis = a;
            }
            continue;
        }
        if (!in || t == "node" || t == "inst" || t == "output") continue;
        if (t == point) {
            if (++points > 1) break;
            continue;
        }
        const bool ac_call = t == "analog_call" && r["anal"].str() == "AC";
        if (points == 0 && !ac_call)
            out.op.push_back(record_text(r));
        else
            out.block.push_back(record_text(r));
    }
    return out;
}

std::string first_difference(const std::vector<std::string>& g, const std::vector<std::string>& n) {
    for (std::size_t i = 0; i < g.size() && i < n.size(); ++i)
        if (g[i] != n[i])
            return "record " + std::to_string(i) + ":\n  golden " + g[i] + "\n  neo    " + n[i];
    if (g.size() != n.size())
        return "record counts differ: golden " + std::to_string(g.size()) + ", neo " +
               std::to_string(n.size());
    return {};
}

fs::path scratch(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / "neospice_test_ac_events";
    fs::create_directories(dir);
    return dir / name;
}

struct SmallSignalCase {
    const char* dir;   // under tests/circuits/mixed_signal
    const char* name;  // deck stem = golden stem
    const char* job;   // "ac" or "noise"
};

class SmallSignalOperatingPoint : public ::testing::TestWithParam<SmallSignalCase> {};

}  // namespace

// Every record of the operating-point stage and of the hybrids' small-signal
// MIFload equals the golden's, doubles bit for bit (record counter aside).
// The analysis record differs only in the node `save` flags, which neospice
// sets to keep every node's history (phase 3 D5), so the header records are
// left out.
TEST_P(SmallSignalOperatingPoint, MatchesTheGoldenTrace) {
    const SmallSignalCase& c = GetParam();
    const std::string dir = kMs + c.dir + "/";
    const fs::path trace = scratch(std::string(c.name) + ".trace.jsonl");
    const SmallSignalRun run = run_small_signal(dir + c.name + ".cir", trace.string());
    ASSERT_TRUE(run.error.empty()) << run.error;
    const auto g = small_signal_records(et::read_trace(dir + "goldens/" + c.name + ".trace.jsonl.gz"),
                                        c.job);
    const auto n = small_signal_records(et::read_trace(trace.string()), c.job);
    ASSERT_FALSE(g.op.empty());
    EXPECT_EQ(g.analysis, n.analysis);
    EXPECT_EQ(first_difference(g.op, n.op), "");
    ASSERT_FALSE(g.block.empty());
    EXPECT_EQ(first_difference(g.block, n.block), "");

    // The result's event history is the trace's history record: one entry per
    // node, op = true, step 0 (EVTop_save(ckt, MIF_TRUE, 0.0)).
    const std::optional<event::EventResult>& events =
        run.ac ? run.ac->events : run.noise->events;
    ASSERT_TRUE(events.has_value());
    EXPECT_EQ(events->analysis, c.job);
    EXPECT_EQ(events->rc, 0);
    for (const auto& node : events->nodes) {
        ASSERT_EQ(node.points.size(), 1u) << node.name;
        EXPECT_TRUE(node.points[0].op);
        EXPECT_EQ(node.points[0].time, 0.0);
    }
}

INSTANTIATE_TEST_SUITE_P(
    Goldens, SmallSignalOperatingPoint,
    ::testing::Values(SmallSignalCase{"analyses/ac", "ac_dac_rc", "ac"},
                      SmallSignalCase{"analyses/ac", "ac_adc_dac_loop", "ac"},
                      SmallSignalCase{"analyses/ac", "ac_bidi", "ac"},
                      SmallSignalCase{"analyses/noise", "noise_dac_rn", "noise"},
                      SmallSignalCase{"analyses/noise", "noise_adc_dac_loop", "noise"},
                      SmallSignalCase{"analyses/defects", "hybrid_trunc_noise_only", "noise"},
                      SmallSignalCase{"models/lut_pwm", "d_pwm_ac", "ac"},
                      SmallSignalCase{"models/real", "real_to_v_ac", "ac"}),
    [](const ::testing::TestParamInfo<SmallSignalCase>& info) {
        return std::string(info.param.name);
    });

// ----------------------------------------------------------------------- U3

// EVTop reaches the alternation limit (evtop.c:172-197). ngspice 47 discards
// the error and exits 0 (acan.c:122-149, noisean.c:175-218); neospice stops
// with the message of the analog branch (acan.c:140, noisean.c:206).
TEST(SmallSignalOperatingPointFailure, AcStops) {
    const SmallSignalRun run = run_small_signal(kMs + "analyses/defects/ac_op_fail.cir");
    EXPECT_FALSE(run.ac.has_value());
    EXPECT_NE(run.error.find("AC operating point failed -"), std::string::npos) << run.error;
}

TEST(SmallSignalOperatingPointFailure, NoiseStops) {
    const SmallSignalRun run = run_small_signal(kMs + "analyses/defects/noise_op_fail.cir");
    EXPECT_FALSE(run.noise.has_value());
    EXPECT_NE(run.error.find("NOISE operating point failed -"), std::string::npos) << run.error;
}

// With options.no_throw the analysis returns a failed status, the message
// and the event history of the failed operating point (rc E_ITERLIM).
TEST(SmallSignalOperatingPointFailure, NoThrowReturnsTheFailedStatus) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "analyses/defects/ac_op_fail.cir");
    ckt.options.no_throw = true;
    const ACResult ac = solve_ac(ckt, ACMode::DEC, 1, 1e3, 1e4);
    EXPECT_FALSE(ac.status.converged);
    bool found = false;
    for (const auto& w : ac.status.warnings)
        found = found || w.find("AC operating point failed -") != std::string::npos;
    EXPECT_TRUE(found);
    ASSERT_TRUE(ac.events.has_value());
    EXPECT_EQ(ac.events->rc, event::kErrIterLim);
    EXPECT_TRUE(ac.frequency.empty());
}

// ---------------------------------------------------------------- hertz (D5)

// ngspice 47 re-runs EVTop per frequency with the AC analysis type still set
// (acan.c:239-276); neospice keeps its hertz refusal.
TEST(SmallSignalHertz, StaysRefused) {
    const SmallSignalRun run = run_small_signal(kMs + "analyses/ac/ac_hertz.cir");
    EXPECT_FALSE(run.ac.has_value());
    EXPECT_NE(run.error.find("uses hertz in its expression"), std::string::npos) << run.error;
}

// ----------------------------------------------------------- noise outputs

namespace {

struct RawPlot {
    std::string name;
    bool complex = false;
    std::vector<std::string> variables;
    std::vector<std::vector<double>> real;  // [variable][point], real part
};

// The plots of an ngspice binary raw file.
std::vector<RawPlot> read_raw_plots(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<RawPlot> plots;
    std::size_t pos = 0;
    while (true) {
        const std::size_t p = text.find("Plotname: ", pos);
        if (p == std::string::npos) break;
        RawPlot plot;
        plot.name = text.substr(p + 10, text.find('\n', p) - p - 10);
        const std::size_t f = text.find("Flags: ", p);
        plot.complex = text.substr(f + 7, 7) == "complex";
        const std::size_t nv = text.find("No. Variables: ", p);
        const int nvars = std::atoi(text.c_str() + nv + 15);
        const std::size_t np = text.find("No. Points: ", p);
        const int npts = std::atoi(text.c_str() + np + 12);
        std::size_t v = text.find("Variables:\n", np) + 11;
        for (int i = 0; i < nvars; ++i) {
            const std::size_t e = text.find('\n', v);
            std::istringstream ls(text.substr(v, e - v));
            int index;
            std::string name;
            ls >> index >> name;
            plot.variables.push_back(name);
            v = e + 1;
        }
        std::size_t b = text.find("Binary:\n", v) + 8;
        const int width = plot.complex ? 2 : 1;
        plot.real.assign(static_cast<std::size_t>(nvars), std::vector<double>(static_cast<std::size_t>(npts)));
        for (int k = 0; k < npts; ++k)
            for (int i = 0; i < nvars; ++i) {
                double d[2];
                std::memcpy(d, text.data() + b, sizeof(double) * static_cast<std::size_t>(width));
                b += sizeof(double) * static_cast<std::size_t>(width);
                plot.real[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)] = d[0];
            }
        plots.push_back(std::move(plot));
        pos = b;
    }
    return plots;
}

}  // namespace

// The noise spectra of an event circuit (the hybrids' AC stamps in the
// matrix, no event noise source, D6) against the golden within the
// compare_noise tolerances.
TEST(SmallSignalNoise, SpectraMatchTheGolden) {
    for (const char* name : {"noise_dac_rn", "noise_adc_dac_loop"}) {
        SCOPED_TRACE(name);
        const std::string dir = kMs + "analyses/noise/";
        const SmallSignalRun run = run_small_signal(dir + name + ".cir");
        ASSERT_TRUE(run.noise.has_value()) << run.error;
        const auto plots = read_raw_plots(dir + "goldens/" + name + ".raw");
        ASSERT_FALSE(plots.empty());
        const RawPlot& p = plots[0];
        ASSERT_EQ(p.name, "Noise Spectral Density Curves");
        NgspiceNoiseResult expected;
        for (std::size_t i = 0; i < p.variables.size(); ++i) {
            if (p.variables[i] == "frequency") expected.frequency = p.real[i];
            if (p.variables[i] == "onoise_spectrum") expected.onoise_spectrum = p.real[i];
            if (p.variables[i] == "inoise_spectrum") expected.inoise_spectrum = p.real[i];
        }
        ASSERT_FALSE(expected.onoise_spectrum.empty());
        const CompareResult cmp = compare_noise(expected, *run.noise);
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_EQ(cmp.num_points_compared > 0, true);
    }
}

// ------------------------------------------------------- D6: noise sources

// MIFnoise adds sources only for code models with noise_* parameters
// (mif/mifnoise.c:461-715); no in-scope code model declares one.
TEST(SmallSignalNoise, NoCodeModelDeclaresNoiseParameters) {
    namespace m = event::models;
    EXPECT_EQ(m::kCodeModelSpecCount, 36u);
    for (std::size_t i = 0; i < m::kCodeModelSpecCount; ++i) {
        const m::CodeModelSpec& spec = *m::kCodeModelSpecs[i];
        for (int j = 0; j < spec.num_params; ++j)
            EXPECT_NE(std::string(spec.params[j].name).rfind("noise_", 0), 0u)
                << spec.spice_model_name << " " << spec.params[j].name;
    }
}

// ---------------------------------------------------- D5: imaginary ac_gain

namespace {

// The bidi_bridge model with an imaginary part added to every AC gain it
// leaves, as a frequency-dependent code model would set AC_GAIN.
struct ImaginaryGain : event::EventModel {
    const event::EventModel* inner = nullptr;
    event::MifInstance* inst = nullptr;
    mutable int set = 0;
    void call(event::CallContext& ctx) const override {
        inner->call(ctx);
        if (ctx.analysis() != event::Analysis::Ac) return;
        for (auto& conn : inst->conn)
            for (auto& port : conn.port)
                for (auto& row : port.ac_gain)
                    for (auto& gain : row) {
                        gain = {gain.real(), 1.0};
                        ++set;
                    }
    }
};

}  // namespace

// neospice stamps the hybrids' AC gains once as real values (D5); a model
// that sets an imaginary gain is refused, not stamped wrongly.
TEST(SmallSignalHybridStamp, RefusesAnImaginaryAcGain) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "analyses/ac/ac_bidi.cir");
    ImaginaryGain model;
    for (auto& dev : ckt.devices())
        if (auto* h = dynamic_cast<XspiceHybridDevice*>(dev.get())) {
            model.inst = &h->adapter().instance();
            model.inner = model.inst->model;
        }
    ASSERT_NE(model.inst, nullptr);
    model.inst->model = &model;
    try {
        (void)solve_ac(ckt, ACMode::DEC, 5, 1e3, 1e6);
        ADD_FAILURE() << "an imaginary ac_gain was stamped";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("imaginary AC gain"), std::string::npos) << e.what();
    }
    EXPECT_GT(model.set, 0);
    model.inst->model = model.inner;
}

// A kernel built by hand whose instance has no code model is refused, as the
// event transient refuses it. (Noise shares event_small_signal_op; this
// circuit's source has no AC value, which noise refuses first.)
TEST(SmallSignalOperatingPointFailure, InstanceWithoutCodeModelIsRefused) {
    event::NodeTypeRegistry types;
    event::EventKernel kernel(types);
    event::MifInstance inst;
    inst.name = "a1";
    event::MifConnData conn;
    conn.name = "out";
    conn.is_output = true;
    conn.size = 1;
    event::MifPortData port;
    port.type = event::MifPortType::Digital;
    port.type_str = "d";
    port.pos_node_str = "q";
    conn.port.push_back(port);
    inst.conn.push_back(conn);
    inst.event_driven = true;
    ASSERT_EQ(kernel.register_terminal(inst, "q", "d", 0, 0), "");
    ASSERT_EQ(kernel.init(), 0);
    Circuit ckt;
    ckt.V("v1", ckt.node("a"), ckt.node("0"), 1.0);
    ckt.R("r1", ckt.node("a"), ckt.node("0"), 1e3);
    ckt.set_event_kernel(&kernel);
    ckt.finalize();
    ASSERT_TRUE(ckt.has_event_instances());
    auto message = [](auto&& fn) -> std::string {
        try {
            fn();
        } catch (const UnsupportedInputError& e) {
            return e.what();
        }
        return "";
    };
    EXPECT_EQ(message([&] { solve_ac(ckt, ACMode::DEC, 10, 1.0, 1e3); }),
              "AC analysis of XSPICE instance a1: it has no code model");
}
