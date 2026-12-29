// Code-model interface: the MIF instance data (include/ngspice/mifdefs.h,
// mifcmdat.h) and the call context that reproduces the cm_... support
// library and the cfunc.mod macros (xspice/cmpp/mod_yacc.y:425-604) for
// event-driven and hybrid code models.
//
// One CallContext is built per code-model call: by EventKernel::load for
// EVENT (and internal STEP_PENDING) calls, and by the analog adapter (task
// 2.6, MIFload) for ANALOG calls. A translated model is a stateless
// EventModel whose call() body follows its cfunc.mod statement by statement.
//
// cfunc.mod macro / cm function       -> CallContext member
// ----------------------------------------------------------------------
// ARGS                                 -> void call(CallContext& ctx) const
// INIT                                 -> ctx.init()
// ANALYSIS (== DC / AC / TRANSIENT)    -> ctx.analysis() (Analysis::Dc/Ac/Tran)
// CALL_TYPE (== ANALOG / EVENT)        -> ctx.call_type() (CallType::Analog/EventDriven)
// NEW_TIMEPOINT                        -> ctx.new_timepoint()
// TIME, T(n), TSTEP, TSTOP             -> ctx.time(), ctx.t(n), ctx.tstep(), ctx.tstop()
// RAD_FREQ, TEMPERATURE                -> ctx.rad_freq(), ctx.temperature()
// PARAM(p) / PARAM(p[i])               -> ctx.param_real(P, i), param_int, param_bool,
//                                          param_string, param_complex
// PARAM_SIZE(p), PARAM_NULL(p)         -> ctx.param_size(P), ctx.param_null(P)
// PORT_SIZE(c), PORT_NULL(c)           -> ctx.port_size(C), ctx.port_null(C)
// INPUT(c[i]) (analog)                 -> ctx.input(C, i)
// INPUT(c[i]) (digital, pointer)       -> ctx.input_value(C, i) / ctx.input_digital(C, i)
// INPUT_STATE(c[i]), INPUT_STRENGTH    -> ctx.input_state(C, i), ctx.input_strength(C, i)
// INPUT_TYPE(c[i]), OUTPUT_TYPE(c[i])  -> ctx.port_type_str(C, i)
// OUTPUT(c[i]) (analog, lvalue)        -> ctx.output(C, i)
// OUTPUT(c[i]) (digital, pointer)      -> ctx.output_value(C, i) / ctx.output_digital(C, i)
// OUTPUT_STATE(c[i]), OUTPUT_STRENGTH  -> ctx.output_state(C, i), ctx.output_strength(C, i)
// OUTPUT_DELAY(c[i])                   -> ctx.output_delay(C, i)
// OUTPUT_CHANGED(c[i]), CHANGED        -> ctx.output_changed(C, i)
// LOAD(c[i]), TOTAL_LOAD(c[i])         -> ctx.load(C, i), ctx.total_load(C, i)
// MESSAGE(c[i])                        -> ctx.message(C, i) = "text"
// PARTIAL(o[i], c[j])                  -> ctx.partial(O, i, C, j)
// AC_GAIN(o[i], c[j])                  -> ctx.ac_gain(O, i, C, j)
// STATIC_VAR(s) / STATIC_VAR(s[i])     -> ctx.static_var(S, i) (MifValue&)
// STATIC_VAR_SIZE(s), STATIC_VAR_INST  -> ctx.static_var_inst(S).size, ctx.static_var_inst(S)
// CALLBACK                             -> ctx.callback()
// cm_event_alloc(tag, bytes)           -> ctx.event_alloc(tag, bytes)
// cm_event_get_ptr(tag, timepoint)     -> ctx.event_get_ptr(tag, timepoint)
// cm_event_queue(time)                 -> ctx.event_queue(time)
// cm_schedule_output(c, p, delay, v)   -> ctx.schedule_output(c, p, delay, v)
// cm_probe_node(c, p, v)               -> ctx.probe_node(c, p, v)
// cm_is_inertial(param)                -> ctx.is_inertial(InertialParam)
// cm_analog_set_temp_bkpt(t)           -> ctx.analog_set_temp_bkpt(t)
// cm_analog_set_perm_bkpt(t)           -> ctx.analog_set_perm_bkpt(t)
// cm_message_send(msg), cm_message_printf -> ctx.message_send(msg)
// cm_message_get_errmsg()              -> ctx.errmsg()
// cm_get_path()                        -> ctx.get_path() (RunFiles::infile_path)
// fopen_with_path(path, mode)          -> ctx.fopen_with_path(path, mode)
// cm_cexit(code)                       -> ctx.cm_cexit(code) (throws RunTerminated)
// (the run's file context)             -> ctx.files() (event/run_files.hpp)
// cm_analog_alloc(tag, bytes)          -> ctx.analog_alloc(tag, bytes)
// cm_analog_get_ptr(tag, timepoint)    -> ctx.analog_get_ptr(tag, timepoint)
// cm_analog_not_converged()            -> ctx.analog_not_converged()
// cm_analog_auto_partial()             -> ctx.analog_auto_partial()
// cm_analog_integrate(x, y, partial)   -> ctx.analog_integrate(x, y, partial)
// cm_analog_converge(state)            -> ctx.analog_converge(state)
// cm_analog_ramp_factor()              -> ctx.analog_ramp_factor()
// cm_smooth_corner, cm_smooth_discontinuity, cm_smooth_pwl, cm_climit_fcn,
// cm_complex_set/add/subtract/multiply/divide
//                                      -> static CallContext::smooth_corner(...) and so on,
//                                         with std::complex<double> for Mif_Complex_t;
//                                         climit_fcn and complex_divide are members, for
//                                         their messages
// NOISE_FREQ, NOISE_DENSITY(i)         -> ctx.noise_freq(), ctx.noise_density(i)
// mif_private->noise->registering      -> ctx.noise_registering()
// cm_noise_add_source(name, c, p, type) -> ctx.noise_add_source(name, C, i, type)
// cm_netlist_get_c(), cm_netlist_get_l() -> ctx.netlist_get_c(), ctx.netlist_get_l()
// cm_irreversible(place)               -> ctx.irreversible(place)
// The analog state functions act on MifInstance::analog_state, which the
// analog adapter (event/mif_analog_load.hpp) binds.
//
// Indices C, P, S are the 0-based connection, parameter and static-variable
// positions of the model's ifspec.ifs tables (event/models/ifspec_tables.hpp),
// which are the indices cmpp substitutes (mod_yacc.y:446-601).
#pragma once

#include "event/run_files.hpp"
#include "event/types.hpp"

#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace neospice::event {

class EventKernel;
struct MifInstance;

// Mif_Analysis_t (miftypes.h:87-92).
enum class Analysis : int { Dc = 0, Ac = 1, Tran = 2, Noise = 3 };

// Mif_Call_Type_t (miftypes.h:75-79).
enum class CallType : int { Analog = 0, EventDriven = 1, StepPending = 2 };

// Mif_Port_Type_t (miftypes.h:100-112).
enum class MifPortType : int {
    Voltage, DiffVoltage, Current, DiffCurrent, VsourceCurrent,
    Conductance, DiffConductance, Resistance, DiffResistance,
    Digital, UserDefined
};

inline bool is_event_port_type(MifPortType t) {
    return t == MifPortType::Digital || t == MifPortType::UserDefined;
}

// Mif_Value_t (miftypes.h): one parameter, static-variable or port value.
// `svalue` owns its text; `pvalue` is a model-managed pointer.
struct MifValue {
    bool bvalue = false;
    int ivalue = 0;
    double rvalue = 0.0;
    std::complex<double> cvalue{};
    std::string svalue;
    void* pvalue = nullptr;
};

// Mif_Evt_Data_t (mifcmdat.h:206-211).
struct MifEvtData {
    int node_index = 0;
    int output_subindex = 0;
    int port_index = 0;
    int output_index = 0;
};

// Mif_Port_Data_t (mifcmdat.h:217-241). The C union `input`/`output` is kept
// as separate analog (rvalue) and event (pvalue) members.
struct MifPortData {
    MifPortType type = MifPortType::Voltage;
    std::string type_str;
    std::string pos_node_str;
    std::string neg_node_str;
    std::string vsource_str;
    bool is_null = false;
    // input.rvalue / output.rvalue (analog ports).
    double input_rvalue = 0.0;
    double output_rvalue = 0.0;
    // input.pvalue / output.pvalue (event ports): pointers into kernel
    // storage, set by EVTsetup_load_ptrs and EVTload.
    const EventValue* input_pvalue = nullptr;
    EventValue* output_pvalue = nullptr;
    // next_event: index into the kernel's output-event arena, -1 for NULL.
    int next_event = -1;
    // partial[j][k]: partial wrt port k of input connection j; ac_gain alike.
    // Allocated by the analog adapter (mifsetup.c), empty otherwise.
    std::vector<std::vector<double>> partial;
    std::vector<std::vector<std::complex<double>>> ac_gain;
    int old_input = 0;
    bool invert = false;
    bool changed = false;
    double load = 0.0;
    double total_load = 0.0;
    double delay = 0.0;
    // msg: NULL when has_msg is false.
    bool has_msg = false;
    std::string msg;
    MifEvtData evt_data;
    double nominal_output = 0.0;
};

// Mif_Conn_Data_t (mifcmdat.h:305-313).
struct MifConnData {
    std::string name;
    std::string description;
    bool is_null = true;
    bool is_input = false;
    bool is_output = false;
    int size = 0;
    std::vector<MifPortData> port;
};

// Mif_Param_Data_t (mifcmdat.h:320-325).
struct MifParamData {
    bool is_null = true;
    int size = 0;
    std::vector<MifValue> element;
};

// Mif_Inst_Var_Data_t (mifcmdat.h:332-335). `storage` lets a model own
// memory that a pointer static variable refers to (the C models malloc it
// and free it in their MIF_CB_DESTROY callback).
struct MifInstVarData {
    int size = 0;
    std::vector<MifValue> element;
    std::shared_ptr<void> storage;
};

class CallContext;
struct MifInstance;

// One block of analog state that a model allocates with cm_analog_alloc.
// ngspice 47 grows CKTstates when the INIT call allocates
// (xspice/cm/cm.c:107-141); neospice sizes the state vectors before the
// run, so a hybrid model declares its blocks in advance and the INIT call's
// cm_analog_alloc must match one of them. `non_numeric_doubles` lists the
// doubles of the block (0-based) whose bytes hold non-numeric data, such as
// a Digital_t: they are excluded from node damping.
struct AnalogStateBlock {
    int tag = 0;
    int bytes = 0;
    std::vector<int> non_numeric_doubles;
};

// A translated code model: the cm_<name>() function of its cfunc.mod.
// Implementations are stateless; all per-instance data lives in the
// MifInstance (static variables) and in the kernel (event state).
class EventModel {
public:
    virtual ~EventModel() = default;
    virtual void call(CallContext& ctx) const = 0;
    // The cm_analog_alloc blocks the model's INIT call makes for `inst`, in
    // allocation order. Empty for models without analog state.
    virtual std::vector<AnalogStateBlock> analog_state_layout(const MifInstance& /*inst*/) const {
        return {};
    }
    // Whether the model's EVENT branch reads its analog state (the
    // cm_analog_alloc blocks) for `inst`. neospice rotates the state vectors
    // when a time point is accepted, ngspice 47 after the event phase
    // (dctran.c:661-665); the two orders agree only for EVENT calls that read
    // no analog state, so the event transient refuses a hybrid for which this
    // is true.
    //
    // A model that allocates analog state overrides this with its
    // compile-time `kEventReadsAnalogState`. The default holds for every
    // model that allocates none (analog_state_layout empty): it has no analog
    // state to read. A model with analog state that does not declare the
    // flag counts as reading it, so a new model cannot silently break the
    // rotation order.
    virtual bool event_reads_analog_state(const MifInstance& inst) const {
        return !analog_state_layout(inst).empty();
    }
};

// The analog state of one hybrid instance in the circuit state vectors
// (cm_analog_alloc, cm_analog_get_ptr, cm_analog_not_converged). The analog
// adapter binds it to the instance; models reach it in every call type,
// because an INIT call that allocates analog state may be an EVENT call.
class MifAnalogState {
public:
    virtual ~MifAnalogState() = default;
    // cm_analog_alloc (cm.c:89-141). Returns the C error message or nullptr.
    virtual const char* alloc(int tag, int bytes) = 0;
    // cm_analog_get_ptr (cm.c:155-193). On error returns nullptr and sets
    // `errmsg` to the C message.
    virtual void* get_ptr(int tag, int timepoint, const char*& errmsg) = 0;
    // cm_analog_not_converged (cm.c:649-652): CKTnoncon++.
    virtual void not_converged() = 0;
    // cm_analog_integrate (cm.c:213-320) and cm_analog_converge (cm.c:333-
    // 397) after their analysis-type test. Return the C error message or
    // nullptr. `new_allowed` is g_mif_info.circuit.anal_init.
    virtual const char* integrate(double integrand, double* integral, double* partial,
                                  bool new_allowed) = 0;
    virtual const char* converge(double* state) = 0;
    // cm_netlist_get_c and cm_netlist_get_l (cmmeters.c): the capacitance or
    // inductance at the positive node of the instance's first port.
    virtual double netlist_c() const { return 0.0; }
    virtual double netlist_l() const { return 0.0; }
};

// MIFinstance (mifdefs.h) as far as the event kernel and the models use it.
// Owned by the run (the elaborated circuit); the kernel refers to it.
struct MifInstance {
    std::string name;                 // MIFname
    const EventModel* model = nullptr;
    std::vector<MifConnData> conn;    // conn[i], num_conn = conn.size()
    std::vector<MifParamData> param;  // model parameters (shared values)
    std::vector<MifInstVarData> inst_var;
    bool initialized = false;
    bool analog = false;              // has an analog connection (mif_inp2.c:333-341)
    bool event_driven = false;        // has an event connection
    unsigned irreversible = 0;        // the place cm_irreversible gave, 0: none
    int inst_index = 0;               // MIFinit_inst sets 0 (mif_inp2.c:686)
    // Mif_Callback_t: called with kMifCbDestroy when the analog adapter ends
    // (MIFdelete) and before a new job (MIFunsetup); for an instance without
    // analog ports, by EventKernel::release_instances. A model that keeps its
    // memory in MifInstVarData::storage or `svalue` needs none.
    void (*callback)(MifInstance&, int reason) = nullptr;
    // Analog state of a hybrid (here->state, cm.c:107-141), bound by the
    // analog adapter. Null for instances without one.
    MifAnalogState* analog_state = nullptr;

    int num_conn() const { return static_cast<int>(conn.size()); }
};

// Mif_Circ_Data_t (mifcmdat.h:286-297): the circuit data passed to a call.
// EVTload leaves frequency, tstep, tstop and t[2..7] unset (stack garbage
// in C, evtload.c:110-156); they are zero here.
struct MifCircuitData {
    bool init = false;
    Analysis anal_type = Analysis::Dc;
    bool anal_init = false;
    CallType call_type = CallType::Analog;
    double time = 0.0;
    double frequency = 0.0;
    double temperature = 0.0;
    double t[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    double tstep = 0.0;
    double tstop = 0.0;
    // Not in Mif_Circ_Data_t: the value cm_analog_ramp_factor returns in
    // this load (cm.c:577-607), 1 without `.options ramptime`.
    double ramp_factor = 1.0;
};

// Mif_Noise_Src_Type_t (miftypes.h:239-244): what a noise source of a model
// drives at its port.
enum class MifNoiseSource : int {
    Current,     // a current between the port nodes
    Voltage,     // a voltage in the port's branch equation
    CurrentPos,  // a current from the positive node to ground
    CurrentNeg   // a current from the negative node to ground
};

// Mif_Noise_Data_t (mifcmdat.h:399-410): what MIFnoise (event/mif_noise.cpp)
// passes to a model call with Analysis::Noise.
struct MifNoiseData {
    struct Source {
        std::string name;
        int conn = -1;  // -1 for a connection or port that does not exist
        int port = 0;
        MifNoiseSource type = MifNoiseSource::Current;
    };
    bool registering = false;     // N_OPEN: the call lists the sources
    std::vector<Source> sources;  // filled while registering
    std::vector<double> density;  // N_CALC: NOISE_DENSITY(i)
    double freq = 0.0;            // hertz
    int next_index = 0;
};

// enum param_vals of include/ngspice/inertial.h:12.
enum class InertialParam : int { Off = 0, On = 1, NotSet = 2 };

// cmconstants / miftypes Mif_Status_t values returned by cm functions.
constexpr int kMifOk = 0;
constexpr int kMifError = 1;
// MIF_CB_DESTROY (miftypes.h).
constexpr int kMifCbDestroy = 1;

class CallContext {
public:
    // `noise` is given in the calls of MIFnoise only.
    CallContext(EventKernel& kernel, MifInstance& inst, const MifCircuitData& circuit,
                MifNoiseData* noise = nullptr)
        : kernel_(kernel), inst_(inst), circuit_(circuit), noise_(noise) {}

    EventKernel& kernel() { return kernel_; }
    MifInstance& instance() { return inst_; }
    MifCircuitData& circuit() { return circuit_; }

    // ---- circuit data (mod_yacc.y:425-450) ----
    bool init() const { return circuit_.init; }
    Analysis analysis() const { return circuit_.anal_type; }
    bool new_timepoint() const { return circuit_.anal_init; }
    CallType call_type() const { return circuit_.call_type; }
    double time() const { return circuit_.time; }
    double t(int n) const { return circuit_.t[n]; }
    double tstep() const { return circuit_.tstep; }
    double tstop() const { return circuit_.tstop; }
    double rad_freq() const { return circuit_.frequency; }
    double temperature() const { return circuit_.temperature; }

    // ---- parameters (mod_yacc.y:451-462) ----
    const MifParamData& param(int p) const { return inst_.param[static_cast<std::size_t>(p)]; }
    double param_real(int p, int i = 0) const { return param(p).element[static_cast<std::size_t>(i)].rvalue; }
    int param_int(int p, int i = 0) const { return param(p).element[static_cast<std::size_t>(i)].ivalue; }
    bool param_bool(int p, int i = 0) const { return param(p).element[static_cast<std::size_t>(i)].bvalue; }
    const std::string& param_string(int p, int i = 0) const { return param(p).element[static_cast<std::size_t>(i)].svalue; }
    std::complex<double> param_complex(int p, int i = 0) const { return param(p).element[static_cast<std::size_t>(i)].cvalue; }
    int param_size(int p) const { return param(p).size; }
    bool param_null(int p) const { return param(p).is_null; }

    // ---- connections and ports (mod_yacc.y:463-597) ----
    MifConnData& conn(int c) { return inst_.conn[static_cast<std::size_t>(c)]; }
    MifPortData& port(int c, int i) { return conn(c).port[static_cast<std::size_t>(i)]; }
    int port_size(int c) { return conn(c).size; }
    bool port_null(int c) { return conn(c).is_null; }
    const std::string& port_type_str(int c, int i) { return port(c, i).type_str; }

    double input(int c, int i = 0) { return port(c, i).input_rvalue; }
    const EventValue* input_value(int c, int i = 0) { return port(c, i).input_pvalue; }
    const Digital& input_digital(int c, int i = 0) { return port(c, i).input_pvalue->digital; }
    DigitalState input_state(int c, int i = 0) { return input_digital(c, i).state; }
    DigitalStrength input_strength(int c, int i = 0) { return input_digital(c, i).strength; }

    // Real and int user-defined-node ports (xtraevt real/int node types): the
    // C models read `*(double*)INPUT(c)` / `*(int*)INPUT(c)` and write through
    // `OUTPUT(c)` (icm/xtraevt/real_gain/cfunc.mod:14-15).
    const double& input_real(int c, int i = 0) { return port(c, i).input_pvalue->real; }
    const int& input_int(int c, int i = 0) { return port(c, i).input_pvalue->integer; }
    double& output_real(int c, int i = 0) { return port(c, i).output_pvalue->real; }
    int& output_int(int c, int i = 0) { return port(c, i).output_pvalue->integer; }

    double& output(int c, int i = 0) { return port(c, i).output_rvalue; }
    EventValue* output_value(int c, int i = 0) { return port(c, i).output_pvalue; }
    Digital& output_digital(int c, int i = 0) { return port(c, i).output_pvalue->digital; }
    DigitalState& output_state(int c, int i = 0) { return output_digital(c, i).state; }
    DigitalStrength& output_strength(int c, int i = 0) { return output_digital(c, i).strength; }
    double& output_delay(int c, int i = 0) { return port(c, i).delay; }
    bool& output_changed(int c, int i = 0) { return port(c, i).changed; }
    double& load(int c, int i = 0) { return port(c, i).load; }
    double& total_load(int c, int i = 0) { return port(c, i).total_load; }
    // MESSAGE(c[i]) = "text"
    void message(int c, int i, std::string text) {
        MifPortData& p = port(c, i);
        p.has_msg = true;
        p.msg = std::move(text);
    }
    double& partial(int out_c, int out_i, int in_c, int in_i) {
        return port(out_c, out_i).partial[static_cast<std::size_t>(in_c)][static_cast<std::size_t>(in_i)];
    }
    std::complex<double>& ac_gain(int out_c, int out_i, int in_c, int in_i) {
        return port(out_c, out_i).ac_gain[static_cast<std::size_t>(in_c)][static_cast<std::size_t>(in_i)];
    }

    // ---- static variables (mod_yacc.y:487-506) ----
    MifInstVarData& static_var_inst(int s) { return inst_.inst_var[static_cast<std::size_t>(s)]; }
    MifValue& static_var(int s, int i = 0) { return static_var_inst(s).element[static_cast<std::size_t>(i)]; }
    void (*&callback())(MifInstance&, int) { return inst_.callback; }

    // ---- event support library (cmevt.c, evtload.c:497-536, cm.c) ----
    // cm_event_alloc (cmevt.c:63-139)
    void event_alloc(int tag, int bytes);
    // cm_event_get_ptr (cmevt.c:157-218); nullptr on error.
    void* event_get_ptr(int tag, int timepoint);
    // cm_event_queue (cmevt.c:231-258); returns kMifOk or kMifError.
    int event_queue(double time);
    // cm_schedule_output (evtload.c:497-536)
    bool schedule_output(unsigned conn_index, unsigned port_index, double delay,
                         const EventValue& value);
    bool schedule_output(unsigned conn_index, unsigned port_index, double delay,
                         const Digital& value) {
        EventValue v;
        v.digital = value;
        return schedule_output(conn_index, port_index, delay, v);
    }
    // cm_probe_node (cm.c:887-927): resolves the node with `value` in place
    // of this port's driver value; the result is written back to `value`.
    bool probe_node(unsigned conn_index, unsigned port_index, EventValue& value);
    // cm_is_inertial (icm/dlmain.c:597-614)
    bool is_inertial(InertialParam param) const;
    // cm_analog_set_temp_bkpt (cm.c:419-447). With analog services attached
    // (the transient driver) it writes the temp_bkpt trace record of the
    // ngspice 47 trace patch.
    int analog_set_temp_bkpt(double time);
    // cm_analog_set_perm_bkpt (cm.c:468-483). With analog services attached
    // it writes the perm_bkpt trace record before the request.
    int analog_set_perm_bkpt(double time);
    // cm_irreversible (cm.c:749-829): the instance gets a STEP_PENDING call
    // at each accepted time step (EventKernel::call_hybrids).
    void irreversible(unsigned place);
    // cm_analog_alloc (cm.c:89-141) on the instance's MifAnalogState.
    void analog_alloc(int tag, int bytes);
    // cm_analog_get_ptr (cm.c:155-193); nullptr on error.
    void* analog_get_ptr(int tag, int timepoint);
    // cm_analog_not_converged (cm.c:649-652)
    void analog_not_converged();
    // cm_analog_auto_partial (cm.c:696-699)
    void analog_auto_partial();
    // cm_analog_integrate (cm.c:213-320): returns kMifOk or kMifError.
    // `integral` must point into a block of analog_alloc at time point 0.
    int analog_integrate(double integrand, double* integral, double* partial);
    // cm_analog_converge (cm.c:333-397): returns kMifOk or kMifError.
    int analog_converge(double* state);
    // cm_analog_ramp_factor (cm.c:577-607)
    double analog_ramp_factor() const { return circuit_.ramp_factor; }
    // cm_noise_add_source (cm.c:944-1010): the index of the source, -1
    // outside a noise call.
    int noise_add_source(const char* name, int conn, int port, MifNoiseSource type);
    bool noise_registering() const { return noise_->registering; }
    double noise_freq() const { return noise_->freq; }
    double& noise_density(int i) { return noise_->density[static_cast<std::size_t>(i)]; }
    // cm_netlist_get_c, cm_netlist_get_l (cmmeters.c)
    double netlist_get_c() const { return inst_.analog_state ? inst_.analog_state->netlist_c() : 0.0; }
    double netlist_get_l() const { return inst_.analog_state ? inst_.analog_state->netlist_l() : 0.0; }
    // cm_smooth_corner (cmutil.c)
    static void smooth_corner(double x_input, double x_center, double y_center, double domain,
                              double lower_slope, double upper_slope, double* y_output,
                              double* dy_dx);
    // cm_smooth_pwl (cmutil.c); NaN when no segment holds x_input.
    static double smooth_pwl(double x_input, const double* x, const double* y, int size,
                             double input_domain, double* dout_din);
    // cm_climit_fcn (cmutil.c); `percent` is the fraction flag.
    void climit_fcn(double in, double in_offset, double cntl_upper, double cntl_lower,
                    double lower_delta, double upper_delta, double limit_range, double gain,
                    bool percent, double* out_final, double* pout_pin_final,
                    double* pout_pcntl_lower_final, double* pout_pcntl_upper_final);
    // cm_complex_set/add/subtract/multiply/divide (cmutil.c), written out so
    // that the operations and their order are those of the C code.
    static std::complex<double> complex_set(double real, double imag) { return {real, imag}; }
    static std::complex<double> complex_add(std::complex<double> x, std::complex<double> y) {
        return {x.real() + y.real(), x.imag() + y.imag()};
    }
    static std::complex<double> complex_subtract(std::complex<double> x, std::complex<double> y) {
        return {x.real() - y.real(), x.imag() - y.imag()};
    }
    static std::complex<double> complex_multiply(std::complex<double> x, std::complex<double> y) {
        return {(x.real() * y.real()) - (x.imag() * y.imag()),
                (x.real() * y.imag()) + (x.imag() * y.real())};
    }
    std::complex<double> complex_divide(std::complex<double> x, std::complex<double> y);
    // cm_smooth_discontinuity (cmutil.c:134-177)
    static void smooth_discontinuity(double x_input, double x_lower, double y_lower,
                                     double x_upper, double y_upper, double* y_output,
                                     double* dy_dx);
    // cm_message_send (cm.c:665-678)
    int message_send(const std::string& msg);
    // cm_message_get_errmsg (cm.c:395-398)
    const char* errmsg() const;

    // ---- run file context and exit (bodies in event/cm_file.cpp) ----
    // The run's file context: EventKernel::files().
    const RunFiles& files() const;
    // cm_get_path (cm.c:710-713): Infile_Path, nullptr when the run has none.
    const char* get_path() const;
    // fopen_with_path (icm/dlmain.c:487-552) over files(); the caller closes
    // the handle.
    FILE* fopen_with_path(const char* path, const char* mode) const;
    // cm_cexit (cmutil.c:528-531), which is controlled_exit(code)
    // (frontend/error.c:28-44): ends the run by throwing RunTerminated with
    // `code` and the messages the run printed so far (event/kernel.hpp).
    [[noreturn]] void cm_cexit(int code);

private:
    EventKernel& kernel_;
    MifInstance& inst_;
    MifCircuitData circuit_;
    MifNoiseData* noise_ = nullptr;
};

}  // namespace neospice::event
