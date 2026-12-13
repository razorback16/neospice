// The XSPICE blocks of ngspice 47's DCtran (spicelib/analysis/dctran.c) as
// one class with one method per block, and the analog side of the code
// models' breakpoint requests (CKTsetBreak on the run's breakpoint table).
//
// TranEventHooks owns no time loop. The event transient driver calls each
// method at its dctran.c site; the kernel replay of the transient goldens
// drives the same methods from the golden's records. The driver keeps
// CKTtime, CKTdelta, CKTsaveDelta, CKTorder and CKTmode in its own locals and
// passes them in; every method publishes the host state it is given into
// EventKernel::host() before its first kernel call, because the models read
// CKTtime - CKTdelta and CKTbreaks[0..1] at the moment of the call
// (xspice/cm/cm.c:427-438) and T(0), T(1) come from CKTtime, CKTdelta and
// CKTdeltaOld[0] (xspice/evt/evtload.c:132-155).
//
// Trace records go to the kernel's EventTraceSink when one is set: the
// tran_event record of each event-phase pass (step_event, kind "tran"), and
// the set_break and clr_break records of every table change made through
// set_break() and clr_break(). The kernel writes hybrids, backup and accept
// itself; CallContext writes temp_bkpt and perm_bkpt while services are
// attached (event/model.cpp).
#pragma once

#include "event/kernel.hpp"

#include <vector>

namespace neospice {

class BreakpointTable;

// The CKTcircuit fields of a transient run that do not change during it.
struct TranHostConfig {
    double min_break = 0.0;   // CKTminBreak (dctran.c:161-164)
    double init_time = 0.0;   // CKTinitTime, TSTART
    double step = 0.0;        // CKTstep, TSTEP
    double final_time = 0.0;  // CKTfinalTime, TSTOP
    double temp = 300.15;     // CKTtemp, kelvin
    double ramptime = 0.0;    // ckt->enh->ramp.ramptime (.options ramptime)
};

// CKTsetBreak and CKTclrBreak for the code models and the driver, on the
// run's BreakpointTable, with the set_break / clr_break trace records of the
// ngspice 47 trace patch. Every change republishes CKTbreaks[0..1] into the
// kernel's host state.
class TranBreakServices final : public event::AnalogServices {
public:
    TranBreakServices(event::EventKernel& kernel, BreakpointTable& breaks, double min_break);

    // CKTsetBreak (cktsetbk.c:20-102) at CKTtime = host().time. Returns OK,
    // or E_INTERN for a time in the past, after writing ngspice's
    // "breakpoint in the past - HELP!" panic message to the kernel's
    // diagnostics (cktsetbk.c:39-42).
    int set_break(double time) override;
    // CKTclrBreak (cktclrbk.c:18-38).
    void clr_break();
    // CKTbreaks[0..1] into host(); has_breaks is true from here on.
    void sync();

private:
    event::EventKernel& kernel_;
    BreakpointTable& breaks_;
    double min_break_;
};

// The event solution before a time step: dctran.c:607-645 and optran.c:603-636
// are the same code on different tables. With event instances, the time-0
// EVTiter under noopalter, then the loop of dequeue and EVTiter while the
// next event time is at or before time + delta, cutting delta at the
// earliest temporary or permanent breakpoint the pass produced. `breaks` is
// the breakpoint table the cut reads (CKTbreaks for DCtran, opbreaks for
// OPtran), read live because models may change it during a pass.
// host().delta is republished after each pass, and a step_event record of
// kind `kind` ("tran" or "optran") written. host().time and host().mode
// are the caller's.
void event_solution(event::EventKernel& kernel, const char* kind, double time, double min_break,
                    const std::vector<double>& breaks, double& delta, double& save_delta);

class TranEventHooks {
public:
    // Attaches the breakpoint services to `kernel` (until destruction) and
    // publishes the fixed host fields.
    TranEventHooks(event::EventKernel& kernel, BreakpointTable& breaks,
                   const TranHostConfig& config);
    ~TranEventHooks();
    TranEventHooks(const TranEventHooks&) = delete;
    TranEventHooks& operator=(const TranEventHooks&) = delete;

    TranBreakServices& services() { return services_; }

    // Breakpoint table changes the driver makes (the UIC breakpoint at
    // resume, device breakpoints in CKTaccept, the clear at nextTime and the
    // throw-out loop): CKTsetBreak / CKTclrBreak with their trace records.
    int set_break(double time) { return services_.set_break(time); }
    void clr_break() { services_.clr_break(); }
    // Republish CKTbreaks[0..1] after a change made to the table directly.
    void sync_breaks() { services_.sync(); }

    // dctran.c:171-176 and 193-194, then 217-221: the analysis type DC with
    // anal_init for the operating point, CKTtime = CKTdelta = 0, and the
    // ramptime breakpoint through CKTsetBreak.
    void begin_op();
    // dctran.c:270-281: anal_init, the analysis type TRAN and both
    // temporary breakpoint variables at 1e30. Republishes the fixed fields.
    void end_op();
    // dctran.c:483-485: order 1 on the first time point after a temporary
    // breakpoint.
    int order_after_temp_break(double time, int order) const;
    // dctran.c:551-561: cut delta at the temporary breakpoint, or mark that
    // it did not set the step.
    void force_temp_break(double time, double& delta, double& save_delta);
    // dctran.c:607-645 (event_solution with kind "tran" on CKTbreaks).
    // `time` is CKTtime (the last accepted time), `mode` CKTmode.
    void event_phase(double time, double& delta, double& save_delta, long mode);
    // dctran.c:691-706 for the attempt at `time` (CKTtime after the advance):
    // the temporary breakpoint at 1e30 and evt_step = time.
    // conv_debug.last_NIiter_call (696-699) has no reader in ngspice 47 and
    // is not ported.
    void begin_attempt(double time, double delta, const double (&delta_old)[7], long mode);
    // dctran.c:745: a code model asked for a time before the attempt's.
    bool past_breakpoint(double time) const;
    // dctran.c:751-761 (label past_breakpoint): back to the last accepted
    // time and on to the temporary breakpoint. The rejected-step count is
    // the driver's.
    void retreat_to_breakpoint(double& time, double& delta, double& save_delta, int& order,
                               bool firsttime, long& mode);
    // dctran.c:812-818: with hybrids, evt_step = time and EVTcall_hybrids,
    // which stops at the first hybrid that leaves the temporary breakpoint
    // before CKTtime (evtcall_hybrids.c:77-85). Returns true when the driver
    // must go to past_breakpoint. `mode` is CKTmode after NIiter,
    // (UIC)|TRAN|INITPRED (dctran.c:712).
    bool call_hybrids(double time, double delta, const double (&delta_old)[7], long mode);
    // dctran.c:916-935, the executable's branch (933): EVTbackup to
    // time + delta, after the driver has stepped back to `time` and set the
    // new `delta`.
    void backup(double time, double delta, long mode);
    // dctran.c:420-425: EVTaccept at the accepted `time`, after the dump.
    void accept(double time, long mode);

private:
    void publish_fixed();
    void publish(double time, double delta, long mode);

    event::EventKernel& kernel_;
    BreakpointTable& breaks_;
    TranHostConfig config_;
    TranBreakServices services_;
};

}  // namespace neospice
