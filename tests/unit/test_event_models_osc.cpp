// d_osc (src/event/models/digital/d_osc.cpp) against ngspice 47 traces.
//
// Each deck is read through the neospice front end, so the instances, their
// parameters (the cntl_array / freq_array vectors), the XspiceHybridDevices
// and their load order come from the same elaboration as a simulation. The
// replay then drives the real event kernel and the real models from the
// golden trace (tests/circuits/mixed_signal/models/goldens), as
// test_hybrid_replay.cpp does for the bridges:
//
// - each golden analog_call with pert=-1 becomes one XspiceHybridDevice::
//   evaluate with the golden's analog inputs, mode and time (MIFload; for
//   d_osc the non-EVENT call that sets the initial state at TIME == 0);
// - op_begin, iter_begin, hybrids, dequeue, op_alter, backup and accept
//   records drive the kernel at the dctran.c / EVTop sites they record;
// - the host state the models read is the golden's: CKTtime and CKTdelta
//   from tran_plan, tran_event (after each event pass) and tran_step,
//   CKTdeltaOld[0] = CKTdelta at each attempt (dctran.c:680-682), CKTbreaks
//   from dctran.c:152-154 and then from the set_break / clr_break records.
//   CKTsetBreak requests that a model makes (cm_analog_set_perm_bkpt) take
//   their table from the golden's set_break record after the model's
//   perm_bkpt record, and their time must equal it.
//
// Every record the kernel and the models produce (inst_call with T(0) and
// T(1), dc_output, post_output, post_inst, the temp_bkpt and perm_bkpt
// breakpoint requests, hybrids with bp_current, dequeue, backup, accept,
// analog_call) must equal the golden's, in order; the final node histories
// must equal the history golden; the code-model messages must equal the
// "Instance: ... Message: ..." lines of the golden stdout. noncon of the
// analog_call records is not compared (it sums every analog device).
//
// The .op deck d_osc_op is also simulated with solve_dc and compared with
// its raw and history goldens.
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/models/digital/factory.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"
#include "parser/tokenizer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace {

const std::string kDir = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/models/";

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

std::string list(const std::vector<std::string>& v) {
    std::string s = "[";
    for (std::size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + v[i];
    return s + "]";
}

std::string analog_call_line(const std::string& name, long inst, long mode, const std::string& anal,
                             bool init, bool anal_init, double time, long pert,
                             const std::vector<std::string>& in, const std::vector<std::string>& ev_in,
                             const std::vector<std::string>& out,
                             const std::vector<std::vector<std::string>>& partial) {
    std::string p = "[";
    for (std::size_t i = 0; i < partial.size(); ++i) p += (i ? "," : "") + list(partial[i]);
    p += "]";
    return "analog_call name=" + name + " inst=" + std::to_string(inst) +
           " mode=" + std::to_string(mode) + " anal=" + anal + " init=" + tf(init) +
           " anal_init=" + tf(anal_init) + " time=" + hex(time) + " pert=" + std::to_string(pert) +
           " in=" + list(in) + " ev_in=" + list(ev_in) + " out=" + list(out) + " partial=" + p;
}

std::string temp_bkpt_line(long inst, double time, long rc, const std::string& reason,
                           double bp_current) {
    return "temp_bkpt inst=" + std::to_string(inst) + " time=" + hex(time) +
           " rc=" + std::to_string(rc) + " reason=" + reason + " bp_current=" + hex(bp_current);
}

std::string perm_bkpt_line(long inst, double time, const std::string& path) {
    return "perm_bkpt inst=" + std::to_string(inst) + " time=" + hex(time) + " path=" + path;
}

// The records of the kernel, the models and the hybrid adapters, as text.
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
        out_.push_back("inst_call inst=" + std::to_string(inst.inst_index) +
                       " call=" + call_name(cm.call_type) + " init=" + tf(cm.init) +
                       " step_pending=" + tf(type == CallType::StepPending) +
                       " anal=" + anal_name(cm.anal_type) + " mode=" + std::to_string(k.host().mode) +
                       " time=" + hex(cm.time) + " t0=" + hex(cm.t[0]) + " t1=" + hex(cm.t[1]));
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
    void temp_bkpt(int inst, double time, int rc, const char* reason, double bp_current) override {
        out_.push_back(temp_bkpt_line(inst, time, rc, reason, bp_current));
    }
    void perm_bkpt(int inst, double time, const char* path) override {
        out_.push_back(perm_bkpt_line(inst, time, path));
    }
    void analog_call(const EventKernel&, const MifInstance& inst, const MifCircuitData& cm,
                     long mode, int pert) override {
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
    if (t == "inst_call")
        return "inst_call inst=" + i("inst") + " call=" + s("call") + " init=" + b("init") +
               " step_pending=" + b("step_pending") + " anal=" + s("anal") + " mode=" + i("mode") +
               " time=" + x("time") + " t0=" + x("t0") + " t1=" + x("t1");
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
    if (t == "temp_bkpt")
        return temp_bkpt_line(r["inst"].integer(), r["time"].real(), r["rc"].integer(), s("reason"),
                              r["bp_current"].real());
    if (t == "perm_bkpt") return perm_bkpt_line(r["inst"].integer(), r["time"].real(), s("path"));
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

// CKTsetBreak for the requests of the models (cm_analog_set_perm_bkpt,
// cm.c:468-483): the request time must be the golden's, and the table after
// the call is the golden's set_break record.
class GoldenBreaks final : public AnalogServices {
public:
    explicit GoldenBreaks(HostState& host) : host_(host) {}
    void push(const et::Record* r) { pending_.push_back(r); }
    int set_break(double time) override {
        if (pending_.empty()) {
            ADD_FAILURE() << "CKTsetBreak(" << hex(time) << ") not in the golden";
            return 0;
        }
        const et::Record& r = *pending_.front();
        pending_.pop_front();
        EXPECT_EQ(hex(time), hex(r["time"].real())) << "set_break n=" << r.seq();
        apply(r);
        return 0;
    }
    void apply(const et::Record& r) {
        host_.has_breaks = true;
        host_.breaks[0] = r["brk0"].real();
        host_.breaks[1] = r["brk1"].real();
    }
    std::size_t unused() const { return pending_.size(); }

private:
    HostState& host_;
    std::deque<const et::Record*> pending_;
};

struct Fixture {
    std::string dir;   // deck directory; goldens in dir + "goldens/"
    std::string name;  // deck and golden base name
};

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// The .tran card of a deck: tstep tstop [tstart [tmax]].
struct TranArgs {
    double tstep = 0.0, tstop = 0.0, tstart = 0.0, tmax = 0.0;
};
TranArgs tran_args(const std::string& deck) {
    TranArgs a;
    std::istringstream in(deck);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string card;
        ls >> card;
        for (char& c : card) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (card != ".tran") continue;
        std::vector<double> v;
        std::string tok;
        while (ls >> tok && v.size() < 4) {
            if (std::tolower(static_cast<unsigned char>(tok[0])) == 'u') break;  // uic
            v.push_back(parse_spice_number(tok));
        }
        if (v.size() > 0) a.tstep = v[0];
        if (v.size() > 1) a.tstop = v[1];
        if (v.size() > 2) a.tstart = v[2];
        if (v.size() > 3) a.tmax = v[3];
    }
    return a;
}

// CKTmaxStep (traninit.c:23-33), CKTdelmin (traninit.c:35), CKTminBreak =
// 10 * CKTdelmin (dctran.c:160-164).
double min_break(const TranArgs& a) {
    double max_step = a.tmax;
    if (max_step == 0) {
        if (a.tstep < (a.tstop - a.tstart) / 50.0)
            max_step = a.tstep;
        else
            max_step = (a.tstop - a.tstart) / 50.0;
    }
    double delmin = 1e-11 * max_step;
    return 10.0 * delmin;
}

// The code-model messages of a stdout: "Instance: <name>   Message: <text>"
// (cm.c:675).
std::vector<std::string> message_lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        if (line.rfind("Instance: ", 0) == 0) out.push_back(line);
    return out;
}

class Replay {
public:
    explicit Replay(const Fixture& fx) : fx_(fx), recorder_(produced_) {}

    void run() {
        records_ = et::read_trace(fx_.dir + "goldens/" + fx_.name + ".trace.jsonl.gz");
        ASSERT_FALSE(records_.empty());
        Simulator sim;
        sim.define_variable("ngbehavior=psa");
        deck_ = read_file(fx_.dir + fx_.name + ".cir");
        ckt_ = sim.load(fx_.dir + fx_.name + ".cir");
        ckt_.finalize_if_needed();
        kernel_ = ckt_.event_kernel();
        ASSERT_NE(kernel_, nullptr);
        ASSERT_NO_FATAL_FAILURE(setup());
        ASSERT_NO_FATAL_FAILURE(check_load_order());
        drive();
        compare();
        check_history();
        check_messages();
    }

    long records_compared = 0;

private:
    const Fixture& fx_;
    std::vector<std::string> produced_;
    Recorder recorder_;
    std::vector<et::Record> records_;
    std::string deck_;
    Circuit ckt_;
    EventKernel* kernel_ = nullptr;
    std::unique_ptr<GoldenBreaks> breaks_;
    std::string analysis_;
    std::map<int, XspiceHybridDevice*> devices_;      // by instance index
    std::map<int, std::vector<int32_t>> analog_eqs_;  // input equations, conn/port order

    void setup() {
        for (Device* dev : ckt_.device_load_order()) {
            auto* h = dynamic_cast<XspiceHybridDevice*>(dev);
            if (!h) continue;
            const MifInstance& inst = h->adapter().instance();
            devices_[inst.inst_index] = h;
            // The equation each analog input reads (MIFload, mifload.c:
            // 265-288): node voltage of a single-ended voltage port, the
            // ibranch of a current port. Branches are created in MIFsetup
            // order (XspiceHybridDevice::branch_vector_names).
            std::vector<int32_t> eqs;
            std::size_t branch = 0;
            const auto& branches = h->adapter().branches();
            for (const MifConnData& c : inst.conn) {
                if (c.is_null) continue;
                for (const MifPortData& p : c.port) {
                    if (p.is_null || is_event_port_type(p.type)) continue;
                    if (c.is_output && (p.type == MifPortType::Voltage ||
                                        p.type == MifPortType::DiffVoltage))
                        ++branch;
                    if (!c.is_input) continue;
                    switch (p.type) {
                    case MifPortType::Voltage:
                    case MifPortType::Conductance:
                        ASSERT_TRUE(p.neg_node_str.empty() || p.neg_node_str == "0")
                            << inst.name << ": differential input not supported here";
                        eqs.push_back(ckt_.node_index(p.pos_node_str));
                        break;
                    case MifPortType::Current:
                        ASSERT_LT(branch, branches.size()) << inst.name;
                        eqs.push_back(branches[branch++]);
                        break;
                    default:
                        FAIL() << inst.name << ": input port type not supported here";
                    }
                }
            }
            analog_eqs_[inst.inst_index] = eqs;
        }

        HostState& host = kernel_->host();
        for (const et::Record& r : records_) {
            if (r.type() == "analysis") {
                analysis_ = r["name"].str();
                EXPECT_EQ(kernel_->counts().num_insts, r["num_insts"].integer());
                EXPECT_EQ(kernel_->counts().num_hybrids, r["num_hybrids"].integer());
                EXPECT_EQ(kernel_->counts().num_nodes, r["num_nodes"].integer());
                EXPECT_EQ(kernel_->counts().num_outputs, r["num_outputs"].integer());
                EXPECT_EQ(kernel_->options().op_alternate, r["op_alternate"].boolean());
            }
            if (r.type() == "inst") {
                const MifInstance& inst = kernel_->instance(static_cast<int>(r["inst"].integer()));
                EXPECT_EQ(inst.name, r["name"].str());
            }
        }
        // The -r batch run discards every node's history (D5 of the phase 3
        // plan): save = false, as the golden's node records say.
        for (int i = 0; i < kernel_->counts().num_nodes; ++i) kernel_->node_info(i).save = false;
        kernel_->set_trace_sink(&recorder_);
        breaks_ = std::make_unique<GoldenBreaks>(host);
        if (analysis_ == "tran") {
            // dctran.c:152-164: the breakpoint table and CKTminBreak exist
            // before the operating point.
            const TranArgs args = tran_args(deck_);
            host.min_break = min_break(args);
            host.has_breaks = true;
            host.breaks[0] = 0.0;
            host.breaks[1] = args.tstop;
            kernel_->set_analog_services(breaks_.get());
        }
    }

    // The order of the first load's analog calls in the golden equals the
    // circuit's load order of the hybrids (DEVices slots: adc_bridge 77,
    // dac_bridge 78, d_osc 94).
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
        ASSERT_EQ(ours, golden) << fx_.name;
    }

    void copy_state(double* dst, const double* src) {
        std::memcpy(dst, src, static_cast<std::size_t>(ckt_.num_states()) * sizeof(double));
    }

    void analog_call(const et::Record& r, double delta) {
        const int inst = static_cast<int>(r["inst"].integer());
        auto it = devices_.find(inst);
        ASSERT_NE(it, devices_.end()) << "analog call of non-hybrid " << r["name"].str();
        HostState& host = kernel_->host();
        MifInfo& mif = kernel_->mif();
        host.mode = r["mode"].integer();
        mif.circuit.anal_type = parse_anal(r["anal"].str());

        IntegratorCtx ctx;
        ctx.mode = static_cast<int>(r["mode"].integer());
        ctx.current_time = r["time"].real();
        ctx.delta_old[0] = delta;
        ctx.options = &ckt_.options;

        std::vector<double> voltages(static_cast<std::size_t>(ckt_.num_vars()), 0.0);
        const auto& ins = r["in"].array();
        const auto& eqs = analog_eqs_[inst];
        ASSERT_EQ(ins.size(), eqs.size()) << r["name"].str();
        for (std::size_t k = 0; k < eqs.size(); ++k)
            voltages[static_cast<std::size_t>(eqs[k])] = ins[k].real();
        NumericMatrix mat(ckt_.pattern());
        std::vector<double> rhs(static_cast<std::size_t>(ckt_.num_vars()), 0.0);

        const IntegratorCtx* saved = tls_integrator_ctx;
        tls_integrator_ctx = &ctx;
        it->second->evaluate(voltages, mat, rhs);
        tls_integrator_ctx = saved;
    }

    void drive() {
        ASSERT_EQ(kernel_->setup(analysis_), 0);
        MifInfo& mif = kernel_->mif();
        HostState& host = kernel_->host();
        mif.circuit.anal_type = Analysis::Dc;

        // The CKTsetBreak calls that models make: a set_break record right
        // after a perm_bkpt "set" record (cm.c:477-480).
        for (std::size_t i = 1; i < records_.size(); ++i)
            if (records_[i].type() == "set_break" && records_[i - 1].type() == "perm_bkpt" &&
                records_[i - 1]["path"].str() == "set")
                breaks_->push(&records_[i]);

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
        bool attempt_pending = false;
        auto rotate = [&] {
            if (!rotate_pending) return;
            ckt_.rotate_state();
            rotate_pending = false;
        };
        // dctran.c:678-706 at the start of an attempt: CKTtime += CKTdelta,
        // CKTdeltaOld[0] = CKTdelta, breakpoint.current = 1e30.
        auto begin_attempt = [&](double new_time) {
            if (!attempt_pending) return;
            attempt_pending = false;
            host.delta_old[0] = host.delta;
            host.time = new_time;
            mif.breakpoint.current = 1.0e30;
        };
        for (std::size_t idx = 0; idx < records_.size(); ++idx) {
            const et::Record& r = records_[idx];
            const std::string& t = r.type();
            if (t == "inst_call") {
                last_call = &r;
            } else if (t == "op_begin") {
                mif.circuit.anal_type = Analysis::Dc;
                mif.circuit.evt_step = 0.0;
                if (r["first_call"].boolean()) kernel_->op_mark_first_call();
            } else if (t == "iter_begin") {
                mif.circuit.anal_type = parse_anal(r["anal"].str());
                mif.circuit.evt_step = r["evt_step"].real();
                host.mode = r["mode"].integer();
                kernel_->iterate();
            } else if (t == "hybrids") {
                if (last_call) {
                    host.mode = (*last_call)["mode"].integer();
                    mif.circuit.anal_type = parse_anal((*last_call)["anal"].str());
                }
                if (tran_started) {
                    begin_attempt(r["time"].real());
                    rotate();
                    mif.circuit.anal_type = Analysis::Tran;
                }
                host.time = r["time"].real();
                mif.circuit.evt_step = r["evt_step"].real();
                kernel_->call_hybrids();
            } else if (t == "post_inst" && r["call"].str() == "ANALOG") {
                // Emitted by a bridge during the analog call that follows.
                mif.circuit.evt_step = r["posted"].real();
            } else if (t == "analog_call") {
                if (r["pert"].integer() != -1) continue;  // made by the same evaluate
                if (tran_started) {
                    begin_attempt(r["time"].real());
                    host.time = r["time"].real();
                }
                rotate();
                ASSERT_NO_FATAL_FAILURE(analog_call(r, step_delta[idx]));
            } else if (t == "op_alter") {
                produced_.push_back("op_alter num_changed=" +
                                    std::to_string(kernel_->output_queue().num_changed));
                if (r["exit"].str() != "continue") kernel_->op_save(analysis_ == "dcop", 0.0);
            } else if (t == "dequeue") {
                mif.circuit.evt_step = r["time"].real();
                mif.breakpoint.current = 1e30;
                kernel_->dequeue(r["time"].real());
            } else if (t == "tran_plan") {
                if (!tran_started) {
                    copy_state(ckt_.state1(), ckt_.state0());  // dctran.c:318-321
                    tran_started = true;
                }
                rotate_pending = true;
                attempt_pending = true;
                host.time = r["time"].real();
                host.delta = r["delta"].real();
                EXPECT_EQ(hex(host.breaks[0]), hex(r["brk0"].real())) << "tran_plan n=" << r.seq();
                EXPECT_EQ(hex(host.breaks[1]), hex(r["brk1"].real())) << "tran_plan n=" << r.seq();
                breaks_->apply(r);
            } else if (t == "tran_event") {
                host.delta = r["delta"].real();
            } else if (t == "tran_step") {
                if (firsttime) {  // dctran.c:713-718
                    copy_state(ckt_.state2(), ckt_.state1());
                    copy_state(ckt_.state3(), ckt_.state1());
                }
                const std::string outcome = r["outcome"].str();
                if (outcome == "first") firsttime = false;
                host.time = r["new_time"].real();
                host.delta = r["new_delta"].real();
                // A rejected attempt is retried from the same time point.
                if (outcome != "first" && outcome != "accept") attempt_pending = true;
            } else if (t == "set_break") {
                // A model's request is applied during its call (GoldenBreaks);
                // the driver's own requests take effect here.
                if (!(idx > 0 && records_[idx - 1].type() == "perm_bkpt" &&
                      records_[idx - 1]["path"].str() == "set"))
                    breaks_->apply(r);
            } else if (t == "clr_break") {
                breaks_->apply(r);
            } else if (t == "backup") {
                host.time = r["ckt_time"].real();
                host.delta = r["delta"].real();
                kernel_->backup(r["time"].real());
            } else if (t == "accept") {
                host.time = r["time"].real();
                kernel_->accept(r["time"].real());
            }
        }
        EXPECT_EQ(breaks_->unused(), 0u) << "model CKTsetBreak calls not made";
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
                ADD_FAILURE() << fx_.name << ": first difference at golden record n=" << seqs[i]
                              << "\n  golden: " << expected[i] << "\n  ours:   " << produced_[i];
                return;
            }
        }
        EXPECT_EQ(expected.size(), produced_.size()) << fx_.name;
        records_compared = static_cast<long>(n);
        std::printf("[ d_osc replay ] %s: %ld records\n", fx_.name.c_str(), records_compared);
    }

    void check_history() {
        const std::vector<et::Record> hist =
            et::read_trace(fx_.dir + "goldens/" + fx_.name + ".history.jsonl.gz");
        ASSERT_FALSE(hist.empty());
        for (const et::Value& node : hist.back()["nodes"].array()) {
            const int i = static_cast<int>(node["node"].integer());
            const auto ours = kernel_->node_history(i);
            const auto& entries = node["entries"].array();
            ASSERT_EQ(ours.size(), entries.size()) << fx_.name << " " << node["name"].str();
            for (std::size_t k = 0; k < entries.size(); ++k) {
                EXPECT_EQ(hex(ours[k].step), hex(entries[k]["step"].real())) << node["name"].str();
                EXPECT_EQ(ours[k].op, entries[k]["op"].boolean()) << node["name"].str();
                EXPECT_EQ(digital_to_string(ours[k].value.digital), entries[k]["val"].str())
                    << node["name"].str();
            }
        }
    }

    void check_messages() {
        std::string text;
        for (const auto& d : kernel_->diagnostics())
            if (!d.to_stderr) text += d.text;
        EXPECT_EQ(message_lines(text), message_lines(read_file(fx_.dir + "goldens/" + fx_.name + ".stdout")))
            << fx_.name;
    }
};

void replay(const Fixture& fx) {
    Replay r(fx);
    r.run();
}

}  // namespace

// Defaults, init_phase 0, 90, -90, 359, duty_cycle 0.1 and 0.9, and a
// phase/duty pair whose first event call takes the forced path at time 0.
TEST(EventModelsOsc, ReplayBasic) { replay({kDir, "d_osc_basic"}); }

// Three-point table, control outside it on both sides (slope continuation),
// voltage and current control, and step controls.
TEST(EventModelsOsc, ReplayTable) { replay({kDir, "d_osc_table"}); }

// Missed transitions: temporary breakpoints set, before the last accepted
// time point and retried at (T(1) + when) / 2; output delay clamped to 0.
TEST(EventModelsOsc, ReplayForced) { replay({kDir, "d_osc_forced"}); }

// "Badly-formed control table" (non-increasing, size mismatch) and the zero
// frequency message.
TEST(EventModelsOsc, ReplayBadTable) { replay({kDir, "d_osc_bad_table"}); }

// The .op trace of d_osc_op.
TEST(EventModelsOsc, ReplayOp) { replay({kDir, "d_osc_op"}); }

// The d_osc fixtures of the dedicated transient set (task 3.2), when present.
TEST(EventModelsOsc, ReplayTranFixtures) {
    const std::string dir = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/tran/";
    int found = 0;
    if (std::filesystem::exists(dir)) {
        std::vector<std::string> names;
        for (const auto& e : std::filesystem::directory_iterator(dir)) {
            const std::string file = e.path().filename().string();
            if (file.rfind("osc_", 0) != 0 || e.path().extension() != ".cir") continue;
            const std::string name = e.path().stem().string();
            if (!std::filesystem::exists(dir + "goldens/" + name + ".trace.jsonl.gz")) continue;
            names.push_back(name);
        }
        std::sort(names.begin(), names.end());
        for (const std::string& name : names) {
            SCOPED_TRACE(name);
            ++found;
            replay({dir, name});
        }
    }
    if (found == 0) GTEST_SKIP() << "no tran/osc_* goldens yet";
}

// .op of d_osc_op through solve_dc: the event values equal the history
// golden and the analog vectors the raw golden (the DC tolerance of
// test_event_elaborate.cpp).
TEST(EventModelsOsc, OpDeckMatchesNgspice47) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    testing::internal::CaptureStdout();
    Circuit ckt = sim.load(kDir + "d_osc_op.cir");
    DCResult result = solve_dc(ckt);
    testing::internal::GetCapturedStdout();
    ASSERT_TRUE(ckt.has_event_instances());
    const EventKernel& k = *ckt.event_kernel();

    const std::vector<et::Record> hist = et::read_trace(kDir + "goldens/d_osc_op.history.jsonl.gz");
    ASSERT_FALSE(hist.empty());
    const auto& nodes = hist.back()["nodes"].array();
    ASSERT_EQ(static_cast<int>(nodes.size()), k.counts().num_nodes);
    for (const et::Value& node : nodes) {
        const int idx = static_cast<int>(node["node"].integer());
        EXPECT_EQ(k.node_info(idx).name, node["name"].str());
        const auto ours = k.node_history(idx);
        const auto& entries = node["entries"].array();
        ASSERT_EQ(ours.size(), entries.size()) << node["name"].str();
        for (std::size_t i = 0; i < entries.size(); ++i)
            EXPECT_EQ(digital_to_string(ours[i].value.digital), entries[i]["val"].str())
                << node["name"].str();
    }

    // The raw golden: one point, names in "Variables:", binary doubles.
    const std::string text = read_file(kDir + "goldens/d_osc_op.raw");
    std::size_t pos = text.find("No. Variables:");
    ASSERT_NE(pos, std::string::npos);
    const int nvars = std::atoi(text.c_str() + pos + 14);
    pos = text.find("Variables:\n", pos);
    std::istringstream vars(text.substr(pos + 11));
    std::vector<std::string> names;
    for (int i = 0; i < nvars; ++i) {
        std::string line, name;
        int index;
        std::getline(vars, line);
        std::istringstream ls(line);
        ls >> index >> name;
        names.push_back(name);
    }
    pos = text.find("Binary:\n");
    ASSERT_NE(pos, std::string::npos);
    std::vector<double> values(static_cast<std::size_t>(nvars));
    std::memcpy(values.data(), text.data() + pos + 8, values.size() * sizeof(double));

    ASSERT_TRUE(result.ngspice_columns);
    ASSERT_EQ(result.columns.size(), names.size());
    for (std::size_t i = 0; i < names.size(); ++i) {
        const double g = values[i];
        const double o = result.columns[i].value;
        const bool current = names[i].rfind("i(", 0) == 0;
        EXPECT_LE(std::fabs(g - o), 1e-3 * std::max(std::fabs(g), std::fabs(o)) +
                                        (current ? 1e-12 : 1e-6))
            << names[i] << " golden " << g << " ours " << o;
    }
}
