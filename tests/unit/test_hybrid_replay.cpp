// Replays ngspice 47 event-trace goldens with the real hybrid bridges
// (adc_bridge, dac_bridge, bidi_bridge) on both sides: their event calls run
// in the event kernel, their analog calls through XspiceHybridDevice in a
// neospice Circuit (load order, branches and state vectors from
// Circuit::finalize). Digital gates run scripted models that repeat the
// golden's calls, as in test_event_replay.cpp.
//
// Each golden analog_call with pert=-1 becomes one XspiceHybridDevice::
// evaluate: the analog inputs come from the golden (MIFload reads them from
// CKTrhsOld; limiting cannot change a value that was already limited), the
// mode and time from the golden, the step from the attempt's tran_step
// record. The device's own trace records (analog_call for every model call,
// post_inst from cm_event_queue) and every event-kernel record are compared
// with the golden in order. noncon is not compared: the golden's CKTnoncon
// sums every analog device of the deck.
//
// State vectors follow dctran.c: state0 is copied to state1 when the
// transient starts (dctran.c:318-321), rotated once per time point after
// the event phase (dctran.c:661-665), and state1 copied to state2/state3
// after each attempt of the first step (dctran.c:713-718).
#include <gtest/gtest.h>

#include "core/circuit.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/kernel.hpp"
#include "event/mif_analog_load.hpp"
#include "event/model.hpp"
#include "event/models/digital/factory.hpp"
#include "event/models/registry.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"
#include "parser/tokenizer.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace {

std::string hex(double d) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%a", d);
    return buf;
}

const char* anal_name(Analysis a) {
    switch (a) {
    case Analysis::Dc: return "DC";
    case Analysis::Ac: return "AC";
    case Analysis::Tran: return "TRAN";
    case Analysis::Noise: return "NOISE";
    }
    return "?";
}

Analysis parse_anal(const std::string& s) {
    if (s == "DC") return Analysis::Dc;
    if (s == "TRAN") return Analysis::Tran;
    if (s == "AC") return Analysis::Ac;
    return Analysis::Noise;
}

const char* call_name(CallType c) {
    switch (c) {
    case CallType::Analog: return "ANALOG";
    case CallType::EventDriven: return "EVENT";
    case CallType::StepPending: return "STEP_PENDING";
    }
    return "?";
}

const char* tf(bool b) { return b ? "true" : "false"; }

Digital parse_digital(const std::string& s) {
    Digital d;
    EXPECT_TRUE(digital_from_string(s, d)) << s;
    return d;
}

// ------------------------------------------------------------ netlist spec

struct PortSpec {
    std::string node;
    bool digital = true;
    bool invert = false;
    char analog_type = 'v';  // 'v' or 'g'
};
struct ConnSpec {
    std::string name;
    bool in = false;
    bool out = false;
    std::vector<PortSpec> ports;  // empty: a null connection
};
struct InstSpec {
    std::string name;
    std::vector<ConnSpec> conns;  // scripted instance
    // A hybrid bridge: SPICE model name, ports per ifspec connection, and
    // the model-card parameters.
    std::string model;
    std::vector<std::vector<PortSpec>> ports;
    std::vector<std::pair<std::string, double>> params;
};

PortSpec d(std::string n, bool inv = false) { return {std::move(n), true, inv, 'v'}; }
PortSpec av(std::string n) { return {std::move(n), false, false, 'v'}; }
PortSpec ag(std::string n) { return {std::move(n), false, false, 'g'}; }
ConnSpec in(std::vector<PortSpec> p) { return {"in", true, false, std::move(p)}; }
ConnSpec out(std::vector<PortSpec> p) { return {"out", false, true, std::move(p)}; }
ConnSpec conn(std::string name, bool i, bool o, std::vector<PortSpec> p) {
    return {std::move(name), i, o, std::move(p)};
}
std::vector<PortSpec> digital(const std::vector<std::string>& nodes) {
    std::vector<PortSpec> v;
    for (const auto& n : nodes) v.push_back(d(n));
    return v;
}

InstSpec gate(std::string name, std::vector<PortSpec> ins, std::string dout) {
    return {std::move(name), {in(std::move(ins)), out({d(std::move(dout))})}, {}, {}, {}};
}
InstSpec scripted(std::string name, std::vector<ConnSpec> conns) {
    return {std::move(name), std::move(conns), {}, {}, {}};
}
InstSpec bridge(std::string name, std::string model, std::vector<std::vector<PortSpec>> ports,
                std::vector<std::pair<std::string, double>> params) {
    return {std::move(name), {}, std::move(model), std::move(ports), std::move(params)};
}
std::vector<PortSpec> analog_ports(const std::string& inst, int n, char type) {
    std::vector<PortSpec> v;
    for (int i = 0; i < n; ++i) v.push_back({inst + "_a" + std::to_string(i), false, false, type});
    return v;
}

// A model-card number as ngspice reads it (INPevaluate, whose decimal
// accumulation makes "3.3" 0x1.a666666666667p+1).
double num(const char* text) { return parse_spice_number(text); }

// The bridges ngspice inserts with vcc = 3.3 (evtcheck_nodes.c:634-651).
// '%g/2' is a numparam expression; its value 1.65 reaches the card as text.
InstSpec auto_adc(std::string name, int n, std::vector<std::string> dout) {
    auto a = analog_ports(name, n, 'v');
    return bridge(std::move(name), "adc_bridge", {a, digital(dout)},
                  {{"in_low", num("1.65")}, {"in_high", num("1.65")}});
}
InstSpec auto_dac(std::string name, std::vector<std::string> din) {
    auto a = analog_ports(name, static_cast<int>(din.size()), 'v');
    return bridge(std::move(name), "dac_bridge", {digital(din), a},
                  {{"out_low", num("0")}, {"out_high", num("3.3")}});
}
InstSpec auto_bidi(std::string name, std::vector<std::string> dnodes) {
    auto a = analog_ports(name, static_cast<int>(dnodes.size()), 'g');
    return bridge(std::move(name), "bidi_bridge", {a, digital(dnodes), {}},
                  {{"out_high", num("3.3")}, {"in_low", num("1.65")}, {"in_high", num("1.65")}});
}

struct Fixture {
    const char* golden;  // relative to TEST_CIRCUITS_DIR
    std::vector<InstSpec> insts;
    int max_op_alternations = -1;
    // CKTminBreak of the transient: 10 * CKTdelmin (dctran.c:160-164),
    // CKTdelmin = 1e-11 * CKTmaxStep (traninit.c:36).
    double min_break = 0.0;
};

// ------------------------------------------------------------- scripting

struct OutAction {
    int out = 0;
    Digital value;
    double delay = 0.0;
};
struct InCallAction {
    bool schedule = false;
    double time = 0.0;
    OutAction sched;
};
struct CallScript {
    std::vector<InCallAction> in_call;
    std::vector<OutAction> outputs;
};

class Replay;

class ScriptModel final : public EventModel {
public:
    explicit ScriptModel(Replay* r) : replay_(r) {}
    void call(CallContext& ctx) const override;

private:
    Replay* replay_;
};

std::string analog_call_line(const std::string& name, long inst, long mode, const std::string& anal,
                             bool init, bool anal_init, double time, long pert,
                             const std::vector<std::string>& in, const std::vector<std::string>& ev_in,
                             const std::vector<std::string>& out,
                             const std::vector<std::vector<std::string>>& partial) {
    auto list = [](const std::vector<std::string>& v) {
        std::string s = "[";
        for (std::size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + v[i];
        return s + "]";
    };
    std::string p = "[";
    for (std::size_t i = 0; i < partial.size(); ++i) p += (i ? "," : "") + list(partial[i]);
    p += "]";
    return "analog_call name=" + name + " inst=" + std::to_string(inst) +
           " mode=" + std::to_string(mode) + " anal=" + anal + " init=" + tf(init) +
           " anal_init=" + tf(anal_init) + " time=" + hex(time) + " pert=" + std::to_string(pert) +
           " in=" + list(in) + " ev_in=" + list(ev_in) + " out=" + list(out) + " partial=" + p;
}

class Recorder final : public EventTraceSink {
public:
    explicit Recorder(std::vector<std::string>& out) : out_(out) {}

    void iter_begin(const EventKernel& k) override {
        out_.push_back(std::string("iter_begin anal=") + anal_name(k.mif().circuit.anal_type) +
                       " evt_step=" + hex(k.mif().circuit.evt_step) +
                       " mode=" + std::to_string(k.host().mode) +
                       " num_changed=" + std::to_string(k.output_queue().num_changed) +
                       " num_to_call=" + std::to_string(k.inst_queue().num_to_call));
    }
    void iter_pass(const EventKernel&, int pass) override {
        out_.push_back("iter_pass pass=" + std::to_string(pass));
    }
    void node_eval(const EventKernel& k, int node, bool equal) override {
        std::string s = "node_eval node=" + std::to_string(node) +
                        " val=" + digital_to_string(k.rhsold(node).node_value.digital) +
                        " changed=" + tf(!equal);
        const auto& info = k.node_info(node);
        if (info.num_outputs > 1) {
            s += " drv=";
            for (int i = 0; i < info.num_outputs; ++i)
                s += (i ? "," : "") +
                     digital_to_string(k.rhs(node).output_value[static_cast<std::size_t>(i)].digital);
        }
        out_.push_back(s);
    }
    void iter_end(const EventKernel&, int passes, int rc) override {
        out_.push_back("iter_end passes=" + std::to_string(passes) + " rc=" + std::to_string(rc));
    }
    void inst_call(const EventKernel& k, const MifInstance& inst, CallType type,
                   const MifCircuitData& cm) override {
        bool sp = type == CallType::StepPending;
        std::string s = "inst_call inst=" + std::to_string(inst.inst_index) +
                        " call=" + call_name(cm.call_type) + " init=" + tf(cm.init) +
                        " step_pending=" + tf(sp) + " anal=" + anal_name(cm.anal_type) +
                        " mode=" + std::to_string(k.host().mode) + " time=" + hex(cm.time) +
                        " t0=" + hex(cm.t[0]);
        if (!(sp && cm.anal_type == Analysis::Tran)) s += " t1=" + hex(cm.t[1]);
        out_.push_back(s);
    }
    void dc_output(const EventKernel& k, int out, bool equal) override {
        const auto& oi = k.output_info(out);
        const auto& ni = k.node_info(oi.node_index);
        const EventValue& v =
            ni.num_outputs > 1
                ? k.rhs(oi.node_index).output_value[static_cast<std::size_t>(oi.output_subindex)]
                : k.rhs(oi.node_index).node_value;
        out_.push_back("dc_output out=" + std::to_string(out) + " node=" +
                       std::to_string(oi.node_index) + " val=" + digital_to_string(v.digital) +
                       " changed=" + tf(!equal) + " inst=" + k.mif().instance->name);
    }
    void post_output(const EventKernel& k, int out, int event, double posted, double time,
                     bool splice, double delay, const char* src) override {
        out_.push_back("post_output out=" + std::to_string(out) +
                       " node=" + std::to_string(k.output_info(out).node_index) +
                       " posted=" + hex(posted) + " time=" + hex(time) + " delay=" + hex(delay) +
                       " src=" + src + " val=" + digital_to_string(k.output_event(event).value.digital) +
                       " splice=" + tf(splice) + " inst=" + k.mif().instance->name);
    }
    void post_inst(const EventKernel& k, int inst, double posted, double time,
                   const char* status) override {
        out_.push_back("post_inst inst=" + std::to_string(inst) + " posted=" + hex(posted) +
                       " time=" + hex(time) + " status=" + status +
                       " call=" + call_name(k.mif().circuit.call_type));
    }
    void dequeue(const EventKernel& k, double time) override {
        out_.push_back("dequeue time=" + hex(time) + " out_next=" + hex(k.output_queue().next_time) +
                       " out_pending=" + std::to_string(k.output_queue().num_pending) +
                       " inst_next=" + hex(k.inst_queue().next_time) +
                       " inst_pending=" + std::to_string(k.inst_queue().num_pending));
    }
    void deq_output(const EventKernel& k, int out, const EventValue& v, bool equal) override {
        out_.push_back("deq_output out=" + std::to_string(out) +
                       " node=" + std::to_string(k.output_info(out).node_index) +
                       " val=" + digital_to_string(v.digital) + " changed=" + tf(!equal));
    }
    void deq_inst(const EventKernel&, int inst) override {
        out_.push_back("deq_inst inst=" + std::to_string(inst));
    }
    void backup(const EventKernel&, double t) override { out_.push_back("backup time=" + hex(t)); }
    void accept(const EventKernel&, double t) override { out_.push_back("accept time=" + hex(t)); }
    void hybrids(const EventKernel& k, int called, int num, const MifInstance* rej) override {
        out_.push_back("hybrids time=" + hex(k.host().time) +
                       " evt_step=" + hex(k.mif().circuit.evt_step) +
                       " num_hybrids=" + std::to_string(num) + " called=" + std::to_string(called) +
                       " reject=" + (rej ? rej->name : std::string("null")) +
                       " bp_current=" + hex(k.mif().breakpoint.current));
    }
    // evt_trace_analog_call (scripts/ngspice47-evt-trace.patch).
    void analog_call(const EventKernel&, const MifInstance& inst, const MifCircuitData& cm,
                     long mode, int pert) override {
        ++analog_calls;
        std::vector<std::string> ins, ev_in, outs;
        std::vector<std::vector<std::string>> partial;
        for (const MifConnData& c : inst.conn) {
            if (c.is_null || !c.is_input) continue;
            for (const MifPortData& p : c.port) {
                if (p.is_null) continue;
                if (is_event_port_type(p.type))
                    ev_in.push_back(digital_to_string(p.input_pvalue->digital));
                else
                    ins.push_back(hex(p.input_rvalue));
            }
        }
        for (const MifConnData& c : inst.conn) {
            if (c.is_null || !c.is_output) continue;
            for (const MifPortData& p : c.port) {
                if (p.is_null || is_event_port_type(p.type)) continue;
                outs.push_back(hex(p.output_rvalue));
                std::vector<std::string> row;
                for (std::size_t k = 0; k < inst.conn.size(); ++k) {
                    const MifConnData& ck = inst.conn[k];
                    if (ck.is_null || !ck.is_input) continue;
                    for (std::size_t l = 0; l < ck.port.size(); ++l) {
                        const MifPortData& q = ck.port[l];
                        if (q.is_null || is_event_port_type(q.type)) continue;
                        row.push_back(hex(p.partial[k][l]));
                    }
                }
                partial.push_back(row);
            }
        }
        out_.push_back(analog_call_line(inst.name, inst.inst_index, mode, anal_name(cm.anal_type),
                                        cm.init, cm.anal_init, cm.time, pert, ins, ev_in, outs,
                                        partial));
    }

    long analog_calls = 0;

private:
    std::vector<std::string>& out_;
};

std::string golden_line(const et::Record& r) {
    const std::string& t = r.type();
    auto s = [&](const char* k) { return r[k].str(); };
    auto i = [&](const char* k) { return std::to_string(r[k].integer()); };
    auto b = [&](const char* k) { return std::string(tf(r[k].boolean())); };
    auto x = [&](const char* k) { return hex(r[k].real()); };
    if (t == "iter_begin")
        return "iter_begin anal=" + s("anal") + " evt_step=" + x("evt_step") + " mode=" + i("mode") +
               " num_changed=" + i("num_changed") + " num_to_call=" + i("num_to_call");
    if (t == "iter_pass") return "iter_pass pass=" + i("pass");
    if (t == "node_eval") {
        std::string out = "node_eval node=" + i("node") + " val=" + s("val") + " changed=" + b("changed");
        if (r.has("drv")) {
            out += " drv=";
            const auto& arr = r["drv"].array();
            for (std::size_t k = 0; k < arr.size(); ++k) out += (k ? "," : "") + arr[k].str();
        }
        return out;
    }
    if (t == "iter_end") return "iter_end passes=" + i("passes") + " rc=" + i("rc");
    if (t == "inst_call") {
        bool sp = r["step_pending"].boolean();
        std::string out = "inst_call inst=" + i("inst") + " call=" + s("call") + " init=" + b("init") +
                          " step_pending=" + b("step_pending") + " anal=" + s("anal") +
                          " mode=" + i("mode") + " time=" + x("time") + " t0=" + x("t0");
        if (!(sp && s("anal") == "TRAN")) out += " t1=" + x("t1");
        return out;
    }
    if (t == "dc_output")
        return "dc_output out=" + i("out") + " node=" + i("node") + " val=" + s("val") +
               " changed=" + b("changed") + " inst=" + s("inst");
    if (t == "post_output")
        return "post_output out=" + i("out") + " node=" + i("node") + " posted=" + x("posted") +
               " time=" + x("time") + " delay=" + x("delay") + " src=" + s("src") + " val=" + s("val") +
               " splice=" + b("splice") + " inst=" + s("inst");
    if (t == "post_inst")
        return "post_inst inst=" + i("inst") + " posted=" + x("posted") + " time=" + x("time") +
               " status=" + s("status") + " call=" + s("call");
    if (t == "dequeue")
        return "dequeue time=" + x("time") + " out_next=" + x("out_next") + " out_pending=" +
               i("out_pending") + " inst_next=" + x("inst_next") + " inst_pending=" + i("inst_pending");
    if (t == "deq_output")
        return "deq_output out=" + i("out") + " node=" + i("node") + " val=" + s("val") +
               " changed=" + b("changed");
    if (t == "deq_inst") return "deq_inst inst=" + i("inst");
    if (t == "backup") return "backup time=" + x("time");
    if (t == "accept") return "accept time=" + x("time");
    if (t == "hybrids")
        return "hybrids time=" + x("time") + " evt_step=" + x("evt_step") + " num_hybrids=" +
               i("num_hybrids") + " called=" + i("called") + " reject=" +
               (r["reject"].is_null() ? std::string("null") : s("reject")) +
               " bp_current=" + x("bp_current");
    if (t == "op_alter") return "op_alter num_changed=" + i("num_changed");
    if (t == "analog_call") {
        auto strs = [](const et::Value& v) {
            std::vector<std::string> out;
            for (const et::Value& e : v.array()) out.push_back(e.is_null() ? "null" : e.str());
            return out;
        };
        auto reals = [](const et::Value& v) {
            std::vector<std::string> out;
            for (const et::Value& e : v.array()) out.push_back(hex(e.real()));
            return out;
        };
        std::vector<std::vector<std::string>> partial;
        for (const et::Value& row : r["partial"].array()) partial.push_back(reals(row));
        return analog_call_line(s("name"), r["inst"].integer(), r["mode"].integer(), s("anal"),
                                r["init"].boolean(), r["anal_init"].boolean(), r["time"].real(),
                                r["pert"].integer(), reals(r["in"]), strs(r["ev_in"]),
                                reals(r["out"]), partial);
    }
    return {};
}

// CKTsetBreak (cktsetbk.c:20-90) on the two breakpoints the golden records;
// the breakpoints after them are not known and not needed by these decks.
class Breaks final : public AnalogServices {
public:
    explicit Breaks(HostState& host) : host_(host) {}
    void reset(double b0, double b1) {
        list_ = {b0, b1};
        sync();
    }
    int set_break(double time) override {
        if (list_.empty()) return 0;
        if (time == host_.time) return 0;  // AlmostEqualUlps(time, CKTtime, 3) for these decks
        if (host_.time > time) return 0;
        for (std::size_t i = 0; i < list_.size(); i++) {
            if (list_[i] > time) {
                if (list_[i] - time <= host_.min_break) {
                    list_[i] = time;
                    sync();
                    return 0;
                }
                if (i > 0 && time - list_[i - 1] <= host_.min_break) return 0;
                list_.insert(list_.begin() + static_cast<std::ptrdiff_t>(i), time);
                sync();
                return 0;
            }
        }
        // After the last known breakpoint: beyond what the decks reach.
        return 0;
    }

private:
    HostState& host_;
    std::vector<double> list_;
    void sync() {
        host_.has_breaks = list_.size() >= 2;
        if (host_.has_breaks) {
            host_.breaks[0] = list_[0];
            host_.breaks[1] = list_[1];
        }
    }
};

class Replay {
public:
    explicit Replay(const Fixture& fx)
        : fx_(fx), kernel_(types_), model_(this), recorder_(produced_), breaks_(kernel_.host()) {}

    void run() {
        records_ = et::read_trace(std::string(TEST_CIRCUITS_DIR) + "/" + fx_.golden);
        ASSERT_FALSE(records_.empty());
        ASSERT_NO_FATAL_FAILURE(build_instances());
        ASSERT_NO_FATAL_FAILURE(build_circuit());
        ASSERT_NO_FATAL_FAILURE(check_load_order());
        ASSERT_NO_FATAL_FAILURE(build_scripts());
        drive();
        compare();
    }

    void on_call(CallContext& ctx) {
        int inst = ctx.instance().inst_index;
        auto& queue = scripts_[inst];
        if (queue.empty()) {
            ADD_FAILURE() << "unexpected call of " << ctx.instance().name;
            return;
        }
        CallScript script = queue.front();
        queue.pop_front();
        for (const InCallAction& act : script.in_call) {
            if (act.schedule) {
                const OutputRef& ref = outputs_[static_cast<std::size_t>(act.sched.out)];
                Digital v = act.sched.value;
                if (ctx.port(ref.conn, ref.port).invert) DigitalNodeType::invert(v);
                ctx.schedule_output(static_cast<unsigned>(ref.conn), static_cast<unsigned>(ref.port),
                                    act.sched.delay, v);
            } else {
                ctx.event_queue(act.time);
            }
        }
        for (const OutputRef& ref : outputs_) {
            if (ref.inst != inst) continue;
            ctx.output_changed(ref.conn, ref.port) = false;
        }
        for (const OutAction& o : script.outputs) {
            const OutputRef& ref = outputs_[static_cast<std::size_t>(o.out)];
            Digital v = o.value;
            if (ctx.port(ref.conn, ref.port).invert) DigitalNodeType::invert(v);
            ctx.output_digital(ref.conn, ref.port) = v;
            ctx.output_delay(ref.conn, ref.port) = o.delay;
            ctx.output_changed(ref.conn, ref.port) = true;
        }
    }

    long analog_calls_compared = 0;
    long records_compared = 0;

private:
    struct OutputRef {
        int inst = 0;
        int conn = 0;
        int port = 0;
    };

    const Fixture& fx_;
    NodeTypeRegistry types_;
    EventKernel kernel_;
    ScriptModel model_;
    std::vector<std::string> produced_;
    Recorder recorder_;
    Breaks breaks_;
    std::vector<et::Record> records_;
    std::deque<MifInstance> insts_;
    std::vector<OutputRef> outputs_;
    std::map<int, std::deque<CallScript>> scripts_;
    std::vector<std::unique_ptr<EventModel>> owned_models_;
    std::set<int> hybrid_insts_;
    std::string analysis_;
    Circuit ckt_;
    std::map<int, XspiceHybridDevice*> devices_;  // by instance index
    std::map<int, std::vector<int32_t>> analog_nodes_;  // input equations, conn/port order

    static MifParamData make_param(const models::ParamSpec& ps, const double* given) {
        MifParamData pd;
        pd.is_null = given == nullptr;
        pd.size = 1;
        pd.element.resize(1);
        MifValue& v = pd.element[0];
        if (given != nullptr) {
            switch (ps.type) {
            case models::DataType::Real: v.rvalue = *given; break;
            case models::DataType::Integer: v.ivalue = static_cast<int>(*given); break;
            case models::DataType::Boolean: v.bvalue = *given != 0.0; break;
            default: ADD_FAILURE() << "unsupported parameter type of " << ps.name; break;
            }
        } else if (ps.num_defaults > 0) {
            const models::ParamValue& dv = ps.defaults[0];
            switch (ps.type) {
            case models::DataType::Real: v.rvalue = dv.rvalue_cmpp; break;
            case models::DataType::Integer: v.ivalue = dv.ivalue; break;
            case models::DataType::Boolean: v.bvalue = dv.bvalue; break;
            case models::DataType::String: v.svalue = dv.svalue; break;
            default: break;
            }
        }
        return pd;
    }

    void build_bridge(MifInstance& inst, const InstSpec& spec) {
        models::CodeModelLookup lk = models::find_code_model(spec.model);
        ASSERT_NE(lk.spec, nullptr) << spec.model;
        const models::CodeModelSpec& cs = *lk.spec;
        std::unique_ptr<EventModel> m = models::digital::make_model(spec.model);
        ASSERT_NE(m, nullptr) << spec.model << " has no translation";
        inst.model = m.get();
        owned_models_.push_back(std::move(m));
        ASSERT_EQ(static_cast<int>(spec.ports.size()), cs.num_ports) << spec.name;
        for (int c = 0; c < cs.num_ports; ++c) {
            const models::PortSpec& ps = cs.ports[c];
            const std::vector<PortSpec>& list = spec.ports[static_cast<std::size_t>(c)];
            MifConnData conn;
            conn.name = ps.name;
            conn.is_null = list.empty();
            conn.is_input = ps.direction != models::Direction::Out;
            conn.is_output = ps.direction != models::Direction::In;
            conn.size = static_cast<int>(list.size());
            for (const PortSpec& p : list) {
                MifPortData port;
                if (p.digital) {
                    port.type = MifPortType::Digital;
                    port.type_str = "d";
                    inst.event_driven = true;
                } else {
                    port.type = p.analog_type == 'g' ? MifPortType::Conductance : MifPortType::Voltage;
                    port.type_str = std::string(1, p.analog_type);
                    inst.analog = true;
                }
                port.pos_node_str = p.node;
                port.invert = p.invert;
                conn.port.push_back(port);
            }
            inst.conn.push_back(std::move(conn));
        }
        for (int p = 0; p < cs.num_params; ++p) {
            const double* given = nullptr;
            for (const auto& [name, value] : spec.params)
                if (name == cs.params[p].name) given = &value;
            inst.param.push_back(make_param(cs.params[p], given));
        }
    }

    void build_instances() {
        for (const InstSpec& spec : fx_.insts) {
            insts_.emplace_back();
            MifInstance& inst = insts_.back();
            inst.name = spec.name;
            inst.model = &model_;
            if (!spec.model.empty()) {
                ASSERT_NO_FATAL_FAILURE(build_bridge(inst, spec));
                continue;
            }
            for (const ConnSpec& c : spec.conns) {
                MifConnData conn;
                conn.name = c.name;
                conn.is_null = c.ports.empty();
                conn.is_input = c.in;
                conn.is_output = c.out;
                conn.size = static_cast<int>(c.ports.size());
                for (const PortSpec& p : c.ports) {
                    MifPortData port;
                    port.type = MifPortType::Digital;
                    port.type_str = "d";
                    port.pos_node_str = p.node;
                    port.invert = p.invert;
                    conn.port.push_back(port);
                    inst.event_driven = true;
                }
                inst.conn.push_back(std::move(conn));
            }
        }
        for (std::size_t n = 0; n < insts_.size(); ++n) {
            MifInstance& inst = insts_[n];
            for (int c = 0; c < inst.num_conn(); ++c) {
                for (int p = 0; p < inst.conn[static_cast<std::size_t>(c)].size; ++p) {
                    const MifPortData& port =
                        inst.conn[static_cast<std::size_t>(c)].port[static_cast<std::size_t>(p)];
                    if (port.type != MifPortType::Digital) continue;
                    std::string err = kernel_.register_terminal(inst, port.pos_node_str, "d", c, p);
                    ASSERT_EQ(err, "");
                    if (inst.conn[static_cast<std::size_t>(c)].is_output)
                        outputs_.push_back({inst.inst_index, c, p});
                }
            }
            if (!fx_.insts[n].model.empty()) hybrid_insts_.insert(inst.inst_index);
        }
        ASSERT_EQ(kernel_.init(), 0);
        if (fx_.max_op_alternations > 0) kernel_.limits().max_op_alternations = fx_.max_op_alternations;
        for (const et::Record& r : records_) {
            if (r.type() == "analysis") {
                kernel_.options().op_alternate = r["op_alternate"].boolean();
                analysis_ = r["name"].str();
                EXPECT_EQ(kernel_.counts().num_hybrids, r["num_hybrids"].integer());
            }
        }
        for (int i = 0; i < kernel_.counts().num_nodes; ++i) kernel_.node_info(i).save = false;
        kernel_.set_trace_sink(&recorder_);
        kernel_.host().min_break = fx_.min_break;
        kernel_.set_analog_services(&breaks_);
    }

    // One XspiceHybridDevice per bridge, in a Circuit that sets their load
    // order, roles, branch equations and state vectors. Model order: one
    // model card per bridge type in fixture order (an instance's model is
    // created when the first instance using it is parsed), instance order:
    // fixture order.
    void build_circuit() {
        std::map<std::string, int> model_order;
        int instance_order = 0;
        for (std::size_t n = 0; n < insts_.size(); ++n) {
            const InstSpec& spec = fx_.insts[n];
            if (spec.model.empty()) continue;
            MifInstance& inst = insts_[n];
            std::vector<std::vector<MifAnalogPort>> ports(inst.conn.size());
            std::vector<int32_t> inputs;
            for (std::size_t c = 0; c < inst.conn.size(); ++c) {
                for (const MifPortData& p : inst.conn[c].port) {
                    MifAnalogPort ap;
                    if (!is_event_port_type(p.type)) {
                        ap.pos_node = static_cast<int32_t>(ckt_.node(p.pos_node_str));
                        if (inst.conn[c].is_input) inputs.push_back(ap.pos_node);
                    }
                    ports[c].push_back(std::move(ap));
                }
            }
            analog_nodes_[inst.inst_index] = inputs;
            const std::string key = spec.model + "/" + (spec.name.rfind("auto_", 0) == 0 ? "auto" : "");
            if (!model_order.count(key)) {
                int next = static_cast<int>(model_order.size());
                model_order[key] = next;
            }
            auto dev = std::make_unique<XspiceHybridDevice>(
                spec.name, kernel_, inst, std::move(ports),
                XspiceHybridDevice::device_type_for(spec.model));
            dev->set_ngspice_setup_order(model_order[key], instance_order++);
            devices_[inst.inst_index] = dev.get();
            ckt_.add_device(std::move(dev));
        }
        ckt_.finalize();
    }

    // The order of the first load's analog calls in the golden equals the
    // circuit's load order of the hybrids.
    void check_load_order() {
        std::vector<std::string> golden;
        for (const et::Record& r : records_) {
            if (r.type() != "analog_call") continue;
            const std::string name = r["name"].str();
            if (std::find(golden.begin(), golden.end(), name) != golden.end()) break;
            golden.push_back(name);
        }
        std::vector<std::string> ours;
        for (const Device* dev : ckt_.device_load_order())
            if (dynamic_cast<const XspiceHybridDevice*>(dev)) ours.push_back(dev->name());
        EXPECT_EQ(ours, golden) << fx_.golden;
    }

    void build_scripts() {
        CallScript* cur = nullptr;
        for (const et::Record& r : records_) {
            const std::string& t = r.type();
            // Breakpoint and truncation records of the transient trace: not call content.
            if (et::is_transient_only_kind(t)) continue;
            if (t == "inst_call") {
                int inst = static_cast<int>(r["inst"].integer());
                if (hybrid_insts_.count(inst)) {
                    cur = nullptr;
                    continue;
                }
                auto& q = scripts_[inst];
                q.push_back(CallScript{});
                cur = &q.back();
                continue;
            }
            if (cur == nullptr) continue;
            if (t == "post_inst" && r["call"].str() == "EVENT") {
                InCallAction act;
                act.time = r["time"].real();
                cur->in_call.push_back(act);
            } else if (t == "post_output" && r["src"].str() == "schedule") {
                InCallAction act;
                act.schedule = true;
                act.sched = {static_cast<int>(r["out"].integer()), unpost(r), r["delay"].real()};
                cur->in_call.push_back(act);
            } else if (t == "post_output") {
                cur->outputs.push_back({static_cast<int>(r["out"].integer()), unpost(r), r["delay"].real()});
            } else if (t == "dc_output") {
                cur->outputs.push_back({static_cast<int>(r["out"].integer()), unpost(r), 0.0});
            } else {
                cur = nullptr;
            }
        }
    }

    Digital unpost(const et::Record& r) {
        Digital v = parse_digital(r["val"].str());
        const OutputRef& ref = outputs_[static_cast<std::size_t>(r["out"].integer())];
        const MifInstance& inst = kernel_.instance(ref.inst);
        if (inst.conn[static_cast<std::size_t>(ref.conn)].port[static_cast<std::size_t>(ref.port)].invert)
            DigitalNodeType::invert(v);
        return v;
    }

    void copy_state(double* dst, const double* src) {
        std::memcpy(dst, src, static_cast<std::size_t>(ckt_.num_states()) * sizeof(double));
    }

    void analog_call(const et::Record& r, double delta) {
        const int inst = static_cast<int>(r["inst"].integer());
        auto it = devices_.find(inst);
        ASSERT_NE(it, devices_.end()) << "analog call of non-hybrid " << r["name"].str();
        HostState& host = kernel_.host();
        MifInfo& mif = kernel_.mif();
        host.mode = r["mode"].integer();
        mif.circuit.anal_type = parse_anal(r["anal"].str());

        IntegratorCtx ctx;
        ctx.mode = static_cast<int>(r["mode"].integer());
        ctx.current_time = r["time"].real();
        ctx.delta_old[0] = delta;
        ctx.options = &ckt_.options;

        std::vector<double> voltages(static_cast<std::size_t>(ckt_.num_vars()), 0.0);
        const auto& ins = r["in"].array();
        const auto& nodes = analog_nodes_[inst];
        ASSERT_EQ(ins.size(), nodes.size()) << r["name"].str();
        for (std::size_t k = 0; k < nodes.size(); ++k)
            voltages[static_cast<std::size_t>(nodes[k])] = ins[k].real();
        NumericMatrix mat(ckt_.pattern());
        std::vector<double> rhs(static_cast<std::size_t>(ckt_.num_vars()), 0.0);

        const IntegratorCtx* saved = tls_integrator_ctx;
        tls_integrator_ctx = &ctx;
        it->second->evaluate(voltages, mat, rhs);
        tls_integrator_ctx = saved;
    }

    void drive() {
        ASSERT_EQ(kernel_.setup(analysis_), 0);
        MifInfo& mif = kernel_.mif();
        HostState& host = kernel_.host();
        mif.circuit.anal_type = Analysis::Dc;

        // The attempt delta (CKTdeltaOld[0]) of each analog call: the delta
        // of the tran_step record that ends its NIiter.
        std::vector<double> step_delta(records_.size(), 0.0);
        {
            double next = 0.0;
            for (std::size_t i = records_.size(); i-- > 0;) {
                if (records_[i].type() == "tran_step") next = records_[i]["delta"].real();
                if (records_[i].type() == "tran_plan") next = 0.0;
                step_delta[i] = next;
            }
        }

        const et::Record* last_call = nullptr;
        bool tran_started = false;
        bool rotate_pending = false;
        bool firsttime = true;
        auto rotate = [&] {
            if (!rotate_pending) return;
            ckt_.rotate_state();
            rotate_pending = false;
        };
        for (std::size_t idx = 0; idx < records_.size(); ++idx) {
            const et::Record& r = records_[idx];
            const std::string& t = r.type();
            if (t == "inst_call") {
                last_call = &r;
            } else if (t == "op_begin") {
                mif.circuit.anal_type = Analysis::Dc;
                mif.circuit.evt_step = 0.0;
                if (r["first_call"].boolean()) kernel_.op_mark_first_call();
            } else if (t == "iter_begin") {
                mif.circuit.anal_type = parse_anal(r["anal"].str());
                mif.circuit.evt_step = r["evt_step"].real();
                host.mode = r["mode"].integer();
                kernel_.iterate();
            } else if (t == "hybrids") {
                if (last_call) {
                    host.mode = (*last_call)["mode"].integer();
                    mif.circuit.anal_type = parse_anal((*last_call)["anal"].str());
                }
                if (tran_started) {
                    rotate();
                    mif.circuit.anal_type = Analysis::Tran;
                    mif.breakpoint.current = 1.0e30;  // dctran.c:692
                }
                host.time = r["time"].real();
                mif.circuit.evt_step = r["evt_step"].real();
                kernel_.call_hybrids();
            } else if (t == "post_inst" && r["call"].str() == "ANALOG") {
                // Emitted by the bridge during the analog call that follows.
                mif.circuit.evt_step = r["posted"].real();
            } else if (t == "analog_call") {
                if (r["pert"].integer() != -1) continue;  // made by the same evaluate
                rotate();
                ASSERT_NO_FATAL_FAILURE(analog_call(r, step_delta[idx]));
                ++analog_calls_compared;
            } else if (t == "op_alter") {
                produced_.push_back("op_alter num_changed=" +
                                    std::to_string(kernel_.output_queue().num_changed));
                if (r["exit"].str() != "continue") kernel_.op_save(analysis_ == "dcop", 0.0);
            } else if (t == "dequeue") {
                mif.circuit.evt_step = r["time"].real();
                mif.breakpoint.current = 1e30;
                kernel_.dequeue(r["time"].real());
            } else if (t == "tran_plan") {
                if (!tran_started) {
                    copy_state(ckt_.state1(), ckt_.state0());  // dctran.c:318-321
                    tran_started = true;
                }
                rotate_pending = true;
                host.time = r["time"].real();
                host.delta = r["delta"].real();
                breaks_.reset(r["brk0"].real(), r["brk1"].real());
            } else if (t == "tran_event") {
                host.delta = r["delta"].real();
            } else if (t == "tran_step") {
                if (firsttime) {  // dctran.c:713-718
                    copy_state(ckt_.state2(), ckt_.state1());
                    copy_state(ckt_.state3(), ckt_.state1());
                }
                if (r["outcome"].str() == "first") firsttime = false;
                host.time = r["new_time"].real();
                host.delta = r["new_delta"].real();
            } else if (t == "backup") {
                host.time = r["ckt_time"].real();
                host.delta = r["delta"].real();
                kernel_.backup(r["time"].real());
            } else if (t == "accept") {
                host.time = r["time"].real();
                kernel_.accept(r["time"].real());
            }
        }
        for (const auto& [inst, q] : scripts_)
            EXPECT_TRUE(q.empty()) << q.size() << " scripted calls of instance " << inst << " not made";
    }

    void compare() {
        std::vector<std::string> expected;
        std::vector<long> seqs;
        for (const et::Record& r : records_) {
            std::string line = golden_line(r);
            if (line.empty()) continue;
            expected.push_back(line);
            seqs.push_back(r.seq());
        }
        std::size_t n = std::min(expected.size(), produced_.size());
        for (std::size_t i = 0; i < n; ++i) {
            if (expected[i] != produced_[i]) {
                ADD_FAILURE() << fx_.golden << ": first difference at golden record n=" << seqs[i]
                              << "\n  golden: " << expected[i] << "\n  ours:   " << produced_[i];
                return;
            }
        }
        EXPECT_EQ(expected.size(), produced_.size()) << fx_.golden;
        records_compared = static_cast<long>(n);
        EXPECT_GT(recorder_.analog_calls, 0);
        std::printf("[ hybrid replay ] %s: %ld records, %ld analog calls\n", fx_.golden,
                    records_compared, recorder_.analog_calls);
    }
};

void ScriptModel::call(CallContext& ctx) const { replay_->on_call(ctx); }

void replay(const Fixture& fx) {
    Replay r(fx);
    r.run();
}

// .tran 1n 480n: CKTmaxStep = 1n, CKTdelmin = 1e-20, CKTminBreak = 1e-19.
constexpr double kMinBreak1n = 10.0 * (1e-11 * 1e-9);

std::vector<std::pair<std::string, double>> adc_params(const char* lo, const char* hi) {
    return {{"in_low", num(lo)}, {"in_high", num(hi)}};
}
std::vector<std::pair<std::string, double>> dac_params() {
    return {{"out_low", num("0")}, {"out_high", num("3.3")}};
}

}  // namespace

TEST(HybridReplay, StartupFeedbackGates) {
    replay({"mixed_signal/dc/goldens/startup_feedback_gates.trace.jsonl.gz",
            {bridge("a1", "adc_bridge", {{av("sb")}, {d("s")}}, adc_params("1.5", "2.5")),
             bridge("a2", "adc_bridge", {{av("rb")}, {d("r")}}, adc_params("1.5", "2.5")),
             gate("a3", {d("s"), d("qb")}, "q"), gate("a4", {d("r"), d("q")}, "qb"),
             bridge("a5", "dac_bridge", {{d("q")}, {av("aq")}}, dac_params()),
             bridge("a6", "dac_bridge", {{d("qb")}, {av("aqb")}}, dac_params())}});
}

TEST(HybridReplay, NoOpAlter) {
    replay({"mixed_signal/dc/goldens/noopalter.trace.jsonl.gz",
            {bridge("a1", "adc_bridge", {{av("vv")}, {d("fb")}}, adc_params("1.4", "1.6")),
             gate("a2", {d("fb")}, "q"),
             bridge("a3", "dac_bridge", {{d("q")}, {av("aq")}}, dac_params())}});
}

TEST(HybridReplay, MaxOpAlterReached) {
    replay({"mixed_signal/dc/goldens/maxopalter_reached.trace.jsonl.gz",
            {bridge("a1", "adc_bridge", {{av("vv")}, {d("fb")}}, adc_params("1.4", "1.6")),
             gate("a2", {d("fb")}, "q"),
             bridge("a3", "dac_bridge", {{d("q")}, {av("aq")}}, dac_params())},
            2});
}

TEST(HybridReplay, StartupContention) {
    replay({"mixed_signal/dc/goldens/startup_contention.trace.jsonl.gz",
            {bridge("a1", "adc_bridge", {{av("hi")}, {d("h")}}, adc_params("1.5", "2.5")),
             bridge("a2", "adc_bridge", {{av("lo")}, {d("l")}}, adc_params("1.5", "2.5")),
             gate("a3", {d("h")}, "y"), gate("a4", {d("l")}, "y"),
             bridge("a5", "dac_bridge", {{d("y")}, {av("ay")}}, dac_params())}});
}

TEST(HybridReplay, StartupInvertedInput) {
    replay({"mixed_signal/dc/goldens/startup_inverted_input.trace.jsonl.gz",
            {bridge("a1", "adc_bridge", {{av("hi")}, {d("h")}}, adc_params("1.5", "2.5")),
             gate("a2", {d("h", true)}, "y1"), gate("a3", {d("u", true)}, "y2"),
             bridge("a4", "dac_bridge", {{d("y1")}, {av("ay1")}}, dac_params()),
             bridge("a5", "dac_bridge", {{d("y2")}, {av("ay2")}}, dac_params())}});
}

// Convergence limiting of the ADC inputs (0, 0.1, 0.2, ... 0.9765625).
TEST(HybridReplay, TwoAutoDacs) {
    replay({"mixed_signal/dc/goldens/two_auto_dacs.trace.jsonl.gz",
            {gate("a.x1.au1", {d("a"), d("b")}, "y1"), gate("a.x2.au1", {d("a"), d("c")}, "y2"),
             auto_dac("auto_dac3", {"y1", "y2"}), auto_adc("auto_adc4", 3, {"a", "b", "c"})}});
}

TEST(HybridReplay, TransientInverterMC54F04) {
    replay({"mixed_signal/tran_reference/goldens/MC54F04_ca0b1a69.trace.jsonl.gz",
            {gate("a.x1.ainv", {d("in_p")}, "out_net"), auto_dac("auto_dac3", {"out_net"}),
             auto_adc("auto_adc4", 1, {"in_p"})},
            -1, kMinBreak1n});
}

TEST(HybridReplay, TransientTristateNand74S134) {
    std::vector<std::string> ins = {"in_p", "in_m", "net_c", "net_d", "net_e", "net_f",
                                    "net_g", "net_h", "net_i", "net_j", "net_k", "net_l"};
    std::vector<std::string> adc_outs = ins;
    adc_outs.insert(adc_outs.begin(), "net_ocbar");
    replay({"mixed_signal/tran_reference/goldens/74S134_c5716168.trace.jsonl.gz",
            {gate("a.x1.au1", {d("net_ocbar")}, "x1.oc"),
             gate("a.x1.au2", digital(ins), "x1.con_au2_y"),
             scripted("a.x1.au2_tri", {in({d("x1.con_au2_y")}), conn("enable", true, false, {d("x1.oc")}),
                                       out({d("out_net")})}),
             auto_dac("auto_dac3", {"out_net"}), auto_adc("auto_adc4", 13, adc_outs)},
            -1, kMinBreak1n});
}

// bidi_bridge with two ports on nodes with two drivers.
TEST(HybridReplay, TransientBidiMultiDriver10107) {
    replay({"mixed_signal/tran_reference/goldens/10107_d119938d.trace.jsonl.gz",
            {scripted("a.x1.au1_0", {out({d("net_ain1")})}),
             scripted("a.x1.au1_1", {out({d("net_ain2")})}),
             gate("a.x1.au2", {d("net_ain1"), d("net_ain2")}, "x1.aout_o"),
             gate("a.x1.au3", {d("x1.aout_o")}, "net_aout"),
             gate("a.x1.au4", {d("x1.aout_o")}, "net_aoutbar"),
             auto_dac("auto_dac3", {"net_aout", "net_aoutbar"}),
             auto_bidi("auto_bidi4", {"net_ain1", "net_ain2"})},
            -1, kMinBreak1n});
}

// All three bridge types in one circuit: the load order adc_bridge,
// dac_bridge, bidi_bridge (DEVices slots 77, 78, 79) is the golden's.
TEST(HybridReplay, TransientAdcDacBidi74AS286) {
    std::vector<std::string> adc = {"in_p",  "in_m",  "net_c", "net_d", "net_e",
                                    "net_f", "net_g", "net_h", "net_i", "net_xmitbar"};
    replay({"mixed_signal/tran_reference/goldens/74AS286_c7cf88b0.trace.jsonl.gz",
            {gate("a.x1.a_2402", {d("net_p_i/o")}, "x1.pio"),
             gate("a.x1.a_2403", {d("in_p"), d("in_m")}, "x1.tmp__4211"),
             gate("a.x1.a_2404", {d("x1.tmp__4211"), d("net_c", true)}, "x1.nx1"),
             gate("a.x1.a_2405", {d("net_d"), d("net_e")}, "x1.tmp__4215"),
             gate("a.x1.a_2406", {d("x1.tmp__4215"), d("net_f", true)}, "x1.nx2"),
             gate("a.x1.a_2407", {d("net_g"), d("net_h")}, "x1.tmp__4219"),
             gate("a.x1.a_2408", {d("x1.tmp__4219"), d("net_i", true)}, "x1.nx3"),
             gate("a.x1.a_2409", {d("x1.nx1"), d("x1.nx2")}, "x1.tmp__4223"),
             gate("a.x1.a_2410", {d("x1.tmp__4223"), d("x1.nx3", true)}, "x1.piobar"),
             gate("a.x1.a_2411", {d("x1.piobar", true)}, "x1.p_i/o_o"),
             gate("a.x1.a_2412", {d("x1.piobar", true)}, "x1.pio2"),
             gate("a.x1.a_2413", {d("x1.pio2"), d("x1.pio", true)}, "x1.nxfin"),
             gate("a.x1.a_2414", {d("x1.nxfin"), d("net_xmitbar")}, "x1.p_err_o"),
             scripted("a.x1.a_2415", {in({d("x1.p_i/o_o")}),
                                      conn("enable", true, false, {d("net_xmitbar", true)}),
                                      out({d("net_p_i/o")})}),
             gate("a.x1.a_2416", {d("x1.p_err_o")}, "net_p_err"),
             auto_dac("auto_dac4", {"net_p_err"}), auto_adc("auto_adc5", 10, adc),
             auto_bidi("auto_bidi6", {"net_p_i/o"})},
            -1, kMinBreak1n});
}
