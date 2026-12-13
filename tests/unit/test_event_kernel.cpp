// Event kernel unit tests: setup values, limits, queues, iteration, load
// rules, state blocks, cm_event_queue, backup and accept, against the
// ngspice 47 xspice/evt sources cited per test.
#include <gtest/gtest.h>

#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/types.hpp"

#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <vector>

using namespace neospice::event;

namespace {

class FnModel final : public EventModel {
public:
    std::function<void(CallContext&)> fn;
    void call(CallContext& ctx) const override {
        if (fn) fn(ctx);
    }
};

// A connection: name, direction, and nodes. "~n" is an inverted digital
// port on n; "@n" is an analog (voltage) port.
struct Conn {
    std::string name;
    bool in;
    bool out;
    std::vector<std::string> nodes;
};
Conn IN(std::vector<std::string> n) { return {"in", true, false, std::move(n)}; }
Conn OUT(std::vector<std::string> n) { return {"out", false, true, std::move(n)}; }

struct CallLog : EventTraceSink {
    std::vector<std::string> calls;
    std::vector<std::string> events;
    void inst_call(const EventKernel&, const MifInstance& inst, CallType t, const MifCircuitData&) override {
        calls.push_back(inst.name + (t == CallType::StepPending ? "*" : ""));
    }
    void node_eval(const EventKernel& k, int node, bool equal) override {
        events.push_back("eval " + k.node_info(node).name + (equal ? "=" : "!"));
    }
    void post_inst(const EventKernel& k, int inst, double, double, const char* status) override {
        events.push_back("post_inst " + k.instance(inst).name + " " + status);
    }
    void post_output(const EventKernel&, int out, int, double, double t, bool splice, double,
                     const char* src) override {
        events.push_back("post_output " + std::to_string(out) + " " + std::to_string(t) +
                         (splice ? " splice " : " ") + src);
    }
};

struct Net {
    NodeTypeRegistry types;
    EventKernel k{types};
    std::deque<MifInstance> insts;
    std::deque<FnModel> models;
    CallLog log;

    MifInstance& add(const std::string& name, std::vector<Conn> conns,
                     std::function<void(CallContext&)> fn = {}) {
        models.emplace_back();
        models.back().fn = std::move(fn);
        insts.emplace_back();
        MifInstance& inst = insts.back();
        inst.name = name;
        inst.model = &models.back();
        for (const Conn& c : conns) {
            MifConnData conn;
            conn.name = c.name;
            conn.is_null = false;
            conn.is_input = c.in;
            conn.is_output = c.out;
            conn.size = static_cast<int>(c.nodes.size());
            for (std::string n : c.nodes) {
                MifPortData port;
                if (n[0] == '@') {
                    port.type = MifPortType::Voltage;
                    inst.analog = true;
                    n = n.substr(1);
                } else {
                    port.type = MifPortType::Digital;
                    inst.event_driven = true;
                    if (n[0] == '~') {
                        port.invert = true;
                        n = n.substr(1);
                    }
                }
                port.pos_node_str = n;
                conn.port.push_back(port);
            }
            inst.conn.push_back(std::move(conn));
        }
        for (int c = 0; c < inst.num_conn(); ++c) {
            for (int p = 0; p < inst.conn[static_cast<std::size_t>(c)].size; ++p) {
                const MifPortData& port = inst.conn[static_cast<std::size_t>(c)].port[static_cast<std::size_t>(p)];
                if (port.type == MifPortType::Digital) {
                    EXPECT_EQ(k.register_terminal(inst, port.pos_node_str, "d", c, p), "");
                }
            }
        }
        return inst;
    }
    void set(const std::string& name, std::function<void(CallContext&)> fn) {
        for (std::size_t i = 0; i < insts.size(); ++i)
            if (insts[i].name == name) models[i].fn = std::move(fn);
    }
    void start(bool tran) {
        ASSERT_EQ(k.init(), 0);
        ASSERT_EQ(k.setup(tran ? "tran" : "dcop"), 0);
        k.set_trace_sink(&log);
        if (tran) {
            k.op_save(false, 0.0);
            k.mif().circuit.anal_type = Analysis::Tran;
            k.host().mode = ckt_mode::kTran;
        }
    }
    int node(const char* n) const { return k.find_node(n); }
    std::string val(const char* n) const { return digital_to_string(k.node_value(node(n)).digital); }
    // The output-event list of an output, from head: "t@posted" and "(x)" when removed.
    std::string out_list(int out) const {
        std::string s;
        for (int e = k.output_queue().head[static_cast<std::size_t>(out)]; e >= 0; e = k.output_event(e).next) {
            const auto& ev = k.output_event(e);
            s += (s.empty() ? "" : " ") + num(ev.event_time) + (ev.removed ? "x" : "");
        }
        return s;
    }
    std::string inst_list(int inst) const {
        std::string s;
        for (int e = k.inst_queue().head[static_cast<std::size_t>(inst)]; e >= 0; e = k.inst_event(e).next)
            s += (s.empty() ? "" : " ") + num(k.inst_event(e).event_time);
        return s;
    }
    static std::string num(double d) {
        char b[32];
        std::snprintf(b, sizeof b, "%g", d);
        return b;
    }
};

Digital D(const char* s) {
    Digital d;
    EXPECT_TRUE(digital_from_string(s, d));
    return d;
}

// A model that writes a fixed digital value to every output with a delay.
std::function<void(CallContext&)> drive(const char* v, double delay = 1.0) {
    Digital d = D(v);
    return [d, delay](CallContext& c) {
        for (int i = 0; i < c.instance().num_conn(); ++i) {
            if (!c.conn(i).is_output) continue;
            for (int p = 0; p < c.port_size(i); ++p) {
                if (c.port(i, p).type != MifPortType::Digital) continue;
                c.output_digital(i, p) = d;
                c.output_delay(i, p) = delay;
            }
        }
    };
}

// Copies input 0 (inverted when inv) to output 0 with a delay.
std::function<void(CallContext&)> buffer(bool inv = false, double delay = 1.0) {
    return [inv, delay](CallContext& c) {
        Digital d = c.input_digital(0, 0);
        if (inv) DigitalNodeType::invert(d);
        c.output_digital(1, 0) = d;
        c.output_delay(1, 0) = delay;
    };
}

}  // namespace

// --------------------------------------------------------------- setup

TEST(EventKernel, RegistrationTablesAndErrors) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"s"})});
    n.add("a2", {IN({"s", "~q"}), OUT({"q"})});
    n.add("a3", {IN({"q", "s"}), OUT({"s"})});
    const auto& c = n.k.counts();
    EXPECT_EQ(c.num_insts, 3);
    EXPECT_EQ(c.num_nodes, 2);
    EXPECT_EQ(c.num_ports, 7);
    EXPECT_EQ(c.num_outputs, 3);
    // evttermi.c:326-389: nodes in first-seen order, invert from the first
    // inverted input, inst_list in insertion order without repeats.
    const auto& s = n.k.node_info(0);
    EXPECT_EQ(s.name, "s");
    EXPECT_EQ(s.num_outputs, 2);
    EXPECT_EQ(s.num_ports, 4);
    EXPECT_EQ(s.inst_list, (std::vector<int>{1, 2}));
    EXPECT_FALSE(s.invert);
    EXPECT_TRUE(n.k.node_info(1).invert);
    EXPECT_EQ(n.k.output_info(2).node_index, 0);
    EXPECT_EQ(n.k.output_info(2).output_subindex, 1);
    EXPECT_EQ(n.insts[2].conn[1].port[0].evt_data.output_subindex, 1);

    MifInstance& bad = n.insts[0];
    EXPECT_EQ(n.k.register_terminal(bad, "s", "foo", 1, 0), "Unrecognized connection type");
    EXPECT_NE(n.k.register_terminal(bad, "s", "real", 1, 0).find("not implemented"), std::string::npos);
}

TEST(EventKernel, InitLimitsAndInitialValues) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"s"})});
    n.add("a2", {IN({"~s"}), OUT({"y"})});
    n.add("a3", {IN({"s"}), OUT({"y"})});
    n.add("a4", {IN({"y"}), OUT({"@o"})});
    ASSERT_EQ(n.k.init(), 0);
    // evtinit.c:130-174, 350-370. Hybrid outputs count every port of an
    // output connection of a hybrid, analog ones included (a4's "@o").
    EXPECT_EQ(n.k.counts().num_hybrids, 2);
    EXPECT_EQ(n.k.counts().num_hybrid_outputs, 2);
    EXPECT_EQ(n.k.limits().max_event_passes, 4);
    EXPECT_EQ(n.k.limits().max_op_alternations, 3);
    ASSERT_EQ(n.k.hybrids().size(), 2u);
    EXPECT_EQ(n.k.hybrids()[0]->name, "a1");
    EXPECT_EQ(n.k.hybrids()[1]->name, "a4");
    EXPECT_TRUE(n.k.options().op_alternate);

    ASSERT_EQ(n.k.setup("dcop"), 0);
    // evtsetup.c:389-426: rhs and rhsold node, driver and inverted values 0u.
    for (int i = 0; i < 2; ++i) {
        EXPECT_EQ(digital_to_string(n.k.rhs(i).node_value.digital), "0u");
        EXPECT_EQ(digital_to_string(n.k.rhsold(i).node_value.digital), "0u");
    }
    EXPECT_EQ(digital_to_string(n.k.rhsold(0).inverted_value.digital), "0u");
    int y = n.node("y");
    ASSERT_EQ(n.k.rhs(y).output_value.size(), 2u);
    for (const auto& v : n.k.rhs(y).output_value) EXPECT_EQ(digital_to_string(v.digital), "0u");
    for (const auto& v : n.k.rhsold(y).output_value) EXPECT_EQ(digital_to_string(v.digital), "0u");
    // evtsetup.c:529-632: an inverted input reads rhsold's inverted value;
    // a single driver writes rhs node_value; one of several its own slot.
    EXPECT_EQ(n.insts[1].conn[0].port[0].input_pvalue, &n.k.rhsold(0).inverted_value);
    EXPECT_EQ(n.insts[2].conn[0].port[0].input_pvalue, &n.k.rhsold(0).node_value);
    EXPECT_EQ(n.insts[0].conn[1].port[0].output_pvalue, &n.k.rhs(0).node_value);
    EXPECT_EQ(n.insts[2].conn[1].port[0].output_pvalue, &n.k.rhs(y).output_value[1]);
    EXPECT_EQ(n.k.mif().circuit.evt_step, 0.0);
    EXPECT_EQ(n.k.next_time(), 1e30);
}

// ----------------------------------------------------------- iteration

TEST(EventKernel, OpFirstCallOrderAndDeferredFanout) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, drive("1s"));
    n.add("a2", {IN({"p"}), OUT({"q"})}, buffer(true));
    n.add("a3", {IN({"q", "p"}), OUT({"r"})}, drive("0s"));
    n.start(false);
    n.k.host().mode = ckt_mode::kDcOp | ckt_mode::kInitJct;
    n.k.op_mark_first_call();
    EXPECT_EQ(n.k.iterate(), 0);
    // evtop.c:103-113 calls every instance in index order on pass 0. In DC
    // a1's output reaches rhsold during its own call (evtload.c:611-655), so
    // a2 already reads 1s on pass 0. Pass 1 evaluates p, q, r and calls the
    // readers of p (a2, a3) in inst_list order; nothing changes after that.
    EXPECT_EQ(n.log.calls, (std::vector<std::string>{"a1", "a2", "a3", "a2", "a3"}));
    EXPECT_EQ(n.val("p"), "1s");
    EXPECT_EQ(n.val("q"), "0s");
    EXPECT_EQ(n.val("r"), "0s");
    EXPECT_EQ(n.k.statistics().op_load_calls, 5);
    EXPECT_EQ(n.k.statistics().op_event_passes, 2);
}

TEST(EventKernel, DcLoadUpdatesNodeAtOnceAndDefersFanout) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, drive("1s"));
    n.add("a2", {IN({"p"}), OUT({"q"})}, buffer());
    n.start(false);
    // evtload.c:611-655: in DC the node takes the value during the call;
    // readers wait for the next EVTiter pass.
    n.k.load(n.insts[0]);
    EXPECT_EQ(n.val("p"), "1s");
    EXPECT_EQ(n.k.output_queue().num_changed, 1);
    EXPECT_EQ(n.k.inst_queue().num_to_call, 0);
    EXPECT_EQ(n.log.calls, (std::vector<std::string>{"a1"}));
    EXPECT_EQ(n.k.iterate(), 0);
    EXPECT_EQ(n.log.calls, (std::vector<std::string>{"a1", "a2"}));
    EXPECT_EQ(n.val("q"), "1s");
}

TEST(EventKernel, IterationLimit) {
    Net n;
    // A self-inverting loop never settles.
    n.add("a1", {IN({"p"}), OUT({"p"})}, buffer(true));
    n.start(false);
    n.k.op_mark_first_call();
    EXPECT_EQ(n.k.limits().max_event_passes, 2);
    EXPECT_EQ(n.k.iterate(), kErrIterLim);
    ASSERT_FALSE(n.k.diagnostics().empty());
    EXPECT_EQ(n.k.diagnostics().back().text,
              "Warning: Too many iteration passes in event-driven circuits\n");
}

TEST(EventKernel, AnalogInputsZeroAtInitJct) {
    Net n;
    double seen = -1;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [&seen](CallContext& c) { seen = c.input(0, 0); });
    n.start(false);
    n.insts[0].conn[0].port[0].input_rvalue = 2.5;
    n.k.host().mode = ckt_mode::kDcOp | ckt_mode::kInitFloat;
    n.k.load(n.insts[0]);
    EXPECT_EQ(seen, 2.5);  // evtload.c:224-228: last MIFload value
    n.k.host().mode = ckt_mode::kDcOp | ckt_mode::kInitJct;
    n.k.load(n.insts[0]);
    EXPECT_EQ(seen, 0.0);
}

TEST(EventKernel, CallDataTimesAndInit) {
    Net n;
    MifCircuitData last;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [&last](CallContext& c) { last = c.circuit(); });
    n.start(true);
    n.k.host().time = 2.0;
    n.k.host().delta = 0.5;
    n.k.host().delta_old[0] = 3.0;
    n.k.host().temp = 300.15;
    n.k.mif().circuit.evt_step = 2.25;
    n.k.load(n.insts[0]);
    // evtload.c:122-156
    EXPECT_TRUE(last.init);
    EXPECT_EQ(last.time, 2.25);
    EXPECT_EQ(last.t[0], 2.5);
    EXPECT_EQ(last.t[1], 2.0);
    EXPECT_EQ(last.call_type, CallType::EventDriven);
    EXPECT_NEAR(last.temperature, 27.0, 1e-12);
    n.k.load(n.insts[0], CallType::StepPending);
    EXPECT_FALSE(last.init);
    EXPECT_EQ(last.t[0], 2.0);
    EXPECT_EQ(last.t[1], 0.0);  // 2 - 3 clamped at 0
    EXPECT_EQ(last.call_type, CallType::EventDriven);  // not irreversible
    n.insts[0].irreversible = true;
    n.k.load(n.insts[0], CallType::StepPending);
    EXPECT_EQ(last.call_type, CallType::StepPending);
}

// -------------------------------------------------------------- queues

TEST(EventKernel, OutputQueueTruncatesLaterOrEqualEvents) {
    Net n;
    Digital v = D("1s");
    std::vector<double> delays;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [&](CallContext& c) {
        c.output_changed(1, 0) = false;
        for (double dly : delays) EXPECT_TRUE(c.schedule_output(1, 0, dly, v));
    });
    n.start(true);
    n.k.mif().circuit.evt_step = 1.0;
    delays = {4.0, 6.0, 8.0};
    n.k.load(n.insts[0]);
    EXPECT_EQ(n.out_list(0), "5 7 9");
    EXPECT_EQ(n.k.output_queue().next_time, 5.0);
    // evtqueue.c:113-137: a new event at or before a queued one splices in
    // and marks every later event removed.
    delays = {6.0};
    n.k.load(n.insts[0]);
    EXPECT_EQ(n.out_list(0), "5 7 7x 9x");
    const auto& first_removed = n.k.output_event(n.k.output_event(n.k.output_event(n.k.output_queue().head[0]).next).next);
    EXPECT_EQ(first_removed.removed_time, 1.0);
    // Negative delays and non-transient calls are refused (evtload.c:509).
    delays = {};
    n.set("a1", [&](CallContext& c) {
        c.output_changed(1, 0) = false;
        EXPECT_FALSE(c.schedule_output(1, 0, -1.0, v));
        EXPECT_FALSE(c.schedule_output(5, 0, 1.0, v));
        EXPECT_FALSE(c.schedule_output(0, 0, 1.0, v));  // analog port
    });
    n.k.load(n.insts[0]);
}

TEST(EventKernel, InstQueueDuplicatesPendingOrderAndCompaction) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"p"})});
    n.add("a2", {IN({"@y"}), OUT({"q"})});
    n.start(true);
    MifInfo& mif = n.k.mif();
    mif.circuit.evt_step = 1.0;
    mif.circuit.call_type = CallType::Analog;
    EXPECT_EQ(n.k.event_queue(n.insts[1], 3.0), kMifOk);
    EXPECT_EQ(n.k.event_queue(n.insts[0], 2.0), kMifOk);
    EXPECT_EQ(n.k.event_queue(n.insts[0], 4.0), kMifOk);
    EXPECT_EQ(n.k.event_queue(n.insts[0], 2.0), kMifOk);  // dropped as duplicate
    EXPECT_EQ(n.inst_list(0), "2 4");
    EXPECT_EQ(n.inst_list(1), "3");
    // evtqueue.c:246-250: pending in first-posting order.
    EXPECT_EQ(n.k.inst_queue().num_pending, 2);
    EXPECT_EQ(n.k.inst_queue().pending_index[0], 1);
    EXPECT_EQ(n.k.inst_queue().pending_index[1], 0);
    EXPECT_EQ(n.k.next_time(), 2.0);
    EXPECT_EQ(n.log.events.back(), "post_inst a1 duplicate");

    n.k.dequeue(2.0);
    EXPECT_EQ(n.k.inst_queue().num_to_call, 1);
    EXPECT_EQ(n.k.inst_queue().next_time, 3.0);
    n.k.dequeue(3.0);
    // evtdeque.c:258-276: a2 has nothing left and leaves the pending list.
    EXPECT_EQ(n.k.inst_queue().num_pending, 1);
    EXPECT_EQ(n.k.inst_queue().pending_index[0], 0);
    EXPECT_EQ(n.k.next_time(), 4.0);
    // dequeue at a time that is not next_time does nothing.
    n.k.dequeue(3.5);
    EXPECT_EQ(n.k.next_time(), 4.0);
}

TEST(EventKernel, EventQueueRejectionRule) {
    Net n;
    std::vector<int> rc;
    std::vector<double> times;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [&](CallContext& c) {
        c.output_changed(1, 0) = false;
        for (double t : times) rc.push_back(c.event_queue(t));
    });
    n.start(true);
    MifInfo& mif = n.k.mif();
    mif.circuit.evt_step = 1.0;
    // cmevt.c:245-251: during an EVENT call, time <= evt_step is refused.
    times = {0.5, 1.0, 1.5};
    n.k.load(n.insts[0]);
    EXPECT_EQ(rc, (std::vector<int>{kMifError, kMifError, kMifOk}));
    EXPECT_STREQ(mif.errmsg, "ERROR - cm_event_queue() - Event time cannot be <= current time\n");
    // During an ANALOG call, time == evt_step is accepted.
    mif.circuit.call_type = CallType::Analog;
    mif.instance = &n.insts[0];
    EXPECT_EQ(n.k.event_queue(n.insts[0], 1.0), kMifOk);
    EXPECT_EQ(n.k.event_queue(n.insts[0], 0.5), kMifError);
    EXPECT_EQ(n.inst_list(0), "1 1.5");
}

// ---------------------------------------------------------- state data

TEST(EventKernel, StateBlocksAllocCopyBackupAccept) {
    Net n;
    int phase = 0;
    int* p0 = nullptr;
    int* p1 = nullptr;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [&](CallContext& c) {
        c.output_changed(1, 0) = false;
        if (c.init()) {
            c.event_alloc(7, sizeof(int));
            EXPECT_EQ(c.errmsg(), nullptr);
            c.event_alloc(7, sizeof(int));
            EXPECT_STREQ(c.errmsg(), "ERROR - cm_event_alloc() - Duplicate tag\n");
            EXPECT_EQ(c.event_get_ptr(7, 1), nullptr);
            EXPECT_STREQ(c.errmsg(),
                         "ERROR - cm_event_get_ptr() - Cannot get_ptr(tag,1) during initialization pass\n");
            *static_cast<int*>(c.event_get_ptr(7, 0)) = 10;
            return;
        }
        c.event_alloc(8, 4);
        EXPECT_STREQ(c.errmsg(), "ERROR - cm_event_alloc() - Cannot alloc when not initialization pass\n");
        EXPECT_EQ(c.event_get_ptr(9, 0), nullptr);
        EXPECT_STREQ(c.errmsg(), "ERROR - cm_event_get_ptr() - Specified tag not found\n");
        p0 = static_cast<int*>(c.event_get_ptr(7, 0));
        p1 = static_cast<int*>(c.event_get_ptr(7, 1));
        *p0 += phase;
    });
    n.start(true);
    MifInfo& mif = n.k.mif();
    mif.circuit.evt_step = 0.0;
    n.k.load(n.insts[0]);  // init: block 10
    n.k.accept(0.0);

    // evtload.c:338-390: each later TRAN call copies the newest block.
    mif.circuit.evt_step = 1.0;
    phase = 1;
    n.k.load(n.insts[0]);
    EXPECT_EQ(*p0, 11);
    EXPECT_EQ(*p1, 10);
    mif.circuit.evt_step = 2.0;
    phase = 5;
    n.k.load(n.insts[0]);
    EXPECT_EQ(*p0, 16);
    EXPECT_EQ(*p1, 11);

    // evtbackup.c:221-291: backing up to 1.5 drops the block of step 2.
    n.k.backup(1.5);
    mif.circuit.evt_step = 1.75;
    phase = 0;
    n.k.load(n.insts[0]);
    EXPECT_EQ(*p0, 11);
    EXPECT_EQ(*p1, 11);
    // evtaccept.c:242-267: accept keeps only the newest block as head; the
    // older ones go to the free list and are reused by the next call.
    n.k.accept(1.75);
    const auto& sd = n.k.state_data();
    int head = sd.head[0];
    EXPECT_EQ(sd.arena[static_cast<std::size_t>(head)].step, 1.75);
    EXPECT_GE(sd.free[0], 0);
    std::size_t arena = sd.arena.size();
    mif.circuit.evt_step = 3.0;
    phase = 1;
    n.k.load(n.insts[0]);
    EXPECT_EQ(*p0, 12);
    EXPECT_EQ(*p1, 11);
    EXPECT_EQ(sd.arena.size(), arena);
}

// ------------------------------------------------------ backup / accept

TEST(EventKernel, BackupRestoresCancelledOutputEvents) {
    Net n;
    double delay = 0.0;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [&](CallContext& c) {
        c.output_digital(1, 0) = D("1s");
        c.output_delay(1, 0) = delay;
    });
    n.start(true);
    MifInfo& mif = n.k.mif();
    mif.circuit.evt_step = 1.0;
    delay = 4.0;
    n.k.load(n.insts[0]);  // event at 5, posted 1
    n.k.accept(1.0);
    mif.circuit.evt_step = 2.0;
    delay = 1.0;
    n.k.load(n.insts[0]);  // event at 3 cancels 5
    EXPECT_EQ(n.out_list(0), "3 5x");
    EXPECT_EQ(n.k.next_time(), 3.0);
    // evtbackup.c:564-581: events posted after the backup time go to the
    // free list; events they cancelled come back.
    n.k.backup(1.5);
    EXPECT_EQ(n.out_list(0), "5");
    EXPECT_EQ(n.k.next_time(), 5.0);
    EXPECT_GE(n.k.output_free_list(0), 0);
    // The freed event is reused by the next posting.
    int freed = n.k.output_free_list(0);
    mif.circuit.evt_step = 1.75;
    n.k.load(n.insts[0]);
    EXPECT_EQ(n.k.output_queue().head[0] >= 0, true);
    EXPECT_EQ(n.out_list(0), "2.75 5x");
    EXPECT_EQ(n.k.output_event(n.k.output_queue().head[0]).next == freed ||
                  n.k.output_queue().head[0] == freed,
              true);
}

TEST(EventKernel, BackupAppendsPendingInModifiedOrder) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, drive("1s", 1.0));
    n.add("a2", {IN({"@y"}), OUT({"q"})}, drive("1s", 3.0));
    n.start(true);
    MifInfo& mif = n.k.mif();
    mif.circuit.evt_step = 1.0;
    n.k.load(n.insts[1]);  // q at 4
    n.k.load(n.insts[0]);  // p at 2
    n.k.accept(1.0);
    EXPECT_EQ(n.k.output_queue().pending_index[0], 1);
    EXPECT_EQ(n.k.output_queue().pending_index[1], 0);
    // Deliver p at 2: output 0 leaves the pending list.
    mif.circuit.evt_step = 2.0;
    n.k.dequeue(2.0);
    EXPECT_EQ(n.k.output_queue().num_pending, 1);
    EXPECT_EQ(n.k.output_queue().pending_index[0], 1);
    EXPECT_EQ(n.val("p"), "1s");
    n.k.iterate();
    // evtbackup.c:600-629: backing up before 2 puts output 0 back, appended
    // after output 1, and restores p's value from the node history.
    n.k.backup(1.5);
    EXPECT_EQ(n.k.output_queue().num_pending, 2);
    EXPECT_EQ(n.k.output_queue().pending_index[0], 1);
    EXPECT_EQ(n.k.output_queue().pending_index[1], 0);
    EXPECT_EQ(n.k.next_time(), 2.0);
    EXPECT_EQ(n.val("p"), "0u");
}

TEST(EventKernel, TransientHistoryAndAcceptSaveRule) {
    for (bool save : {true, false}) {
        Net n;
        n.add("a1", {IN({"@x"}), OUT({"p"})}, drive("1s", 1.0));
        n.add("a2", {IN({"p"}), OUT({"q"})}, buffer(true, 1.0));
        n.k.node_info(0).save = save;
        n.k.node_info(1).save = save;
        n.start(true);
        MifInfo& mif = n.k.mif();
        HostState& host = n.k.host();
        mif.circuit.evt_step = 0.0;
        n.k.load(n.insts[0]);  // p <- 1s at 1
        n.k.accept(0.0);
        for (double t : {1.0, 2.0}) {
            host.time = t;
            ASSERT_EQ(n.k.next_time(), t);
            mif.circuit.evt_step = t;
            n.k.dequeue(t);
            n.k.iterate();
            n.k.accept(t);
        }
        EXPECT_EQ(n.val("p"), "1s");
        EXPECT_EQ(n.val("q"), "0s");
        auto hp = n.k.node_history(n.node("p"));
        auto hq = n.k.node_history(n.node("q"));
        if (save) {
            // evtop.c:240-276 seeds 0u at step 0 with op FALSE; EVTiter
            // appends one entry per evaluation (evtiter.c:233-244).
            ASSERT_EQ(hp.size(), 2u);
            EXPECT_EQ(hp[0].step, 0.0);
            EXPECT_FALSE(hp[0].op);
            EXPECT_EQ(digital_to_string(hp[0].value.digital), "0u");
            EXPECT_EQ(hp[1].step, 1.0);
            EXPECT_EQ(digital_to_string(hp[1].value.digital), "1s");
            ASSERT_EQ(hq.size(), 2u);
            EXPECT_EQ(hq[1].step, 2.0);
        } else {
            // evtaccept.c:226-234: only the last entry is kept.
            ASSERT_EQ(hp.size(), 1u);
            EXPECT_EQ(hp[0].step, 1.0);
            ASSERT_EQ(hq.size(), 1u);
            EXPECT_EQ(hq[0].step, 2.0);
            EXPECT_EQ(digital_to_string(hq[0].value.digital), "0s");
        }
    }
}

TEST(EventKernel, AcceptFreesStaleInstEvents) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"p"})});
    n.start(true);
    MifInfo& mif = n.k.mif();
    mif.circuit.call_type = CallType::Analog;
    mif.circuit.evt_step = 0.0;
    n.k.event_queue(n.insts[0], 1.0);
    n.k.event_queue(n.insts[0], 2.0);
    n.k.accept(0.0);
    mif.circuit.evt_step = 1.0;
    n.k.dequeue(1.0);
    // evtaccept.c:94-123: events before the accepted time are freed up to
    // the current pointer.
    n.k.accept(1.0);
    EXPECT_EQ(n.inst_list(0), "1 2");  // current is &(event 1)->next: kept
    mif.circuit.evt_step = 2.0;
    n.k.dequeue(2.0);
    n.k.accept(2.0);
    EXPECT_EQ(n.inst_list(0), "2");
    EXPECT_GE(n.k.inst_queue().free[0], 0);
}

TEST(EventKernel, CallHybridsStopsAtRejectingInstance) {
    Net n;
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [](CallContext& c) {
        c.output_changed(1, 0) = false;
        c.analog_set_temp_bkpt(0.5);
    });
    n.add("a2", {IN({"p"}), OUT({"@y"})});
    n.start(true);
    HostState& host = n.k.host();
    host.time = 1.0;
    host.delta = 0.6;
    host.min_break = 1e-3;
    n.k.mif().breakpoint.current = 1e30;
    n.k.mif().circuit.evt_step = 1.0;
    n.k.call_hybrids();
    // evtcall_hybrids.c:62-86 and cm.c:419-447: a temp breakpoint before
    // CKTtime ends the loop; a2 is not called.
    EXPECT_EQ(n.log.calls, (std::vector<std::string>{"a1*"}));
    EXPECT_EQ(n.k.mif().breakpoint.current, 0.5);
}

TEST(EventKernel, InertialRule) {
    Net n;
    bool r[6] = {};
    n.add("a1", {IN({"@x"}), OUT({"p"})}, [&](CallContext& c) {
        r[0] = c.is_inertial(InertialParam::NotSet);
        r[1] = c.is_inertial(InertialParam::On);
        r[2] = c.is_inertial(InertialParam::Off);
    });
    n.start(false);
    n.k.load(n.insts[0]);
    // icm/dlmain.c:597-614 without the variable: only an explicit ON.
    EXPECT_FALSE(r[0]);
    EXPECT_TRUE(r[1]);
    EXPECT_FALSE(r[2]);
    n.k.options().has_digital_delay_type = true;
    n.k.options().digital_delay_type = 1;
    n.k.load(n.insts[0]);
    EXPECT_TRUE(r[0]);
    EXPECT_TRUE(r[1]);
    EXPECT_FALSE(r[2]);
    n.k.options().digital_delay_type = 3;  // overrides: inertial
    n.k.load(n.insts[0]);
    EXPECT_TRUE(r[0] && r[1] && r[2]);
    n.k.options().digital_delay_type = 2;  // overrides: transport
    n.k.load(n.insts[0]);
    EXPECT_FALSE(r[0] || r[1] || r[2]);
}
