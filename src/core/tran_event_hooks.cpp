// The XSPICE blocks of ngspice 47's DCtran (spicelib/analysis/dctran.c)
// and CKTsetBreak / CKTclrBreak (cktsetbk.c, cktclrbk.c) for code models.
// See core/tran_event_hooks.hpp.
#include "core/tran_event_hooks.hpp"

#include "core/timestep.hpp"

#include <algorithm>
#include <iterator>

namespace neospice {

namespace {

// E_INTERN is E_PANIC (include/ngspice/sperror.h:15, iferrmsg.h:19).
constexpr int kErrIntern = 1;
constexpr int kOk = 0;

}  // namespace

// ------------------------------------------------------- TranBreakServices

TranBreakServices::TranBreakServices(event::EventKernel& kernel, BreakpointTable& breaks,
                                     double min_break)
    : kernel_(kernel), breaks_(breaks), min_break_(min_break) {}

void TranBreakServices::sync() {
    event::HostState& host = kernel_.host();
    host.has_breaks = true;
    host.breaks[0] = breaks_[0];
    host.breaks[1] = breaks_[1];
}

// CKTsetBreak (cktsetbk.c:20-102). BreakpointTable::set_break makes the
// change; the outcome and slot the trace patch records are found here by the
// same tests on the table before the change.
int TranBreakServices::set_break(double time) {
    const double now = kernel_.host().time;
    event::EventTraceSink* trace = kernel_.trace_sink();
    const std::vector<double>& b = breaks_.entries();

    const char* result = nullptr;
    int index = -1;
    int rc = kOk;
    if (almost_equal_ulps(time, now, 3)) {
        // cktsetbk.c:30-37
        result = "now";
    } else if (now > time) {
        // cktsetbk.c:39-42: SPfrontEnd->IFerrorf(ERR_PANIC, ...), printed to
        // stderr as "Panic: ..." (frontend/outitf.c:1430-1436, 1474-1493).
        kernel_.add_diagnostic(true, "Panic: breakpoint in the past - HELP!\n");
        result = "past";
        rc = kErrIntern;
    } else {
        // cktsetbk.c:43-101
        std::size_t i = 0;
        for (; i < b.size(); i++) {
            if (b[i] > time) {
                if ((b[i] - time) <= min_break_) {
                    result = "replace";
                    index = static_cast<int>(i);
                } else if (i > 0 && time - b[i - 1] <= min_break_) {
                    result = "skip";
                } else {
                    result = "insert";
                    index = static_cast<int>(i);
                }
                break;
            }
        }
        if (i == b.size()) {
            if (time - b[b.size() - 1] <= min_break_) {
                result = "skip_end";
            } else {
                result = "append";
                index = static_cast<int>(b.size());  // CKTbreakSize - 1 after the append
            }
        }
        breaks_.set_break(time, now);
        sync();
    }
    if (trace) trace->set_break(time, now, result, index, breaks_[0], breaks_[1]);
    return rc;
}

// CKTclrBreak (cktclrbk.c:18-38).
void TranBreakServices::clr_break() {
    const double removed = breaks_[0];
    breaks_.clr_break();
    sync();
    if (event::EventTraceSink* trace = kernel_.trace_sink())
        trace->clr_break(removed, kernel_.host().time, breaks_[0], breaks_[1]);
}

// ---------------------------------------------------------- event_solution

// dctran.c:607-645 (optran.c:603-636 is the same code on opbreaks).
void event_solution(event::EventKernel& kernel, const char* kind, double time, double min_break,
                    const std::vector<double>& breaks, double& delta, double& save_delta) {
    if (kernel.counts().num_insts <= 0) return;
    event::MifInfo& mif = kernel.mif();
    event::EventTraceSink* trace = kernel.trace_sink();

    // dctran.c:609-613: with op_alternate false at time 0, call the changed
    // instances so that they post their outputs with their delays.
    if ((time == 0.0) && (!kernel.options().op_alternate)) kernel.iterate();

    // dctran.c:615-643
    while ((mif.circuit.evt_step = kernel.next_time()) <= (time + delta)) {
        // Initialize temp analog bkpt to infinity
        mif.breakpoint.current = 1e30;

        // Pull items off queue and process them (EVTiter's result is not
        // examined, dctran.c:625).
        kernel.dequeue(mif.circuit.evt_step);
        kernel.iterate();

        // If any instances have forced an earlier next analog time, cut the
        // delta.
        if (breaks[0] < mif.breakpoint.current)
            if (breaks[0] > time + min_break) mif.breakpoint.current = breaks[0];
        if (mif.breakpoint.current < time + delta) {
            // Breakpoint must be > last accepted timepoint and >= current
            // event time.
            if (mif.breakpoint.current > time + min_break &&
                mif.breakpoint.current >= mif.circuit.evt_step) {
                save_delta = delta;
                delta = mif.breakpoint.current - time;
                mif.breakpoint.last = time + delta;
            }
        }
        // CKTdelta is the cut delta for the next pass's calls.
        kernel.host().delta = delta;
        if (trace) trace->step_event(kernel, kind, time, delta);
    }
}

// ---------------------------------------------------------- TranEventHooks

TranEventHooks::TranEventHooks(event::EventKernel& kernel, BreakpointTable& breaks,
                               const TranHostConfig& config)
    : kernel_(kernel), breaks_(breaks), config_(config),
      services_(kernel, breaks, config.min_break) {
    kernel_.set_analog_services(&services_);
    publish_fixed();
    services_.sync();
}

TranEventHooks::~TranEventHooks() {
    if (kernel_.analog_services() == &services_) kernel_.set_analog_services(nullptr);
}

void TranEventHooks::publish_fixed() {
    event::HostState& host = kernel_.host();
    host.min_break = config_.min_break;
    host.init_time = config_.init_time;
    host.step = config_.step;
    host.final_time = config_.final_time;
    host.temp = config_.temp;
}

void TranEventHooks::publish(double time, double delta, long mode) {
    event::HostState& host = kernel_.host();
    host.time = time;
    host.delta = delta;
    host.mode = mode;
    publish_fixed();
    services_.sync();
}

void TranEventHooks::begin_op() {
    event::MifInfo& mif = kernel_.mif();
    // dctran.c:171-176: tell the code models what mode we're in.
    mif.circuit.anal_type = event::Analysis::Dc;
    mif.circuit.anal_init = true;
    // dctran.c:193-194
    event::HostState& host = kernel_.host();
    host.time = 0.0;
    host.delta = 0.0;
    publish_fixed();
    services_.sync();
    // dctran.c:217-221: a breakpoint at the end of the supply ramping time,
    // after CKTtime is set to 0.
    if (config_.ramptime > 0.0) services_.set_break(config_.ramptime);
}

void TranEventHooks::end_op() {
    event::MifInfo& mif = kernel_.mif();
    // dctran.c:270-281
    mif.circuit.anal_init = true;
    mif.circuit.anal_type = event::Analysis::Tran;
    mif.breakpoint.current = 1.0e30;
    mif.breakpoint.last = 1.0e30;
    // The operating point's own drivers (OPtran) may have changed the fixed
    // fields.
    publish_fixed();
    services_.sync();
}

int TranEventHooks::order_after_temp_break(double time, int order) const {
    // dctran.c:483-485: cut integration order if first timepoint after
    // breakpoint.
    if (almost_equal_ulps(time, kernel_.mif().breakpoint.last, 100)) return 1;
    return order;
}

void TranEventHooks::force_temp_break(double time, double& delta, double& save_delta) {
    event::MifInfo& mif = kernel_.mif();
    // dctran.c:551-562
    if (time + delta >= mif.breakpoint.current) {
        // If next time > temporary breakpoint, force it to the breakpoint,
        // and mark that timestep was set by temporary breakpoint.
        save_delta = delta;
        delta = mif.breakpoint.current - time;
        mif.breakpoint.last = time + delta;
    } else {
        // Else, mark that timestep was not set by temporary breakpoint.
        mif.breakpoint.last = 1.0e30;
    }
}

void TranEventHooks::event_phase(double time, double& delta, double& save_delta, long mode) {
    publish(time, delta, mode);
    event_solution(kernel_, "tran", time, config_.min_break, breaks_.entries(), delta,
                   save_delta);
}

void TranEventHooks::begin_attempt(double time, double delta, const double (&delta_old)[7],
                                   long mode) {
    publish(time, delta, mode);
    std::copy(std::begin(delta_old), std::end(delta_old), kernel_.host().delta_old);
    event::MifInfo& mif = kernel_.mif();
    // dctran.c:691-692: initialize temporary breakpoint to infinity.
    mif.breakpoint.current = 1.0e30;
    // dctran.c:703-706: set evt_step.
    if (kernel_.counts().num_insts > 0) mif.circuit.evt_step = time;
}

bool TranEventHooks::past_breakpoint(double time) const {
    // dctran.c:745
    return kernel_.mif().breakpoint.current < time;
}

void TranEventHooks::retreat_to_breakpoint(double& time, double& delta, double& save_delta,
                                           int& order, bool firsttime, long& mode) {
    event::MifInfo& mif = kernel_.mif();
    // dctran.c:751-761 (past_breakpoint): save old delta, retract time by
    // old delta, new delta by difference between retracted time and
    // breakpoint.
    save_delta = delta;
    time -= delta;
    delta = mif.breakpoint.current - time;
    mif.breakpoint.last = time + delta;
    if (firsttime)
        mode = (mode & event::ckt_mode::kUic) | event::ckt_mode::kTran |
               event::ckt_mode::kInitTran;
    order = 1;
    publish(time, delta, mode);
}

bool TranEventHooks::call_hybrids(double time, double delta, const double (&delta_old)[7],
                                  long mode) {
    // dctran.c:812-819
    if (kernel_.counts().num_hybrids <= 0) return false;
    publish(time, delta, mode);
    std::copy(std::begin(delta_old), std::end(delta_old), kernel_.host().delta_old);
    kernel_.mif().circuit.evt_step = time;
    kernel_.call_hybrids();
    // A hybrid requested a breakpoint in the past.
    return kernel_.mif().breakpoint.current < time;
}

void TranEventHooks::backup(double time, double delta, long mode) {
    // dctran.c:916-935, the executable's EVTbackup (933).
    if (kernel_.counts().num_insts <= 0) return;
    publish(time, delta, mode);
    kernel_.backup(time + delta);
}

void TranEventHooks::accept(double time, long mode) {
    // dctran.c:420-425: after the dump, so that the event data of the
    // accepted point is what was sent.
    if (kernel_.counts().num_insts <= 0) return;
    event::HostState& host = kernel_.host();
    host.time = time;
    host.mode = mode;
    publish_fixed();
    services_.sync();
    kernel_.accept(time);
}

}  // namespace neospice
