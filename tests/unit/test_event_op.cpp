// EventOp (EVTop, dcop.c) and the OPtran event hooks against ngspice 47
// event-trace goldens, through the real .op path: solve_dc -> event_dcop ->
// event_op -> ckt_op (CKTop, with OPtran) and newton_solve.
//
// Each fixture builds its deck programmatically: the analog cards as neospice
// devices in deck order (so nodes, branches and the load order are those of
// the parsed deck), every A card as a MifInstance running its translated code
// model, registered in the event kernel in ngspice's EVT order, and every
// hybrid as an XspiceHybridDevice. Nothing is scripted.
//
// Compared, in order and exactly:
//   - the driver records op_begin, op_solve, op_alter, marker and the
//     optran_plan / optran_event / optran_step records of OPtran;
//   - every kernel record (iter_*, node_eval, inst_call, dc_output, post_*,
//     dequeue, deq_*, backup, accept, hybrids);
//   - analog_call, every MIFload call with its analog inputs, outputs and
//     partials as hex floats (the golden records them, so they are compared
//     exactly; `noncon` is not compared, it sums every analog device);
//   - the event node history after EVTop_save (the golden's history record);
//   - the kernel limits and op_alternate against the golden's analysis
//     record.
// The final analog solution is compared with the golden's raw file within
// the compare_dc tolerances (relative 1e-3, absolute 1e-9); the maximum
// difference is printed.
//
// Results (task 2.10): DCResult::events against the golden's history record
// (every node, entry, step, op flag, value and driver, exactly), its JSON
// form parsed back, operating_point_events through SimulationResult, and
// DCResult::columns and the raw file neospice writes against the golden raw:
// the same Plotname, Flags and variable list (index, ngspice label and type,
// in order, repeated i(auto_dac3) labels included), and values within the
// compare_dc tolerances.
//
// Expected exits (from the goldens, written down before the run):
//   noopalter               CKTop, op_alter noopalter (1 alternation)
//   maxopalter_reached      CKTop, continue, NIiter, maxopalter rc 103
//   maxopalter_not_reached  CKTop, continue, NIiter, nochange
//   startup_feedback_gates  CKTop, continue, NIiter, nochange
//   two_auto_dacs           CKTop, continue, NIiter, nochange
//   xspice_optran_op        OPtran (optran 0 0 0 100n 10u 0) inside CKTop,
//                           continue, NIiter, nochange
#include <gtest/gtest.h>

#include "core/ac.hpp"
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "core/noise.hpp"
#include "core/sim_status.hpp"
#include "core/transient.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_op.hpp"
#include "event/kernel.hpp"
#include "event/mif_analog_load.hpp"
#include "event/model.hpp"
#include "event/models/digital/factory.hpp"
#include "event/models/registry.hpp"
#include "event/event_result.hpp"
#include "event/types.hpp"
#include "api/neospice.hpp"
#include "framework/evt_trace.hpp"
#include "output/raw_writer.hpp"
#include "parser/tokenizer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace {

// ------------------------------------------------------------ formatting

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

std::string plan_line(double time, double delta, long order, double brk0, double brk1,
                      double bp_current, double bp_last, double save_delta, long brk) {
    return "optran_plan time=" + hex(time) + " delta=" + hex(delta) +
           " order=" + std::to_string(order) + " brk0=" + hex(brk0) + " brk1=" + hex(brk1) +
           " bp_current=" + hex(bp_current) + " bp_last=" + hex(bp_last) +
           " save_delta=" + hex(save_delta) + " break=" + std::to_string(brk);
}

std::string event_line(double time, double evt_step, double delta, double bp_current,
                       double bp_last) {
    return "optran_event time=" + hex(time) + " evt_step=" + hex(evt_step) + " delta=" + hex(delta) +
           " bp_current=" + hex(bp_current) + " bp_last=" + hex(bp_last);
}

std::string step_line(double time, double delta, long mode, long conv, const std::string& outcome,
                      double new_time, double new_delta, long order, double bp_current,
                      double bp_last) {
    return "optran_step time=" + hex(time) + " delta=" + hex(delta) + " mode=" + std::to_string(mode) +
           " conv=" + std::to_string(conv) + " outcome=" + outcome + " new_time=" + hex(new_time) +
           " new_delta=" + hex(new_delta) + " order=" + std::to_string(order) +
           " bp_current=" + hex(bp_current) + " bp_last=" + hex(bp_last);
}

class Recorder final : public EventTraceSink {
public:
    explicit Recorder(std::vector<std::string>& out) : out_(out) {}

    // ---- driver records
    void op_begin(const EventKernel& k, long firstmode, long continuemode, bool first_call) override {
        out_.push_back("op_begin firstmode=" + std::to_string(firstmode) +
                       " continuemode=" + std::to_string(continuemode) +
                       " first_call=" + tf(first_call) +
                       " alternations=" + std::to_string(k.statistics().op_alternations) +
                       " num_to_call=" + std::to_string(k.inst_queue().num_to_call));
    }
    void op_solve(const EventKernel&, const char* kind, int rc, long mode) override {
        out_.push_back(std::string("op_solve kind=") + kind + " rc=" + std::to_string(rc) +
                       " mode=" + std::to_string(mode));
    }
    void op_alter(const EventKernel& k, const char* exit, int rc) override {
        out_.push_back("op_alter alternations=" + std::to_string(k.statistics().op_alternations) +
                       " num_changed=" + std::to_string(k.output_queue().num_changed) +
                       " exit=" + exit + " rc=" + std::to_string(rc));
    }
    void marker(const EventKernel&, const char* what, int rc) override {
        out_.push_back(std::string("marker what=") + what + " rc=" + std::to_string(rc));
    }
    void step_plan(const EventKernel& k, const char*, double time, double delta, int order,
                   double brk0, double brk1, double save_delta, int brk) override {
        out_.push_back(plan_line(time, delta, order, brk0, brk1, k.mif().breakpoint.current,
                                 k.mif().breakpoint.last, save_delta, brk));
    }
    void step_event(const EventKernel& k, const char*, double time, double delta) override {
        out_.push_back(event_line(time, k.mif().circuit.evt_step, delta, k.mif().breakpoint.current,
                                  k.mif().breakpoint.last));
    }
    void step_outcome(const EventKernel& k, const char*, double attempt_time, double attempt_delta,
                      long attempt_mode, int conv, const char* outcome, double new_time,
                      double new_delta, int order) override {
        out_.push_back(step_line(attempt_time, attempt_delta, attempt_mode, conv, outcome, new_time,
                                 new_delta, order, k.mif().breakpoint.current,
                                 k.mif().breakpoint.last));
    }

    // ---- kernel records (as tests/unit/test_hybrid_replay.cpp)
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

// The golden record in the Recorder's format; empty for records that are not
// compared line by line (deck tables, history).
std::string golden_line(const et::Record& r) {
    const std::string& t = r.type();
    auto s = [&](const char* k) { return r[k].str(); };
    auto i = [&](const char* k) { return std::to_string(r[k].integer()); };
    auto b = [&](const char* k) { return std::string(tf(r[k].boolean())); };
    auto x = [&](const char* k) { return hex(r[k].real()); };
    if (t == "op_begin")
        return "op_begin firstmode=" + i("firstmode") + " continuemode=" + i("continuemode") +
               " first_call=" + b("first_call") + " alternations=" + i("alternations") +
               " num_to_call=" + i("num_to_call");
    if (t == "op_solve") return "op_solve kind=" + s("kind") + " rc=" + i("rc") + " mode=" + i("mode");
    if (t == "op_alter")
        return "op_alter alternations=" + i("alternations") + " num_changed=" + i("num_changed") +
               " exit=" + s("exit") + " rc=" + i("rc");
    if (t == "marker") return "marker what=" + s("what") + " rc=" + i("rc");
    if (t == "optran_plan")
        return plan_line(r["time"].real(), r["delta"].real(), r["order"].integer(), r["brk0"].real(),
                         r["brk1"].real(), r["bp_current"].real(), r["bp_last"].real(),
                         r["save_delta"].real(), r["break"].integer());
    if (t == "optran_event")
        return event_line(r["time"].real(), r["evt_step"].real(), r["delta"].real(),
                          r["bp_current"].real(), r["bp_last"].real());
    if (t == "optran_step")
        return step_line(r["time"].real(), r["delta"].real(), r["mode"].integer(), r["conv"].integer(),
                         s("outcome"), r["new_time"].real(), r["new_delta"].real(),
                         r["order"].integer(), r["bp_current"].real(), r["bp_last"].real());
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

// ------------------------------------------------------------ deck spec

struct APort {
    std::string node;
    bool digital = true;
    bool invert = false;
    char analog_type = 'v';
};
APort d(std::string n, bool inv = false) { return {std::move(n), true, inv, 'v'}; }
APort av(std::string n) { return {std::move(n), false, false, 'v'}; }
std::vector<APort> digital(const std::vector<std::string>& nodes) {
    std::vector<APort> v;
    for (const auto& n : nodes) v.push_back(d(n));
    return v;
}
std::vector<APort> analog(const std::vector<std::string>& nodes) {
    std::vector<APort> v;
    for (const auto& n : nodes) v.push_back(av(n));
    return v;
}

// One A card: SPICE model name, ports per ifspec connection, model-card
// parameters. `model_key` names the .model card (instances of one card share
// it; the hybrid model order is the card creation order).
struct ACard {
    std::string name;
    std::string model;
    std::vector<std::vector<APort>> ports;
    std::vector<std::pair<std::string, double>> params;
    std::string model_key;
};

// An analog card: 'R' or 'V' between two nodes ("0" is ground).
struct Analog {
    char kind;
    std::string name;
    std::string pos;
    std::string neg;
    double value;
};

struct Deck {
    const char* trace;  // relative to TEST_CIRCUITS_DIR
    const char* raw;
    // Analog nodes in ngspice's numbering order (order of first use in the
    // deck); event nodes are not analog nodes.
    std::vector<std::string> nodes;
    std::vector<Analog> analog;  // deck order
    std::vector<ACard> event;    // EVT registration order (A cards in deck order)
    std::function<void(SimOptions&)> options;
    bool expect_failure = false;
};

// A model-card number as ngspice reads it (INPevaluate).
double num(const char* text) { return parse_spice_number(text); }

// The raw golden: variable names and the one point of an .op.
struct RawOp {
    std::vector<std::string> names;
    std::vector<double> values;
};

RawOp read_raw(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    RawOp out;
    std::size_t pos = text.find("No. Variables:");
    int nvars = std::atoi(text.c_str() + pos + 14);
    pos = text.find("No. Points:");
    int npoints = std::atoi(text.c_str() + pos + 11);
    pos = text.find("Variables:\n", pos);
    std::istringstream vars(text.substr(pos + 11));
    for (int i = 0; i < nvars; ++i) {
        std::string line;
        std::getline(vars, line);
        std::istringstream ls(line);
        int idx;
        std::string name;
        ls >> idx >> name;
        out.names.push_back(name);
    }
    if (npoints < 1) return out;
    pos = text.find("Binary:\n");
    const char* data = text.data() + pos + 8;
    out.values.resize(static_cast<std::size_t>(nvars));
    std::memcpy(out.values.data(), data, static_cast<std::size_t>(nvars) * sizeof(double));
    return out;
}

// The header lines of a raw file that name the plot and its variables:
// Plotname, Flags, No. Variables and every Variables line.
std::vector<std::string> raw_header(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<std::string> out;
    std::string line;
    bool vars = false;
    while (std::getline(f, line)) {
        if (line == "Binary:") break;
        if (vars || line.rfind("Plotname:", 0) == 0 || line.rfind("Flags:", 0) == 0 ||
            line.rfind("No. Variables:", 0) == 0)
            out.push_back(line);
        if (line == "Variables:") vars = true;
    }
    return out;
}

MifParamData make_param(const models::ParamSpec& ps, const double* given) {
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

class Run {
public:
    explicit Run(const Deck& deck) : deck_(deck), kernel_(types_), recorder_(produced_) {}

    void run() {
        records_ = et::read_trace(std::string(TEST_CIRCUITS_DIR) + "/" + deck_.trace);
        ASSERT_FALSE(records_.empty());
        if (deck_.options) deck_.options(ckt_.options);
        conv_limit_ = conv_limit_from_options(ckt_.options);
        ASSERT_NO_FATAL_FAILURE(build());
        solve();
        compare_records();
        compare_history();
        compare_analog();
        compare_results();
    }

private:
    const Deck& deck_;
    NodeTypeRegistry types_;
    EventKernel kernel_;
    std::vector<std::string> produced_;
    Recorder recorder_;
    std::vector<et::Record> records_;
    std::deque<MifInstance> insts_;
    std::vector<std::unique_ptr<EventModel>> models_;
    EnhConvLimit conv_limit_;
    Circuit ckt_;
    DCResult result_;
    bool failed_ = false;
    std::string failure_;

    void build_instance(MifInstance& inst, const ACard& card) {
        models::CodeModelLookup lk = models::find_code_model(card.model);
        ASSERT_NE(lk.spec, nullptr) << card.model;
        const models::CodeModelSpec& cs = *lk.spec;
        std::unique_ptr<EventModel> m = models::digital::make_model(card.model);
        ASSERT_NE(m, nullptr) << card.model << " has no translation";
        inst.name = card.name;
        inst.model = m.get();
        models_.push_back(std::move(m));
        ASSERT_EQ(static_cast<int>(card.ports.size()), cs.num_ports) << card.name;
        for (int c = 0; c < cs.num_ports; ++c) {
            const models::PortSpec& ps = cs.ports[c];
            const std::vector<APort>& list = card.ports[static_cast<std::size_t>(c)];
            MifConnData conn;
            conn.name = ps.name;
            conn.is_null = list.empty();
            conn.is_input = ps.direction != models::Direction::Out;
            conn.is_output = ps.direction != models::Direction::In;
            conn.size = static_cast<int>(list.size());
            for (const APort& p : list) {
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
            for (const auto& [name, value] : card.params)
                if (name == cs.params[p].name) given = &value;
            inst.param.push_back(make_param(cs.params[p], given));
        }
        for (const auto& [name, value] : card.params) {
            bool known = false;
            for (int p = 0; p < cs.num_params; ++p) known = known || name == cs.params[p].name;
            EXPECT_TRUE(known) << card.model << " has no parameter " << name;
        }
        for (int s = 0; s < cs.num_static_vars; ++s) {
            MifInstVarData iv;
            iv.size = 1;
            iv.element.resize(1);
            inst.inst_var.push_back(std::move(iv));
        }
    }

    void build() {
        // Analog nodes in deck order, then the analog cards.
        for (const std::string& n : deck_.nodes) ckt_.node(n);
        for (const Analog& a : deck_.analog) {
            if (a.kind == 'R')
                ckt_.R(a.name, ckt_.node(a.pos), ckt_.node(a.neg), a.value);
            else
                ckt_.V(a.name, ckt_.node(a.pos), ckt_.node(a.neg), a.value);
        }
        ASSERT_EQ(ckt_.num_nodes(), static_cast<int32_t>(deck_.nodes.size()))
            << "an analog card names a node missing from Deck::nodes";

        // A cards: instances, then EVTtermInsert of every event port in
        // MIF_INP2A order.
        for (const ACard& card : deck_.event) {
            insts_.emplace_back();
            ASSERT_NO_FATAL_FAILURE(build_instance(insts_.back(), card));
        }
        for (MifInstance& inst : insts_) {
            for (int c = 0; c < inst.num_conn(); ++c) {
                for (int p = 0; p < inst.conn[static_cast<std::size_t>(c)].size; ++p) {
                    const MifPortData& port =
                        inst.conn[static_cast<std::size_t>(c)].port[static_cast<std::size_t>(p)];
                    if (!is_event_port_type(port.type)) continue;
                    ASSERT_EQ(kernel_.register_terminal(inst, port.pos_node_str, "d", c, p), "");
                }
            }
        }
        ASSERT_EQ(kernel_.init(), 0);
        for (const et::Record& r : records_)
            if (r.type() == "node")
                kernel_.node_info(static_cast<int>(r["node"].integer())).save = r["save"].boolean();
        kernel_.set_trace_sink(&recorder_);

        // Hybrids: one model card per model_key in card order.
        std::map<std::string, int> model_order;
        int instance_order = 0;
        for (std::size_t n = 0; n < insts_.size(); ++n) {
            MifInstance& inst = insts_[n];
            if (!inst.analog) continue;
            const ACard& card = deck_.event[n];
            std::vector<std::vector<MifAnalogPort>> ports(inst.conn.size());
            for (std::size_t c = 0; c < inst.conn.size(); ++c) {
                for (const MifPortData& p : inst.conn[c].port) {
                    MifAnalogPort ap;
                    if (!is_event_port_type(p.type))
                        ap.pos_node = static_cast<int32_t>(ckt_.node(p.pos_node_str));
                    ports[c].push_back(std::move(ap));
                }
            }
            const std::string key = card.model_key.empty() ? card.model : card.model_key;
            if (!model_order.count(key)) {
                int next = static_cast<int>(model_order.size());
                model_order[key] = next;
            }
            auto dev = std::make_unique<XspiceHybridDevice>(
                card.name, kernel_, inst, std::move(ports),
                XspiceHybridDevice::device_type_for(card.model), &conv_limit_);
            dev->set_ngspice_setup_order(model_order[key], instance_order++);
            ckt_.add_device(std::move(dev));
        }
        ASSERT_EQ(ckt_.num_nodes(), static_cast<int32_t>(deck_.nodes.size()))
            << "a hybrid names a node missing from Deck::nodes";
        ckt_.set_event_kernel(&kernel_);
        ckt_.finalize();
    }

    void solve() {
        try {
            result_ = solve_dc(ckt_);
        } catch (const SimulationError& e) {
            failed_ = true;
            failure_ = e.what();
            for (const std::string& w : e.status().warnings) failure_ += "\n" + w;
        }
        EXPECT_EQ(failed_, deck_.expect_failure) << failure_;
        if (deck_.expect_failure) {
            EXPECT_NE(failure_.find("iteration limit reached"), std::string::npos) << failure_;
            EXPECT_NE(failure_.find("Warning: Too many analog/event-driven solution alternations"),
                      std::string::npos)
                << failure_;
            EXPECT_NE(failure_.find("WARNING: Convergence problems at node ("), std::string::npos)
                << failure_;
        }
        for (const et::Record& r : records_) {
            if (r.type() != "analysis") continue;
            EXPECT_EQ(kernel_.limits().max_event_passes, r["max_event_passes"].integer());
            EXPECT_EQ(kernel_.limits().max_op_alternations, r["max_op_alternations"].integer());
            EXPECT_EQ(kernel_.options().op_alternate, r["op_alternate"].boolean());
            EXPECT_EQ(kernel_.counts().num_hybrids, r["num_hybrids"].integer());
        }
    }

    void compare_records() {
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
                std::string context;
                for (std::size_t k = (i > 3 ? i - 3 : 0); k < i; ++k) context += "\n  same:   " + produced_[k];
                ADD_FAILURE() << deck_.trace << ": first difference at golden record n=" << seqs[i]
                              << " (line " << i << ")" << context << "\n  golden: " << expected[i]
                              << "\n  ours:   " << produced_[i];
                return;
            }
        }
        EXPECT_EQ(expected.size(), produced_.size()) << deck_.trace;
        if (expected.size() != produced_.size() && n < std::max(expected.size(), produced_.size())) {
            if (n < expected.size()) ADD_FAILURE() << "golden continues: " << expected[n];
            if (n < produced_.size()) ADD_FAILURE() << "ours continues: " << produced_[n];
        }
        std::printf("[ event op ] %s: %zu records compared\n", deck_.trace, n);
    }

    void compare_history() {
        const et::Record* hist = nullptr;
        for (const et::Record& r : records_)
            if (r.type() == "history") hist = &r;
        ASSERT_NE(hist, nullptr);
        const auto& nodes = (*hist)["nodes"].array();
        ASSERT_EQ(static_cast<int>(nodes.size()), kernel_.counts().num_nodes);
        for (const et::Value& node : nodes) {
            int idx = static_cast<int>(node["node"].integer());
            EXPECT_EQ(kernel_.node_info(idx).name, node["name"].str());
            std::vector<EventKernel::HistoryEntry> ours = kernel_.node_history(idx);
            const auto& entries = node["entries"].array();
            ASSERT_EQ(ours.size(), entries.size()) << node["name"].str();
            for (std::size_t k = 0; k < entries.size(); ++k) {
                EXPECT_EQ(hex(ours[k].step), hex(entries[k]["step"].real()));
                EXPECT_EQ(ours[k].op, entries[k]["op"].boolean());
                EXPECT_EQ(digital_to_string(ours[k].value.digital), entries[k]["val"].str())
                    << node["name"].str();
            }
        }
    }

    // The raw golden's columns against the solution: v(<node>) by node,
    // i(<name>) by the hybrid or source branches in raw order.
    void compare_analog() {
        RawOp raw = read_raw(std::string(TEST_CIRCUITS_DIR) + "/" + deck_.raw);
        if (deck_.expect_failure) {
            EXPECT_TRUE(raw.values.empty());
            return;
        }
        ASSERT_EQ(raw.values.size(), raw.names.size());
        const std::vector<double>* sol = ckt_.operating_point();
        ASSERT_NE(sol, nullptr);
        // Branch columns: ngspice writes them in equation order, which is
        // the device load order neospice assigns branches in.
        std::vector<int32_t> branches;
        for (const Device* dev : ckt_.device_load_order()) {
            if (auto* h = dynamic_cast<const XspiceHybridDevice*>(dev)) {
                for (int32_t b : h->adapter().branches()) branches.push_back(b);
            } else if (dev->branch_index() >= 0) {
                branches.push_back(dev->branch_index());
            }
        }
        std::sort(branches.begin(), branches.end());
        std::size_t next_branch = 0;
        double worst = 0.0;
        std::string worst_name;
        for (std::size_t i = 0; i < raw.names.size(); ++i) {
            const std::string& name = raw.names[i];
            double ours;
            if (name.rfind("v(", 0) == 0) {
                std::string node = name.substr(2, name.size() - 3);
                int32_t idx = ckt_.node_index(node);
                ASSERT_GE(idx, 0) << node;
                ours = (*sol)[static_cast<std::size_t>(idx)];
            } else {
                ASSERT_LT(next_branch, branches.size()) << name;
                ours = (*sol)[static_cast<std::size_t>(branches[next_branch++])];
            }
            double ref = raw.values[i];
            double err = std::fabs(ours - ref);
            EXPECT_LE(err, 1e-3 * std::fabs(ref) + 1e-9)
                << name << " golden " << hex(ref) << " ours " << hex(ours);
            if (err > worst) {
                worst = err;
                worst_name = name;
            }
        }
        std::printf("[ event op ] %s: %zu analog values, max |diff| %.3g (%s)\n", deck_.raw,
                    raw.names.size(), worst, worst_name.empty() ? "-" : worst_name.c_str());
    }

    // The golden's history record against an EventResult.
    void expect_history(const event::EventResult& got, const char* what) {
        const et::Record* hist = nullptr;
        for (const et::Record& r : records_)
            if (r.type() == "history") hist = &r;
        ASSERT_NE(hist, nullptr);
        EXPECT_EQ(got.analysis, (*hist)["analysis"].str()) << what;
        EXPECT_EQ(got.rc, (*hist)["rc"].integer()) << what;
        const auto& nodes = (*hist)["nodes"].array();
        ASSERT_EQ(got.nodes.size(), nodes.size()) << what;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const et::Value& node = nodes[i];
            const event::EventNodeResult& n = got.nodes[i];
            EXPECT_EQ(n.index, node["node"].integer()) << what;
            EXPECT_EQ(n.name, node["name"].str()) << what;
            EXPECT_EQ(n.type, node["type"].str()) << what;
            const auto& entries = node["entries"].array();
            ASSERT_EQ(n.points.size(), entries.size()) << what << " " << n.name;
            for (std::size_t k = 0; k < entries.size(); ++k) {
                const event::EventPoint& p = n.points[k];
                EXPECT_EQ(hex(p.time), hex(entries[k]["step"].real())) << what << " " << n.name;
                EXPECT_EQ(p.op, entries[k]["op"].boolean()) << what << " " << n.name;
                EXPECT_EQ(p.text, entries[k]["val"].str()) << what << " " << n.name;
                EXPECT_EQ(p.state + p.strength, p.text) << what << " " << n.name;
                std::vector<std::string> drv;
                if (entries[k].has("drv"))
                    for (const et::Value& d : entries[k]["drv"].array()) drv.push_back(d.str());
                EXPECT_EQ(p.drivers, drv) << what << " " << n.name;
            }
        }
    }

    void compare_results() {
        if (deck_.expect_failure) return;
        // EventResult, directly and through the API.
        ASSERT_TRUE(result_.events.has_value());
        expect_history(*result_.events, "DCResult::events");
        SimulationResult sim;
        sim.analysis = result_;
        const event::EventResult* via_api = operating_point_events(sim);
        ASSERT_NE(via_api, nullptr);
        expect_history(*via_api, "operating_point_events");
        // The JSON form, parsed back.
        const std::string json = event::event_result_json(*result_.events);
        et::Value parsed = et::Value::parse(json);
        event::EventResult back;
        back.analysis = parsed["analysis"].str();
        back.rc = static_cast<int>(parsed["rc"].integer());
        for (const et::Value& node : parsed["nodes"].array()) {
            event::EventNodeResult n;
            n.index = static_cast<int>(node["node"].integer());
            n.name = node["name"].str();
            n.type = node["type"].str();
            for (const et::Value& e : node["entries"].array()) {
                event::EventPoint p;
                p.time = e["step"].real();
                p.op = e["op"].boolean();
                p.text = e["val"].str();
                p.state = p.text.substr(0, 1);
                p.strength = p.text.substr(1);
                if (e.has("drv"))
                    for (const et::Value& d : e["drv"].array()) p.drivers.push_back(d.str());
                n.points.push_back(p);
            }
            back.nodes.push_back(std::move(n));
        }
        expect_history(back, "event_result_json");

        // Columns and the raw file against the golden raw.
        const std::string golden = std::string(TEST_CIRCUITS_DIR) + "/" + deck_.raw;
        RawOp raw = read_raw(golden);
        ASSERT_TRUE(result_.ngspice_columns);
        ASSERT_EQ(result_.columns.size(), raw.names.size());
        for (std::size_t i = 0; i < raw.names.size(); ++i) {
            const auto& c = result_.columns[i];
            EXPECT_EQ(ngspice_raw_variable(c.name).label, raw.names[i]) << c.name;
            EXPECT_LE(std::fabs(c.value - raw.values[i]), 1e-3 * std::fabs(raw.values[i]) + 1e-9)
                << c.name;
            if (c.current && c.name.find("#branch_") != std::string::npos) {
                // A hybrid branch keeps its full name in the map:
                // i(auto_dac3#branch_1_0).
                EXPECT_EQ(result_.current(c.name), c.value) << c.name;
            } else if (c.current) {
                // Other branches keep the analog key, i(va) for va#branch.
                EXPECT_EQ(result_.current(c.name.substr(0, c.name.find('#'))), c.value) << c.name;
            } else {
                EXPECT_EQ(result_.voltage(c.name), c.value) << c.name;
            }
        }
        const std::string ours = ::testing::TempDir() + "event_op_" +
                                 std::to_string(reinterpret_cast<std::uintptr_t>(this)) + ".raw";
        write_raw(ours, result_, "t");
        EXPECT_EQ(raw_header(ours), raw_header(golden)) << deck_.raw;
        RawOp written = read_raw(ours);
        ASSERT_EQ(written.values.size(), result_.columns.size());
        for (std::size_t i = 0; i < written.values.size(); ++i)
            EXPECT_EQ(hex(written.values[i]), hex(result_.columns[i].value));
        std::remove(ours.c_str());
    }
};

void run(const Deck& deck) {
    Run r(deck);
    r.run();
}

// Model cards of the hybrid-loop decks.
std::vector<std::pair<std::string, double>> adc_params(const char* lo, const char* hi) {
    return {{"in_low", num(lo)}, {"in_high", num(hi)}};
}
std::vector<std::pair<std::string, double>> dac_params() {
    return {{"out_low", num("0")}, {"out_high", num("3.3")}};
}
std::vector<std::pair<std::string, double>> gate_params() {
    return {{"rise_delay", num("1n")}, {"fall_delay", num("1n")}};
}

// noopalter / maxopalter_*: a1 [vv] [fb] adc1; a2 fb q <gate>;
// a3 [q] [aq] dac1; rq aq vv 1k; rv vv 0 1k; vb vb 0 1; rb vb vv 1meg.
Deck loop_deck(const char* trace, const char* raw, const char* gate,
               std::function<void(SimOptions&)> options, bool expect_failure = false) {
    Deck deck;
    deck.trace = trace;
    deck.raw = raw;
    deck.nodes = {"vv", "aq", "vb"};
    deck.analog = {{'R', "rq", "aq", "vv", 1e3},
                   {'R', "rv", "vv", "0", 1e3},
                   {'V', "vb", "vb", "0", 1.0},
                   {'R', "rb", "vb", "vv", 1e6}};
    deck.event = {{"a1", "adc_bridge", {analog({"vv"}), digital({"fb"})}, adc_params("1.4", "1.6"), "adc1"},
                  {"a2", gate, {digital({"fb"}), digital({"q"})}, gate_params(), "gate"},
                  {"a3", "dac_bridge", {digital({"q"}), analog({"aq"})}, dac_params(), "dac1"}};
    deck.options = std::move(options);
    deck.expect_failure = expect_failure;
    return deck;
}

}  // namespace

TEST(EventOp, NoOpAlter) {
    run(loop_deck("mixed_signal/dc/goldens/noopalter.trace.jsonl.gz",
                  "mixed_signal/dc/goldens/noopalter.raw", "d_inverter",
                  [](SimOptions& o) { o.noopalter = true; }));
}

TEST(EventOp, MaxOpAlterReached) {
    run(loop_deck("mixed_signal/dc/goldens/maxopalter_reached.trace.jsonl.gz",
                  "mixed_signal/dc/goldens/maxopalter_reached.raw", "d_inverter",
                  [](SimOptions& o) { o.maxopalter = 2; }, true));
}

TEST(EventOp, MaxOpAlterNotReached) {
    run(loop_deck("mixed_signal/dc/goldens/maxopalter_not_reached.trace.jsonl.gz",
                  "mixed_signal/dc/goldens/maxopalter_not_reached.raw", "d_buffer",
                  [](SimOptions& o) { o.maxopalter = 2; }));
}

// vs sb 0 5; vr rb 0 5; a1 [sb] [s] adc1; a2 [rb] [r] adc1;
// a3 [s qb] q nand1; a4 [r q] qb nand1; a5 [q] [aq] dac1; a6 [qb] [aqb] dac1;
// r1 aq 0 10k; r2 aqb 0 10k.
TEST(EventOp, StartupFeedbackGates) {
    Deck deck;
    deck.trace = "mixed_signal/dc/goldens/startup_feedback_gates.trace.jsonl.gz";
    deck.raw = "mixed_signal/dc/goldens/startup_feedback_gates.raw";
    deck.nodes = {"sb", "rb", "aq", "aqb"};
    deck.analog = {{'V', "vs", "sb", "0", 5.0},
                   {'V', "vr", "rb", "0", 5.0},
                   {'R', "r1", "aq", "0", 10e3},
                   {'R', "r2", "aqb", "0", 10e3}};
    deck.event = {
        {"a1", "adc_bridge", {analog({"sb"}), digital({"s"})}, adc_params("1.5", "2.5"), "adc1"},
        {"a2", "adc_bridge", {analog({"rb"}), digital({"r"})}, adc_params("1.5", "2.5"), "adc1"},
        {"a3", "d_nand", {digital({"s", "qb"}), digital({"q"})}, gate_params(), "nand1"},
        {"a4", "d_nand", {digital({"r", "q"}), digital({"qb"})}, gate_params(), "nand1"},
        {"a5", "dac_bridge", {digital({"q"}), analog({"aq"})}, dac_params(), "dac1"},
        {"a6", "dac_bridge", {digital({"qb"}), analog({"aqb"})}, dac_params(), "dac1"}};
    run(deck);
}

// Two U NAND(2) gates in subcircuits, each output auto-bridged:
// a.x1.au1 [a b] y1; a.x2.au1 [a c] y2; auto_dac3 [y1 y2] [y1 y2];
// auto_adc4 [a b c] [a b c]; va a 0 5; vb b 0 5; vc c 0 0; r1 y1 0 1k;
// r2 y2 0 2k. The bridges are the cards evtcheck_nodes.c:634-651 inserts
// (vcc = 3.3).
TEST(EventOp, TwoAutoDacs) {
    Deck deck;
    deck.trace = "mixed_signal/dc/goldens/two_auto_dacs.trace.jsonl.gz";
    deck.raw = "mixed_signal/dc/goldens/two_auto_dacs.raw";
    deck.nodes = {"a", "b", "c", "y1", "y2"};
    deck.analog = {{'V', "va", "a", "0", 5.0},
                   {'V', "vb", "b", "0", 5.0},
                   {'V', "vc", "c", "0", 0.0},
                   {'R', "r1", "y1", "0", 1e3},
                   {'R', "r2", "y2", "0", 2e3}};
    deck.event = {
        {"a.x1.au1", "d_nand", {digital({"a", "b"}), digital({"y1"})}, {}, "nand"},
        {"a.x2.au1", "d_nand", {digital({"a", "c"}), digital({"y2"})}, {}, "nand"},
        {"auto_dac3", "dac_bridge", {digital({"y1", "y2"}), analog({"y1", "y2"})},
         {{"out_low", num("0")}, {"out_high", num("3.3")}}, "auto_dac"},
        {"auto_adc4", "adc_bridge", {analog({"a", "b", "c"}), digital({"a", "b", "c"})},
         {{"in_low", num("1.65")}, {"in_high", num("1.65")}}, "auto_adc"}};
    run(deck);
}

// The operating point through OPtran: `optran 0 0 0 100n 10u 0` skips the
// first NIiter, gmin and source stepping, so CKTop goes straight to OPtran
// with the event calls of optran.c.
// va in 0 dc 3.3; a1 [in] [din] adc1; a2 din dout inv1; a3 [dout] [out] dac1;
// rl out 0 10k.
TEST(EventOp, OpTranInverterChain) {
    Deck deck;
    deck.trace = "mixed_signal/trace_smoke/goldens/xspice_optran_op.trace.jsonl.gz";
    deck.raw = "mixed_signal/trace_smoke/goldens/xspice_optran_op.raw";
    deck.nodes = {"in", "out"};
    deck.analog = {{'V', "va", "in", "0", num("3.3")}, {'R', "rl", "out", "0", 10e3}};
    deck.event = {
        {"a1", "adc_bridge", {analog({"in"}), digital({"din"})}, adc_params("0.8", "2.0"), "adc1"},
        {"a2", "d_inverter", {digital({"din"}), digital({"dout"})}, gate_params(), "inv1"},
        {"a3", "dac_bridge", {digital({"dout"}), analog({"out"})}, dac_params(), "dac1"}};
    deck.options = [](SimOptions& o) {
        o.noopiter = true;
        o.gminsteps = 0;
        o.srcsteps = 0;
        o.optran = true;
        // com_optran reads both with INPevaluate (optran.c:155-161):
        // "10u" is 0x1.4f8b588e368fp-17, one ulp below 10e-6.
        o.optran_step = num("100n");
        o.optran_final = num("10u");
    };
    run(deck);
}

// Hooks return at once without event instances: a circuit without a kernel,
// and one with an empty kernel, solve as before.
TEST(EventOp, AnalogOnlyCircuitIsUnchanged) {
    auto solve = [](bool with_kernel) {
        NodeTypeRegistry types;
        EventKernel kernel(types);
        Circuit ckt;
        ckt.V("v1", ckt.node("a"), ckt.node("0"), 2.0);
        ckt.R("r1", ckt.node("a"), ckt.node("b"), 1e3);
        ckt.R("r2", ckt.node("b"), ckt.node("0"), 3e3);
        if (with_kernel) ckt.set_event_kernel(&kernel);
        EXPECT_FALSE(ckt.has_event_instances());
        ckt.finalize();
        return solve_dc(ckt).node_voltages_dense;
    };
    EXPECT_EQ(solve(false), solve(true));
}

// Analyses whose event calls come in later phases refuse event circuits.
namespace {

// The message of the UnsupportedInputError `fn` throws ("" when it throws none).
template <typename Fn>
std::string unsupported_message(Fn&& fn) {
    try {
        fn();
    } catch (const UnsupportedInputError& e) {
        return e.what();
    }
    return "";
}

}  // namespace

// DC sweep, AC and noise analyses still refuse a circuit with event instances
// (core/dc.cpp, core/ac.cpp, core/noise.cpp through refuse_event_analysis);
// the transient runs it (core/transient_events.cpp), but refuses an instance
// with no code model, which it cannot call.
TEST(EventOp, OtherAnalysesRefuseEventCircuits) {
    NodeTypeRegistry types;
    EventKernel kernel(types);
    MifInstance inst;
    inst.name = "a1";
    MifConnData conn;
    conn.name = "out";
    conn.is_output = true;
    conn.size = 1;
    MifPortData port;
    port.type = MifPortType::Digital;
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
    ASSERT_EQ(kernel.instance(0).model, nullptr);

    const std::string refused =
        " of a circuit with XSPICE event-driven instances is not supported yet";
    EXPECT_EQ(unsupported_message(
                  [&] { solve_dc_sweep(ckt, {DCSweepParam{"v1", 0.0, 1.0, 0.5}}); }),
              "DC sweep analysis" + refused);
    EXPECT_EQ(unsupported_message([&] { solve_ac(ckt, ACMode::DEC, 10, 1.0, 1e3); }),
              "AC analysis" + refused);
    EXPECT_EQ(unsupported_message(
                  [&] { solve_noise(ckt, "a", "v1", ACMode::DEC, 10, 1.0, 1e3); }),
              "Noise analysis" + refused);
    EXPECT_EQ(unsupported_message([&] { solve_transient(ckt, 1e-9, 1e-8); }),
              "Transient analysis of XSPICE instance a1: it has no code model");
}
