// Production writer of the event trace: one JSON object per line, in the
// format of the ngspice 47 event-trace patch (scripts/ngspice47-evt-trace.patch,
// evttrace.c). Key "r" is the record type and "n" a running sequence number
// that starts at 0. Doubles are strings in C99 "%a" form, digital values are
// two-character strings ("0s", "1r", "Uz"), int values are JSON integers.
//
// Two layers. The EventTraceSink virtuals read their operands from the kernel
// exactly as the C hooks read ckt, g_mif_info and ckt->evt, and call the
// record methods (put_*), which take plain values and write one record. The
// driver-level records of the transient driver (tran_plan, tran_event,
// tran_step, hybrids, backup, accept, trunc, set_break, clr_break and the
// breakpoint records) are the same sink callbacks, which TranEventHooks and
// the driver call directly on the writer.
//
// The writer owns its FILE*, keeps no static state and is not thread-safe;
// one writer belongs to one run. Output is buffered and flushed by flush(),
// close() and the destructor.
#pragma once

#include "event/kernel.hpp"

#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace neospice::event {

class EventTraceWriter : public EventTraceSink {
public:
    // Opens `path` for writing (truncating). ok() is false when it fails.
    explicit EventTraceWriter(const std::string& path);
    // Takes ownership of an open stream (closed by close() or the destructor).
    explicit EventTraceWriter(std::FILE* file);
    ~EventTraceWriter() override;
    EventTraceWriter(const EventTraceWriter&) = delete;
    EventTraceWriter& operator=(const EventTraceWriter&) = delete;

    bool ok() const { return file_ != nullptr && !failed_; }
    // Records written so far (the next record's "n").
    unsigned long records() const { return seq_; }
    // Sets the "n" of the next record. The patch writes history records into
    // the one trace stream; a *.history.jsonl file of the goldens is those
    // records picked out of the trace, so their numbers have gaps.
    void set_sequence(unsigned long next) { seq_ = next; }
    void flush();
    // Flushes and closes the stream. Returns false if a write failed.
    bool close();

    // CKTnoncon at the time of an analog_call record. The sink call carries
    // no CKTnoncon, so the analog engine's owner supplies it; the default
    // reads as 0.
    void set_noncon_source(std::function<int()> source) { noncon_ = std::move(source); }

    // ------------------------------------------------ header and history
    // evt_trace_analysis: an "analysis" record and the "node", "inst" and
    // "output" records of the kernel's tables. Call after setup().
    void write_header(const EventKernel& kernel, std::string_view name);
    // evt_trace_history: the retained node histories of the current job.
    void write_history(const EventKernel& kernel, std::string_view name, int rc);

    // ---------------------------------------------- sink (kernel reading)
    void iter_begin(const EventKernel&) override;
    void iter_pass(const EventKernel&, int pass) override;
    void node_eval(const EventKernel&, int node_index, bool equal) override;
    void iter_end(const EventKernel&, int passes, int rc) override;
    void inst_call(const EventKernel&, const MifInstance&, CallType type,
                   const MifCircuitData&) override;
    void dc_output(const EventKernel&, int output_index, bool equal) override;
    void post_output(const EventKernel&, int output_index, int event, double posted_time,
                     double event_time, bool splice, double delay,
                     const char* delay_source) override;
    void post_inst(const EventKernel&, int inst_index, double posted_time, double event_time,
                   const char* status) override;
    void dequeue(const EventKernel&, double time) override;
    void deq_output(const EventKernel&, int output_index, const EventValue&, bool equal) override;
    void deq_inst(const EventKernel&, int inst_index) override;
    void backup(const EventKernel&, double new_time) override;
    void accept(const EventKernel&, double time) override;
    void hybrids(const EventKernel&, int called, int num_hybrids,
                 const MifInstance* rejecter) override;
    void analog_call(const EventKernel&, const MifInstance&, const MifCircuitData&, long mode,
                     int pert) override;
    void op_begin(const EventKernel&, long firstmode, long continuemode, bool first_call) override;
    void op_solve(const EventKernel&, const char* kind, int rc, long mode) override;
    void op_alter(const EventKernel&, const char* exit, int rc) override;
    void marker(const EventKernel&, const char* what, int rc) override;
    void step_plan(const EventKernel&, const char* kind, double time, double delta, int order,
                   double brk0, double brk1, double save_delta, int brk) override;
    void step_event(const EventKernel&, const char* kind, double time, double delta) override;
    void step_outcome(const EventKernel&, const char* kind, double attempt_time,
                      double attempt_delta, long attempt_mode, int conv, const char* outcome,
                      double new_time, double new_delta, int order) override;
    void set_break(double time, double ckt_time, const char* result, int index, double brk0,
                   double brk1) override;
    void clr_break(double removed, double ckt_time, double brk0, double brk1) override;
    void temp_bkpt(int inst, double time, int rc, const char* reason, double bp_current) override;
    void perm_bkpt(int inst, double time, const char* path) override;
    void trunc(int order, double delta, double newdelta) override;
    void dc_point(bool first, double step, double ckt_time, long point) override;
    void dc_niiter(int rc, long num_changed) override;
    void dc_evtop(bool first_call, int rc, double step) override;
    void small_signal_op(const char* analysis, int rc) override;
    void small_signal_point(const char* analysis, double freq) override;

    // ------------------------------------------------ value formatting
    // JSON text of a node value of the kernel node `node_index`'s type
    // (tr_value_raw): "\"0s\"", a "%a" string, an integer, {"udn":"x"}.
    static std::string format_value(const NodeType& type, const EventValue& value);
    // Digital value text with one '?' per out-of-range part.
    static std::string format_digital(const Digital& d);
    // JSON string literal with the escapes of tr_str_raw.
    static std::string json_string(std::string_view s);
    // "%a" double as a JSON string.
    static std::string json_double(double v);

    // --------------------------------------------- records (plain values)
    // Values passed as std::string are raw JSON text (a format_value result
    // or "null"); a null `const char*` writes JSON null.
    struct HistoryEntryText {
        double step = 0.0;
        bool op = false;
        std::string val;
        bool has_drv = false;
        std::vector<std::string> drv;
    };
    struct HistoryNodeText {
        int node = 0;
        std::string name;
        std::string type;
        std::vector<HistoryEntryText> entries;
    };

    void put_analysis(const char* name, long num_insts, long num_hybrids, long num_nodes,
                      long num_outputs, long num_ports, long max_event_passes,
                      long max_op_alternations, bool op_alternate);
    void put_node(long node, const char* name, const char* type, long num_outputs,
                  long num_insts, bool invert, bool save);
    void put_inst(long inst, const char* name, bool analog, bool hybrid);
    void put_output(long out, long node, long subindex, long inst, const char* inst_name,
                    const char* conn, long port);
    void put_history(const char* analysis, long rc, const std::vector<HistoryNodeText>& nodes);
    void put_marker(const char* what, long rc);
    void put_op_begin(long firstmode, long continuemode, bool first_call, long alternations,
                      long num_to_call);
    void put_op_solve(const char* kind, long rc, long mode);
    void put_op_alter(long alternations, long num_changed, const char* exit, long rc);
    void put_iter_begin(const char* anal, double evt_step, long mode, long num_changed,
                        long num_to_call);
    void put_iter_pass(long pass);
    void put_iter_end(long passes, long rc);
    // `drv` is null for a node with one output, else the driver values.
    void put_node_eval(long node, const char* name, const std::string& val, bool changed,
                       const std::vector<std::string>* drv);
    void put_inst_call(long inst, const char* name, const char* call, bool init,
                       bool step_pending, const char* anal, long mode, double time, double t0,
                       double t1);
    void put_dc_output(long out, long node, const std::string& val, bool changed,
                       const char* inst);
    // `delay_src` null: no delay and src keys.
    void put_post_output(long out, long node, double posted, double time, const double* delay,
                         const char* delay_src, const std::string& val, bool splice,
                         const char* inst);
    void put_post_inst(long inst, const char* name, double posted, double time,
                       const char* status, const char* call);
    void put_dequeue(double time, double out_next, long out_pending, double inst_next,
                     long inst_pending);
    void put_deq_output(long out, long node, const std::string& val, bool changed);
    void put_deq_inst(long inst, const char* name);
    void put_backup(double time, double ckt_time, double delta);
    void put_accept(double time);
    void put_hybrids(double time, double evt_step, long num_hybrids, long called,
                     const char* reject, double bp_current);
    // `partial` null (AC): no partial key.
    void put_analog_call(const char* name, long inst, long mode, const char* anal, bool init,
                         bool anal_init, double time, long pert, long noncon,
                         const std::vector<double>& in, const std::vector<std::string>& ev_in,
                         const std::vector<double>& out,
                         const std::vector<std::vector<double>>* partial);
    // `kind_plan` is "tran" or "optran".
    void put_step_plan(const char* kind, double time, double delta, long order, double brk0,
                       double brk1, double bp_current, double bp_last, double save_delta,
                       long brk);
    void put_step_event(const char* kind, double time, double evt_step, double delta,
                        double bp_current, double bp_last);
    void put_step_outcome(const char* kind, double time, double delta, long mode, long conv,
                          const char* outcome, double new_time, double new_delta, long order,
                          double bp_current, double bp_last);
    void put_set_break(double time, double ckt_time, const char* result, long index,
                       double brk0, double brk1);
    void put_clr_break(double removed, double ckt_time, double brk0, double brk1);
    void put_temp_bkpt(long inst, double time, long rc, const char* reason, double bp_current);
    void put_perm_bkpt(long inst, double time, const char* path);
    void put_trunc(long order, double delta, double newdelta);
    // evt_trace_dc_point, _dc_niiter, _dc_evtop, _small_signal_op (type `ac_op` or `noise_op`)
    // and _small_signal_point (`ac_point` or `noise_point`); the type is the kind passed in.
    void put_dc_point(bool first, double step, double ckt_time, long point);
    void put_dc_niiter(long rc, long num_changed);
    void put_dc_evtop(bool first_call, long rc, double step);
    void put_small_signal_op(const char* type, long rc);
    void put_small_signal_point(const char* type, double freq);

private:
    void begin(std::string_view type);
    void end();
    void key(const char* k);
    void raw(std::string_view text);
    void dbl(const char* k, double v);
    void num(const char* k, long v);
    void str(const char* k, const char* s);
    void boolean(const char* k, bool v);
    void write_bytes(const char* data, std::size_t n);

    std::FILE* file_ = nullptr;
    bool failed_ = false;
    unsigned long seq_ = 0;
    std::string buf_;
    std::function<int()> noncon_;
};

}  // namespace neospice::event
