// TranEventHooks: the XSPICE blocks of ngspice 47's DCtran
// (spicelib/analysis/dctran.c) on small scripted kernels, CKTsetBreak /
// CKTclrBreak against the set_break and clr_break records of every
// transient golden, and the per-model flag of design decision D4.
#include <gtest/gtest.h>

#include "core/timestep.hpp"
#include "core/tran_event_hooks.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/models/digital/factory.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"
#include "parser/tokenizer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;
namespace fs = std::filesystem;

namespace {

constexpr double kMinBreak = 1e-3;
constexpr double kFinal = 100.0;

class FnModel final : public EventModel {
public:
    std::function<void(CallContext&)> fn;
    std::vector<AnalogStateBlock> layout;
    void call(CallContext& ctx) const override {
        if (fn) fn(ctx);
    }
    std::vector<AnalogStateBlock> analog_state_layout(const MifInstance&) const override {
        return layout;
    }
};

// What the sink saw, one line per record.
struct Log : EventTraceSink {
    std::vector<std::string> lines;
    static std::string g(double d) {
        char b[64];
        std::snprintf(b, sizeof b, "%.17g", d);
        return b;
    }
    void inst_call(const EventKernel&, const MifInstance& inst, CallType t,
                   const MifCircuitData& cm) override {
        lines.push_back("call " + inst.name + (t == CallType::StepPending ? "*" : "") +
                        " time=" + g(cm.time) + " t0=" + g(cm.t[0]) + " t1=" + g(cm.t[1]));
    }
    void iter_begin(const EventKernel&) override { lines.push_back("iter_begin"); }
    void step_event(const EventKernel& k, const char* kind, double time, double delta) override {
        lines.push_back(std::string(kind) + "_event time=" + g(time) +
                        " evt_step=" + g(k.mif().circuit.evt_step) + " delta=" + g(delta) +
                        " bp_current=" + g(k.mif().breakpoint.current) +
                        " bp_last=" + g(k.mif().breakpoint.last));
    }
    void hybrids(const EventKernel& k, int called, int num, const MifInstance* rej) override {
        lines.push_back("hybrids time=" + g(k.host().time) + " evt_step=" +
                        g(k.mif().circuit.evt_step) + " called=" + std::to_string(called) + "/" +
                        std::to_string(num) + " reject=" + (rej ? rej->name : "-"));
    }
    void backup(const EventKernel& k, double t) override {
        lines.push_back("backup " + g(t) + " ckt_time=" + g(k.host().time) +
                        " delta=" + g(k.host().delta));
    }
    void accept(const EventKernel& k, double t) override {
        lines.push_back("accept " + g(t) + " ckt_time=" + g(k.host().time));
    }
    void set_break(double time, double ckt_time, const char* result, int index, double b0,
                   double b1) override {
        lines.push_back("set_break " + g(time) + " ckt_time=" + g(ckt_time) + " " + result + " " +
                        std::to_string(index) + " brk=" + g(b0) + "," + g(b1));
    }
    void clr_break(double removed, double ckt_time, double b0, double b1) override {
        lines.push_back("clr_break " + g(removed) + " ckt_time=" + g(ckt_time) + " brk=" + g(b0) +
                        "," + g(b1));
    }
    void temp_bkpt(int inst, double time, int rc, const char* reason, double cur) override {
        lines.push_back("temp_bkpt " + std::to_string(inst) + " " + g(time) + " rc=" +
                        std::to_string(rc) + " " + reason + " bp_current=" + g(cur));
    }
    void perm_bkpt(int inst, double time, const char* path) override {
        lines.push_back("perm_bkpt " + std::to_string(inst) + " " + g(time) + " " + path);
    }
    std::vector<std::string> take() {
        std::vector<std::string> out;
        out.swap(lines);
        return out;
    }
    // The records whose line starts with `prefix`.
    std::vector<std::string> only(const std::string& prefix) const {
        std::vector<std::string> out;
        for (const std::string& l : lines)
            if (l.compare(0, prefix.size(), prefix) == 0) out.push_back(l);
        return out;
    }
};

std::string g(double d) { return Log::g(d); }

// A scripted circuit: instances with "@n" analog ports (a hybrid has one)
// and digital ports, a breakpoint table {0, kFinal}, and the hooks.
struct Bench {
    NodeTypeRegistry types;
    EventKernel k{types};
    std::deque<MifInstance> insts;
    std::deque<FnModel> models;
    Log log;
    BreakpointTable table;
    std::unique_ptr<TranEventHooks> hooks;

    Bench() { table.init(kFinal, kMinBreak); }

    MifInstance& add(const std::string& name, std::vector<std::string> in,
                     std::vector<std::string> out, std::function<void(CallContext&)> fn = {}) {
        models.emplace_back();
        // Outputs unchanged unless the script says otherwise: these models
        // post no output events.
        models.back().fn = [fn = std::move(fn)](CallContext& c) {
            for (int i = 0; i < c.instance().num_conn(); ++i) {
                if (!c.conn(i).is_output) continue;
                for (int p = 0; p < c.port_size(i); ++p)
                    if (c.port(i, p).type == MifPortType::Digital) c.output_changed(i, p) = false;
            }
            if (fn) fn(c);
        };
        insts.emplace_back();
        MifInstance& inst = insts.back();
        inst.name = name;
        inst.model = &models.back();
        auto conn = [&](const char* cname, bool is_in, std::vector<std::string> nodes) {
            MifConnData c;
            c.name = cname;
            c.is_null = false;
            c.is_input = is_in;
            c.is_output = !is_in;
            c.size = static_cast<int>(nodes.size());
            for (std::string n : nodes) {
                MifPortData port;
                if (n[0] == '@') {
                    port.type = MifPortType::Voltage;
                    inst.analog = true;
                    n = n.substr(1);
                } else {
                    port.type = MifPortType::Digital;
                    inst.event_driven = true;
                }
                port.pos_node_str = n;
                c.port.push_back(port);
            }
            inst.conn.push_back(std::move(c));
        };
        conn("in", true, std::move(in));
        conn("out", false, std::move(out));
        for (int c = 0; c < inst.num_conn(); ++c)
            for (int p = 0; p < inst.conn[static_cast<std::size_t>(c)].size; ++p) {
                const MifPortData& port =
                    inst.conn[static_cast<std::size_t>(c)].port[static_cast<std::size_t>(p)];
                if (port.type == MifPortType::Digital)
                    EXPECT_EQ(k.register_terminal(inst, port.pos_node_str, "d", c, p), "");
            }
        return inst;
    }

    // EVTinit, EVTsetup, the hooks, the OP blocks and EVTop_save, as DCtran
    // runs them before its first time step.
    void start() {
        ASSERT_EQ(k.init(), 0);
        ASSERT_EQ(k.setup("tran"), 0);
        k.set_trace_sink(&log);
        TranHostConfig cfg;
        cfg.min_break = kMinBreak;
        cfg.step = 1.0;
        cfg.final_time = kFinal;
        hooks = std::make_unique<TranEventHooks>(k, table, cfg);
        hooks->begin_op();
        k.op_save(false, 0.0);
        hooks->end_op();
        log.take();
    }

    // An inst event for instance `i` at `t`, as an ANALOG call queues it.
    void queue(int i, double t) {
        MifInfo& mif = k.mif();
        mif.circuit.call_type = CallType::Analog;
        const double saved = mif.circuit.evt_step;
        mif.circuit.evt_step = 0.0;
        ASSERT_EQ(k.event_queue(insts[static_cast<std::size_t>(i)], t), kMifOk);
        mif.circuit.evt_step = saved;
    }
};

const long kTranPred = ckt_mode::kTran | ckt_mode::kInitPred;

}  // namespace

// ------------------------------------------------------------- OP blocks

TEST(TranEventHooks, BeginOpSetsDcAndRamptimeBreakpoint) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    ASSERT_EQ(b.k.init(), 0);
    ASSERT_EQ(b.k.setup("tran"), 0);
    b.k.set_trace_sink(&b.log);
    b.k.mif().circuit.anal_type = Analysis::Tran;
    b.k.mif().circuit.anal_init = false;
    b.k.host().time = 7.0;
    b.k.host().delta = 3.0;
    TranHostConfig cfg;
    cfg.min_break = kMinBreak;
    cfg.init_time = 2.0;
    cfg.step = 0.5;
    cfg.final_time = kFinal;
    cfg.temp = 310.0;
    cfg.ramptime = 4.0;
    TranEventHooks hooks(b.k, b.table, cfg);
    EXPECT_EQ(b.k.analog_services(), &hooks.services());
    hooks.begin_op();
    // dctran.c:171-176
    EXPECT_EQ(b.k.mif().circuit.anal_type, Analysis::Dc);
    EXPECT_TRUE(b.k.mif().circuit.anal_init);
    // dctran.c:193-194 and the fixed fields.
    const HostState& h = b.k.host();
    EXPECT_EQ(h.time, 0.0);
    EXPECT_EQ(h.delta, 0.0);
    EXPECT_EQ(h.min_break, kMinBreak);
    EXPECT_EQ(h.init_time, 2.0);
    EXPECT_EQ(h.step, 0.5);
    EXPECT_EQ(h.final_time, kFinal);
    EXPECT_EQ(h.temp, 310.0);
    EXPECT_TRUE(h.has_breaks);
    // dctran.c:217-221: CKTsetBreak(ramptime), inserted before the final time.
    EXPECT_EQ(b.log.take(), (std::vector<std::string>{"set_break 4 ckt_time=0 insert 1 brk=0,4"}));
    EXPECT_EQ(b.table.entries(), (std::vector<double>{0.0, 4.0, kFinal}));
    EXPECT_EQ(h.breaks[0], 0.0);
    EXPECT_EQ(h.breaks[1], 4.0);
}

TEST(TranEventHooks, BeginOpWithoutRamptimeSetsNoBreakpoint) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    EXPECT_EQ(b.table.entries(), (std::vector<double>{0.0, kFinal}));
}

TEST(TranEventHooks, EndOpSetsTranAndInfiniteTempBreakpoint) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    // dctran.c:270-281
    EXPECT_EQ(b.k.mif().circuit.anal_type, Analysis::Tran);
    EXPECT_TRUE(b.k.mif().circuit.anal_init);
    EXPECT_EQ(b.k.mif().breakpoint.current, 1.0e30);
    EXPECT_EQ(b.k.mif().breakpoint.last, 1.0e30);
}

TEST(TranEventHooks, DestructorDetachesServices) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    EXPECT_NE(b.k.analog_services(), nullptr);
    b.hooks.reset();
    EXPECT_EQ(b.k.analog_services(), nullptr);
}

// --------------------------------------------------------------- resume

TEST(TranEventHooks, OrderAfterTempBreak) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    // dctran.c:483-485: AlmostEqualUlps(CKTtime, breakpoint.last, 100).
    b.k.mif().breakpoint.last = 3.0;
    EXPECT_EQ(b.hooks->order_after_temp_break(3.0, 2), 1);
    EXPECT_EQ(b.hooks->order_after_temp_break(std::nextafter(3.0, 4.0), 2), 1);
    double far = 3.0;
    for (int i = 0; i < 101; ++i) far = std::nextafter(far, 4.0);
    EXPECT_EQ(b.hooks->order_after_temp_break(far, 2), 2);
    b.k.mif().breakpoint.last = 1.0e30;
    EXPECT_EQ(b.hooks->order_after_temp_break(3.0, 2), 2);
}

TEST(TranEventHooks, ForceTempBreak) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    MifInfo& mif = b.k.mif();
    // dctran.c:553-558: time + delta reaches the temporary breakpoint.
    mif.breakpoint.current = 5.0;
    double delta = 4.0, save = 9.0;
    b.hooks->force_temp_break(2.0, delta, save);
    EXPECT_EQ(save, 4.0);
    EXPECT_EQ(delta, 3.0);
    EXPECT_EQ(mif.breakpoint.last, 5.0);
    // Exactly at it (>=).
    delta = 3.0;
    b.hooks->force_temp_break(2.0, delta, save);
    EXPECT_EQ(delta, 3.0);
    EXPECT_EQ(save, 3.0);
    // dctran.c:559-562: before it.
    delta = 1.0;
    save = 7.0;
    b.hooks->force_temp_break(2.0, delta, save);
    EXPECT_EQ(delta, 1.0);
    EXPECT_EQ(save, 7.0);
    EXPECT_EQ(mif.breakpoint.last, 1.0e30);
}

// ---------------------------------------------------------- event phase

// dctran.c:617-645 with one pass: the event at 2 runs, the model asks for a
// temporary breakpoint at 6 and delta is cut from 10 to 6.
TEST(TranEventHooks, EventPhaseCutsAtTempBreakpoint) {
    Bench b;
    b.add("a1", {"@x"}, {"p"}, [](CallContext& c) {
        if (c.call_type() == CallType::EventDriven) c.analog_set_temp_bkpt(6.0);
    });
    b.start();
    b.queue(0, 2.0);
    double delta = 10.0, save = 0.0;
    b.hooks->event_phase(0.0, delta, save, kTranPred);
    EXPECT_EQ(delta, 6.0);
    EXPECT_EQ(save, 10.0);
    EXPECT_EQ(b.k.mif().breakpoint.last, 6.0);
    EXPECT_EQ(b.k.host().delta, 6.0);
    EXPECT_EQ(b.log.only("tran_event"),
              (std::vector<std::string>{"tran_event time=0 evt_step=2 delta=6 bp_current=6 bp_last=6"}));
}

// A temporary breakpoint before CKTtime + CKTminBreak sets
// breakpoint.current but cuts nothing (dctran.c:635).
TEST(TranEventHooks, EventPhaseIgnoresBreakpointBeforeMinBreak) {
    Bench b;
    b.add("a1", {"@x"}, {"p"}, [](CallContext& c) {
        if (c.call_type() == CallType::EventDriven) c.analog_set_temp_bkpt(4.0);
    });
    b.start();
    b.queue(0, 6.0);
    double delta = 10.0, save = 0.5;
    // CKTtime 5: the request at 4 is after CKTtime - CKTdelta + minBreak and
    // more than minBreak from CKTtime, so cm.c accepts it.
    b.hooks->event_phase(5.0, delta, save, kTranPred);
    EXPECT_EQ(delta, 10.0);
    EXPECT_EQ(save, 0.5);
    EXPECT_EQ(b.k.mif().breakpoint.current, 4.0);
    EXPECT_EQ(b.log.only("temp_bkpt"),
              (std::vector<std::string>{"temp_bkpt 0 4 rc=0 set bp_current=4"}));
}

// A permanent breakpoint at exactly evt_step cuts (>= evt_step,
// dctran.c:629-640).
TEST(TranEventHooks, EventPhaseCutsAtPermanentBreakpointAtEvtStep) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    b.hooks->set_break(2.0);
    b.hooks->clr_break();  // {2, 100}
    b.queue(0, 2.0);
    b.log.take();
    double delta = 10.0, save = 0.0;
    b.hooks->event_phase(0.0, delta, save, kTranPred);
    EXPECT_EQ(delta, 2.0);
    EXPECT_EQ(save, 10.0);
    EXPECT_EQ(b.k.mif().breakpoint.last, 2.0);
}

// A permanent breakpoint between CKTtime + minBreak and evt_step is not a
// cut (breakpoint.current < evt_step).
TEST(TranEventHooks, EventPhaseIgnoresBreakpointBeforeEvtStep) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    b.hooks->set_break(1.0);
    b.hooks->clr_break();  // {1, 100}
    b.queue(0, 2.0);
    double delta = 10.0, save = 0.25;
    b.hooks->event_phase(0.0, delta, save, kTranPred);
    EXPECT_EQ(delta, 10.0);
    EXPECT_EQ(save, 0.25);
    EXPECT_EQ(b.k.mif().breakpoint.current, 1.0);
}

// A permanent breakpoint within minBreak of CKTtime does not become the
// temporary one (dctran.c:630).
TEST(TranEventHooks, EventPhaseSkipsPermanentBreakpointNearTime) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    b.hooks->set_break(5.0005);
    b.hooks->clr_break();  // {5.0005, 100}
    b.queue(0, 7.0);
    double delta = 10.0, save = 0.0;
    b.hooks->event_phase(5.0, delta, save, kTranPred);
    EXPECT_EQ(delta, 10.0);
    EXPECT_EQ(b.k.mif().breakpoint.current, 1e30);
}

// Several passes, each cutting further; a later pass sees the cut delta in
// T(0) = CKTtime + CKTdelta (evtload.c:138-140).
TEST(TranEventHooks, EventPhaseSuccessiveCuts) {
    Bench b;
    std::vector<std::string> seen;
    int pass = 0;
    b.add("a1", {"@x"}, {"p"}, [&](CallContext& c) {
        if (c.call_type() != CallType::EventDriven) return;
        seen.push_back("time=" + g(c.time()) + " t0=" + g(c.t(0)) + " t1=" + g(c.t(1)));
        ++pass;
        if (pass == 1) c.analog_set_temp_bkpt(18.0);
        if (pass == 2) c.analog_set_temp_bkpt(15.0);
    });
    b.start();
    b.queue(0, 12.0);
    b.queue(0, 14.0);
    b.queue(0, 16.0);
    double delta = 10.0, save = 0.0;
    b.hooks->event_phase(10.0, delta, save, kTranPred);
    // Pass 1 at 12 cuts to 8 (18 - 10); pass 2 at 14 cuts to 5 (15 - 10);
    // the event at 16 is after 10 + 5 and stays queued.
    EXPECT_EQ(delta, 5.0);
    EXPECT_EQ(save, 8.0);
    EXPECT_EQ(b.k.mif().breakpoint.last, 15.0);
    EXPECT_EQ(seen, (std::vector<std::string>{"time=12 t0=20 t1=10", "time=14 t0=18 t1=10"}));
    EXPECT_EQ(b.log.only("tran_event"),
              (std::vector<std::string>{
                  "tran_event time=10 evt_step=12 delta=8 bp_current=18 bp_last=18",
                  "tran_event time=10 evt_step=14 delta=5 bp_current=15 bp_last=15"}));
    EXPECT_EQ(b.k.next_time(), 16.0);
}

// cm_analog_set_temp_bkpt during the event phase measures "last accepted
// time" as CKTtime - CKTdelta with the current, possibly cut, delta
// (cm.c:429). Pass 1 asks for 12 and cuts delta from 10 to 2; pass 2 asks
// for 7, which is after 10 - 10 + minBreak but before 10 - 2 + minBreak.
TEST(TranEventHooks, TempBreakpointUsesCutDelta) {
    Bench b;
    int pass = 0;
    b.add("a1", {"@x"}, {"p"}, [&](CallContext& ctx) {
        if (ctx.call_type() != CallType::EventDriven) return;
        ++pass;
        if (pass == 1) ctx.analog_set_temp_bkpt(12.0);
        if (pass == 2) ctx.analog_set_temp_bkpt(7.0);
    });
    b.start();
    b.queue(0, 11.0);
    b.queue(0, 11.5);
    double delta = 10.0, save = 0.0;
    b.hooks->event_phase(10.0, delta, save, kTranPred);
    EXPECT_EQ(delta, 2.0);
    EXPECT_EQ(b.log.only("temp_bkpt"),
              (std::vector<std::string>{"temp_bkpt 0 12 rc=0 set bp_current=12",
                                        "temp_bkpt 0 7 rc=1 before_accepted bp_current=1e+30"}));
}

// dctran.c:612-613: at time 0 with op_alternate false, one EVTiter before
// the loop; with op_alternate true none.
TEST(TranEventHooks, EventPhaseTimeZeroIterUnderNoOpAlter) {
    for (bool alternate : {true, false}) {
        Bench b;
        b.add("a1", {"@x"}, {"p"});
        b.start();
        b.k.options().op_alternate = alternate;
        b.queue(0, 50.0);
        double delta = 1.0, save = 0.0;
        b.hooks->event_phase(0.0, delta, save, kTranPred);
        EXPECT_EQ(b.log.only("iter_begin").size(), alternate ? 0u : 1u);
        EXPECT_TRUE(b.log.only("tran_event").empty());
        // Not at time 0: no EVTiter either way.
        b.log.take();
        b.hooks->event_phase(1.0, delta, save, kTranPred);
        EXPECT_TRUE(b.log.only("iter_begin").empty());
    }
}

// ------------------------------------------------------------- attempts

TEST(TranEventHooks, BeginAttemptPublishesAndResets) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    b.k.mif().breakpoint.current = 3.0;
    const double old[7] = {0.5, 0.25, 0.125, 1, 1, 1, 1};
    b.hooks->begin_attempt(4.5, 0.5, old, ckt_mode::kTran | ckt_mode::kInitTran);
    // dctran.c:692, 704-706
    EXPECT_EQ(b.k.mif().breakpoint.current, 1.0e30);
    EXPECT_EQ(b.k.mif().circuit.evt_step, 4.5);
    const HostState& h = b.k.host();
    EXPECT_EQ(h.time, 4.5);
    EXPECT_EQ(h.delta, 0.5);
    EXPECT_EQ(h.delta_old[0], 0.5);
    EXPECT_EQ(h.delta_old[2], 0.125);
    EXPECT_EQ(h.mode, ckt_mode::kTran | ckt_mode::kInitTran);
}

TEST(TranEventHooks, PastBreakpointAndRetreat) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    MifInfo& mif = b.k.mif();
    mif.breakpoint.current = 4.25;
    // dctran.c:745
    EXPECT_TRUE(b.hooks->past_breakpoint(4.5));
    EXPECT_FALSE(b.hooks->past_breakpoint(4.25));
    // dctran.c:751-761
    double time = 4.5, delta = 0.5, save = 0.0;
    int order = 2;
    long mode = ckt_mode::kUic | ckt_mode::kTran | ckt_mode::kInitPred;
    b.hooks->retreat_to_breakpoint(time, delta, save, order, false, mode);
    EXPECT_EQ(save, 0.5);
    EXPECT_EQ(time, 4.0);
    EXPECT_EQ(delta, 0.25);
    EXPECT_EQ(mif.breakpoint.last, 4.25);
    EXPECT_EQ(order, 1);
    EXPECT_EQ(mode, ckt_mode::kUic | ckt_mode::kTran | ckt_mode::kInitPred);
    // First time point: back to MODEINITTRAN, keeping UIC.
    time = 4.5;
    delta = 0.5;
    b.hooks->retreat_to_breakpoint(time, delta, save, order, true, mode);
    EXPECT_EQ(mode, ckt_mode::kUic | ckt_mode::kTran | ckt_mode::kInitTran);
}

// STEP_PENDING calls see T(0) = CKTtime and T(1) = CKTtime - CKTdeltaOld[0]
// (evtload.c:135-137); the loop stops at the first hybrid that leaves the
// temporary breakpoint before CKTtime (evtcall_hybrids.c:77-85).
TEST(TranEventHooks, CallHybridsStopsAtFirstRejecter) {
    Bench b;
    b.add("h1", {"@x"}, {"p"});
    b.add("h2", {"@y"}, {"q"}, [](CallContext& c) {
        if (c.call_type() == CallType::EventDriven) c.analog_set_temp_bkpt(9.0);
    });
    b.add("h3", {"@z"}, {"r"});
    b.start();
    const double old[7] = {1.5, 1, 1, 1, 1, 1, 1};
    b.hooks->begin_attempt(10.0, 2.0, old, kTranPred);
    EXPECT_TRUE(b.hooks->call_hybrids(10.0, 2.0, old, kTranPred));
    EXPECT_EQ(b.k.mif().circuit.evt_step, 10.0);
    EXPECT_EQ(b.log.only("call"),
              (std::vector<std::string>{"call h1* time=10 t0=10 t1=8.5",
                                        "call h2* time=10 t0=10 t1=8.5"}));
    EXPECT_EQ(b.log.only("hybrids"),
              (std::vector<std::string>{"hybrids time=10 evt_step=10 called=2/3 reject=h2"}));
    EXPECT_EQ(b.log.only("temp_bkpt"),
              (std::vector<std::string>{"temp_bkpt 1 9 rc=0 set bp_current=9"}));
}

TEST(TranEventHooks, CallHybridsAllAccept) {
    Bench b;
    b.add("h1", {"@x"}, {"p"});
    b.add("g1", {"p"}, {"q"});
    b.start();
    const double old[7] = {2, 1, 1, 1, 1, 1, 1};
    b.hooks->begin_attempt(10.0, 2.0, old, kTranPred);
    EXPECT_FALSE(b.hooks->call_hybrids(10.0, 2.0, old, kTranPred));
    EXPECT_EQ(b.log.only("hybrids"),
              (std::vector<std::string>{"hybrids time=10 evt_step=10 called=1/1 reject=-"}));
}

// dctran.c:812: without hybrids EVTcall_hybrids is not called.
TEST(TranEventHooks, CallHybridsWithoutHybrids) {
    Bench b;
    b.add("g1", {"p"}, {"q"});
    b.start();
    const double old[7] = {2, 1, 1, 1, 1, 1, 1};
    b.hooks->begin_attempt(10.0, 2.0, old, kTranPred);
    EXPECT_FALSE(b.hooks->call_hybrids(10.0, 2.0, old, kTranPred));
    EXPECT_TRUE(b.log.only("hybrids").empty());
    EXPECT_TRUE(b.log.only("call").empty());
}

// dctran.c:933 and 420-425.
TEST(TranEventHooks, BackupAndAccept) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    b.hooks->accept(0.0, ckt_mode::kTran | ckt_mode::kInitTran);
    b.hooks->backup(4.0, 0.25, kTranPred);
    EXPECT_EQ(b.log.take(), (std::vector<std::string>{"accept 0 ckt_time=0",
                                                      "backup 4.25 ckt_time=4 delta=0.25"}));
    EXPECT_EQ(b.k.host().time, 4.0);
    EXPECT_EQ(b.k.host().delta, 0.25);
    b.hooks->accept(4.25, kTranPred);
    EXPECT_EQ(b.log.take(), (std::vector<std::string>{"accept 4.25 ckt_time=4.25"}));
    EXPECT_EQ(b.k.host().mode, kTranPred);
}

// ------------------------------------------------------------ CKTsetBreak

TEST(TranBreakServices, SetBreakResults) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    TranEventHooks& h = *b.hooks;
    b.k.host().time = 1.0;
    EXPECT_EQ(h.set_break(1.0), 0);                           // now
    EXPECT_EQ(h.set_break(50.0), 0);                          // insert at 1
    EXPECT_EQ(h.set_break(49.9995), 0);                       // replace 50
    EXPECT_EQ(h.set_break(50.0), 0);                          // skip (after 49.9995)
    EXPECT_EQ(h.set_break(100.0005), 0);                      // skip_end
    EXPECT_EQ(h.set_break(200.0), 0);                         // append
    EXPECT_EQ(b.log.take(),
              (std::vector<std::string>{
                  "set_break 1 ckt_time=1 now -1 brk=0,100",
                  "set_break 50 ckt_time=1 insert 1 brk=0,50",
                  "set_break 49.999499999999998 ckt_time=1 replace 1 brk=0,49.999499999999998",
                  "set_break 50 ckt_time=1 skip -1 brk=0,49.999499999999998",
                  "set_break 100.0005 ckt_time=1 skip_end -1 brk=0,49.999499999999998",
                  "set_break 200 ckt_time=1 append 3 brk=0,49.999499999999998"}));
    EXPECT_EQ(b.table.entries(), (std::vector<double>{0.0, 49.9995, kFinal, 200.0}));
    h.clr_break();
    EXPECT_EQ(b.log.take(), (std::vector<std::string>{"clr_break 0 ckt_time=1 brk=49.999499999999998,100"}));
    EXPECT_EQ(b.k.host().breaks[0], 49.9995);
    EXPECT_EQ(b.k.host().breaks[1], kFinal);
}

// cktsetbk.c:39-42: a time in the past is E_INTERN with the panic message.
TEST(TranBreakServices, SetBreakInThePast) {
    Bench b;
    b.add("a1", {"@x"}, {"p"});
    b.start();
    b.k.host().time = 5.0;
    EXPECT_EQ(b.hooks->set_break(4.0), 1);  // E_INTERN == E_PANIC == 1
    EXPECT_EQ(b.log.take(), (std::vector<std::string>{"set_break 4 ckt_time=5 past -1 brk=0,100"}));
    ASSERT_FALSE(b.k.diagnostics().empty());
    EXPECT_TRUE(b.k.diagnostics().back().to_stderr);
    EXPECT_EQ(b.k.diagnostics().back().text, "Panic: breakpoint in the past - HELP!\n");
    EXPECT_EQ(b.table.entries(), (std::vector<double>{0.0, kFinal}));
}

// cm_analog_set_perm_bkpt (cm.c:468-483) with the patch's records: "set"
// goes through CKTsetBreak, "temp" through cm_analog_set_temp_bkpt.
TEST(TranBreakServices, PermBreakpointRecords) {
    Bench b;
    b.add("a1", {"@x"}, {"p"}, [](CallContext& c) {
        if (c.call_type() != CallType::EventDriven) return;
        c.analog_set_perm_bkpt(30.0);
        c.analog_set_perm_bkpt(c.time());
    });
    b.start();
    b.queue(0, 2.0);
    double delta = 10.0, save = 0.0;
    b.hooks->event_phase(0.0, delta, save, kTranPred);
    // TIME 2 >= CKTtime 0 + minBreak: both go to CKTsetBreak. No cut:
    // CKTbreaks[0] is still 0, not after CKTtime + minBreak (dctran.c:630).
    EXPECT_EQ(b.log.only("perm_bkpt"),
              (std::vector<std::string>{"perm_bkpt 0 30 set", "perm_bkpt 0 2 set"}));
    EXPECT_EQ(b.log.only("set_break"),
              (std::vector<std::string>{"set_break 30 ckt_time=0 insert 1 brk=0,30",
                                        "set_break 2 ckt_time=0 insert 1 brk=0,2"}));
    EXPECT_EQ(delta, 10.0);
}

// Without analog services (outside a transient) the breakpoint records are
// not written and CKTsetBreak requests are ignored.
TEST(TranBreakServices, NoRecordsWithoutServices) {
    Bench b;
    b.add("a1", {"@x"}, {"p"}, [](CallContext& c) {
        c.analog_set_perm_bkpt(30.0);
        c.analog_set_temp_bkpt(40.0);
    });
    ASSERT_EQ(b.k.init(), 0);
    ASSERT_EQ(b.k.setup("dcop"), 0);
    b.k.set_trace_sink(&b.log);
    b.k.load(b.insts[0]);
    EXPECT_TRUE(b.log.only("perm_bkpt").empty());
    EXPECT_TRUE(b.log.only("temp_bkpt").empty());
    EXPECT_TRUE(b.log.only("set_break").empty());
}

// ----------------------------------------- set_break records of the goldens

namespace {

struct DeckTran {
    double tstep = 0.0, tstop = 0.0, tstart = 0.0, tmax = 0.0, minbreak = 0.0;
    bool ok = false;
};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The .tran line and `.options minbreak` of a deck.
DeckTran read_deck_tran(const fs::path& deck) {
    DeckTran d;
    std::ifstream in(deck);
    std::string line;
    std::getline(in, line);  // the title line
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::vector<std::string> tok;
        for (std::string t; ss >> t;) tok.push_back(t);
        if (tok.empty()) continue;
        const std::string head = lower(tok[0]);
        if (head == ".tran" && tok.size() >= 3) {
            d.tstep = parse_spice_number(tok[1]);
            d.tstop = parse_spice_number(tok[2]);
            if (tok.size() >= 4 && lower(tok[3]) != "uic") d.tstart = parse_spice_number(tok[3]);
            if (tok.size() >= 5 && lower(tok[4]) != "uic") d.tmax = parse_spice_number(tok[4]);
            d.ok = true;
        } else if (head.rfind(".opt", 0) == 0) {
            for (std::size_t i = 1; i < tok.size(); ++i) {
                const std::string t = lower(tok[i]);
                if (t.rfind("minbreak=", 0) == 0) d.minbreak = parse_spice_number(t.substr(9));
            }
        }
    }
    return d;
}

// The set_break, clr_break and analysis lines of a gzip trace, parsed.
std::vector<et::Value> breakpoint_records(const fs::path& trace) {
    std::vector<et::Value> out;
    const std::string cmd = "gzip -dc '" + trace.string() + "'";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return out;
    std::string line;
    char buf[8192];
    while (std::fgets(buf, sizeof buf, p)) {
        line += buf;
        if (line.empty() || line.back() != '\n') continue;
        if (line.find("\"r\":\"set_break\"") != std::string::npos ||
            line.find("\"r\":\"clr_break\"") != std::string::npos ||
            line.find("\"r\":\"analysis\"") != std::string::npos)
            out.push_back(et::Value::parse(line));
        line.clear();
    }
    pclose(p);
    return out;
}

// One captured record: the fields of the golden record it must equal.
struct Captured {
    std::string kind, result;
    double time = 0, ckt_time = 0, removed = 0, brk0 = 0, brk1 = 0;
    int index = 0;
};

struct Capture : EventTraceSink {
    std::vector<Captured> recs;
    void set_break(double time, double ckt_time, const char* result, int index, double b0,
                   double b1) override {
        recs.push_back({"set_break", result, time, ckt_time, 0, b0, b1, index});
    }
    void clr_break(double removed, double ckt_time, double b0, double b1) override {
        recs.push_back({"clr_break", "", 0, ckt_time, removed, b0, b1, 0});
    }
};

bool bits_equal(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

}  // namespace

// Every CKTsetBreak and CKTclrBreak of ngspice 47's DCtran in every
// transient golden, replayed in order on a BreakpointTable through
// TranBreakServices from {0, TSTOP} (dctran.c:147-154), gives the recorded
// result, slot and CKTbreaks[0..1]. CKTminBreak is 10 * CKTdelmin
// (dctran.c:163-164) with CKTdelmin = 1e-11 * CKTmaxStep (traninit.c:28-36).
TEST(TranBreakServices, GoldenSetBreakRecords) {
    const fs::path root = fs::path(TEST_CIRCUITS_DIR) / "mixed_signal";
    int decks = 0, records = 0;
    for (const char* dir : {"tran_reference", "trace_smoke", "models", "tran"}) {
        const fs::path goldens = root / dir / "goldens";
        if (!fs::is_directory(goldens)) continue;
        std::vector<fs::path> traces;
        for (const auto& e : fs::directory_iterator(goldens)) {
            const std::string name = e.path().filename().string();
            if (name.size() > 15 && name.compare(name.size() - 15, 15, ".trace.jsonl.gz") == 0)
                traces.push_back(e.path());
        }
        std::sort(traces.begin(), traces.end());
        for (const fs::path& trace : traces) {
            const std::string name = trace.filename().string();
            const std::string stem = name.substr(0, name.size() - 15);
            std::vector<et::Value> recs = breakpoint_records(trace);
            if (std::none_of(recs.begin(), recs.end(),
                             [](const et::Value& r) { return r["r"].str() != "analysis"; }))
                continue;
            fs::path deck;
            for (const fs::path& cand :
                 {root / dir / "decks" / (stem + ".cir"), root / dir / (stem + ".cir"),
                  root / dir / "examples" / (stem + ".deck"),
                  root / dir / "examples" / (stem + ".cir")})
                if (fs::exists(cand)) {
                    deck = cand;
                    break;
                }
            ASSERT_FALSE(deck.empty()) << trace;
            const DeckTran tr = read_deck_tran(deck);
            ASSERT_TRUE(tr.ok) << deck;
            double max_step = tr.tmax;
            if (max_step == 0.0)
                max_step = (tr.tstep < (tr.tstop - tr.tstart) / 50.0) ? tr.tstep
                                                                     : (tr.tstop - tr.tstart) / 50.0;
            const double delmin = 1e-11 * max_step;
            const double min_break = tr.minbreak != 0.0 ? tr.minbreak : 10.0 * delmin;

            NodeTypeRegistry types;
            EventKernel kernel(types);
            Capture cap;
            kernel.set_trace_sink(&cap);
            BreakpointTable table;
            table.init(tr.tstop, min_break);
            TranHostConfig cfg;
            cfg.min_break = min_break;
            cfg.final_time = tr.tstop;
            TranEventHooks hooks(kernel, table, cfg);
            ++decks;
            for (std::size_t i = 0; i < recs.size(); ++i) {
                const et::Value& r = recs[i];
                const std::string kind = r["r"].str();
                if (kind == "analysis") {
                    // Each DCtran starts from {0, TSTOP} (dctran.c:147-154);
                    // a .control `run` repeats the analysis.
                    table.init(tr.tstop, min_break);
                    continue;
                }
                kernel.host().time = r["ckt_time"].real();
                cap.recs.clear();
                if (kind == "set_break")
                    hooks.set_break(r["time"].real());
                else
                    hooks.clr_break();
                ASSERT_EQ(cap.recs.size(), 1u);
                const Captured& c = cap.recs[0];
                const std::string where = stem + " record n=" + std::to_string(r["n"].integer());
                ASSERT_EQ(c.kind, kind) << where;
                if (kind == "set_break") {
                    ASSERT_EQ(c.result, r["result"].str()) << where;
                    ASSERT_EQ(c.index, r["index"].integer()) << where;
                    ASSERT_TRUE(bits_equal(c.time, r["time"].real())) << where;
                } else {
                    ASSERT_TRUE(bits_equal(c.removed, r["removed"].real())) << where;
                }
                ASSERT_TRUE(bits_equal(c.ckt_time, r["ckt_time"].real())) << where;
                ASSERT_TRUE(bits_equal(c.brk0, r["brk0"].real()))
                    << where << " brk0 " << g(c.brk0) << " vs " << g(r["brk0"].real());
                ASSERT_TRUE(bits_equal(c.brk1, r["brk1"].real()))
                    << where << " brk1 " << g(c.brk1) << " vs " << g(r["brk1"].real());
                ++records;
            }
        }
    }
    // The 150 reference decks and the smoke and model goldens carry
    // breakpoint records.
    EXPECT_GE(decks, 150);
    EXPECT_GT(records, 10000);
    std::printf("checked %d set_break/clr_break records of %d goldens\n", records, decks);
}

// ------------------------------------------------------------ the D4 flag

TEST(EventReadsAnalogState, Models) {
    MifInstance dummy;
    for (const char* name : {"adc_bridge", "dac_bridge", "bidi_bridge", "d_and", "d_dff"}) {
        auto m = models::digital::make_model(name);
        ASSERT_NE(m, nullptr) << name;
        EXPECT_FALSE(m->event_reads_analog_state(dummy)) << name;
    }
    // d_osc (task 3.3) allocates no analog state (no cm_analog_alloc in
    // d_osc/cfunc.mod), so it needs no declaration.
    if (auto m = models::digital::make_model("d_osc"))
        EXPECT_FALSE(m->event_reads_analog_state(dummy));
    else
        std::printf("d_osc not registered yet\n");

    // A model with analog state that declares nothing counts as reading it.
    FnModel with_state;
    with_state.layout = {{0, 8, {}}};
    EXPECT_TRUE(with_state.event_reads_analog_state(dummy));
    FnModel without_state;
    EXPECT_FALSE(without_state.event_reads_analog_state(dummy));
}
