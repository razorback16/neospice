/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(dctran.c) and derive from the earlier SPICE2G6 (1983) Fortran,
tracing to L. Nagel's SPICE, UC Berkeley ERL Memorandum M382 (1973).
The CKTmode MODE/INITF state machine and LTE timestep control follow
the SPICE3 transient analysis algorithm.

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/transient.hpp"
#include "event/event_op.hpp"
#include "core/newton.hpp"
#include "core/convergence.hpp"
#include "core/dc.hpp"
#include "core/neo_solver.hpp"
#include "core/solver_iface.hpp"
#include "core/timestep.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/capacitor.hpp"
#include "devices/inductor.hpp"
#include "devices/vcvs.hpp"
#include "devices/ccvs.hpp"
#include "devices/vcvs_nonlinear.hpp"
#include "devices/xspice_pwl.hpp"
#include "devices/xspice_xfer.hpp"
#include "devices/tline.hpp"
#include "devices/ltra.hpp"
#include "devices/asrc/asrc_device.hpp"
#include "core/ckt_mode.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iostream>
#include <limits>

namespace neospice {

// ===================================================================
// Named constants
// ===================================================================

/// ngspice 47 traninit.c: CKTdelmin = 1e-11 * CKTmaxStep
constexpr double kMinTimeStepRatio = 1e-11;

// CKTmode bits (ngspice cktdefs.h)

// ===================================================================
// Small utility functions
// ===================================================================

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

// ===================================================================
// Helper: Compute DC operating point
// ===================================================================
// dctran.c:237: CKTop(ckt, (mode & MODEUIC) | MODETRANOP | MODEINITJCT,
// (mode & MODEUIC) | MODETRANOP | MODEINITFLOAT, CKTdcMaxIter), the same
// sequence as .op.  Returns the converged solution in `solution` and the
// stage in `op_status`; throws SimulationError on failure.
static void compute_dc_operating_point(Circuit& ckt, ISolver& solver,
                                       std::vector<double>& solution,
                                       int& total_newton_iters, bool uic,
                                       SimStatus& op_status) {
    // ngspice 47 CKTic (cktic.c): CKTrhs holds zeros, then each node's
    // .nodeset value, then its .ic value, which wins on a node with both.
    // Without UIC, newton_solve then enforces the nodesets in MODEINITJCT
    // and MODEINITFIX and the .ic values in every MODETRANOP iteration, as
    // CKTload does, so the operating point holds the .ic values. Under
    // MODEUIC it then calls DEVsetic for every device, before the one UIC
    // load below, so device initial conditions not given on the card take
    // their values from these node voltages.
    const int32_t n = ckt.num_vars();
    seed_nodeset_ic(ckt, solution);
    if (uic) {
        std::vector<double> ckt_rhs(static_cast<std::size_t>(n) + 1, 0.0);
        std::copy(solution.begin(), solution.begin() + n, ckt_rhs.begin() + 1);
        for (auto& dev : ckt.devices())
            dev->set_uic_initial_conditions(ckt_rhs.data());
    }

    // The transient initial operating point uses MODETRANOP (0x20), NOT the
    // full MODEDC mask (0x70) or MODEDCOP (0x10).
    const int uic_bit = uic ? MODEUIC_BIT : 0;
    const auto result = ckt_op(ckt, solver, solution,
                               uic_bit | MODETRANOP_BIT | MODEINITJCT_BIT,
                               uic_bit | MODETRANOP_BIT | MODEINITFLOAT_BIT, op_status);
    if (result.converged) {
        total_newton_iters += result.iterations;
        return;
    }
    throw SimulationError("DC operating point failed to converge", op_status);
}

// ===================================================================
// Helper structs for result extraction slots
// ===================================================================
struct TranSlot { std::string key; int32_t idx; };

struct ExtractionSlots {
    std::vector<TranSlot> v_slots;
    std::vector<TranSlot> c_slots;
};

// ===================================================================
// Helper: Build extraction slots for output storage
// ===================================================================
static ExtractionSlots build_extraction_slots(const Circuit& ckt, int32_t num_nodes,
                                              int32_t n) {
    ExtractionSlots slots;

    for (int32_t i = 0; i < num_nodes; ++i) {
        if (ckt.is_internal_node(i)) continue;
        slots.v_slots.push_back({"v(" + to_lower(ckt.node_name(i)) + ")", i});
    }

    auto add_slot = [&](int32_t br, const std::string& key) {
        if (br >= 0 && br < n)
            slots.c_slots.push_back({key, br});
    };
    for (const auto& dev : ckt.devices()) {
        if (auto* vs = dynamic_cast<const VSource*>(dev.get()))
            add_slot(vs->branch_index(), dev->branch_current_key());
        else if (auto* ind = dynamic_cast<const Inductor*>(dev.get()))
            add_slot(ind->branch_index(), dev->branch_current_key());
        else if (auto* e = dynamic_cast<const VCVS*>(dev.get()))
            add_slot(e->branch_index(), dev->branch_current_key());
        else if (auto* h = dynamic_cast<const CCVS*>(dev.get()))
            add_slot(h->branch_index(), dev->branch_current_key());
        else if (auto* enl = dynamic_cast<const NonlinearVCVS*>(dev.get()))
            add_slot(enl->branch_index(), dev->branch_current_key());
        else if (auto* apwl = dynamic_cast<const XspicePwl*>(dev.get()))
            add_slot(apwl->branch_index(), dev->branch_current_key());
        else if (auto* axfer = dynamic_cast<const XspiceXfer*>(dev.get()))
            add_slot(axfer->branch_index(), dev->branch_current_key());
        else if (auto* bs = dynamic_cast<const ASRCDevice*>(dev.get())) {
            if (bs->mode() == ASRCDevice::Mode::VOLTAGE)
                add_slot(bs->branch_index(), dev->branch_current_key());
        } else if (auto* ltra = dynamic_cast<const LossyTransmissionLine*>(dev.get())) {
            for (const auto& [suffix, br] : ltra->published_port_currents())
                add_slot(br, ltra->branch_current_key(suffix));
        }
    }

    return slots;
}

// ===================================================================
// Helper: Enable transient mode and set integration method on devices
// ===================================================================
static void enable_transient_on_devices(Circuit& ckt, double tstep, bool use_gear) {
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
            cap->set_transient(tstep);
            cap->set_integration_method(use_gear ? 1 : 0);
        } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
            ind->set_transient(tstep);
            ind->set_integration_method(use_gear ? 1 : 0);
        } else if (auto* tl = dynamic_cast<TransmissionLine*>(dev.get())) {
            tl->set_transient(true);
        } else if (auto* ltl = dynamic_cast<LossyTransmissionLine*>(dev.get())) {
            ltl->set_transient(true);
        }
    }
}

// ===================================================================
// Helper: Initialize DC state on reactive devices and apply UIC overrides
// ===================================================================
static void initialize_device_dc_state(Circuit& ckt, std::vector<double>& solution,
                                       bool uic) {
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
            cap->init_dc_state(solution);
        } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
            ind->init_dc_state(solution);
        } else if (auto* tl = dynamic_cast<TransmissionLine*>(dev.get())) {
            tl->init_dc_state(solution, uic);
        } else if (auto* ltl = dynamic_cast<LossyTransmissionLine*>(dev.get())) {
            ltl->init_dc_state(solution);
        }
    }

    if (uic) {
        for (auto& dev : ckt.devices()) {
            if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
                cap->apply_ic_override();
            } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
                ind->apply_ic_override(solution);
            }
        }
    }
}

// ===================================================================
// Helper: Resolve source defaults and set up timestep controller
// ===================================================================
static void resolve_source_defaults(Circuit& ckt, double tstep, double tstop) {
    for (auto& dev : ckt.devices()) {
        if (auto* vs = dynamic_cast<VSource*>(dev.get()))
            vs->resolve_defaults(tstep, tstop);
        else if (auto* is = dynamic_cast<ISource*>(dev.get()))
            is->resolve_defaults(tstep, tstop);
    }
}

// ===================================================================
// Helper: Update timestep on reactive devices for current dt
// ===================================================================
static void update_device_timestep(Circuit& ckt, double dt, int order = 1) {
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
            cap->set_transient(dt);
            cap->set_integrator_order(order);
        } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
            ind->set_transient(dt);
            ind->set_integrator_order(order);
        }
    }
}

// ===================================================================
// Helper: Update time on sources and behavioral elements
// ===================================================================
static void update_source_time(Circuit& ckt, double t) {
    for (auto& dev : ckt.devices()) {
        if (auto* vs = dynamic_cast<VSource*>(dev.get())) {
            vs->set_time(t);
        } else if (auto* is = dynamic_cast<ISource*>(dev.get())) {
            is->set_time(t);
        } else if (auto* bs = dynamic_cast<ASRCDevice*>(dev.get())) {
            bs->set_time(t);
        }
    }
}

// ===================================================================
// Helper: Fill integrator context with coefficients for current step
// ===================================================================
// `time` is CKTtime after the attempt's delta was added, `delta_old` is
// CKTdeltaOld (entry 0 is this attempt's delta) and `first_time` is dctran.c's
// firsttime, under which every attempt runs in MODEINITTRAN.
static void fill_integrator_context(Circuit& ckt, double time, const double* delta_old,
                                    int cur_order, bool first_time) {
    const double dt = delta_old[0];
    ckt.integrator_ctx.order = cur_order;
    ckt.integrator_ctx.delta = dt;
    ckt.integrator_ctx.current_time = time;
    for (int i = 0; i < 7; ++i) ckt.integrator_ctx.delta_old[i] = delta_old[i];
    ckt.integrator_ctx.mode = (ckt.integrator_ctx.mode & MODEUIC_BIT) |
        MODETRAN_BIT | (first_time ? MODEINITTRAN_BIT : MODEINITPRED_BIT);

    // Honor the requested integration method throughout the analysis.
    bool eff_gear = (ckt.integrator_ctx.integrate_method == 1);

    if (cur_order == 1) {
        // Backward Euler: y'(t_n) ~ (y_n - y_{n-1}) / dt
        ckt.integrator_ctx.ag[0] =  1.0 / dt;
        ckt.integrator_ctx.ag[1] = -1.0 / dt;
        ckt.integrator_ctx.ag[2] =  0.0;
        ckt.integrator_ctx.xmu_ratio = 0.0;  // BE: no previous-derivative term
    } else if (!eff_gear) {
        // ngspice NIcomCof stores the previous-current multiplier in ag[1]
        // for trapezoidal order 2. NIintegrate then evaluates
        // -ag[1]*i_{n-1} + ag[0]*(q_n-q_{n-1}).
        double xmu = ckt.options.xmu;
        double one_minus_xmu = 1.0 - xmu;
        ckt.integrator_ctx.ag[0] =  1.0 / (dt * one_minus_xmu);
        ckt.integrator_ctx.ag[1] = xmu / one_minus_xmu;
        ckt.integrator_ctx.ag[2] =  0.0;
        ckt.integrator_ctx.xmu_ratio = ckt.integrator_ctx.ag[1];
    } else {
        // Variable-step Gear-2 (BDF2)
        double h_old = delta_old[1];
        if (h_old > 0.0) {
            double sum = dt + h_old;
            ckt.integrator_ctx.ag[0] =  (2.0 * dt + h_old) / (dt    * sum  );
            ckt.integrator_ctx.ag[1] = -(dt + h_old)        / (dt    * h_old);
            ckt.integrator_ctx.ag[2] =  dt                  / (h_old * sum  );
        } else {
            // Fallback to BE if prev_dt not yet set
            ckt.integrator_ctx.ag[0] =  1.0 / dt;
            ckt.integrator_ctx.ag[1] = -1.0 / dt;
            ckt.integrator_ctx.ag[2] =  0.0;
        }
        ckt.integrator_ctx.xmu_ratio = 0.0;  // Gear: no previous-derivative term
    }
}

// ===================================================================
// Helper: Clean up transient state on all devices
// ===================================================================
static void cleanup_transient_devices(Circuit& ckt) {
    // ngspice 47 dctran.c clears the integration coefficients on the final
    // return and on "Timestep too small" (lines 452 and 911), so a later
    // analysis on this circuit does not see the last transient step.
    ckt.integrator_ctx.ag[0] = ckt.integrator_ctx.ag[1] = 0.0;
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get()))
            cap->clear_transient();
        else if (auto* ind = dynamic_cast<Inductor*>(dev.get()))
            ind->clear_transient();
        else if (auto* tl = dynamic_cast<TransmissionLine*>(dev.get()))
            tl->set_transient(false);
        else if (auto* ltl = dynamic_cast<LossyTransmissionLine*>(dev.get()))
            ltl->set_transient(false);
    }
}

// ===================================================================
// Cached typed device pointers — built once, eliminates per-step dynamic_cast
// ===================================================================
struct CachedDevicePtrs {
    std::vector<Capacitor*> caps;
    std::vector<Inductor*> inds;
    std::vector<VSource*> vsrc;
    std::vector<ISource*> isrc;
    std::vector<ASRCDevice*> asrc;
    std::vector<TransmissionLine*> tline;
    std::vector<LossyTransmissionLine*> ltline;
    std::vector<const Device*> trunc;  // devices with an LTE timestep limit

    void build(Circuit& ckt) {
        for (auto& dev : ckt.devices()) {
            if (dev->has_trunc()) trunc.push_back(dev.get());
            if (auto* p = dynamic_cast<Capacitor*>(dev.get())) caps.push_back(p);
            else if (auto* p = dynamic_cast<Inductor*>(dev.get())) inds.push_back(p);
            else if (auto* p = dynamic_cast<VSource*>(dev.get())) vsrc.push_back(p);
            else if (auto* p = dynamic_cast<ISource*>(dev.get())) isrc.push_back(p);
            else if (auto* p = dynamic_cast<ASRCDevice*>(dev.get())) asrc.push_back(p);
            else if (auto* p = dynamic_cast<TransmissionLine*>(dev.get())) tline.push_back(p);
            else if (auto* p = dynamic_cast<LossyTransmissionLine*>(dev.get())) ltline.push_back(p);
        }
    }
};

// ===================================================================
// Helper: Interpolate solution and store output points
// ===================================================================
static void interpolate_and_store_outputs(
    double time, double dt,
    double tstep, double tstop, int32_t n,
    const std::vector<double>& solution,
    const std::vector<double>& sol_prev,
    size_t& next_output_index,
    const std::function<void(double, const std::vector<double>&)>& store_point)
{
    for (;;) {
        // Compute each output timestamp directly from its index.
        // Repeated addition drifts far enough on long grids to omit the last
        // point or label its solution with a time short of the requested stop.
        double next_output_time = next_output_index * tstep;
        const double stop_roundoff = 4 * std::numeric_limits<double>::epsilon()
            * std::max(std::abs(next_output_time), std::abs(tstop));
        if (std::abs(next_output_time - tstop) <= stop_roundoff)
            next_output_time = tstop;
        if (next_output_time > time + 1e-18 ||
            next_output_time > tstop)
            break;
        if (std::abs(time - next_output_time) < 1e-18) {
            // Landed exactly on output point
            store_point(next_output_time, solution);
        } else {
            // Linear output interpolation between accepted steps, as in ngspice.
            double alpha = (next_output_time - (time - dt)) / dt;
            alpha = std::max(0.0, std::min(1.0, alpha));
            std::vector<double> interp(n);
            for (int32_t i = 0; i < n; ++i) {
                interp[i] = sol_prev[i] + alpha * (solution[i] - sol_prev[i]);
            }
            store_point(next_output_time, interp);
        }
        ++next_output_index;
    }
}

// ===================================================================
// Cached-pointer overloads of per-step helpers (no dynamic_cast)
// ===================================================================

static void update_device_timestep(const CachedDevicePtrs& c, double dt, int order = 1) {
    for (auto* cap : c.caps) { cap->set_transient(dt); cap->set_integrator_order(order); }
    for (auto* ind : c.inds) { ind->set_transient(dt); ind->set_integrator_order(order); }
}

static void update_source_time(const CachedDevicePtrs& c, double t) {
    for (auto* vs : c.vsrc) vs->set_time(t);
    for (auto* is : c.isrc) is->set_time(t);
    for (auto* bs : c.asrc) bs->set_time(t);
}

// `at_break` is ngspice's CKTbreak: true at t = 0 and when the accepted step
// was cut to land on a breakpoint. ngspice 47 VSRCaccept ignores it;
// ISRCaccept only schedules PULSE corners when it is set. Each request goes
// through CKTsetBreak at the accepted time `t`.
static void accept_pulse_breakpoints(const CachedDevicePtrs& c, double t,
                                      BreakpointTable& breaks, double min_break,
                                      bool at_break) {
    for (auto* source : c.vsrc)
        if (const auto next = source->accept_pulse_breakpoint(t, min_break))
            breaks.set_break(*next, t);
    for (auto* source : c.isrc)
        if (const auto next = source->accept_pulse_breakpoint(t, min_break, at_break))
            breaks.set_break(*next, t);
}

static void accept_step_on_devices(const CachedDevicePtrs& c, double t,
                                   const std::vector<double>& solution,
                                   const IntegratorCtx& ctx,
                                   BreakpointTable& breaks, double min_break) {
    for (auto* cap : c.caps) cap->accept_step_from_solution(solution);
    for (auto* ind : c.inds) ind->accept_step_from_solution(solution);
    for (auto* tl : c.tline)
        if (const auto bp = tl->accept_step(t, solution, ctx, min_break))
            breaks.set_break(*bp, t);
    for (auto* ltl : c.ltline)
        if (const auto bp = ltl->accept_step(t, solution, ctx.options->reltol,
                                             ctx.options->abstol))
            breaks.set_break(*bp, t);
    // ltraacct.c with the trytocompact option: when the last three
    // timepoints of every LTRA instance lie on a straight line, the middle
    // one is dropped from all of them (CKTtimeIndex--).
    if (ctx.options->trytocompact && !c.ltline.empty()) {
        bool compact = true;
        for (auto* ltl : c.ltline)
            if (compact) compact = ltl->history_on_straight_line();
        if (compact)
            for (auto* ltl : c.ltline) ltl->compact_history();
    }
    for (auto* asrc : c.asrc) asrc->expression().accept_idt();
}

// ngspice 47 CKTtrunc (ckttrunc.c) with CKTnewtrunc 0, the only setting the
// reference build accepts: every DEVtrunc lowers the limit from HUGE, then
// the result is MIN(2 * timeStep, limit). The device routines read the order
// and step history from the integrator context.
static double ckt_trunc(const Circuit& ckt, const CachedDevicePtrs& c,
                        const std::vector<double>& solution, double time_step) {
    double timetemp = HUGE_VAL;
    for (const Device* dev : c.trunc)
        timetemp = std::min(timetemp, dev->compute_trunc(ckt.integrator_ctx, ckt.options));
    for (auto* tl : c.tline)
        timetemp = std::min(timetemp, tl->trunc_timestep(ckt.integrator_ctx, solution));
    for (auto* ltl : c.ltline)
        timetemp = std::min(timetemp, ltl->trunc_timestep(ckt.integrator_ctx, solution));
    return std::min(2.0 * time_step, timetemp);
}

// ===================================================================
// Main entry point: solve_transient
// ===================================================================
double transient_max_step(double tstep, double tstop, double tstart, double tmax,
                          bool nostepsizelimit) {
    // traninit.c:29-34. A TMAX of 0 means it was not given.
    if (tmax != 0.0) return tmax;
    const double span = (tstop - tstart) / 50.0;
    if (tstep < span && !nostepsizelimit) return tstep;
    return span;
}

TransientResult solve_transient(Circuit& ckt, double tstep, double tstop,
                                bool uic, double tstart, double tmax) {
    event::refuse_event_analysis(ckt, "Transient analysis");
    auto t_start = std::chrono::steady_clock::now();
    int total_newton_iters = 0;
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();

    // Publish SimOptions so BSIM4v7Device can read user-configured values.
    ckt.integrator_ctx.options = &ckt.options;
    ckt.integrator_ctx.current_time = 0.0;
    ckt.integrator_ctx.delta = 0.0;
    // dctran.c:317 clears CKTag before the transient operating point.
    ckt.integrator_ctx.ag[0] = ckt.integrator_ctx.ag[1] = 0.0;
    const bool use_gear = (ckt.options.method == "gear");

    // ---------------------------------------------------------------
    // 1. DC operating point
    // ---------------------------------------------------------------
    // Under UIC, ngspice NIiter performs one initial device load and skips
    // the DC solve. Otherwise establish the transient operating point.
    update_source_time(ckt, 0.0);
    ckt.set_job_uic(uic);
    // The operating point starts from the CKTrhsOld the previous analysis of
    // the job left.  Under UIC, NIiter swaps in CKTrhs instead, which CKTic
    // zeroed before seeding the .nodeset and .ic values (cktic.c:22-24,
    // niiter.c:40-46), so that start is zero.
    std::vector<double> solution =
        uic ? std::vector<double>(static_cast<std::size_t>(n), 0.0) : ckt.job_start_vector();
    SimStatus op_status;
    auto dc_solver = make_solver(ckt.num_vars(), ckt.is_linear());
    dc_solver->symbolic(ckt.pattern());
    // TRANinit (traninit.c:36) sets CKTdelmin = 1e-11 * CKTmaxStep before
    // DCtran calls CKTop, so an OPtran in this operating point stops at that
    // step. Every other analysis runs CKTop with CKTdelmin = 0.
    struct DelminScope {
        IntegratorCtx& ctx;
        ~DelminScope() { ctx.delmin = 0.0; }
    } delmin_scope{ckt.integrator_ctx};
    ckt.integrator_ctx.delmin =
        transient_max_step(tstep, tstop, tstart, tmax, ckt.options.nostepsizelimit) *
        kMinTimeStepRatio;
    try {
        compute_dc_operating_point(ckt, *dc_solver, solution, total_newton_iters, uic,
                                   op_status);
        ckt.integrator_ctx.delmin = 0.0;
    } catch (const SimulationError& e) {
        if (!ckt.options.no_throw) throw;
        TransientResult fail_result;
        fail_result.status = e.status();
        auto t_end = std::chrono::steady_clock::now();
        fail_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
        return fail_result;
    }

    auto solver = make_transient_solver(ckt.num_vars(), ckt.is_linear());
    solver->symbolic(ckt.pattern());
    NewtonWorkspace newton_workspace(ckt.pattern());
    newton_workspace.track_residual = false;

    // Cache typed device pointers (one-time cost, eliminates per-step dynamic_cast)
    CachedDevicePtrs cached;
    cached.build(ckt);

    if (ckt.options.verbose) {
        std::cerr << "[tran] DC OP done" << (uic ? " (UIC)" : "") << ". Checking for large values:\n";
        for (int32_t i = 0; i < num_nodes; ++i) {
            if (std::abs(solution[i]) > 100.0)
                std::cerr << "  " << ckt.node_name(i) << " = " << solution[i] << "\n";
        }
    }

    // ---------------------------------------------------------------
    // 2. Prepare result storage
    // ---------------------------------------------------------------
    TransientResult tran_result;
    // The operating-point stage and its notes lead the run's status.
    tran_result.status.convergence_method = op_status.convergence_method;
    tran_result.status.gmin_steps = op_status.gmin_steps;
    tran_result.status.source_steps = op_status.source_steps;
    tran_result.status.warnings = op_status.warnings;
    auto slots = build_extraction_slots(ckt, num_nodes, n);

    std::vector<std::vector<double>*> v_ptrs, c_ptrs;
    for (auto& s : slots.v_slots)
        v_ptrs.push_back(&tran_result.voltages[s.key]);
    for (auto& s : slots.c_slots)
        c_ptrs.push_back(&tran_result.currents[s.key]);

    // Initialize dense arrays for handle-based access
    tran_result.voltages_dense.resize(num_nodes);
    tran_result.currents_dense.resize(ckt.devices().size());

    // Branch indices are fixed once the circuit is set up.
    std::vector<int32_t> dense_branch(ckt.devices().size());
    for (std::size_t d = 0; d < dense_branch.size(); ++d) {
        int32_t br = ckt.devices()[d]->branch_index();
        dense_branch[d] = (br >= 0 && br < n) ? br : -1;
    }

    // Accepted points are buffered row-major, one solution vector per point,
    // and copied into the per-signal result vectors by flush_points(), which
    // runs once before solve_transient() returns. Appending a row per point
    // is much cheaper than one push_back into every signal vector.
    std::vector<double> point_rows;
    auto store_point = [&](double t, const std::vector<double>& sol) {
        if (t < tstart - 1e-18) return;  // skip points before tstart
        tran_result.time.push_back(t);
        point_rows.insert(point_rows.end(), sol.begin(), sol.begin() + n);
    };
    auto flush_points = [&]() {
        const std::size_t npts = n > 0 ? point_rows.size() / n : 0;
        // Transpose in column blocks: each row read stays within a few lines.
        std::vector<std::vector<double>> columns(n, std::vector<double>(npts));
        constexpr int32_t kBlock = 8;
        for (int32_t j0 = 0; j0 < n; j0 += kBlock) {
            const int32_t j1 = std::min(n, j0 + kBlock);
            for (std::size_t k = 0; k < npts; ++k) {
                const double* row = point_rows.data() + k * n;
                for (int32_t j = j0; j < j1; ++j)
                    columns[j][k] = row[j];
            }
        }
        std::vector<double>().swap(point_rows);
        // Named slots normally have distinct keys. If two share a vector, keep
        // the point-major interleaving of a per-point push_back.
        std::vector<std::vector<double>*> named(v_ptrs);
        named.insert(named.end(), c_ptrs.begin(), c_ptrs.end());
        std::sort(named.begin(), named.end());
        if (std::adjacent_find(named.begin(), named.end()) == named.end()) {
            for (std::size_t k = 0; k < slots.v_slots.size(); ++k)
                *v_ptrs[k] = columns[slots.v_slots[k].idx];
            for (std::size_t k = 0; k < slots.c_slots.size(); ++k)
                *c_ptrs[k] = columns[slots.c_slots[k].idx];
        } else {
            for (std::size_t p = 0; p < npts; ++p) {
                for (std::size_t k = 0; k < slots.v_slots.size(); ++k)
                    v_ptrs[k]->push_back(columns[slots.v_slots[k].idx][p]);
                for (std::size_t k = 0; k < slots.c_slots.size(); ++k)
                    c_ptrs[k]->push_back(columns[slots.c_slots[k].idx][p]);
            }
        }
        // Dense branch current array (indexed by device ordinal)
        for (std::size_t d = 0; d < dense_branch.size(); ++d) {
            if (dense_branch[d] >= 0)
                tran_result.currents_dense[d] = columns[dense_branch[d]];
            else
                tran_result.currents_dense[d].assign(npts, 0.0);
        }
        // Dense node voltage array (ALL nodes, including internal)
        for (int32_t i = 0; i < num_nodes; ++i)
            tran_result.voltages_dense[i] = std::move(columns[i]);
    };

    // ---------------------------------------------------------------
    // 3. Initialize transient state
    // ---------------------------------------------------------------
    enable_transient_on_devices(ckt, tstep, use_gear);
    initialize_device_dc_state(ckt, solution, uic);

    // Seed state history from DC operating point.
    // ngspice bcopy's state0→state1 (dctran.c:343), then at the start of
    // each step it rotates: state0→state1→state2→…  After the first
    // rotation, state1=DC and state2=DC, so the MODEINITTRAN predictor
    // computes  v = (1+xfact)*state1 − xfact*state2 = DC  (perfect).
    // We don't rotate before solving, so seed state2 too.
    {
        const int32_t ns = ckt.num_states();
        if (ns > 0) {
            std::copy_n(ckt.state0(), ns, ckt.state1());
            std::copy_n(ckt.state0(), ns, ckt.state2());
            std::copy_n(ckt.state0(), ns, ckt.state3());
        }
    }

    // Resolve PULSE/SIN default parameters before the first source accept.
    resolve_source_defaults(ckt, tstep, tstop);

    // ---------------------------------------------------------------
    // 4. Transient start: ngspice 47 DCtran (dctran.c:126-336) as built
    //    with XSPICE, the configuration of both reference builds
    // ---------------------------------------------------------------
    // traninit.c: CKTmaxStep from TMAX, TSTEP or (TSTOP-TSTART)/50, then
    // CKTdelmin = 1e-11 * CKTmaxStep.
    const double max_step = transient_max_step(tstep, tstop, tstart, tmax,
                                               ckt.options.nostepsizelimit);
    const double delmin = max_step * kMinTimeStepRatio;
    // CKTminBreak is `.options minbreak` (cktdojob.c). When it is zero the
    // XSPICE build sets it to 10*delmin (dctran.c:161-164).
    const double min_break = ckt.options.minbreak != 0.0 ? ckt.options.minbreak
                                                         : 10.0 * delmin;

    double delta = std::min(tstop / 100.0, tstep) / 10.0;  // CKTdelta (dctran.c:134)
    BreakpointTable breaks;
    breaks.init(tstop, min_break);  // {0, final time} (dctran.c:146-153)
    double time = 0.0;              // CKTtime
    bool ckt_break = true;          // CKTbreak (dctran.c:183)
    bool firsttime = true;
    int order = 1;                  // CKTorder (dctran.c:304)
    // CKTdeltaOld starts at CKTmaxStep (dctran.c:306-308).
    double delta_old[7];
    std::fill(std::begin(delta_old), std::end(delta_old), max_step);
    double save_delta = tstop / 50.0;  // CKTsaveDelta (dctran.c:313)
    int rejected = 0;                  // STATrejected
    const int max_order = ckt.options.maxord;  // CKTmaxOrder
    ckt.integrator_ctx.integrate_method = use_gear ? 1 : 0;

    const bool interp = ckt.options.interp;
    // Like ngspice outitf.c, interpolation changes output only. It must not
    // add solver breakpoints or implicitly enable a different LTE controller.

    std::vector<double> sol_prev = solution;  // the last accepted point
    size_t next_output_index = 1;  // only used in interp mode
    // Throttle: one SOA warning per device per simulation.
    std::vector<char> soa_warned(ckt.devices().size(), 0);

    // Ends the analysis without reaching the final time: the accepted points
    // so far are kept, as ngspice keeps the plot up to the failure.
    auto fail = [&](const std::string& warning, const std::string& message,
                    double last_delta) {
        cleanup_transient_devices(ckt);
        SimStatus failure;
        failure.converged = false;
        failure.iterations = total_newton_iters;
        failure.min_timestep = last_delta;
        failure.elapsed_seconds = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - t_start).count();
        failure.warnings.push_back(warning);
        ckt.set_job_rhs_old(solution);
        if (!ckt.options.no_throw)
            throw SimulationError(message, failure);
        flush_points();
        tran_result.status = failure;
        tran_result.rejected_steps = rejected;
        return tran_result;
    };

    // The t = 0 point enters nextTime (dctran.c:355-447) like any accepted
    // point: CKTaccept schedules the first source corners with CKTbreak set,
    // then CKTbreak is cleared and the point is written. UIC has no solved
    // operating point and writes no t = 0 point.
    accept_pulse_breakpoints(cached, time, breaks, min_break, ckt_break);
    if (time > breaks[0]) breaks.clr_break();
    ckt_break = false;
    if (!uic && time >= tstart) store_point(time, solution);
    bool finished = almost_equal_ulps(time, tstop, 100);

    // ---------------------------------------------------------------
    // 5. Time stepping
    // ---------------------------------------------------------------
    while (!finished) {
        // resume (dctran.c:536-659): limit the next delta once per accepted
        // point. The retry loop below never clamps again.
        delta = std::min(delta, max_step);

        // At a breakpoint, or indistinguishably close: cut the order and
        // limit delta to 0.1 times the smaller of the step saved before the
        // breakpoint and the distance to the next one.
        if (almost_equal_ulps(time, breaks[0], 100) || breaks[0] - time <= delmin) {
            order = 1;
            delta = std::min(delta, 0.1 * std::min(save_delta, breaks[1] - breaks[0]));
            if (firsttime) {
                // A breakpoint to reduce ringing of current in devices.
                if (uic) breaks.set_break(tstep, time);
                delta /= 10;
            }
            // The XSPICE build has no 2*delmin floor here (dctran.c:522-524).
        }

        // Throw out every breakpoint at or within CKTminBreak of the current
        // time, unless it is the final stop break.
        while ((breaks[0] <= time + min_break || almost_equal_ulps(breaks[0], time, 100)) &&
               breaks[0] < tstop)
            breaks.clr_break();

        if (time + delta > breaks[0]) {
            // Force the breakpoint.
            ckt_break = true;
            save_delta = delta;
            delta = breaks[0] - time;
        } else if (!almost_equal_ulps(time + delta, tstop, 100) &&
                   time + 1.9 * delta > breaks[0]) {
            // Equalise the last two steps before the breakpoint.
            save_delta = delta;
            delta = (breaks[0] - time) / 2.0;
        }

        for (int i = 5; i >= 0; --i) delta_old[i + 1] = delta_old[i];
        delta_old[0] = delta;

        // Retry loop (dctran.c:668-912).
        for (;;) {
            // ngspice has no guard here and would loop forever on a
            // non-finite delta, which only an interval it rejects when
            // parsing .tran can produce.
            if (!std::isfinite(delta)) {
                return fail("Transient timestep cannot advance time",
                            "Transient timestep cannot advance time", delta);
            }
            const double olddelta = delta;
            time += delta;
            delta_old[0] = delta;

            update_device_timestep(cached, delta, order);
            update_source_time(cached, time);
            fill_integrator_context(ckt, time, delta_old, order, firsttime);

            SimOptions tran_opts = ckt.options;
            // dctran.c passes CKTtranMaxIter (ITL4) to NIiter, and ngspice 47
            // NIiter raises any budget below 100 to 100 (niiter.c:38).
            tran_opts.max_iter = std::max(ckt.options.itl4, 100);
            auto nr = newton_solve(ckt, *solver, solution, tran_opts, newton_workspace);
            if (firsttime && ckt.num_states() > 0) {
                // MODEINITTRAN initializes charge/current history in state1.
                // Seed deeper history after each first-point load, as
                // dctran.c:712-717 does.
                const auto ns = ckt.num_states();
                std::copy_n(ckt.state1(), ns, ckt.state2());
                std::copy_n(ckt.state1(), ns, ckt.state3());
            }

            if (!nr.converged) {
                // No convergence: back out the time, cut delta by 8 and the
                // order to 1 (dctran.c:723-740).
                if (ckt.options.verbose)
                    std::cerr << "[tran] NEWTON FAIL t=" << time << " delta=" << delta << "\n";
                time = time - delta;
                ++rejected;
                delta = delta / 8;
                order = 1;
            } else {
                total_newton_iters += nr.iterations;
                // No truncation check on the first time point.
                if (firsttime) {
                    firsttime = false;
                    break;
                }
                double newdelta = ckt_trunc(ckt, cached, solution, delta);
                if (newdelta > .9 * delta) {
                    // Accepted. At order 1 try order 2: its proposal becomes
                    // the next delta even when it is too small to keep the
                    // higher order (dctran.c:817-835).
                    if (order == 1 && max_order > 1) {
                        order = 2;
                        ckt.integrator_ctx.order = order;
                        newdelta = ckt_trunc(ckt, cached, solution, delta);
                        if (newdelta <= 1.05 * delta) order = 1;
                        ckt.integrator_ctx.order = order;
                    }
                    delta = newdelta;
                    break;
                }
                // Truncation error too large: redo the step with the new delta.
                if (ckt.options.verbose)
                    std::cerr << "[tran] LTE REJECT t=" << time << " delta=" << delta
                              << " newdelta=" << newdelta << "\n";
                time = time - delta;
                ++rejected;
                delta = newdelta;
            }

            // Neither failure restores the solution: dctran.c leaves
            // CKTrhsOld as NIiter left it, so the retry's first load reads
            // the last iterate of the failed or rejected attempt, not the
            // last accepted point. newton_solve leaves that iterate in
            // `solution` on every return.

            // Newton and truncation failures alike: the first delta at or
            // below delmin is raised to delmin; a second one ends the run.
            if (delta <= delmin) {
                if (olddelta > delmin) {
                    delta = delmin;
                } else {
                    char message[160];
                    std::snprintf(message, sizeof message,
                                  "Timestep too small at t=%.17g, timestep = %.17g",
                                  time, delta);
                    return fail("Timestep too small", message, delta);
                }
            }
        }

        // nextTime (dctran.c:355-447): accept the point.
        const double accepted_delta = delta_old[0];
        ckt.rotate_state();
        accept_pulse_breakpoints(cached, time, breaks, min_break, ckt_break);
        // traacct.c spaces the delay history by CKTminBreak.
        accept_step_on_devices(cached, time, solution, ckt.integrator_ctx, breaks, min_break);
        // A breakpoint the accepted time has passed is outdated.
        if (time > breaks[0]) breaks.clr_break();

        // SOA (Safe Operating Area) checking — informational, once per device
        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            if (soa_warned[d]) continue;
            const auto& dev = ckt.devices()[d];
            auto soa = dev->check_soa(solution);
            if (!soa.ok) {
                std::fprintf(stderr, "Warning: SOA violation in %s: %s = %g (limit %g)\n",
                             dev->name().c_str(), soa.param_name,
                             soa.value, soa.limit);
                soa_warned[d] = 1;
            }
        }
        ckt_break = false;

        if (interp) {
            // Interpolated uniform grid output (.option interp)
            interpolate_and_store_outputs(time, accepted_delta, tstep, tstop,
                                          n, solution, sol_prev,
                                          next_output_index, store_point);
            // outitf.c InterpPlotAdd also writes a point that is exactly the
            // final time.
            if (time == tstop &&
                (tran_result.time.empty() || tran_result.time.back() < tstop))
                store_point(tstop, solution);
        } else if (time >= tstart) {
            // Raw adaptive timestep output (default), CKTdump at CKTtime.
            store_point(time, solution);
        }
        sol_prev = solution;

        // The run ends when CKTtime is within 100 ULPs of the final time.
        finished = almost_equal_ulps(time, tstop, 100);
    }

    // ---------------------------------------------------------------
    // 6. Clean up
    // ---------------------------------------------------------------
    cleanup_transient_devices(ckt);
    flush_points();
    // DCtran leaves CKTrhsOld at the last accepted point.
    ckt.set_job_rhs_old(solution);

    tran_result.rejected_steps = rejected;

    auto t_end = std::chrono::steady_clock::now();
    tran_result.status.converged = true;
    tran_result.status.iterations = total_newton_iters;
    tran_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();

    return tran_result;
}

TransientResult solve_transient(Circuit& ckt, double tstep, double tstop,
                                const TransientOptions& opts) {
    if (opts.ic_from) {
        for (const auto& [key, val] : opts.ic_from->node_voltages) {
            if (key.size() > 3 && key.front() == 'v' && key[1] == '(') {
                std::string node_name = key.substr(2, key.size() - 3);
                int32_t idx = ckt.node_index(node_name);
                if (idx >= 0) {
                    ckt.ic[NodeId{idx}] = val;
                }
            }
        }
    }
    return solve_transient(ckt, tstep, tstop, opts.uic, opts.tstart, opts.tmax);
}

} // namespace neospice
