// Model-level replay of ngspice 47 event-trace goldens (see model_replay.hpp).
// The driver and the record comparison are those of tests/unit/test_event_replay.cpp.
#include "framework/model_replay.hpp"

#include <gtest/gtest.h>

#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/models/digital/factory.hpp"
#include "event/models/registry.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"

#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace neospice::test::model_replay {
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

struct OutAction {
    int out = 0;
    Digital value;  // before the port's inversion
    double delay = 0.0;
};
struct InCallAction {
    bool schedule = false;
    double time = 0.0;  // cm_event_queue
    OutAction sched;    // cm_schedule_output
};
struct CallScript {
    long seq = 0;
    std::vector<InCallAction> in_call;
    std::vector<OutAction> outputs;
    bool set_bp = false;
    double bp = 0.0;
};

class Replay;

class ScriptModel final : public EventModel {
public:
    explicit ScriptModel(Replay* r) : replay_(r) {}
    void call(CallContext& ctx) const override;

private:
    Replay* replay_;
};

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
        const EventValue& v = ni.num_outputs > 1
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

private:
    std::vector<std::string>& out_;
};

// The same text from a golden record, or empty for records the kernel does
// not emit.
std::string golden_line(const et::Record& r, bool tran_step_pending_skip_t1) {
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
        if (!(sp && s("anal") == "TRAN" && tran_step_pending_skip_t1)) out += " t1=" + x("t1");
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
    return {};
}

class Replay {
public:
    Replay(const Fixture& fx) : fx_(fx), kernel_(types_), model_(this), recorder_(produced_) {}

    void run() {
        records_ = et::read_trace(std::string(TEST_CIRCUITS_DIR) + "/" + fx_.golden);
        ASSERT_FALSE(records_.empty());
        build_instances();
        ASSERT_NO_FATAL_FAILURE(check_tables());
        ASSERT_NO_FATAL_FAILURE(build_scripts());
        drive();
        compare();
        check_history();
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
        if (script.set_bp) kernel_.mif().breakpoint.current = script.bp;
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
    std::vector<et::Record> records_;
    std::deque<MifInstance> insts_;
    std::vector<OutputRef> outputs_;
    std::map<int, std::deque<CallScript>> scripts_;
    std::vector<std::unique_ptr<EventModel>> owned_models_;
    std::set<int> model_inst_;  // instances that run a translated model
    std::string analysis_;
    bool tran_ = false;

    // MIFparam defaults of a model (mifsetup.c:130-250): every parameter not
    // given on the model card is null and holds the cmpp-compiled default.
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

    void build_model_instance(MifInstance& inst, const InstSpec& spec) {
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
                port.type = MifPortType::Digital;
                port.type_str = "d";
                port.pos_node_str = p.node;
                port.invert = p.invert;
                conn.port.push_back(port);
                inst.event_driven = true;
            }
            inst.conn.push_back(std::move(conn));
        }
        for (int p = 0; p < cs.num_params; ++p) {
            const double* given = nullptr;
            for (const auto& [name, value] : spec.params)
                if (name == cs.params[p].name) given = &value;
            inst.param.push_back(make_param(cs.params[p], given));
        }
        for (const auto& [name, value] : spec.params) {
            bool known = false;
            for (int p = 0; p < cs.num_params; ++p) known = known || name == cs.params[p].name;
            EXPECT_TRUE(known) << spec.model << " has no parameter " << name;
        }
        for (int s = 0; s < cs.num_static_vars; ++s) {
            MifInstVarData iv;
            iv.size = 1;
            iv.element.resize(1);
            inst.inst_var.push_back(std::move(iv));
        }
    }

    void build_instances() {
        for (const InstSpec& spec : fx_.insts) {
            insts_.emplace_back();
            MifInstance& inst = insts_.back();
            inst.name = spec.name;
            inst.model = &model_;
            if (!spec.model.empty()) {
                ASSERT_NO_FATAL_FAILURE(build_model_instance(inst, spec));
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
                    port.type = p.digital ? MifPortType::Digital : MifPortType::Voltage;
                    port.type_str = p.digital ? "d" : "v";
                    port.pos_node_str = p.node;
                    port.invert = p.invert;
                    conn.port.push_back(port);
                    if (p.digital)
                        inst.event_driven = true;
                    else
                        inst.analog = true;
                }
                inst.conn.push_back(std::move(conn));
            }
        }
        // MIF_INP2A registers event terminals connection by connection.
        for (std::size_t n = 0; n < insts_.size(); ++n) {
            MifInstance& inst = insts_[n];
            for (int c = 0; c < inst.num_conn(); ++c) {
                for (int p = 0; p < inst.conn[static_cast<std::size_t>(c)].size; ++p) {
                    const MifPortData& port = inst.conn[static_cast<std::size_t>(c)].port[static_cast<std::size_t>(p)];
                    if (port.type != MifPortType::Digital) continue;
                    std::string err = kernel_.register_terminal(inst, port.pos_node_str, "d", c, p);
                    ASSERT_EQ(err, "");
                    if (inst.conn[static_cast<std::size_t>(c)].is_output)
                        outputs_.push_back({inst.inst_index, c, p});
                }
            }
        }
        for (std::size_t n = 0; n < insts_.size(); ++n)
            if (!fx_.insts[n].model.empty()) model_inst_.insert(insts_[n].inst_index);
        ASSERT_EQ(kernel_.init(), 0);
        if (fx_.digital_delay_type) {
            kernel_.options().has_digital_delay_type = true;
            kernel_.options().digital_delay_type = *fx_.digital_delay_type;
        }
        if (fx_.max_op_alternations > 0) kernel_.limits().max_op_alternations = fx_.max_op_alternations;
        for (const et::Record& r : records_)
            if (r.type() == "analysis") kernel_.options().op_alternate = r["op_alternate"].boolean();
        // main.c:1569: batch mode (-r) calls EVTdiscard, clearing every save flag.
        for (int i = 0; i < kernel_.counts().num_nodes; ++i) kernel_.node_info(i).save = false;
        kernel_.set_trace_sink(&recorder_);
    }

    void check_tables() {
        for (const et::Record& r : records_) {
            const std::string& t = r.type();
            if (t == "analysis") {
                analysis_ = r["name"].str();
                tran_ = analysis_ == "tran";
                const auto& c = kernel_.counts();
                EXPECT_EQ(c.num_insts, r["num_insts"].integer());
                EXPECT_EQ(c.num_hybrids, r["num_hybrids"].integer());
                EXPECT_EQ(c.num_nodes, r["num_nodes"].integer());
                EXPECT_EQ(c.num_outputs, r["num_outputs"].integer());
                EXPECT_EQ(c.num_ports, r["num_ports"].integer());
                EXPECT_EQ(kernel_.limits().max_event_passes, r["max_event_passes"].integer());
                EXPECT_EQ(kernel_.limits().max_op_alternations, r["max_op_alternations"].integer());
            } else if (t == "node") {
                int i = static_cast<int>(r["node"].integer());
                ASSERT_LT(i, kernel_.counts().num_nodes);
                const auto& ni = kernel_.node_info(i);
                EXPECT_EQ(ni.name, r["name"].str());
                EXPECT_EQ(ni.num_outputs, r["num_outputs"].integer()) << ni.name;
                EXPECT_EQ(ni.num_insts, r["num_insts"].integer()) << ni.name;
                EXPECT_EQ(ni.invert, r["invert"].boolean()) << ni.name;
                EXPECT_EQ(ni.save, r["save"].boolean()) << ni.name;
            } else if (t == "inst") {
                int i = static_cast<int>(r["inst"].integer());
                ASSERT_LT(i, kernel_.counts().num_insts);
                const MifInstance& inst = kernel_.instance(i);
                EXPECT_EQ(inst.name, r["name"].str());
                EXPECT_EQ(inst.analog, r["analog"].boolean()) << inst.name;
                bool hybrid = false;
                for (const MifInstance* h : kernel_.hybrids()) hybrid = hybrid || h == &inst;
                EXPECT_EQ(hybrid, r["hybrid"].boolean()) << inst.name;
            } else if (t == "output") {
                int o = static_cast<int>(r["out"].integer());
                ASSERT_LT(o, kernel_.counts().num_outputs);
                const auto& oi = kernel_.output_info(o);
                EXPECT_EQ(oi.node_index, r["node"].integer());
                EXPECT_EQ(oi.output_subindex, r["subindex"].integer());
                EXPECT_EQ(oi.inst_index, r["inst"].integer());
                const auto& pi = kernel_.port_info(oi.port_index);
                EXPECT_EQ(pi.conn_name, r["conn"].str());
                EXPECT_EQ(pi.port_num, r["port"].integer());
            }
        }
    }

    // Splits the golden's instance calls into per-instance call scripts.
    void build_scripts() {
        CallScript* cur = nullptr;
        CallScript* last = nullptr;
        for (const et::Record& r : records_) {
            const std::string& t = r.type();
            // Breakpoint and truncation records of the transient trace: not call content.
            if (et::is_transient_only_kind(t)) continue;
            if (t == "inst_call") {
                if (model_inst_.count(static_cast<int>(r["inst"].integer()))) {
                    cur = nullptr;
                    continue;
                }
                auto& q = scripts_[static_cast<int>(r["inst"].integer())];
                q.push_back(CallScript{});
                cur = last = &q.back();
                cur->seq = r.seq();
                continue;
            }
            if (t == "hybrids" && !r["reject"].is_null() && last) {
                last->set_bp = true;
                last->bp = r["bp_current"].real();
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

    // The value the model wrote: the recorded value before port inversion.
    Digital unpost(const et::Record& r) {
        Digital v = parse_digital(r["val"].str());
        const OutputRef& ref = outputs_[static_cast<std::size_t>(r["out"].integer())];
        const MifInstance& inst = kernel_.instance(ref.inst);
        if (inst.conn[static_cast<std::size_t>(ref.conn)].port[static_cast<std::size_t>(ref.port)].invert)
            DigitalNodeType::invert(v);
        return v;
    }

    void drive() {
        ASSERT_EQ(kernel_.setup(analysis_), 0);
        MifInfo& mif = kernel_.mif();
        HostState& host = kernel_.host();
        mif.circuit.anal_type = Analysis::Dc;
        const et::Record* last_call = nullptr;
        for (const et::Record& r : records_) {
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
                host.time = r["time"].real();
                mif.circuit.evt_step = r["evt_step"].real();
                mif.breakpoint.current = r["reject"].is_null() ? r["bp_current"].real() : 1e30;
                kernel_.call_hybrids();
            } else if (t == "post_inst" && r["call"].str() == "ANALOG") {
                int inst = static_cast<int>(r["inst"].integer());
                mif.circuit.call_type = CallType::Analog;
                mif.instance = &kernel_.instance(inst);
                mif.circuit.evt_step = r["posted"].real();
                kernel_.event_queue(kernel_.instance(inst), r["time"].real());
            } else if (t == "op_alter") {
                produced_.push_back("op_alter num_changed=" +
                                    std::to_string(kernel_.output_queue().num_changed));
                if (r["exit"].str() != "continue") kernel_.op_save(analysis_ == "dcop", 0.0);
            } else if (t == "dequeue") {
                mif.circuit.evt_step = r["time"].real();
                mif.breakpoint.current = 1e30;
                kernel_.dequeue(r["time"].real());
            } else if (t == "tran_plan") {
                host.time = r["time"].real();
                host.delta = r["delta"].real();
            } else if (t == "tran_event") {
                host.delta = r["delta"].real();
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
            std::string line = golden_line(r, true);
            if (line.empty()) continue;
            expected.push_back(line);
            seqs.push_back(r.seq());
        }
        std::size_t n = std::min(expected.size(), produced_.size());
        for (std::size_t i = 0; i < n; ++i) {
            if (expected[i] != produced_[i]) {
                ADD_FAILURE() << fx_.golden << ": first difference at golden record n=" << seqs[i]
                              << "\n  golden: " << expected[i] << "\n  kernel: " << produced_[i];
                return;
            }
        }
        EXPECT_EQ(expected.size(), produced_.size()) << fx_.golden;
    }

    void check_history() {
        for (const et::Record& r : records_) {
            if (r.type() != "history") continue;
            for (const et::Value& node : r["nodes"].array()) {
                int i = static_cast<int>(node["node"].integer());
                auto hist = kernel_.node_history(i);
                const auto& entries = node["entries"].array();
                ASSERT_EQ(hist.size(), entries.size()) << node["name"].str();
                for (std::size_t k = 0; k < entries.size(); ++k) {
                    EXPECT_EQ(hex(hist[k].step), hex(entries[k]["step"].real())) << node["name"].str();
                    EXPECT_EQ(hist[k].op, entries[k]["op"].boolean()) << node["name"].str();
                    EXPECT_EQ(digital_to_string(hist[k].value.digital), entries[k]["val"].str())
                        << node["name"].str();
                }
            }
        }
    }
};


void ScriptModel::call(CallContext& ctx) const { replay_->on_call(ctx); }

}  // namespace

PortSpec d(std::string node, bool invert) { return {std::move(node), true, invert}; }
PortSpec a(std::string node) { return {std::move(node), false, false}; }
std::vector<PortSpec> digital(const std::vector<std::string>& nodes) {
    std::vector<PortSpec> out;
    for (const auto& n : nodes) out.push_back(d(n));
    return out;
}
std::vector<PortSpec> analog(int count) {
    std::vector<PortSpec> out;
    for (int i = 0; i < count; ++i) out.push_back(a("an" + std::to_string(i)));
    return out;
}
ConnSpec conn(std::string name, bool in, bool out, std::vector<PortSpec> ports) {
    return {std::move(name), in, out, std::move(ports)};
}

InstSpec adc(std::string name, std::string ain, std::string dout) {
    InstSpec s;
    s.name = std::move(name);
    s.conns = {conn("in", true, false, {a(std::move(ain))}), conn("out", false, true, {d(std::move(dout))})};
    return s;
}
InstSpec dac(std::string name, std::string din, std::string aout) {
    InstSpec s;
    s.name = std::move(name);
    s.conns = {conn("in", true, false, {d(std::move(din))}), conn("out", false, true, {a(std::move(aout))})};
    return s;
}
InstSpec model(std::string name, std::string model_name, std::vector<std::vector<PortSpec>> ports,
               std::vector<std::pair<std::string, double>> params) {
    InstSpec s;
    s.name = std::move(name);
    s.model = std::move(model_name);
    s.ports = std::move(ports);
    s.params = std::move(params);
    return s;
}

void replay(const Fixture& fixture) {
    Replay r(fixture);
    r.run();
}

}  // namespace neospice::test::model_replay
