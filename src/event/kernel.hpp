// The XSPICE event-driven kernel of ngspice 47 (xspice/evt/*.c), translated
// to per-run C++ state.
//
// The kernel holds everything ngspice keeps in ckt->evt (include/ngspice/
// evt.h) and in g_mif_info (include/ngspice/mif.h). It has no global or
// static mutable state: one EventKernel belongs to one simulation run.
//
// Linked lists. The C code keeps singly linked lists and "pointer to link"
// cursors (current, last_step, tail) that point either at a list head or at
// the `next` field of an element, and moves elements between lists and
// free lists. Here every element kind lives in an arena (std::deque, so
// references stay valid while it grows) and is addressed by index; a link is
// an `int` holding an arena index or -1 for NULL, and a cursor is a Link
// naming either the head of its list (elem == -1) or the `next` field of
// arena element `elem`. Two cursors are equal exactly when the C pointers
// are equal. The free lists are kept as in C, so element reuse follows the
// same order. Elements are never released before the kernel is destroyed;
// the free lists bound the growth as in C.
//
// Driver hooks. The analysis drivers (EventOp, OPtran, transient, DC sweep,
// AC and noise) call:
//   op_mark_first_call()   EVTop first-call marking   (evtop.c:103-113)
//   iterate()              EVTiter                     (evtiter.c:84-296)
//   call_hybrids()         EVTcall_hybrids             (evtcall_hybrids.c:62-86)
//   next_time()            EVTnext_time                (evtnext_time.c:60-90)
//   dequeue(t)             EVTdequeue                  (evtdeque.c:71-84)
//   backup(t)              EVTbackup                   (evtbackup.c:92-116)
//   accept(t)              EVTaccept                   (evtaccept.c:63-284)
//   op_save(op, step)      EVTop_save                  (evtop.c:211-278)
// and set the shared circuit state through mif() (g_mif_info: evt_step,
// anal_type, anal_init, breakpoint) and host() (the CKTcircuit fields the
// event code reads). None of these hooks owns a time loop.
#pragma once

#include "event/model.hpp"
#include "event/run_files.hpp"
#include "event/types.hpp"

#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace neospice::event {

// CKTmode bits (include/ngspice/cktdefs.h:171-199). host().mode uses them.
namespace ckt_mode {
constexpr long kTran = 0x1;
constexpr long kAc = 0x2;
constexpr long kDcOp = 0x10;
constexpr long kTranOp = 0x20;
constexpr long kDcTranCurve = 0x40;
constexpr long kInitFloat = 0x100;
constexpr long kInitJct = 0x200;
constexpr long kInitFix = 0x400;
constexpr long kInitSmSig = 0x800;
constexpr long kInitTran = 0x1000;
constexpr long kInitPred = 0x2000;
constexpr long kUic = 0x10000;
}  // namespace ckt_mode

// SPICE return codes used by the event code (include/ngspice/sperror.h).
constexpr int kOk = 0;
constexpr int kErrIterLim = 103;  // E_ITERLIM
constexpr int kErrTimestep = 106;  // E_TIMESTEP

// g_mif_info.circuit (mif.h:49-55).
struct MifCircuitInfo {
    bool init = false;
    bool anal_init = false;
    Analysis anal_type = Analysis::Dc;
    CallType call_type = CallType::Analog;
    double evt_step = 0.0;
};

// g_mif_info.breakpoint (mif.h:58-61). ngspice's global starts zeroed; the
// transient and OPtran drivers set both to 1e30 (dctran.c:279-280,
// optran.c:400-401).
struct MifBreakpointInfo {
    double current = 0.0;
    double last = 0.0;
};

// g_mif_info.auto_partial (mif.h:64-67).
struct MifAutoPartial {
    bool global = false;
    bool local = false;
};

// g_mif_info (mif.h:70-77) without the ckt pointer.
struct MifInfo {
    MifCircuitInfo circuit;
    MifInstance* instance = nullptr;
    const char* errmsg = nullptr;
    MifBreakpointInfo breakpoint;
    MifAutoPartial auto_partial;
};

// The CKTcircuit fields the event code reads. The driver keeps them current.
struct HostState {
    long mode = 0;                 // CKTmode
    double time = 0.0;             // CKTtime
    double delta = 0.0;            // CKTdelta
    double delta_old[7] = {0, 0, 0, 0, 0, 0, 0};  // CKTdeltaOld
    double temp = 300.15;          // CKTtemp, kelvin
    double min_break = 0.0;        // CKTminBreak
    double init_time = 0.0;        // CKTinitTime (TSTART)
    double step = 0.0;             // CKTstep
    double final_time = 0.0;       // CKTfinalTime
    // CKTbreaks[0], CKTbreaks[1]; has_breaks false when CKTbreaks is NULL.
    bool has_breaks = false;
    double breaks[2] = {0.0, 0.0};
};

// Services of the analog engine that code models reach through cm_...
// functions. Optional; without it CKTsetBreak requests are ignored.
class AnalogServices {
public:
    virtual ~AnalogServices() = default;
    // CKTsetBreak (spicelib/analysis/cktsetbk.c). Returns a SPICE error code.
    virtual int set_break(double time) = 0;
};

// Observer of kernel actions, at the sites of the ngspice 47 event-trace
// patch (scripts/ngspice47-evt-trace.patch). Every method has an empty
// default. Arguments are what the C hooks read; values can be read back
// from the kernel during the call.
class EventTraceSink {
public:
    virtual ~EventTraceSink() = default;
    virtual void iter_begin(const EventKernel&) {}
    virtual void iter_pass(const EventKernel&, int /*pass*/) {}
    virtual void node_eval(const EventKernel&, int /*node_index*/, bool /*equal*/) {}
    virtual void iter_end(const EventKernel&, int /*passes*/, int /*rc*/) {}
    virtual void inst_call(const EventKernel&, const MifInstance&, CallType /*type*/,
                           const MifCircuitData&) {}
    virtual void dc_output(const EventKernel&, int /*output_index*/, bool /*equal*/) {}
    // `delay_source` is "output" or "schedule".
    virtual void post_output(const EventKernel&, int /*output_index*/, int /*event*/,
                             double /*posted_time*/, double /*event_time*/, bool /*splice*/,
                             double /*delay*/, const char* /*delay_source*/) {}
    // `status` is "queued", "duplicate" or "rejected".
    virtual void post_inst(const EventKernel&, int /*inst_index*/, double /*posted_time*/,
                           double /*event_time*/, const char* /*status*/) {}
    virtual void dequeue(const EventKernel&, double /*time*/) {}
    virtual void deq_output(const EventKernel&, int /*output_index*/, const EventValue&,
                            bool /*equal*/) {}
    virtual void deq_inst(const EventKernel&, int /*inst_index*/) {}
    virtual void backup(const EventKernel&, double /*new_time*/) {}
    virtual void accept(const EventKernel&, double /*time*/) {}
    virtual void hybrids(const EventKernel&, int /*called*/, int /*num_hybrids*/,
                         const MifInstance* /*rejecter*/) {}
    // MIFload, after each code-model call (mifload.c:455, 849, 908): `pert`
    // is -1 for the nominal call, the perturbed input's position for an
    // auto-partial call and -2 for the final nominal call. `mode` is CKTmode.
    virtual void analog_call(const EventKernel&, const MifInstance&, const MifCircuitData&,
                             long /*mode*/, int /*pert*/) {}

    // Driver records (EventOp and the OPtran hooks, event/event_op.hpp).
    // EVTop entry (evt_trace_op_begin): the alternation count and to_call
    // count are read from the kernel.
    virtual void op_begin(const EventKernel&, long /*firstmode*/, long /*continuemode*/,
                          bool /*first_call*/) {}
    // After each analog solve of EVTop: `kind` is "CKTop", "NIiter" or
    // "CKTop_fallback"; `mode` is CKTmode after the solve.
    virtual void op_solve(const EventKernel&, const char* /*kind*/, int /*rc*/, long /*mode*/) {}
    // Each EVTop exit and continuation: `exit` is "evtiter_fail",
    // "solve_fail", "noopalter", "nochange", "maxopalter" or "continue".
    virtual void op_alter(const EventKernel&, const char* /*exit*/, int /*rc*/) {}
    // evt_trace_marker: "optran_begin" (rc: CKTop's result before OPtran)
    // and "optran_end".
    virtual void marker(const EventKernel&, const char* /*what*/, int /*rc*/) {}
    // OPtran time-point plan before its event phase (evt_trace_step_plan).
    virtual void step_plan(const EventKernel&, const char* /*kind*/, double /*time*/,
                           double /*delta*/, int /*order*/, double /*brk0*/, double /*brk1*/,
                           double /*save_delta*/, int /*brk*/) {}
    // After each dequeue/iterate pass of OPtran's event phase
    // (evt_trace_step_event).
    virtual void step_event(const EventKernel&, const char* /*kind*/, double /*time*/,
                            double /*delta*/) {}
    // Outcome of one OPtran attempt (evt_trace_step_outcome): the attempt's
    // time, delta and mode, NIiter's result, the outcome name and the time,
    // delta and order after it.
    virtual void step_outcome(const EventKernel&, const char* /*kind*/, double /*attempt_time*/,
                              double /*attempt_delta*/, long /*attempt_mode*/, int /*conv*/,
                              const char* /*outcome*/, double /*new_time*/, double /*new_delta*/,
                              int /*order*/) {}

    // Transient-only records (ngspice 47 patch, emitted inside DCtran of a circuit with
    // event instances; evttrace.c evt_trace_set_break and following).
    // CKTsetBreak (cktsetbk.c:20-100): `result` is "now", "past", "replace", "skip",
    // "insert", "skip_end" or "append"; `index` is the slot touched or -1; `brk0`, `brk1`
    // are CKTbreaks[0..1] after the call.
    virtual void set_break(double /*time*/, double /*ckt_time*/, const char* /*result*/,
                           int /*index*/, double /*brk0*/, double /*brk1*/) {}
    // CKTclrBreak (cktclrbk.c:19-38): the removed first breakpoint and the table after.
    virtual void clr_break(double /*removed*/, double /*ckt_time*/, double /*brk0*/,
                           double /*brk1*/) {}
    // cm_analog_set_temp_bkpt (cm.c:419-447): `reason` is "before_accepted", "near_break",
    // "set" or "not_earlier"; `bp_current` is g_mif_info.breakpoint.current after the call.
    virtual void temp_bkpt(int /*inst*/, double /*time*/, int /*rc*/, const char* /*reason*/,
                           double /*bp_current*/) {}
    // cm_analog_set_perm_bkpt (cm.c:468-483): `path` is "temp" or "set".
    virtual void perm_bkpt(int /*inst*/, double /*time*/, const char* /*path*/) {}
    // After each CKTtrunc call of DCtran (dctran.c:796, 825).
    virtual void trunc(int /*order*/, double /*delta*/, double /*newdelta*/) {}

    // `.dc`, AC and noise records (ngspice 47 patch, emitted inside DCtrCurv, ACan and
    // NOISEan of a circuit with event instances; evttrace.c evt_trace_dc_point and following).
    // DCtrCurv, before the event block of one sweep point (dctrcurv.c:318-336): `first` is
    // the firstTime flag, `step` the evt_step the point uses, `ckt_time` the host CKTtime
    // (the previous point's sweep value) and `point` the index of the point.
    virtual void dc_point(bool /*first*/, double /*step*/, double /*ckt_time*/, long /*point*/) {}
    // DCtrCurv, after NIiter and EVTcall_hybrids of a non-first point (dctrcurv.c:352-353):
    // NIiter's result and the changed-output count after the hybrid call.
    virtual void dc_niiter(int /*rc*/, long /*num_changed*/) {}
    // DCtrCurv, after each EVTop (dctrcurv.c:338, 355): `step` is evt_step after the call,
    // which shows the OPtran overwrite.
    virtual void dc_evtop(bool /*first_call*/, int /*rc*/, double /*step*/) {}
    // ACan and NOISEan, after the first EVTop (acan.c:122, noisean.c:175): `analysis` is
    // "ac" or "noise".
    virtual void small_signal_op(const char* /*analysis*/, int /*rc*/) {}
    // ACan and NOISEan, at the top of each frequency.
    virtual void small_signal_point(const char* /*analysis*/, double /*freq*/) {}
};

class EventKernel {
public:
    // ---------------------------------------------------------------- info
    // Evt_Node_Info_t (evt.h:93-104); inst_list keeps insertion order.
    struct NodeInfo {
        std::string name;
        int udn_index = 0;
        bool invert = false;
        bool save = true;
        int num_ports = 0;
        int num_outputs = 0;
        int num_insts = 0;
        std::vector<int> inst_list;
    };
    // Evt_Port_Info_t (evt.h:65-73).
    struct PortInfo {
        int inst_index = 0;
        int node_index = 0;
        std::string node_name;
        std::string inst_name;
        std::string conn_name;
        int port_num = 0;
    };
    // Evt_Output_Info_t (evt.h:57-63).
    struct OutputInfo {
        int node_index = 0;
        int output_subindex = 0;
        int inst_index = 0;
        int port_index = 0;
    };
    // Evt_Count_t (evt.h:300-307).
    struct Counts {
        int num_insts = 0;
        int num_hybrids = 0;
        int num_hybrid_outputs = 0;
        int num_nodes = 0;
        int num_ports = 0;
        int num_outputs = 0;
    };
    // Evt_Limit_t (evt.h:316-319).
    struct Limits {
        int max_event_passes = 0;
        int max_op_alternations = 0;
    };
    // Evt_Option_t (evt.h:344-346). CKTinit sets op_alternate TRUE.
    struct Options {
        bool op_alternate = true;
        // `set digital_delay_type` / `.options digital_delay_type`, read by
        // cm_is_inertial through cm_getvar (icm/dlmain.c:597-614). Unset
        // when has_digital_delay_type is false.
        bool has_digital_delay_type = false;
        int digital_delay_type = 0;
        // `set noisyxspice` (evtload.c:252-257).
        bool noisy_xspice = false;
    };
    // Evt_Statistic_t (evt.h:263-269).
    struct Statistics {
        int op_alternations = 0;
        int op_load_calls = 0;
        int op_event_passes = 0;
        int tran_load_calls = 0;
        int tran_time_backups = 0;
    };

    // A cursor: the head of list `list` (elem == -1) or the next field of
    // arena element `elem`.
    struct Link {
        int elem = -1;
        friend bool operator==(Link a, Link b) { return a.elem == b.elem; }
        friend bool operator!=(Link a, Link b) { return a.elem != b.elem; }
    };

    // --------------------------------------------------------------- arenas
    // Evt_Output_Event_t (evt.h:162-169).
    struct OutputEvent {
        int next = -1;
        double event_time = 0.0;
        double posted_time = 0.0;
        bool removed = false;
        double removed_time = 0.0;
        EventValue value{};
    };
    // Evt_Inst_Event_t (evt.h:115-119).
    struct InstEvent {
        int next = -1;
        double event_time = 0.0;
        double posted_time = 0.0;
    };
    // Evt_Node_t (evt.h:199-207).
    struct NodeRec {
        int next = -1;
        bool op = false;
        double step = 0.0;
        std::vector<EventValue> output_value;  // only when num_outputs > 1
        EventValue node_value{};
        EventValue inverted_value{};           // only meaningful when invert
    };
    // Evt_State_t (evt.h:226-231).
    struct StateRec {
        int next = -1;
        int prev = -1;
        double step = 0.0;
        std::vector<unsigned char> block;
    };
    // Evt_State_Desc_t (evt.h:234-239).
    struct StateDesc {
        int tag = 0;
        int size = 0;
        int offset = 0;
    };
    // Evt_Msg_t (evt.h:256-262).
    struct MsgRec {
        int next = -1;
        bool op = false;
        double step = 0.0;
        std::string text;
        int port_index = 0;
    };

    // --------------------------------------------------------------- queues
    // Evt_Inst_Queue_t (evt.h:121-139).
    struct InstQueue {
        std::vector<int> head;
        std::vector<Link> current;
        std::vector<Link> last_step;
        std::vector<int> free;
        double last_time = 0.0;
        double next_time = 0.0;
        int num_modified = 0;
        std::vector<int> modified_index;
        std::vector<bool> modified;
        int num_pending = 0;
        std::vector<int> pending_index;
        std::vector<bool> pending;
        int num_to_call = 0;
        std::vector<int> to_call_index;
        std::vector<bool> to_call;
    };
    // Evt_Node_Queue_t (evt.h:144-151).
    struct NodeQueue {
        int num_to_eval = 0;
        std::vector<int> to_eval_index;
        std::vector<bool> to_eval;
        int num_changed = 0;
        std::vector<int> changed_index;
        std::vector<bool> changed;
    };
    // Evt_Output_Queue_t (evt.h:171-190). free_list[i] names the shared
    // free list of output i's node type (evtsetup.c:287-293).
    struct OutputQueue {
        std::vector<int> head;
        std::vector<Link> current;
        std::vector<Link> last_step;
        std::vector<int> free_list;  // udn index per output
        double last_time = 0.0;
        double next_time = 0.0;
        int num_modified = 0;
        std::vector<int> modified_index;
        std::vector<bool> modified;
        int num_pending = 0;
        std::vector<int> pending_index;
        std::vector<bool> pending;
        int num_changed = 0;
        std::vector<int> changed_index;
        std::vector<bool> changed;
    };

    // ----------------------------------------------------------------- data
    // Evt_Node_Data_t (evt.h:211-222). tail and last_step are cursors.
    struct NodeData {
        std::vector<int> head;
        std::vector<Link> tail;
        std::vector<Link> last_step;
        std::vector<int> free;
        int num_modified = 0;
        std::vector<int> modified_index;
        std::vector<bool> modified;
        std::vector<NodeRec> rhs;
        std::vector<NodeRec> rhsold;
        std::vector<double> total_load;
        std::deque<NodeRec> arena;
    };
    // Evt_State_Data_t (evt.h:242-252).
    struct StateData {
        std::vector<int> head;
        std::vector<Link> tail;
        std::vector<Link> last_step;
        std::vector<int> free;
        int num_modified = 0;
        std::vector<int> modified_index;
        std::vector<bool> modified;
        std::vector<int> total_size;
        std::vector<std::vector<StateDesc>> desc;
        std::deque<StateRec> arena;
    };
    // Evt_Msg_Data_t (evt.h:265-273).
    struct MsgData {
        std::vector<int> head;
        std::vector<Link> tail;
        std::vector<Link> last_step;
        std::vector<int> free;
        int num_modified = 0;
        std::vector<int> modified_index;
        std::vector<bool> modified;
        std::deque<MsgRec> arena;
    };
    // One job's results (Evt_Job_t, evt.h:325-335).
    struct Job {
        std::string name;
        std::unique_ptr<NodeData> node;
        std::unique_ptr<StateData> state;
        std::unique_ptr<MsgData> msg;
        std::unique_ptr<Statistics> statistics;
    };

    // One retained history entry of a node (node-value dump).
    struct HistoryEntry {
        double step = 0.0;
        bool op = false;
        EventValue value{};
        std::vector<EventValue> drivers;  // num_outputs > 1 only
    };

    // A message line the C code prints (printf to stdout or stderr).
    struct Diagnostic {
        bool to_stderr = false;
        std::string text;
    };

    explicit EventKernel(const NodeTypeRegistry& types);
    EventKernel(const EventKernel&) = delete;
    EventKernel& operator=(const EventKernel&) = delete;

    // ------------------------------------------------------ registration
    // EVTtermInsert (evttermi.c:118-162): called for each digital or
    // user-defined port in MIF_INP2A order (mif_inp2.c:940-951). Returns the
    // C error message, or an empty string.
    std::string register_terminal(MifInstance& inst, std::string_view node_name,
                                  std::string_view type_name, int conn_num, int port_num);

    // EVTinit (evtinit.c:82-121): counts hybrids, builds the tables, sizes
    // the queues and sets the limits. Call once after registration.
    int init();

    // EVTsetup (evtsetup.c:96-135): per-job reset of queues, node, state and
    // message data, the job list and the port pointers. Call before each
    // analysis job.
    int setup(std::string_view job_name);
    // EVTunsetup (evtsetup.c:138-158).
    int unsetup();

    // ----------------------------------------------------- driver hooks
    void op_mark_first_call();
    int iterate();
    void call_hybrids();
    double next_time() const;
    void dequeue(double time);
    void backup(double new_time);
    void accept(double time);
    void op_save(bool op, double step);

    // EVTload / EVTload_with_event (evtload.c:84-324).
    int load(MifInstance& inst, CallType type = CallType::EventDriven);

    // EVTqueue_output (evtqueue.c:82-157). `event` is an output-event arena
    // index. `delay`/`delay_source` only feed the trace sink.
    void queue_output(int output_index, int udn_index, int event, double posted_time,
                      double event_time, double delay = 0.0,
                      const char* delay_source = nullptr);
    // EVTqueue_inst (evtqueue.c:176-251).
    void queue_inst(int inst_index, double posted_time, double event_time);

    // ------------------------------------------------- state and access
    MifInfo& mif() { return mif_; }
    const MifInfo& mif() const { return mif_; }
    HostState& host() { return host_; }
    const HostState& host() const { return host_; }
    Limits& limits() { return limits_; }
    const Limits& limits() const { return limits_; }
    Options& options() { return options_; }
    const Options& options() const { return options_; }
    // ckt->evt->data.statistics: the current job's (zeros before setup).
    Statistics& statistics() { return *data_stats_; }
    const Statistics& statistics() const { return *data_stats_; }
    const Counts& counts() const { return counts_; }
    const NodeTypeRegistry& types() const { return types_; }
    const NodeType& node_type(int node_index) const;

    void set_trace_sink(EventTraceSink* sink) { trace_ = sink; }
    EventTraceSink* trace_sink() const { return trace_; }
    void set_analog_services(AnalogServices* services) { analog_ = services; }
    AnalogServices* analog_services() const { return analog_; }

    const NodeInfo& node_info(int i) const { return node_list_[static_cast<std::size_t>(i)]; }
    NodeInfo& node_info(int i) { return node_list_[static_cast<std::size_t>(i)]; }
    const PortInfo& port_info(int i) const { return port_list_[static_cast<std::size_t>(i)]; }
    const OutputInfo& output_info(int i) const { return output_list_[static_cast<std::size_t>(i)]; }
    MifInstance& instance(int i) const { return *inst_list_[static_cast<std::size_t>(i)]; }
    const std::vector<MifInstance*>& hybrids() const { return hybrids_; }
    // Index of a node by exact name, or -1.
    int find_node(std::string_view name) const;

    const InstQueue& inst_queue() const { return inst_queue_; }
    const NodeQueue& node_queue() const { return node_queue_; }
    const OutputQueue& output_queue() const { return output_queue_; }
    const NodeData& node_data() const { return *data_node_; }
    const StateData& state_data() const { return *data_state_; }
    const MsgData& msg_data() const { return *data_msg_; }
    const OutputEvent& output_event(int i) const { return output_events_[static_cast<std::size_t>(i)]; }
    const InstEvent& inst_event(int i) const { return inst_events_[static_cast<std::size_t>(i)]; }
    // Head of the shared free list of output events of node type udn.
    int output_free_list(int udn_index) const { return udn_free_list_[static_cast<std::size_t>(udn_index)]; }

    // Resolved value now in rhsold / rhs for a node.
    const EventValue& node_value(int node_index) const;
    const NodeRec& rhs(int node_index) const { return data_node_->rhs[static_cast<std::size_t>(node_index)]; }
    const NodeRec& rhsold(int node_index) const { return data_node_->rhsold[static_cast<std::size_t>(node_index)]; }

    // Node-value dump: the retained history of a node in the current job
    // (or job `job`), from head to the end of its list.
    std::vector<HistoryEntry> node_history(int node_index) const;
    std::vector<HistoryEntry> node_history(int job, int node_index) const;
    int num_jobs() const { return static_cast<int>(jobs_.size()); }
    const std::string& job_name(int job) const { return jobs_[static_cast<std::size_t>(job)].name; }

    const std::vector<Diagnostic>& diagnostics() const { return diagnostics_; }
    void add_diagnostic(bool to_stderr, std::string text) {
        diagnostics_.push_back({to_stderr, std::move(text)});
    }

    // The run's file context (event/run_files.hpp): Infile_Path and
    // NGSPICE_INPUT_DIR, set by the parser when it builds the run.
    const RunFiles& files() const { return files_; }
    void set_files(RunFiles files) { files_ = std::move(files); }

    // Whether d_process and d_cosim may start (event/external_code.hpp), set
    // by the parser from the caller's choice.
    bool external_code_allowed() const { return external_code_allowed_; }
    void set_external_code_allowed(bool allowed) { external_code_allowed_ = allowed; }

    // The MIF_CB_DESTROY callback of every instance without analog ports, so
    // that its next call is an INIT call: programs and libraries end here.
    // setup() calls it before a new job, the Simulator at the end of a run,
    // and the Elaboration when it is destroyed. (The analog adapter calls the
    // callback of a hybrid.)
    void release_instances();

    // ------------------------------------- services for the call context
    // EVTcreate_state is internal; these back cm_event_alloc/get_ptr.
    void event_alloc(MifInstance& here, int tag, int bytes);
    void* event_get_ptr(MifInstance& here, int tag, int timepoint);
    int event_queue(MifInstance& here, double time);
    void irreversible(MifInstance& here, unsigned place);
    bool schedule_output(unsigned conn_index, unsigned port_index, double delay,
                         const EventValue& value);
    bool probe_node(unsigned conn_index, unsigned port_index, EventValue& value);

private:
    // evtinit.c
    void count_hybrids();
    void init_info();
    void init_queue();
    void init_limits();
    // evtsetup.c
    void setup_queues();
    void purge_free_outputs();
    void setup_data();
    void setup_jobs(std::string_view job_name);
    void setup_load_ptrs();
    // evtdeque.c
    void dequeue_output(double time);
    void dequeue_inst(double time);
    void deque_process_output(int output_index, const EventValue& value);
    // evtload.c
    void create_state(int inst_index);
    void add_msg(int port_index, const std::string& msg_text);
    int get_output_event(const MifPortData& port);
    void load_process_output(MifPortData& port);
    // evtnode_copy.c
    void node_copy(int node_index, const NodeRec& from, NodeRec& here);
    void node_copy_alloc(int node_index, const NodeRec& from, int& to);
    // evtbackup.c
    void backup_node_data(double new_time);
    void backup_state_data(double new_time);
    void backup_msg_data(double new_time);
    void backup_inst_queue(double new_time);
    void backup_output_queue(double new_time);

    // Cursor dereference: the int a Link names.
    int& inst_link(int index, Link l) {
        return l.elem < 0 ? inst_queue_.head[static_cast<std::size_t>(index)]
                          : inst_events_[static_cast<std::size_t>(l.elem)].next;
    }
    int& output_link(int index, Link l) {
        return l.elem < 0 ? output_queue_.head[static_cast<std::size_t>(index)]
                          : output_events_[static_cast<std::size_t>(l.elem)].next;
    }
    int& node_link(int index, Link l) {
        return l.elem < 0 ? data_node_->head[static_cast<std::size_t>(index)]
                          : data_node_->arena[static_cast<std::size_t>(l.elem)].next;
    }
    int& state_link(int index, Link l) {
        return l.elem < 0 ? data_state_->head[static_cast<std::size_t>(index)]
                          : data_state_->arena[static_cast<std::size_t>(l.elem)].next;
    }
    int& msg_link(int index, Link l) {
        return l.elem < 0 ? data_msg_->head[static_cast<std::size_t>(index)]
                          : data_msg_->arena[static_cast<std::size_t>(l.elem)].next;
    }

    const NodeTypeRegistry& types_;
    EventTraceSink* trace_ = nullptr;
    AnalogServices* analog_ = nullptr;

    MifInfo mif_;
    HostState host_;
    Counts counts_;
    Limits limits_;
    Options options_;

    // Info lists in registration order (the C linked lists and tables).
    std::vector<MifInstance*> inst_list_;
    std::vector<NodeInfo> node_list_;
    std::vector<PortInfo> port_list_;
    std::vector<OutputInfo> output_list_;
    std::vector<MifInstance*> hybrids_;
    bool initialized_ = false;

    InstQueue inst_queue_;
    NodeQueue node_queue_;
    OutputQueue output_queue_;

    std::deque<InstEvent> inst_events_;
    std::deque<OutputEvent> output_events_;
    // g_evt_udn_info[i]->free_list, one per node type, per run.
    std::vector<int> udn_free_list_;

    std::vector<Job> jobs_;
    NodeData* data_node_ = nullptr;
    StateData* data_state_ = nullptr;
    MsgData* data_msg_ = nullptr;
    Statistics pre_setup_stats_;
    Statistics* data_stats_ = &pre_setup_stats_;
    bool output_free_lists_set_ = false;

    std::vector<Diagnostic> diagnostics_;
    RunFiles files_;
    bool external_code_allowed_ = false;
};

// cm_cexit(code) (xspice/cm/cmutil.c:528-531) is controlled_exit(code)
// (frontend/error.c:28-44): ngspice 47 prints
// "\nERROR: fatal error in ngspice, exit(<code>)\n" to stderr when code is
// nonzero and ends the process. neospice ends the run instead: the model call
// throws RunTerminated, which leaves the analysis drivers and is converted
// by the Simulator API into RunTerminatedError (api/neospice.hpp).
//
// It is deliberately not a std::exception: the drivers turn a
// std::runtime_error from a Newton solve into a failed solve
// (core/convergence.cpp, event/event_op.cpp) and must not swallow an exit.
struct RunTerminated {
    int code = 0;
    // Every message the run's event code printed before the exit, in order
    // (EventKernel::diagnostics), the model's own last messages included.
    std::vector<EventKernel::Diagnostic> messages;
};

}  // namespace neospice::event
