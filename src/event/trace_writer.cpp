// Event-trace writer. Record layout, key order and value formats are those
// of evttrace.c in scripts/ngspice47-evt-trace.patch; each method cites the
// evt_trace_* function it mirrors.
#include "event/trace_writer.hpp"

#include <cstring>

namespace neospice::event {

namespace {

const char* anal_name(Analysis a) {  // tr_anal_name
    switch (a) {
        case Analysis::Dc: return "DC";
        case Analysis::Ac: return "AC";
        case Analysis::Tran: return "TRAN";
        case Analysis::Noise: return "NOI";
    }
    return "?";
}

const char* call_name(CallType c) {  // tr_call_name
    switch (c) {
        case CallType::Analog: return "ANALOG";
        case CallType::EventDriven: return "EVENT";
        case CallType::StepPending: return "STEP_PENDING";
    }
    return "?";
}

std::string long_text(long v) { return std::to_string(v); }

}  // namespace

// ------------------------------------------------------------ lifecycle
EventTraceWriter::EventTraceWriter(const std::string& path)
    : file_(std::fopen(path.c_str(), "wb")) {}

EventTraceWriter::EventTraceWriter(std::FILE* file) : file_(file) {}

EventTraceWriter::~EventTraceWriter() { close(); }

void EventTraceWriter::write_bytes(const char* data, std::size_t n) {
    if (!file_ || failed_ || n == 0) return;
    if (std::fwrite(data, 1, n, file_) != n) failed_ = true;
}

void EventTraceWriter::flush() {
    if (!file_) return;
    write_bytes(buf_.data(), buf_.size());
    buf_.clear();
    if (std::fflush(file_) != 0) failed_ = true;
}

bool EventTraceWriter::close() {
    if (!file_) return !failed_;
    flush();
    if (std::fclose(file_) != 0) failed_ = true;
    file_ = nullptr;
    return !failed_;
}

// ------------------------------------------------------------ primitives
void EventTraceWriter::raw(std::string_view text) {
    buf_.append(text);
    if (buf_.size() >= (1u << 16)) {  // tr_buf is 64 KiB
        write_bytes(buf_.data(), buf_.size());
        buf_.clear();
    }
}

std::string EventTraceWriter::json_string(std::string_view s) {  // tr_str_raw
    std::string out = "\"";
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 0x20) {
            char esc[8];
            std::snprintf(esc, sizeof esc, "\\u%04x", c);
            out += esc;
        } else {
            out += static_cast<char>(c);
        }
    }
    out += '"';
    return out;
}

std::string EventTraceWriter::json_double(double v) {  // tr_dbl_raw
    char tmp[64];
    const int n = std::snprintf(tmp, sizeof tmp, "\"%a\"", v);
    return std::string(tmp, static_cast<std::size_t>(n));
}

std::string EventTraceWriter::format_digital(const Digital& d) {
    static const char states[] = "01U";
    static const char strengths[] = "srzu";
    const unsigned st = static_cast<unsigned>(d.state);
    const unsigned sg = static_cast<unsigned>(d.strength);
    std::string s = "\"";
    s += st < 3 ? states[st] : '?';
    s += sg < 4 ? strengths[sg] : '?';
    s += '"';
    return s;
}

std::string EventTraceWriter::format_value(const NodeType& type, const EventValue& value) {
    const std::string_view name = type.name();  // tr_value_raw
    if (name == "d") return format_digital(value.digital);
    if (name == "real") return json_double(value.real);
    if (name == "int") return long_text(value.integer);
    return "{\"udn\":" + json_string(name) + "}";
}

void EventTraceWriter::begin(std::string_view type) {  // tr_begin
    raw("{\"r\":\"");
    raw(type);
    raw("\",\"n\":");
    raw(long_text(static_cast<long>(seq_++)));
}

void EventTraceWriter::end() { raw("}\n"); }

void EventTraceWriter::key(const char* k) {  // tr_key
    raw(",\"");
    raw(k);
    raw("\":");
}

void EventTraceWriter::dbl(const char* k, double v) {
    key(k);
    raw(json_double(v));
}
void EventTraceWriter::num(const char* k, long v) {
    key(k);
    raw(long_text(v));
}
void EventTraceWriter::str(const char* k, const char* s) {
    key(k);
    raw(s ? json_string(s) : std::string("null"));
}
void EventTraceWriter::boolean(const char* k, bool v) {
    key(k);
    raw(v ? "true" : "false");
}

// --------------------------------------------------------------- records
void EventTraceWriter::put_analysis(const char* name, long num_insts, long num_hybrids,
                                    long num_nodes, long num_outputs, long num_ports,
                                    long max_event_passes, long max_op_alternations,
                                    bool op_alternate) {
    begin("analysis");
    str("name", name);
    num("num_insts", num_insts);
    num("num_hybrids", num_hybrids);
    num("num_nodes", num_nodes);
    num("num_outputs", num_outputs);
    num("num_ports", num_ports);
    num("max_event_passes", max_event_passes);
    num("max_op_alternations", max_op_alternations);
    boolean("op_alternate", op_alternate);
    end();
}

void EventTraceWriter::put_node(long node, const char* name, const char* type, long num_outputs,
                                long num_insts, bool invert, bool save) {
    begin("node");
    num("node", node);
    str("name", name);
    str("type", type);
    num("num_outputs", num_outputs);
    num("num_insts", num_insts);
    boolean("invert", invert);
    boolean("save", save);
    end();
}

void EventTraceWriter::put_inst(long inst, const char* name, bool analog, bool hybrid) {
    begin("inst");
    num("inst", inst);
    str("name", name);
    boolean("analog", analog);
    boolean("hybrid", hybrid);
    end();
}

void EventTraceWriter::put_output(long out, long node, long subindex, long inst,
                                  const char* inst_name, const char* conn, long port) {
    begin("output");
    num("out", out);
    num("node", node);
    num("subindex", subindex);
    num("inst", inst);
    str("inst_name", inst_name);
    str("conn", conn);
    num("port", port);
    end();
}

void EventTraceWriter::put_history(const char* analysis, long rc,
                                   const std::vector<HistoryNodeText>& nodes) {
    begin("history");
    str("analysis", analysis);
    num("rc", rc);
    key("nodes");
    raw("[");
    bool first_node = true;
    for (const HistoryNodeText& n : nodes) {
        if (!first_node) raw(",");
        first_node = false;
        raw("{\"node\":");
        raw(long_text(n.node));
        raw(",\"name\":");
        raw(json_string(n.name));
        raw(",\"type\":");
        raw(json_string(n.type));
        raw(",\"entries\":[");
        bool first_entry = true;
        for (const HistoryEntryText& e : n.entries) {
            if (!first_entry) raw(",");
            first_entry = false;
            raw("{\"step\":");
            raw(json_double(e.step));
            raw(",\"op\":");
            raw(e.op ? "true" : "false");
            raw(",\"val\":");
            raw(e.val);
            if (e.has_drv) {
                raw(",\"drv\":[");
                for (std::size_t k = 0; k < e.drv.size(); ++k) {
                    if (k > 0) raw(",");
                    raw(e.drv[k]);
                }
                raw("]");
            }
            raw("}");
        }
        raw("]}");
    }
    raw("]");
    end();
    flush();  // evt_trace_history ends with tr_flush()
}

void EventTraceWriter::put_marker(const char* what, long rc) {
    begin("marker");
    str("what", what);
    num("rc", rc);
    end();
}

void EventTraceWriter::put_op_begin(long firstmode, long continuemode, bool first_call,
                                    long alternations, long num_to_call) {
    begin("op_begin");
    num("firstmode", firstmode);
    num("continuemode", continuemode);
    boolean("first_call", first_call);
    num("alternations", alternations);
    num("num_to_call", num_to_call);
    end();
}

void EventTraceWriter::put_op_solve(const char* kind, long rc, long mode) {
    begin("op_solve");
    str("kind", kind);
    num("rc", rc);
    num("mode", mode);
    end();
}

void EventTraceWriter::put_op_alter(long alternations, long num_changed, const char* exit,
                                    long rc) {
    begin("op_alter");
    num("alternations", alternations);
    num("num_changed", num_changed);
    str("exit", exit);
    num("rc", rc);
    end();
}

void EventTraceWriter::put_iter_begin(const char* anal, double evt_step, long mode,
                                      long num_changed, long num_to_call) {
    begin("iter_begin");
    str("anal", anal);
    dbl("evt_step", evt_step);
    num("mode", mode);
    num("num_changed", num_changed);
    num("num_to_call", num_to_call);
    end();
}

void EventTraceWriter::put_iter_pass(long pass) {
    begin("iter_pass");
    num("pass", pass);
    end();
}

void EventTraceWriter::put_iter_end(long passes, long rc) {
    begin("iter_end");
    num("passes", passes);
    num("rc", rc);
    end();
}

void EventTraceWriter::put_node_eval(long node, const char* name, const std::string& val,
                                     bool changed, const std::vector<std::string>* drv) {
    begin("node_eval");
    num("node", node);
    str("name", name);
    key("val");
    raw(val);
    boolean("changed", changed);
    if (drv) {
        key("drv");
        raw("[");
        for (std::size_t k = 0; k < drv->size(); ++k) {
            if (k > 0) raw(",");
            raw((*drv)[k]);
        }
        raw("]");
    }
    end();
}

void EventTraceWriter::put_inst_call(long inst, const char* name, const char* call, bool init,
                                     bool step_pending, const char* anal, long mode, double time,
                                     double t0, double t1) {
    begin("inst_call");
    num("inst", inst);
    str("name", name);
    str("call", call);
    boolean("init", init);
    boolean("step_pending", step_pending);
    str("anal", anal);
    num("mode", mode);
    dbl("time", time);
    dbl("t0", t0);
    dbl("t1", t1);
    end();
}

void EventTraceWriter::put_dc_output(long out, long node, const std::string& val, bool changed,
                                     const char* inst) {
    begin("dc_output");
    num("out", out);
    num("node", node);
    key("val");
    raw(val);
    boolean("changed", changed);
    str("inst", inst);
    end();
}

void EventTraceWriter::put_post_output(long out, long node, double posted, double time,
                                       const double* delay, const char* delay_src,
                                       const std::string& val, bool splice, const char* inst) {
    begin("post_output");
    num("out", out);
    num("node", node);
    dbl("posted", posted);
    dbl("time", time);
    if (delay) {
        dbl("delay", *delay);
        str("src", delay_src);
    }
    key("val");
    raw(val);
    boolean("splice", splice);
    str("inst", inst);
    end();
}

void EventTraceWriter::put_post_inst(long inst, const char* name, double posted, double time,
                                     const char* status, const char* call) {
    begin("post_inst");
    num("inst", inst);
    str("name", name);
    dbl("posted", posted);
    dbl("time", time);
    str("status", status);
    str("call", call);
    end();
}

void EventTraceWriter::put_dequeue(double time, double out_next, long out_pending,
                                   double inst_next, long inst_pending) {
    begin("dequeue");
    dbl("time", time);
    dbl("out_next", out_next);
    num("out_pending", out_pending);
    dbl("inst_next", inst_next);
    num("inst_pending", inst_pending);
    end();
}

void EventTraceWriter::put_deq_output(long out, long node, const std::string& val,
                                      bool changed) {
    begin("deq_output");
    num("out", out);
    num("node", node);
    key("val");
    raw(val);
    boolean("changed", changed);
    end();
}

void EventTraceWriter::put_deq_inst(long inst, const char* name) {
    begin("deq_inst");
    num("inst", inst);
    str("name", name);
    end();
}

void EventTraceWriter::put_backup(double time, double ckt_time, double delta) {
    begin("backup");
    dbl("time", time);
    dbl("ckt_time", ckt_time);
    dbl("delta", delta);
    end();
}

void EventTraceWriter::put_accept(double time) {
    begin("accept");
    dbl("time", time);
    end();
}

void EventTraceWriter::put_hybrids(double time, double evt_step, long num_hybrids, long called,
                                   const char* reject, double bp_current) {
    begin("hybrids");
    dbl("time", time);
    dbl("evt_step", evt_step);
    num("num_hybrids", num_hybrids);
    num("called", called);
    str("reject", reject);
    dbl("bp_current", bp_current);
    end();
}

void EventTraceWriter::put_analog_call(const char* name, long inst, long mode, const char* anal,
                                       bool init, bool anal_init, double time, long pert,
                                       long noncon, const std::vector<double>& in,
                                       const std::vector<std::string>& ev_in,
                                       const std::vector<double>& out,
                                       const std::vector<std::vector<double>>* partial) {
    begin("analog_call");
    str("name", name);
    num("inst", inst);
    num("mode", mode);
    str("anal", anal);
    boolean("init", init);
    boolean("anal_init", anal_init);
    dbl("time", time);
    num("pert", pert);
    num("noncon", noncon);
    key("in");
    raw("[");
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (i > 0) raw(",");
        raw(json_double(in[i]));
    }
    raw("]");
    key("ev_in");
    raw("[");
    for (std::size_t i = 0; i < ev_in.size(); ++i) {
        if (i > 0) raw(",");
        raw(ev_in[i]);
    }
    raw("]");
    key("out");
    raw("[");
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (i > 0) raw(",");
        raw(json_double(out[i]));
    }
    raw("]");
    if (partial) {
        key("partial");
        raw("[");
        for (std::size_t i = 0; i < partial->size(); ++i) {
            if (i > 0) raw(",");
            raw("[");
            const std::vector<double>& row = (*partial)[i];
            for (std::size_t j = 0; j < row.size(); ++j) {
                if (j > 0) raw(",");
                raw(json_double(row[j]));
            }
            raw("]");
        }
        raw("]");
    }
    end();
}

void EventTraceWriter::put_step_plan(const char* kind, double time, double delta, long order,
                                     double brk0, double brk1, double bp_current,
                                     double bp_last, double save_delta, long brk) {
    begin(std::string(kind) + "_plan");
    dbl("time", time);
    dbl("delta", delta);
    num("order", order);
    dbl("brk0", brk0);
    dbl("brk1", brk1);
    dbl("bp_current", bp_current);
    dbl("bp_last", bp_last);
    dbl("save_delta", save_delta);
    num("break", brk);
    end();
}

void EventTraceWriter::put_step_event(const char* kind, double time, double evt_step,
                                      double delta, double bp_current, double bp_last) {
    begin(std::string(kind) + "_event");
    dbl("time", time);
    dbl("evt_step", evt_step);
    dbl("delta", delta);
    dbl("bp_current", bp_current);
    dbl("bp_last", bp_last);
    end();
}

void EventTraceWriter::put_step_outcome(const char* kind, double time, double delta, long mode,
                                        long conv, const char* outcome, double new_time,
                                        double new_delta, long order, double bp_current,
                                        double bp_last) {
    begin(std::string(kind) + "_step");
    dbl("time", time);
    dbl("delta", delta);
    num("mode", mode);
    num("conv", conv);
    str("outcome", outcome);
    dbl("new_time", new_time);
    dbl("new_delta", new_delta);
    num("order", order);
    dbl("bp_current", bp_current);
    dbl("bp_last", bp_last);
    end();
}

void EventTraceWriter::put_set_break(double time, double ckt_time, const char* result,
                                     long index, double brk0, double brk1) {
    begin("set_break");
    dbl("time", time);
    dbl("ckt_time", ckt_time);
    str("result", result);
    num("index", index);
    dbl("brk0", brk0);
    dbl("brk1", brk1);
    end();
}

void EventTraceWriter::put_clr_break(double removed, double ckt_time, double brk0,
                                     double brk1) {
    begin("clr_break");
    dbl("removed", removed);
    dbl("ckt_time", ckt_time);
    dbl("brk0", brk0);
    dbl("brk1", brk1);
    end();
}

void EventTraceWriter::put_temp_bkpt(long inst, double time, long rc, const char* reason,
                                     double bp_current) {
    begin("temp_bkpt");
    num("inst", inst);
    dbl("time", time);
    num("rc", rc);
    str("reason", reason);
    dbl("bp_current", bp_current);
    end();
}

void EventTraceWriter::put_perm_bkpt(long inst, double time, const char* path) {
    begin("perm_bkpt");
    num("inst", inst);
    dbl("time", time);
    str("path", path);
    end();
}

void EventTraceWriter::put_trunc(long order, double delta, double newdelta) {
    begin("trunc");
    num("order", order);
    dbl("delta", delta);
    dbl("newdelta", newdelta);
    end();
}

void EventTraceWriter::put_dc_point(bool first, double step, double ckt_time, long point) {
    begin("dc_point");
    boolean("first", first);
    dbl("step", step);
    dbl("ckt_time", ckt_time);
    num("point", point);
    end();
}

void EventTraceWriter::put_dc_niiter(long rc, long num_changed) {
    begin("dc_niiter");
    num("rc", rc);
    num("num_changed", num_changed);
    end();
}

void EventTraceWriter::put_dc_evtop(bool first_call, long rc, double step) {
    begin("dc_evtop");
    boolean("first_call", first_call);
    num("rc", rc);
    dbl("step", step);
    end();
}

void EventTraceWriter::put_small_signal_op(const char* type, long rc) {
    begin(type);
    num("rc", rc);
    end();
}

void EventTraceWriter::put_small_signal_point(const char* type, double freq) {
    begin(type);
    dbl("freq", freq);
    end();
}

// ------------------------------------------------- header and history
void EventTraceWriter::write_header(const EventKernel& k, std::string_view name) {
    // evt_trace_analysis (evttrace.c)
    const EventKernel::Counts& c = k.counts();
    const std::string nm(name);
    put_analysis(nm.c_str(), c.num_insts, c.num_hybrids, c.num_nodes, c.num_outputs,
                 c.num_ports, k.limits().max_event_passes, k.limits().max_op_alternations,
                 k.options().op_alternate);
    for (int i = 0; i < c.num_nodes; ++i) {
        const EventKernel::NodeInfo& ni = k.node_info(i);
        const std::string type(k.node_type(i).name());
        put_node(i, ni.name.c_str(), type.c_str(), ni.num_outputs, ni.num_insts, ni.invert,
                 ni.save);
    }
    for (int i = 0; i < c.num_insts; ++i) {
        const MifInstance& inst = k.instance(i);
        bool hybrid = false;
        for (const MifInstance* h : k.hybrids())
            if (h == &inst) hybrid = true;
        put_inst(i, inst.name.c_str(), inst.analog, hybrid);
    }
    for (int i = 0; i < c.num_outputs; ++i) {
        const EventKernel::OutputInfo& oi = k.output_info(i);
        const EventKernel::PortInfo& pi = k.port_info(oi.port_index);
        put_output(i, oi.node_index, oi.output_subindex, oi.inst_index, pi.inst_name.c_str(),
                   pi.conn_name.c_str(), pi.port_num);
    }
}

void EventTraceWriter::write_history(const EventKernel& k, std::string_view name, int rc) {
    // evt_trace_history (evttrace.c)
    std::vector<HistoryNodeText> nodes;
    const int n = k.counts().num_nodes;
    for (int i = 0; i < n; ++i) {
        const NodeType& type = k.node_type(i);
        const EventKernel::NodeInfo& ni = k.node_info(i);
        HistoryNodeText hn;
        hn.node = i;
        hn.name = ni.name;
        hn.type = std::string(type.name());
        for (const EventKernel::HistoryEntry& e : k.node_history(i)) {
            HistoryEntryText he;
            he.step = e.step;
            he.op = e.op;
            he.val = format_value(type, e.value);
            if (ni.num_outputs > 1 && !e.drivers.empty()) {
                he.has_drv = true;
                for (const EventValue& d : e.drivers) he.drv.push_back(format_value(type, d));
            }
            hn.entries.push_back(std::move(he));
        }
        nodes.push_back(std::move(hn));
    }
    const std::string nm(name);
    put_history(nm.c_str(), rc, nodes);
}

// ---------------------------------------------------------------- sink
void EventTraceWriter::iter_begin(const EventKernel& k) {  // evt_trace_iter_begin
    put_iter_begin(anal_name(k.mif().circuit.anal_type), k.mif().circuit.evt_step, k.host().mode,
                   k.output_queue().num_changed, k.inst_queue().num_to_call);
}

void EventTraceWriter::iter_pass(const EventKernel&, int pass) { put_iter_pass(pass); }

void EventTraceWriter::iter_end(const EventKernel&, int passes, int rc) {
    put_iter_end(passes, rc);
}

void EventTraceWriter::node_eval(const EventKernel& k, int node_index, bool equal) {
    // evt_trace_node_eval: val is rhsold's value, drv are rhs's drivers
    const EventKernel::NodeInfo& ni = k.node_info(node_index);
    const NodeType& type = k.node_type(node_index);
    const std::string val = format_value(type, k.rhsold(node_index).node_value);
    if (ni.num_outputs > 1) {
        std::vector<std::string> drv;
        const EventKernel::NodeRec& rhs = k.rhs(node_index);
        for (int j = 0; j < ni.num_outputs; ++j)
            drv.push_back(format_value(type, rhs.output_value[static_cast<std::size_t>(j)]));
        put_node_eval(node_index, ni.name.c_str(), val, !equal, &drv);
    } else {
        put_node_eval(node_index, ni.name.c_str(), val, !equal, nullptr);
    }
}

void EventTraceWriter::inst_call(const EventKernel& k, const MifInstance& inst, CallType type,
                                 const MifCircuitData& cm) {
    put_inst_call(inst.inst_index, inst.name.c_str(), call_name(cm.call_type), cm.init,
                  type == CallType::StepPending, anal_name(cm.anal_type), k.host().mode, cm.time,
                  cm.t[0], cm.t[1]);
}

void EventTraceWriter::dc_output(const EventKernel& k, int output_index, bool equal) {
    const EventKernel::OutputInfo& oi = k.output_info(output_index);
    const EventKernel::NodeInfo& ni = k.node_info(oi.node_index);
    const EventKernel::NodeRec& rhs = k.rhs(oi.node_index);
    const EventValue& v = ni.num_outputs > 1
        ? rhs.output_value[static_cast<std::size_t>(oi.output_subindex)] : rhs.node_value;
    const MifInstance* cur = k.mif().instance;
    put_dc_output(output_index, oi.node_index, format_value(k.node_type(oi.node_index), v),
                  !equal, cur ? cur->name.c_str() : nullptr);
}

void EventTraceWriter::post_output(const EventKernel& k, int output_index, int event,
                                   double posted_time, double event_time, bool splice,
                                   double delay, const char* delay_source) {
    const EventKernel::OutputInfo& oi = k.output_info(output_index);
    const MifInstance* cur = k.mif().instance;
    put_post_output(output_index, oi.node_index, posted_time, event_time,
                    delay_source ? &delay : nullptr, delay_source,
                    format_value(k.node_type(oi.node_index), k.output_event(event).value), splice,
                    cur ? cur->name.c_str() : nullptr);
}

void EventTraceWriter::post_inst(const EventKernel& k, int inst_index, double posted_time,
                                 double event_time, const char* status) {
    const bool in_range = inst_index >= 0 && inst_index < k.counts().num_insts;
    put_post_inst(inst_index, in_range ? k.instance(inst_index).name.c_str() : nullptr,
                  posted_time, event_time, status, call_name(k.mif().circuit.call_type));
}

void EventTraceWriter::dequeue(const EventKernel& k, double time) {
    put_dequeue(time, k.output_queue().next_time, k.output_queue().num_pending,
                k.inst_queue().next_time, k.inst_queue().num_pending);
}

void EventTraceWriter::deq_output(const EventKernel& k, int output_index,
                                  const EventValue& value, bool equal) {
    const int node = k.output_info(output_index).node_index;
    put_deq_output(output_index, node, format_value(k.node_type(node), value), !equal);
}

void EventTraceWriter::deq_inst(const EventKernel& k, int inst_index) {
    put_deq_inst(inst_index, k.instance(inst_index).name.c_str());
}

void EventTraceWriter::backup(const EventKernel& k, double new_time) {
    put_backup(new_time, k.host().time, k.host().delta);
}

void EventTraceWriter::accept(const EventKernel&, double time) { put_accept(time); }

void EventTraceWriter::hybrids(const EventKernel& k, int called, int num_hybrids,
                               const MifInstance* rejecter) {
    put_hybrids(k.host().time, k.mif().circuit.evt_step, num_hybrids, called,
                rejecter ? rejecter->name.c_str() : nullptr, k.mif().breakpoint.current);
}

void EventTraceWriter::analog_call(const EventKernel& k, const MifInstance& inst,
                                   const MifCircuitData& cm, long mode, int pert) {
    // evt_trace_analog_call: ports in connection/port order
    std::vector<double> in, out;
    std::vector<std::string> ev_in;
    for (const MifConnData& c : inst.conn) {
        if (c.is_null || !c.is_input) continue;
        for (const MifPortData& p : c.port) {
            if (p.is_null) continue;
            if (is_event_port_type(p.type)) {
                if (p.input_pvalue && p.evt_data.node_index >= 0 &&
                    p.evt_data.node_index < k.counts().num_nodes)
                    ev_in.push_back(format_value(k.node_type(p.evt_data.node_index),
                                                 *p.input_pvalue));
                else
                    ev_in.push_back("null");
            } else {
                in.push_back(p.input_rvalue);
            }
        }
    }
    for (const MifConnData& c : inst.conn) {
        if (c.is_null || !c.is_output) continue;
        for (const MifPortData& p : c.port) {
            if (p.is_null || is_event_port_type(p.type)) continue;
            out.push_back(p.output_rvalue);
        }
    }
    std::vector<std::vector<double>> partial;
    if (cm.anal_type != Analysis::Ac) {
        for (const MifConnData& c : inst.conn) {
            if (c.is_null || !c.is_output) continue;
            for (const MifPortData& p : c.port) {
                if (p.is_null || is_event_port_type(p.type)) continue;
                std::vector<double> row;
                for (std::size_t kk = 0; kk < inst.conn.size(); ++kk) {
                    const MifConnData& ck = inst.conn[kk];
                    if (ck.is_null || !ck.is_input) continue;
                    for (std::size_t l = 0; l < ck.port.size(); ++l) {
                        const MifPortData& q = ck.port[l];
                        if (q.is_null || is_event_port_type(q.type)) continue;
                        const bool have = kk < p.partial.size() && l < p.partial[kk].size();
                        row.push_back(have ? p.partial[kk][l] : 0.0);
                    }
                }
                partial.push_back(std::move(row));
            }
        }
    }
    put_analog_call(inst.name.c_str(), inst.inst_index, mode, anal_name(cm.anal_type), cm.init,
                    cm.anal_init, cm.time, pert, noncon_ ? noncon_() : 0, in, ev_in, out,
                    cm.anal_type != Analysis::Ac ? &partial : nullptr);
}

void EventTraceWriter::op_begin(const EventKernel& k, long firstmode, long continuemode,
                                bool first_call) {
    put_op_begin(firstmode, continuemode, first_call, k.statistics().op_alternations,
                 k.inst_queue().num_to_call);
}

void EventTraceWriter::op_solve(const EventKernel&, const char* kind, int rc, long mode) {
    put_op_solve(kind, rc, mode);
}

void EventTraceWriter::op_alter(const EventKernel& k, const char* exit, int rc) {
    put_op_alter(k.statistics().op_alternations, k.output_queue().num_changed, exit, rc);
}

void EventTraceWriter::marker(const EventKernel&, const char* what, int rc) {
    put_marker(what, rc);
}

void EventTraceWriter::step_plan(const EventKernel& k, const char* kind, double time,
                                 double delta, int order, double brk0, double brk1,
                                 double save_delta, int brk) {
    put_step_plan(kind, time, delta, order, brk0, brk1, k.mif().breakpoint.current,
                  k.mif().breakpoint.last, save_delta, brk);
}

void EventTraceWriter::step_event(const EventKernel& k, const char* kind, double time,
                                  double delta) {
    put_step_event(kind, time, k.mif().circuit.evt_step, delta, k.mif().breakpoint.current,
                   k.mif().breakpoint.last);
}

void EventTraceWriter::step_outcome(const EventKernel& k, const char* kind, double attempt_time,
                                    double attempt_delta, long attempt_mode, int conv,
                                    const char* outcome, double new_time, double new_delta,
                                    int order) {
    put_step_outcome(kind, attempt_time, attempt_delta, attempt_mode, conv, outcome, new_time,
                     new_delta, order, k.mif().breakpoint.current, k.mif().breakpoint.last);
}

void EventTraceWriter::set_break(double time, double ckt_time, const char* result, int index,
                                 double brk0, double brk1) {
    put_set_break(time, ckt_time, result, index, brk0, brk1);
}

void EventTraceWriter::clr_break(double removed, double ckt_time, double brk0, double brk1) {
    put_clr_break(removed, ckt_time, brk0, brk1);
}

void EventTraceWriter::temp_bkpt(int inst, double time, int rc, const char* reason,
                                 double bp_current) {
    put_temp_bkpt(inst, time, rc, reason, bp_current);
}

void EventTraceWriter::perm_bkpt(int inst, double time, const char* path) {
    put_perm_bkpt(inst, time, path);
}

void EventTraceWriter::trunc(int order, double delta, double newdelta) {
    put_trunc(order, delta, newdelta);
}

// evt_trace_small_signal_op / _point pick the type from `what` (strcmp "noise").
void EventTraceWriter::dc_point(bool first, double step, double ckt_time, long point) {
    put_dc_point(first, step, ckt_time, point);
}

void EventTraceWriter::dc_niiter(int rc, long num_changed) {
    put_dc_niiter(rc, num_changed);
}

void EventTraceWriter::dc_evtop(bool first_call, int rc, double step) {
    put_dc_evtop(first_call, rc, step);
}

void EventTraceWriter::small_signal_op(const char* analysis, int rc) {
    put_small_signal_op(std::strcmp(analysis, "noise") == 0 ? "noise_op" : "ac_op", rc);
}

void EventTraceWriter::small_signal_point(const char* analysis, double freq) {
    put_small_signal_point(std::strcmp(analysis, "noise") == 0 ? "noise_point" : "ac_point", freq);
}

}  // namespace neospice::event
