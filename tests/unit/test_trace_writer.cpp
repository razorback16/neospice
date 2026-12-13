// Tests of the production event-trace writer (src/event/trace_writer.*)
// against the records of the ngspice 47 trace patch (evttrace.c): every
// record kind of the goldens is parsed with the evt_trace reader, written
// again by the writer and compared byte for byte.
#include <gtest/gtest.h>

#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/trace_writer.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <thread>

using namespace neospice::event;
namespace et = neospice::test::evt_trace;
namespace fs = std::filesystem;

namespace {

std::string tmp_path(const std::string& tag) {
    static std::atomic<int> counter{0};
    return (fs::temp_directory_path() / ("neospice_trace_writer_" + tag + "_" +
                                         std::to_string(::getpid()) + "_" +
                                         std::to_string(counter++) + ".jsonl"))
        .string();
}

std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Decompressed bytes of a .jsonl or .jsonl.gz file.
std::string read_golden_text(const std::string& path) {
    if (path.size() < 3 || path.compare(path.size() - 3, 3, ".gz") != 0) return slurp(path);
    std::string cmd = "gzip -dc '" + path + "'";
    std::FILE* p = ::popen(cmd.c_str(), "r");
    EXPECT_NE(p, nullptr);
    std::string out;
    char buf[1 << 16];
    std::size_t n;
    while (p && (n = std::fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
    if (p) ::pclose(p);
    return out;
}

// ----------------------------------------------------- record transcription
using V = et::Value;

std::vector<double> reals(const V& a) {
    std::vector<double> r;
    for (const V& x : a.array()) r.push_back(x.real());
    return r;
}
std::vector<std::string> raws(const V& a) {
    std::vector<std::string> r;
    for (const V& x : a.array()) r.push_back(x.dump());
    return r;
}
const char* cstr(const V& v, std::string& hold) {  // null -> nullptr
    if (v.is_null()) return nullptr;
    hold = v.str();
    return hold.c_str();
}

// Writes `r` through the writer's record methods, reading every operand
// from the parsed record. Returns false for a record kind not handled.
bool write_record(EventTraceWriter& w, const et::Record& r) {
    const std::string& t = r.type();
    std::string s1, s2, s3, s4;
    auto L = [&](const char* k) { return r[k].integer(); };
    auto D = [&](const char* k) { return r[k].real(); };
    auto B = [&](const char* k) { return r[k].boolean(); };
    if (t == "analysis") {
        w.put_analysis(cstr(r["name"], s1), L("num_insts"), L("num_hybrids"), L("num_nodes"),
                       L("num_outputs"), L("num_ports"), L("max_event_passes"),
                       L("max_op_alternations"), B("op_alternate"));
    } else if (t == "node") {
        w.put_node(L("node"), cstr(r["name"], s1), cstr(r["type"], s2), L("num_outputs"),
                   L("num_insts"), B("invert"), B("save"));
    } else if (t == "inst") {
        w.put_inst(L("inst"), cstr(r["name"], s1), B("analog"), B("hybrid"));
    } else if (t == "output") {
        w.put_output(L("out"), L("node"), L("subindex"), L("inst"), cstr(r["inst_name"], s1),
                     cstr(r["conn"], s2), L("port"));
    } else if (t == "history") {
        std::vector<EventTraceWriter::HistoryNodeText> nodes;
        for (const V& n : r["nodes"].array()) {
            EventTraceWriter::HistoryNodeText hn;
            hn.node = static_cast<int>(n["node"].integer());
            hn.name = n["name"].str();
            hn.type = n["type"].str();
            for (const V& e : n["entries"].array()) {
                EventTraceWriter::HistoryEntryText he;
                he.step = e["step"].real();
                he.op = e["op"].boolean();
                he.val = e["val"].dump();
                if (e.has("drv")) {
                    he.has_drv = true;
                    he.drv = raws(e["drv"]);
                }
                hn.entries.push_back(std::move(he));
            }
            nodes.push_back(std::move(hn));
        }
        w.put_history(cstr(r["analysis"], s1), L("rc"), nodes);
    } else if (t == "marker") {
        w.put_marker(cstr(r["what"], s1), L("rc"));
    } else if (t == "op_begin") {
        w.put_op_begin(L("firstmode"), L("continuemode"), B("first_call"), L("alternations"),
                       L("num_to_call"));
    } else if (t == "op_solve") {
        w.put_op_solve(cstr(r["kind"], s1), L("rc"), L("mode"));
    } else if (t == "op_alter") {
        w.put_op_alter(L("alternations"), L("num_changed"), cstr(r["exit"], s1), L("rc"));
    } else if (t == "iter_begin") {
        w.put_iter_begin(cstr(r["anal"], s1), D("evt_step"), L("mode"), L("num_changed"),
                         L("num_to_call"));
    } else if (t == "iter_pass") {
        w.put_iter_pass(L("pass"));
    } else if (t == "iter_end") {
        w.put_iter_end(L("passes"), L("rc"));
    } else if (t == "node_eval") {
        std::vector<std::string> drv;
        if (r.has("drv")) drv = raws(r["drv"]);
        w.put_node_eval(L("node"), cstr(r["name"], s1), r["val"].dump(), B("changed"),
                        r.has("drv") ? &drv : nullptr);
    } else if (t == "inst_call") {
        w.put_inst_call(L("inst"), cstr(r["name"], s1), cstr(r["call"], s2), B("init"),
                        B("step_pending"), cstr(r["anal"], s3), L("mode"), D("time"), D("t0"),
                        D("t1"));
    } else if (t == "dc_output") {
        w.put_dc_output(L("out"), L("node"), r["val"].dump(), B("changed"),
                        cstr(r["inst"], s1));
    } else if (t == "post_output") {
        const double delay = r.has("delay") ? D("delay") : 0.0;
        w.put_post_output(L("out"), L("node"), D("posted"), D("time"),
                          r.has("delay") ? &delay : nullptr,
                          r.has("src") ? cstr(r["src"], s1) : nullptr, r["val"].dump(),
                          B("splice"), cstr(r["inst"], s2));
    } else if (t == "post_inst") {
        w.put_post_inst(L("inst"), cstr(r["name"], s1), D("posted"), D("time"),
                        cstr(r["status"], s2), cstr(r["call"], s3));
    } else if (t == "dequeue") {
        w.put_dequeue(D("time"), D("out_next"), L("out_pending"), D("inst_next"),
                      L("inst_pending"));
    } else if (t == "deq_output") {
        w.put_deq_output(L("out"), L("node"), r["val"].dump(), B("changed"));
    } else if (t == "deq_inst") {
        w.put_deq_inst(L("inst"), cstr(r["name"], s1));
    } else if (t == "backup") {
        w.put_backup(D("time"), D("ckt_time"), D("delta"));
    } else if (t == "accept") {
        w.put_accept(D("time"));
    } else if (t == "hybrids") {
        w.put_hybrids(D("time"), D("evt_step"), L("num_hybrids"), L("called"),
                      cstr(r["reject"], s1), D("bp_current"));
    } else if (t == "analog_call") {
        std::vector<std::vector<double>> partial;
        if (r.has("partial"))
            for (const V& row : r["partial"].array()) partial.push_back(reals(row));
        w.put_analog_call(cstr(r["name"], s1), L("inst"), L("mode"), cstr(r["anal"], s2),
                          B("init"), B("anal_init"), D("time"), L("pert"), L("noncon"),
                          reals(r["in"]), raws(r["ev_in"]), reals(r["out"]),
                          r.has("partial") ? &partial : nullptr);
    } else if (t == "tran_plan" || t == "optran_plan") {
        const std::string kind = t.substr(0, t.size() - 5);
        w.put_step_plan(kind.c_str(), D("time"), D("delta"), L("order"), D("brk0"), D("brk1"),
                        D("bp_current"), D("bp_last"), D("save_delta"), L("break"));
    } else if (t == "tran_event" || t == "optran_event") {
        const std::string kind = t.substr(0, t.size() - 6);
        w.put_step_event(kind.c_str(), D("time"), D("evt_step"), D("delta"), D("bp_current"),
                         D("bp_last"));
    } else if (t == "tran_step" || t == "optran_step") {
        const std::string kind = t.substr(0, t.size() - 5);
        w.put_step_outcome(kind.c_str(), D("time"), D("delta"), L("mode"), L("conv"),
                           cstr(r["outcome"], s1), D("new_time"), D("new_delta"), L("order"),
                           D("bp_current"), D("bp_last"));
    } else if (t == "set_break") {
        w.put_set_break(D("time"), D("ckt_time"), cstr(r["result"], s1), L("index"), D("brk0"),
                        D("brk1"));
    } else if (t == "clr_break") {
        w.put_clr_break(D("removed"), D("ckt_time"), D("brk0"), D("brk1"));
    } else if (t == "temp_bkpt") {
        w.put_temp_bkpt(L("inst"), D("time"), L("rc"), cstr(r["reason"], s1),
                        D("bp_current"));
    } else if (t == "perm_bkpt") {
        w.put_perm_bkpt(L("inst"), D("time"), cstr(r["path"], s1));
    } else if (t == "trunc") {
        w.put_trunc(L("order"), D("delta"), D("newdelta"));
    } else if (t == "dc_point") {
        w.put_dc_point(B("first"), D("step"), D("ckt_time"), L("point"));
    } else if (t == "dc_niiter") {
        w.put_dc_niiter(L("rc"), L("num_changed"));
    } else if (t == "dc_evtop") {
        w.put_dc_evtop(B("first_call"), L("rc"), D("step"));
    } else if (t == "ac_op" || t == "noise_op") {
        w.put_small_signal_op(t.c_str(), L("rc"));
    } else if (t == "ac_point" || t == "noise_point") {
        w.put_small_signal_point(t.c_str(), D("freq"));
    } else {
        return false;
    }
    return true;
}

std::vector<std::string> golden_paths() {
    std::vector<std::string> out;
    const fs::path root = fs::path(TEST_CIRCUITS_DIR) / "mixed_signal";
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        const std::string n = e.path().filename().string();
        if (n.size() > 6 && (n.find(".jsonl") != std::string::npos)) out.push_back(e.path().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

// Every golden file is parsed, written again and compared byte for byte; the
// run covers every record kind present in the goldens.
TEST(TraceWriter, GoldenRoundTripIsByteIdentical) {
    const std::vector<std::string> paths = golden_paths();
    ASSERT_FALSE(paths.empty());
    std::map<std::string, long> kinds;
    for (const std::string& path : paths) {
        const std::string original = read_golden_text(path);
        ASSERT_FALSE(original.empty()) << path;
        const std::string out_path = tmp_path("golden");
        {
            EventTraceWriter w(out_path);
            ASSERT_TRUE(w.ok());
            std::istringstream lines(original);
            std::string line;
            // A *.history.jsonl golden holds the history records of the
            // trace stream (evttrace.c writes one stream with one counter), so
            // its "n" values are those of the stream, with gaps.
            const bool picked = path.find(".history.") != std::string::npos;
            bool first = true;
            while (std::getline(lines, line)) {
                et::Record rec{V::parse(line)};
                if (picked || first) w.set_sequence(static_cast<unsigned long>(rec.seq()));
                first = false;
                ASSERT_TRUE(write_record(w, rec)) << path << ": unhandled kind " << rec.type();
                ++kinds[rec.type()];
            }
            ASSERT_TRUE(w.close());
        }
        const std::string written = slurp(out_path);
        fs::remove(out_path);
        if (written != original) {
            std::size_t i = 0;
            while (i < written.size() && i < original.size() && written[i] == original[i]) ++i;
            const std::size_t ls = original.rfind('\n', i == 0 ? 0 : i - 1);
            const std::size_t b = ls == std::string::npos ? 0 : ls + 1;
            const std::size_t le = original.find('\n', i);
            const std::size_t lw_s = written.rfind('\n', i == 0 ? 0 : i - 1);
            const std::size_t bw = lw_s == std::string::npos ? 0 : lw_s + 1;
            const std::size_t lw_e = written.find('\n', i);
            FAIL() << path << ": first difference at byte " << i << "\n golden: "
                   << original.substr(b, le - b) << "\n writer: " << written.substr(bw, lw_e - bw);
        }
    }
    // The record kinds the plan and the patch define.
    for (const char* k : {"analysis", "node", "inst", "output", "history", "marker", "op_begin",
                          "op_solve", "op_alter", "iter_begin", "iter_pass", "iter_end",
                          "node_eval", "inst_call", "dc_output", "post_output", "post_inst",
                          "dequeue", "deq_output", "deq_inst", "backup", "accept", "hybrids",
                          "analog_call", "tran_plan", "tran_event", "tran_step", "optran_plan",
                          "optran_step", "set_break", "clr_break", "temp_bkpt", "perm_bkpt",
                          "trunc", "dc_point", "dc_niiter", "dc_evtop", "ac_op", "noise_op",
                          "ac_point", "noise_point"})
        EXPECT_GT(kinds[k], 0) << "no golden record of kind " << k;
    for (const auto& [k, n] : kinds) std::printf("[ trace writer ] %-12s %ld records\n", k.c_str(), n);
}

// The .dc, AC and noise records (evttrace.c evt_trace_dc_point and following):
// field names, order and formats, through put_ and through the sink virtuals.
TEST(TraceWriter, DcAcNoiseRecords) {
    const std::string p = tmp_path("dcac");
    {
        EventTraceWriter w(p);
        w.put_dc_point(true, 0.25, 0.0, 3);
        w.put_dc_niiter(103, 2);
        w.put_dc_evtop(false, 0, 1.0);
        w.put_small_signal_op("ac_op", 0);
        w.put_small_signal_op("noise_op", 103);
        w.put_small_signal_point("ac_point", 1000.0);
        w.put_small_signal_point("noise_point", 1.0);
        EventTraceSink& s = w;
        s.dc_point(false, 0.5, 0.25, 4);
        s.dc_niiter(0, 1);
        s.dc_evtop(true, 0, 0.0);
        s.small_signal_op("ac", 0);
        s.small_signal_op("noise", 0);
        s.small_signal_point("ac", 10.0);
        s.small_signal_point("noise", 20.0);
    }
    const std::string s = slurp(p);
    fs::remove(p);
    const char* expect =
        "{\"r\":\"dc_point\",\"n\":0,\"first\":true,\"step\":\"0x1p-2\",\"ckt_time\":\"0x0p+0\",\"point\":3}\n"
        "{\"r\":\"dc_niiter\",\"n\":1,\"rc\":103,\"num_changed\":2}\n"
        "{\"r\":\"dc_evtop\",\"n\":2,\"first_call\":false,\"rc\":0,\"step\":\"0x1p+0\"}\n"
        "{\"r\":\"ac_op\",\"n\":3,\"rc\":0}\n"
        "{\"r\":\"noise_op\",\"n\":4,\"rc\":103}\n"
        "{\"r\":\"ac_point\",\"n\":5,\"freq\":\"0x1.f4p+9\"}\n"
        "{\"r\":\"noise_point\",\"n\":6,\"freq\":\"0x1p+0\"}\n"
        "{\"r\":\"dc_point\",\"n\":7,\"first\":false,\"step\":\"0x1p-1\",\"ckt_time\":\"0x1p-2\",\"point\":4}\n"
        "{\"r\":\"dc_niiter\",\"n\":8,\"rc\":0,\"num_changed\":1}\n"
        "{\"r\":\"dc_evtop\",\"n\":9,\"first_call\":true,\"rc\":0,\"step\":\"0x0p+0\"}\n"
        "{\"r\":\"ac_op\",\"n\":10,\"rc\":0}\n"
        "{\"r\":\"noise_op\",\"n\":11,\"rc\":0}\n"
        "{\"r\":\"ac_point\",\"n\":12,\"freq\":\"0x1.4p+3\"}\n"
        "{\"r\":\"noise_point\",\"n\":13,\"freq\":\"0x1.4p+4\"}\n";
    EXPECT_EQ(s, expect);
}

// "optran_event" does not occur in the goldens; the writer builds its type
// from the kind exactly as evt_trace_step_event does.
TEST(TraceWriter, StepEventKindPrefix) {
    const std::string p = tmp_path("kind");
    {
        EventTraceWriter w(p);
        w.put_step_event("optran", 1.0, 2.0, 3.0, 4.0, 5.0);
    }
    const std::string s = slurp(p);
    fs::remove(p);
    EXPECT_EQ(s.rfind("{\"r\":\"optran_event\",\"n\":0,\"time\":\"0x1p+0\",\"evt_step\":\"0x1p+1\"", 0), 0u) << s;
}

TEST(TraceWriter, ValueFormats) {
    DigitalNodeType d;
    const char* states = "01U";
    const char* strengths = "srzu";
    for (int st = 0; st < 3; ++st)
        for (int sg = 0; sg < 4; ++sg) {
            EventValue v;
            v.digital.state = static_cast<DigitalState>(st);
            v.digital.strength = static_cast<DigitalStrength>(sg);
            const std::string expect = std::string("\"") + states[st] + strengths[sg] + "\"";
            EXPECT_EQ(EventTraceWriter::format_value(d, v), expect);
        }
    EventValue bad;
    bad.digital.state = static_cast<DigitalState>(5);
    bad.digital.strength = static_cast<DigitalStrength>(9);
    EXPECT_EQ(EventTraceWriter::format_value(d, bad), "\"??\"");
    EXPECT_EQ(EventTraceWriter::json_double(1.0), "\"0x1p+0\"");
    EXPECT_EQ(EventTraceWriter::json_double(-0.0), "\"-0x0p+0\"");
    EXPECT_EQ(EventTraceWriter::json_double(0.1), "\"0x1.999999999999ap-4\"");
    EXPECT_EQ(EventTraceWriter::json_string("a\"b\\c\n"), "\"a\\\"b\\\\c\\u000a\"");
}

// The same writer calls produce the same bytes in two threads, each into
// its own file, and read_trace reads a written file back unchanged.
TEST(TraceWriter, TwoWritersInTwoThreads) {
    const std::string pa = tmp_path("ta"), pb = tmp_path("tb");
    auto job = [](const std::string& path, int n) {
        EventTraceWriter w(path);
        for (int i = 0; i < n; ++i) {
            w.put_iter_pass(i);
            w.put_accept(i * 0.5);
        }
        w.put_marker(n == 1000 ? "a" : "b", n);
    };
    std::thread ta(job, pa, 1000), tb(job, pb, 1500);
    ta.join();
    tb.join();
    const auto ra = et::read_trace(pa);
    const auto rb = et::read_trace(pb);
    ASSERT_EQ(ra.size(), 2001u);
    ASSERT_EQ(rb.size(), 3001u);
    for (std::size_t i = 0; i < ra.size(); ++i) EXPECT_EQ(ra[i].seq(), static_cast<long>(i));
    for (std::size_t i = 0; i < rb.size(); ++i) EXPECT_EQ(rb[i].seq(), static_cast<long>(i));
    EXPECT_EQ(ra.back()["what"].str(), "a");
    EXPECT_EQ(rb.back()["what"].str(), "b");
    EXPECT_EQ(rb.back()["rc"].integer(), 1500);
    fs::remove(pa);
    fs::remove(pb);
}

TEST(TraceWriter, ReadTraceReadsAWrittenFileBackUnchanged) {
    const std::string p = tmp_path("rt");
    {
        EventTraceWriter w(p);
        w.put_set_break(1e-9, 0.0, "insert", 2, 1.5, 1e30);
        w.put_trunc(2, 1e-12, 2.5e-12);
        w.put_dc_output(3, 1, "\"1s\"", true, nullptr);
    }
    const auto recs = et::read_trace(p);
    ASSERT_EQ(recs.size(), 3u);
    EXPECT_EQ(recs[0].type(), "set_break");
    EXPECT_EQ(recs[0]["time"].real(), 1e-9);
    EXPECT_EQ(recs[0]["brk1"].real(), 1e30);
    EXPECT_EQ(recs[0]["index"].integer(), 2);
    EXPECT_EQ(recs[1]["newdelta"].real(), 2.5e-12);
    EXPECT_EQ(recs[2]["val"].str(), "1s");
    EXPECT_TRUE(recs[2]["inst"].is_null());
    fs::remove(p);
}

TEST(TraceWriter, UnopenablePathIsNotOk) {
    EventTraceWriter w("/nonexistent-dir-for-neospice/x.jsonl");
    EXPECT_FALSE(w.ok());
    w.put_accept(1.0);  // must not crash
    EXPECT_FALSE(w.ok());
}

// -------------------------------------------- kernel-reading sink methods
namespace {

class FnModel final : public EventModel {
public:
    std::function<void(CallContext&)> fn;
    void call(CallContext& ctx) const override {
        if (fn) fn(ctx);
    }
};

// A buffer ("a" in, "b" out) with delay 1e-9 and an inverter ("b" in, "c" out).
struct Net {
    NodeTypeRegistry types;
    EventKernel k{types};
    std::deque<MifInstance> insts;
    std::deque<FnModel> models;

    void add(const std::string& name, const std::string& in, const std::string& out, bool inv) {
        models.emplace_back();
        models.back().fn = [inv](CallContext& c) {
            Digital d = c.input_digital(0, 0);
            if (inv) DigitalNodeType::invert(d);
            c.output_digital(1, 0) = d;
            c.output_delay(1, 0) = 1e-9;
        };
        insts.emplace_back();
        MifInstance& inst = insts.back();
        inst.name = name;
        inst.model = &models.back();
        inst.event_driven = true;
        for (int c = 0; c < 2; ++c) {
            MifConnData conn;
            conn.name = c == 0 ? "in" : "out";
            conn.is_null = false;
            conn.is_input = c == 0;
            conn.is_output = c == 1;
            conn.size = 1;
            MifPortData port;
            port.type = MifPortType::Digital;
            port.pos_node_str = c == 0 ? in : out;
            conn.port.push_back(port);
            inst.conn.push_back(std::move(conn));
        }
        for (int c = 0; c < 2; ++c)
            EXPECT_EQ(k.register_terminal(inst, inst.conn[static_cast<std::size_t>(c)].port[0].pos_node_str,
                                          "d", c, 0), "");
    }
};

}  // namespace

TEST(TraceWriter, KernelHeaderAndIterationRecords) {
    Net n;
    n.add("a1", "a", "b", false);
    n.add("a2", "b", "c", true);
    ASSERT_EQ(n.k.init(), 0);
    ASSERT_EQ(n.k.setup("tran"), 0);
    const std::string p = tmp_path("kernel");
    {
        EventTraceWriter w(p);
        n.k.set_trace_sink(&w);
        w.write_header(n.k, "tran");
        n.k.op_save(false, 0.0);
        n.k.mif().circuit.anal_type = Analysis::Tran;
        n.k.host().mode = ckt_mode::kTran;
        n.k.op_mark_first_call();
        EXPECT_EQ(n.k.iterate(), 0);
        w.write_history(n.k, "tran", 0);
        n.k.set_trace_sink(nullptr);
    }
    const auto recs = et::read_trace(p);
    fs::remove(p);
    ASSERT_GT(recs.size(), 8u);
    // analysis, then 3 nodes, 2 insts, 2 outputs.
    EXPECT_EQ(recs[0].type(), "analysis");
    EXPECT_EQ(recs[0]["name"].str(), "tran");
    EXPECT_EQ(recs[0]["num_insts"].integer(), 2);
    EXPECT_EQ(recs[0]["num_nodes"].integer(), 3);
    EXPECT_EQ(recs[0]["num_outputs"].integer(), 2);
    EXPECT_EQ(recs[0]["num_ports"].integer(), 4);
    EXPECT_EQ(recs[0]["op_alternate"].boolean(), true);
    EXPECT_EQ(recs[1].type(), "node");
    EXPECT_EQ(recs[1]["name"].str(), "a");
    EXPECT_EQ(recs[1]["type"].str(), "d");
    EXPECT_EQ(recs[4].type(), "inst");
    EXPECT_EQ(recs[4]["name"].str(), "a1");
    EXPECT_FALSE(recs[4]["analog"].boolean());
    EXPECT_FALSE(recs[4]["hybrid"].boolean());
    EXPECT_EQ(recs[6].type(), "output");
    EXPECT_EQ(recs[6]["inst_name"].str(), "a1");
    EXPECT_EQ(recs[6]["conn"].str(), "out");
    EXPECT_EQ(recs[6]["node"].integer(), 1);

    std::set<std::string> kinds;
    for (std::size_t i = 0; i < recs.size(); ++i) {
        EXPECT_EQ(recs[i].seq(), static_cast<long>(i));
        kinds.insert(recs[i].type());
    }
    for (const char* k : {"iter_begin", "iter_pass", "inst_call", "post_output", "iter_end",
                          "history"})
        EXPECT_TRUE(kinds.count(k)) << k;
    for (const auto& r : recs) {
        if (r.type() == "iter_begin") {
            EXPECT_EQ(r["anal"].str(), "TRAN");
            EXPECT_EQ(r["mode"].integer(), ckt_mode::kTran);
        } else if (r.type() == "inst_call") {
            EXPECT_EQ(r["call"].str(), "EVENT");
            EXPECT_EQ(r["anal"].str(), "TRAN");
        } else if (r.type() == "post_output") {
            EXPECT_EQ(r["src"].str(), "output");
            EXPECT_EQ(r["time"].real(), 1e-9);
            EXPECT_EQ(r["val"].str().size(), 2u);
        } else if (r.type() == "history") {
            EXPECT_EQ(r["nodes"].array().size(), 3u);
            EXPECT_EQ(r["nodes"].array()[0]["entries"].array().size(), 1u);
        }
    }
}
