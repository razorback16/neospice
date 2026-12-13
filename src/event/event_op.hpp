// The operating-point drivers of circuits with XSPICE event instances:
// EVTop (ngspice 47 xspice/evt/evtop.c:71-197), the XSPICE branch of DCop
// (spicelib/analysis/dcop.c:60-124) and the CKTload that DCop repeats in
// MODEINITSMSIG before the dump.
//
// EventOp alternates event iterations (EventKernel::iterate) with analog
// solves. The analog solves are neospice's: the first alternation runs the
// whole CKTop of core/dc.cpp (ckt_op, with OPtran and, after the certified
// cascade, the neospice-only aids), later alternations run one NIiter
// (newton_solve) in the continue mode and fall back to ckt_op. OPtran makes
// its own event calls (core/convergence.cpp, transient_operating_point).
//
// Every function here assumes Circuit::has_event_instances(); the analog
// drivers test it before they call in, so analog-only circuits never reach
// this file.
#pragma once

#include "core/newton.hpp"
#include "core/sim_status.hpp"
#include "core/types.hpp"
#include "event/kernel.hpp"
#include "event/mif_analog_load.hpp"

#include <vector>

namespace neospice {
class Circuit;
class ISolver;
}  // namespace neospice

namespace neospice::event {

// The event options of SimOptions applied to the kernel, as CKTsetOpt does
// for .options (cktsopt.c:210-242): maxopalter and maxevtiter override the
// EVTinit_limits values when given, noopalter clears op_alternate and
// autopartial sets g_mif_info.auto_partial.global. The analysis drivers call
// it before EventOp.
void apply_event_options(EventKernel& kernel, const SimOptions& opts);

// ckt->enh->conv_limit from SimOptions (cktinit.c:119-121, cktsopt.c:226-238).
// The owner of the run builds it once and passes it to every hybrid.
EnhConvLimit conv_limit_from_options(const SimOptions& opts);

struct EventOpResult {
    // 0, the EVTiter error, E_ITERLIM after maxopalter, or the analog error
    // (core/dc.cpp ckt_op reports no error code: a failed analog solve is
    // E_ITERLIM here).
    int rc = 0;
    // The last analog solve.
    NewtonResult analog;
};

// EVTop (evtop.c:71-197). `firstmode`/`continuemode` are the CKTop modes,
// `first_call` marks every instance to be called on the first pass. The
// analog solution is `solution` (CKTrhsOld). `status` takes the analog
// cascade's statistics; it has neospice_only_aid set when the last full
// CKTop converged only through a neospice-only aid.
EventOpResult event_op(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                       long firstmode, long continuemode, bool first_call, SimStatus& status,
                       NewtonWorkspace* workspace = nullptr);

// The XSPICE branch of DCop (dcop.c:60-124) for `.op`: sets the DC analysis
// type, runs EVTop, saves the event operating point (EVTop_save, before the
// convergence check) and, when EVTop succeeded, repeats CKTload in
// MODEDCOP|MODEINITSMSIG on the solution. `uic_bit` is CKTmode's MODEUIC.
// EVTsetup is the caller's (CKTdoJob, cktdojob.c:188-205).
EventOpResult event_dcop(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                         int uic_bit, SimStatus& status, NewtonWorkspace* workspace = nullptr);

// Throws UnsupportedInputError when `ckt` has event instances: the drivers
// of `analysis` (transient, .dc, AC, noise) do not make the XSPICE event
// calls yet. A no-op for circuits without event instances.
void refuse_event_analysis(const Circuit& ckt, const char* analysis);

// One CKTload (cktload.c) of every device in load order at `rhs_old`, in the
// mode now in ckt.integrator_ctx. The matrix and right-hand side are
// discarded. Returns false when a device load failed.
bool ckt_load(Circuit& ckt, const std::vector<double>& rhs_old);

}  // namespace neospice::event
