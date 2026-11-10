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
#include "core/newton.hpp"
#include "core/convergence.hpp"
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
// Named constants — replace magic numbers with descriptive names
// ===================================================================

/// Initial dt = min(tstop/100, tstep) / 10  (ngspice dctran.c:134)
constexpr double kInitialStopDivisor = 100.0;
constexpr double kInitialStepDivisor = 10.0;

/// Maximum dt: transient_max_step() (ngspice traninit.c)

/// Minimum dt = max_step * kMinTimeStepRatio
constexpr double kMinTimeStepRatio = 1e-11;

/// Safety iteration cap for the main transient loop
constexpr int kMaxTransientIterations = 500000;

/// Steps to settle after a source breakpoint before enabling global LTE
constexpr int kBreakpointSettleSteps = 3;

/// Value indicating "no recent breakpoint" (sentinel for steps_after_bp)
constexpr int kNoRecentBreakpoint = 1000;

/// Factor by which dt is reduced on Newton failure (ngspice dctran.c ~802)
constexpr double kNewtonFailureDtFactor = 8.0;

/// Threshold for device LTE rejection: reject if device_dt < dt * kDeviceLteRejectRatio
constexpr double kDeviceLteRejectRatio = 0.9;

/// Maximum dt growth factor per accepted step
constexpr double kMaxDtGrowthFactor = 2.0;

/// Minimum steps before global LTE proposal is used in next-dt computation
constexpr int kGlobalLteMinStepsAfterBp = 4;

/// Minimum number of accepted steps before LTE evaluation starts
constexpr int kLteMinStepCount = 2;

// CKTmode bits (ngspice cktdefs.h)

// ===================================================================
// Small utility functions
// ===================================================================

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

// Classify a source function as HARD or SOFT breakpoint type.
// HARD: PULSE, EXP, PWL (sharp edges / corners)
// SOFT: SIN, AM, SFFM (smooth zero-crossings / envelope crossings)
static TimeStepController::BreakpointType classify_source(SourceFunction func) {
    switch (func) {
    case SourceFunction::SIN:
    case SourceFunction::AM:
    case SourceFunction::SFFM:
        return TimeStepController::BreakpointType::SOFT;
    default:
        return TimeStepController::BreakpointType::HARD;
    }
}

// Collect fixed source corners. PULSE and PWL schedule their next corner at
// acceptance, as ngspice 47 VSRCaccept/ISRCaccept do.
static void collect_breakpoints(Circuit& ckt, TimeStepController& ctrl, double tstop) {
    for (auto& dev : ckt.devices()) {
        if (auto* vs = dynamic_cast<VSource*>(dev.get())) {
            if (vs->source_function() == SourceFunction::PULSE ||
                vs->source_function() == SourceFunction::PWL) continue;
            auto type = classify_source(vs->source_function());
            auto bps = vs->get_breakpoints(0.0, tstop);
            for (double bp : bps) ctrl.add_source_breakpoint(bp, type);
        } else if (auto* is = dynamic_cast<ISource*>(dev.get())) {
            if (is->source_function() == SourceFunction::PULSE ||
                is->source_function() == SourceFunction::PWL) continue;
            auto type = classify_source(is->source_function());
            auto bps = is->get_breakpoints(0.0, tstop);
            for (double bp : bps) ctrl.add_source_breakpoint(bp, type);
        }
    }
}

// ===================================================================
// Helper: Compute DC operating point
// ===================================================================
// Tries Newton, then gmin stepping, source stepping, pseudo-transient.
// Returns the converged solution; throws SimulationError on failure.
static void compute_dc_operating_point(Circuit& ckt, ISolver& solver,
                                       std::vector<double>& solution,
                                       int& total_newton_iters, bool uic) {
    // Initial guess: zeros + .nodeset hints; .ic as fallback for unpinned nodes.
    const int32_t n = ckt.num_vars();
    std::vector<char> pinned(n, 0);
    for (auto& [node_id, value] : ckt.nodeset) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n) {
            solution[node_idx] = value;
            pinned[node_idx] = 1;
        }
    }
    for (auto& [node_id, value] : ckt.ic) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n && (uic || !pinned[node_idx])) {
            solution[node_idx] = value;
        }
    }

    // ngspice 47 CKTic (cktic.c): CKTrhs holds zeros, then each node's
    // .nodeset and .ic value, which is what `solution` holds now. Under
    // MODEUIC it then calls DEVsetic for every device, before the one UIC
    // load below, so device initial conditions not given on the card take
    // their values from these node voltages.
    if (uic) {
        std::vector<double> ckt_rhs(static_cast<std::size_t>(n) + 1, 0.0);
        std::copy(solution.begin(), solution.begin() + n, ckt_rhs.begin() + 1);
        for (auto& dev : ckt.devices())
            dev->set_uic_initial_conditions(ckt_rhs.data());
    }

    // DC preamble — the transient initial operating point uses MODETRANOP
    // (0x20), NOT the full MODEDC mask (0x70) or MODEDCOP (0x10).
    ckt.integrator_ctx.mode = MODETRANOP_BIT | MODEINITJCT_BIT |
                              (uic ? MODEUIC_BIT : 0);
    auto result = newton_solve(ckt, solver, solution, ckt.options);
    if (result.converged) {
        total_newton_iters += result.iterations;
        ckt.options.diag_gmin = ckt.options.gshunt;
        return;
    }

    result = gmin_stepping(ckt, solver, solution, ckt.options,
                           MODETRANOP_BIT | MODEINITJCT_BIT,
                           MODETRANOP_BIT | MODEINITFLOAT_BIT);
    if (result.converged) {
        total_newton_iters += result.iterations;
        ckt.options.diag_gmin = ckt.options.gshunt;
        return;
    }

    ckt.integrator_ctx.mode = MODETRANOP_BIT | MODEINITJCT_BIT;
    result = source_stepping(ckt, solver, solution, ckt.options);
    if (result.converged) {
        total_newton_iters += result.iterations;
        ckt.options.diag_gmin = ckt.options.gshunt;
        return;
    }

    ckt.integrator_ctx.mode = MODETRANOP_BIT | MODEINITJCT_BIT;
    result = pseudo_transient(ckt, solver, solution, ckt.options);
    if (ckt.options.verbose)
        std::fprintf(stderr, "[dc] Pseudo-transient %s (%d iters)\n",
                     result.converged ? "converged" : "failed", result.iterations);
    if (result.converged) {
        total_newton_iters += result.iterations;
        ckt.options.diag_gmin = ckt.options.gshunt;
        return;
    }

    SimStatus dc_fail_status;
    dc_fail_status.converged = false;
    dc_fail_status.residual = result.residual;
    dc_fail_status.worst_node_idx = result.worst_node_idx;
    throw SimulationError("DC operating point failed to converge", dc_fail_status);
}

// ===================================================================
// Helper: Apply .ic overrides to solution vector
// ===================================================================
static void apply_ic_overrides(Circuit& ckt, std::vector<double>& solution) {
    const int32_t n = ckt.num_vars();
    for (auto& [node_id, value] : ckt.ic) {
        int32_t node_idx = static_cast<int32_t>(node_id);
        if (node_idx >= 0 && node_idx < n)
            solution[node_idx] = value;
    }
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
static void fill_integrator_context(Circuit& ckt, double dt, int step_count,
                                    const TimeStepController& ctrl,
                                    double prev_prev_dt) {
    bool first_step = (step_count == 0);
    int cur_order = ctrl.order();
    ckt.integrator_ctx.order = cur_order;
    ckt.integrator_ctx.delta = dt;
    ckt.integrator_ctx.current_time = ctrl.current_time() + dt;
    ckt.integrator_ctx.delta_old[0] = dt;
    ckt.integrator_ctx.delta_old[1] = ctrl.prev_dt();
    ckt.integrator_ctx.delta_old[2] = prev_prev_dt;
    ckt.integrator_ctx.mode = (ckt.integrator_ctx.mode & MODEUIC_BIT) |
        MODETRAN_BIT | (first_step ? MODEINITTRAN_BIT : MODEINITPRED_BIT);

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
        double h_old = ctrl.prev_dt();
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
// Helper: Evaluate global and device LTE; return whether step is accepted.
// On rejection, sets proposed_dt_out to the suggested next timestep.
// ===================================================================
static bool evaluate_lte(Circuit& ckt, const CachedDevicePtrs& cached,
                         TimeStepController& ctrl,
                         const std::vector<double>& solution,
                         const std::vector<double>& sol_prev,
                         const std::vector<double>& sol_prev2,
                         int32_t num_nodes, double dt, double dt_min,
                         int step_count, int steps_after_bp,
                         double& device_dt_out) {
    bool accepted = true;

    // Device-specific LTE for step rejection (matches ngspice CKTtrunc).
    device_dt_out = 1e30;
    // step_count excludes the candidate being checked. ngspice skips only
    // the first timepoint, then evaluates device LTE on the second candidate.
    if (step_count + 1 >= kLteMinStepCount) {
        for (const Device* dev : cached.trunc)
            device_dt_out = std::min(device_dt_out,
                dev->compute_trunc(ckt.integrator_ctx, ckt.options));
        for (auto* tl : cached.tline)
            device_dt_out = std::min(device_dt_out,
                tl->trunc_timestep(ckt.integrator_ctx, solution));
        for (auto* ltl : cached.ltline)
            device_dt_out = std::min(device_dt_out,
                ltl->trunc_timestep(ckt.integrator_ctx, solution));
        device_dt_out = std::min(kMaxDtGrowthFactor * dt, device_dt_out);
        if (device_dt_out < dt * kDeviceLteRejectRatio && dt > dt_min * 1.01) {
            accepted = false;
            ctrl.record_rejection();
            ctrl.set_dt(dt);
        }
    }

    // Global node-voltage LTE — gated only on .option newtrunc.
    // When enabled: proposal-only (never rejects when devices provide LTE).
    // When disabled: no global voltage LTE at all (ngspice default behavior).
    bool has_device_lte = (device_dt_out < 1e29);
    if (ckt.options.newtrunc &&
        step_count >= kLteMinStepCount && steps_after_bp >= kBreakpointSettleSteps) {
        ctrl.set_dt(dt);
        bool global_ok = ctrl.evaluate_step(solution, sol_prev, sol_prev2,
                                            num_nodes, ckt.options);
        if (!global_ok && !has_device_lte && accepted) {
            if (dt > dt_min * 1.01) {
                accepted = false;
            }
        }
    }

    return accepted;
}

// ===================================================================
// Helper: Interpolate solution and store output points
// ===================================================================
static void interpolate_and_store_outputs(
    const TimeStepController& ctrl, double dt,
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
        if (next_output_time > ctrl.current_time() + 1e-18 ||
            next_output_time > tstop)
            break;
        if (std::abs(ctrl.current_time() - next_output_time) < 1e-18) {
            // Landed exactly on output point
            store_point(next_output_time, solution);
        } else {
            // Linear output interpolation between accepted steps, as in ngspice.
            double alpha = (next_output_time - (ctrl.current_time() - dt)) / dt;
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
// ISRCaccept only schedules PULSE corners when it is set.
static void accept_pulse_breakpoints(const CachedDevicePtrs& c,
                                      TimeStepController& ctrl, double min_break,
                                      bool at_break) {
    const double t = ctrl.current_time();
    for (auto* source : c.vsrc)
        if (const auto next = source->accept_pulse_breakpoint(t, min_break))
            ctrl.add_source_breakpoint(*next);
    for (auto* source : c.isrc)
        if (const auto next = source->accept_pulse_breakpoint(t, min_break, at_break))
            ctrl.add_source_breakpoint(*next);
}

static void accept_step_on_devices(const CachedDevicePtrs& c, double t,
                                   const std::vector<double>& solution,
                                   const IntegratorCtx& ctx,
                                   TimeStepController& ctrl, double min_break) {
    for (auto* cap : c.caps) cap->accept_step_from_solution(solution);
    for (auto* ind : c.inds) ind->accept_step_from_solution(solution);
    for (auto* tl : c.tline)
        if (const auto bp = tl->accept_step(t, solution, ctx, min_break))
            ctrl.add_source_breakpoint(*bp);
    for (auto* ltl : c.ltline)
        if (const auto bp = ltl->accept_step(t, solution, ctx.options->reltol,
                                             ctx.options->abstol))
            ctrl.add_source_breakpoint(*bp);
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
    std::vector<double> solution(n, 0.0);
    auto dc_solver = make_solver(ckt.num_vars(), ckt.is_linear());
    dc_solver->symbolic(ckt.pattern());
    try {
        compute_dc_operating_point(ckt, *dc_solver, solution, total_newton_iters, uic);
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

    // Apply .ic overrides
    apply_ic_overrides(ckt, solution);

    // ---------------------------------------------------------------
    // 2. Prepare result storage
    // ---------------------------------------------------------------
    TransientResult tran_result;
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

    // UIC has no solved t=0 operating point. Like ngspice, start its output
    // with the first accepted transient step.
    if (!uic) store_point(0.0, solution);

    // Resolve PULSE/SIN default parameters before breakpoint collection
    resolve_source_defaults(ckt, tstep, tstop);

    // ---------------------------------------------------------------
    // 4. Set up timestep controller
    // ---------------------------------------------------------------
    // ngspice 47 traninit.c: CKTmaxStep from TMAX, TSTEP or (TSTOP-TSTART)/50,
    // then CKTdelmin = 1e-11 * CKTmaxStep.
    const double max_step = transient_max_step(tstep, tstop, tstart, tmax,
                                               ckt.options.nostepsizelimit);
    const double dt_min = max_step * kMinTimeStepRatio;
    const double dt_max = max_step;

    TimeStepController ctrl;
    // CKTminBreak is `.options minbreak` (cktdojob.c). When it is zero the
    // reference XSPICE build sets it to 10*delmin (dctran.c:161-164).
    const double min_break = ckt.options.minbreak != 0.0 ? ckt.options.minbreak
                                                         : 10.0 * dt_min;
    ctrl.init(tstep, tstop, max_step, min_break);
    collect_breakpoints(ckt, ctrl, tstop);
    // dctran.c sets CKTbreak before accepting the t = 0 point.
    accept_pulse_breakpoints(cached, ctrl, min_break, true);
    // CKTbreak for the step being attempted. ngspice sets it once per accepted
    // point, when the next delta is cut to a breakpoint; a rejected retry keeps it.
    bool ckt_break = false;
    bool ckt_break_pending = true;

    const bool interp = ckt.options.interp;
    // Like ngspice outitf.c, interpolation changes output only. It must not
    // add solver breakpoints or implicitly enable a different LTE controller.

    // History for LTE — ring buffer of 3 vectors (pointer rotation instead of 3 copies)
    std::vector<double> hist_buf0 = solution;
    std::vector<double> hist_buf1 = solution;
    std::vector<double> hist_buf2 = solution;
    std::vector<double>* sol_prev  = &hist_buf0;
    std::vector<double>* sol_prev2 = &hist_buf1;
    std::vector<double>* sol_prev3 = &hist_buf2;
    size_t next_output_index = 1;  // only used in interp mode
    int step_count = 0;

    // ---------------------------------------------------------------
    // 5. Adaptive time-stepping loop
    // ---------------------------------------------------------------
    // ngspice dctran.c:134: delta = MIN(finalTime/100, step) / 10
    double dt = std::min(tstop / kInitialStopDivisor, tstep) / kInitialStepDivisor;
    ckt.integrator_ctx.integrate_method = use_gear ? 1 : 0;

    double saved_delta = dt;
    int steps_after_bp = kNoRecentBreakpoint;

    // ngspice dctran.c:548-577: t=0 is always the first breakpoint,
    // clamp dt by breakpoint gap and reduce further for firsttime.
    // Use ngspice's CKTsaveDelta initial value (finalTime/50, dctran.c:317)
    // instead of our already-reduced dt; this prevents the formula from
    // double-reducing dt when dt < bp_gap (as in the CMOS inverter circuit).
    {
        double bp_gap = ctrl.next_breakpoint_gap();
        double init_save_delta = tstop / 50.0;  // ngspice dctran.c:317
        dt = std::min(dt, 0.1 * std::min(init_save_delta, bp_gap));
        dt /= 10;  // firsttime reduction also applies without source breakpoints
        dt = std::max(dt, dt_min * 2.0);
    }
    saved_delta = dt;
    // ngspice dctran.c adds a startup breakpoint at CKTstep under UIC after
    // choosing the initial delta. It applies even to a constant linear circuit.
    if (uic) ctrl.add_source_breakpoint(tstep);
    // dctran.c initializes CKTdeltaOld to maxStep before shifting in the
    // first candidate. Keep older intervals independent of startup reduction.
    ctrl.set_prev_dt(max_step);
    double prev_prev_dt = max_step;

    int total_iterations = 0;
    bool loop_converged = true;  // set false if we break due to no_throw failure
    bool tried_delmin = false;   // ngspice: one last try at dt_min before aborting
    // Throttle: one SOA warning per device per simulation.
    std::vector<char> soa_warned(ckt.devices().size(), 0);

    while (ctrl.current_time() < tstop) {
        if (++total_iterations > kMaxTransientIterations) {
            SimStatus iter_fail_status;
            iter_fail_status.converged = false;
            iter_fail_status.iterations = total_newton_iters;
            iter_fail_status.elapsed_seconds = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - t_start).count();
            if (!ckt.options.no_throw) {
                throw SimulationError(
                    "Transient exceeded " + std::to_string(kMaxTransientIterations) +
                    " iterations at t=" + std::to_string(ctrl.current_time()) +
                    " step_count=" + std::to_string(step_count) +
                    " dt=" + std::to_string(dt) +
                    " order=" + std::to_string(ctrl.order()) +
                    " steps_after_bp=" + std::to_string(steps_after_bp),
                    iter_fail_status);
            }
            // no_throw: break out of loop with partial results
            loop_converged = false;
            break;
        }

        // Clamp dt to bounds and breakpoints
        ctrl.discard_reached_breakpoints();
        dt = std::min(dt, dt_max);
        dt = std::max(dt, dt_min);
        double unclamped_dt = dt;
        bool hits_breakpoint = false;
        dt = ctrl.clamp_to_breakpoint(dt, &hits_breakpoint);
        if (ckt_break_pending) {
            ckt_break = hits_breakpoint;
            ckt_break_pending = false;
        }
        if (dt < unclamped_dt - 1e-18)
            saved_delta = unclamped_dt;
        dt = ctrl.clamp_to_end(dt);
        if (!std::isfinite(dt) || dt <= 0.0 ||
            ctrl.current_time() + dt <= ctrl.current_time()) {
            cleanup_transient_devices(ckt);
            SimStatus failure;
            failure.converged = false;
            failure.iterations = total_newton_iters;
            failure.min_timestep = dt;
            failure.elapsed_seconds = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - t_start).count();
            failure.warnings.push_back("Transient timestep cannot advance time");
            if (!ckt.options.no_throw)
                throw SimulationError(failure.warnings.back(), failure);
            flush_points();
            tran_result.status = failure;
            tran_result.rejected_steps = ctrl.rejected_count();
            return tran_result;
        }

        double t = ctrl.current_time() + dt;

        // Prepare devices and integrator for this timestep
        update_device_timestep(cached, dt, ctrl.order());
        update_source_time(cached, t);
        fill_integrator_context(ckt, dt, step_count, ctrl, prev_prev_dt);

        // Newton-Raphson solve
        SimOptions tran_opts = ckt.options;
        // dctran.c passes CKTtranMaxIter (ITL4) to NIiter, and ngspice 47
        // NIiter raises any budget below 100 to 100 (niiter.c:38).
        tran_opts.max_iter = std::max(ckt.options.itl4, 100);
        auto nr = newton_solve(ckt, *solver, solution, tran_opts, newton_workspace);
        if (step_count == 0 && ckt.num_states() > 0) {
            // MODEINITTRAN initializes charge/current history in state1.
            // Seed deeper history after that first load, as dctran.c does;
            // the DC seed above predates transient-only charge evaluation.
            const auto ns = ckt.num_states();
            std::copy_n(ckt.state1(), ns, ckt.state2());
            std::copy_n(ckt.state1(), ns, ckt.state3());
        }
        if (!nr.converged) {
            if (ckt.options.verbose)
                std::cerr << "[tran] NEWTON FAIL sc=" << step_count << " dt=" << dt << " t=" << t << "\n";
            dt /= kNewtonFailureDtFactor;
            ctrl.set_order(1);  // ngspice: drop to backward Euler on Newton failure
            if (dt < dt_min) {
                if (!tried_delmin) {
                    dt = dt_min;
                    tried_delmin = true;
                } else {
                    cleanup_transient_devices(ckt);
                    SimStatus nr_fail_status;
                    nr_fail_status.converged = false;
                    nr_fail_status.iterations = total_newton_iters;
                    nr_fail_status.min_timestep = dt;
                    nr_fail_status.elapsed_seconds = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - t_start).count();
                    if (!ckt.options.no_throw) {
                        throw SimulationError("Transient failed to converge at t=" + std::to_string(t),
                                              nr_fail_status);
                    }
                    flush_points();
                    tran_result.rejected_steps = ctrl.rejected_count();
                    tran_result.status = nr_fail_status;
                    return tran_result;
                }
            }
            solution = *sol_prev;   // restore last accepted solution
            continue;
        }
        // newton_solve modifies solution in-place; no copy needed
        total_newton_iters += nr.iterations;

        // Evaluate LTE — reject step if error too large
        double device_dt = 1e30;
        bool accepted = evaluate_lte(ckt, cached, ctrl, solution, *sol_prev, *sol_prev2,
                                     num_nodes, dt, dt_min, step_count, steps_after_bp,
                                     device_dt);
        if (!accepted) {
            if (ckt.options.verbose)
                std::cerr << "[tran] LTE REJECT sc=" << step_count << " dt=" << dt << " proposed=" << ctrl.proposed_dt() << "\n";
            solution = *sol_prev;
            double proposed = ctrl.proposed_dt();
            if (device_dt < proposed)
                proposed = device_dt;
            dt = std::max(proposed, dt_min);
            continue;
        }

        // Accept step — advance controller
        double accepted_dt = dt;
        prev_prev_dt = ctrl.prev_dt();
        ctrl.set_prev_dt(dt);
        ctrl.advance(dt);
        // Register the following corner before selecting the restart step,
        // which is bounded by the distance to that next corner.
        accept_pulse_breakpoints(cached, ctrl, min_break, ckt_break);
        ckt_break_pending = true;
        ctrl.discard_reached_breakpoints();
        ctrl.set_dt(dt);
        step_count++;
        tried_delmin = false;
        if (steps_after_bp < kNoRecentBreakpoint) ++steps_after_bp;

        // Apply the restart bound to the final next-step proposal. Applying it
        // here to dt alone lets the growth proposal below double it again.
        double restart_dt_limit = 1e30;
        // After crossing a source breakpoint: limit the next dt and drop order
        if (ctrl.crossed_source_breakpoint() && step_count > 2) {
            steps_after_bp = 0;
            ctrl.set_order(1);  // ngspice: CKTorder = 1 at breakpoints (dctran.c:548)
            double bp_gap = ctrl.next_breakpoint_gap();
            double scale = ckt.options.restart_step_scale;
            if (ctrl.last_bp_type() == TimeStepController::BreakpointType::SOFT) {
                scale = std::sqrt(scale);
            }
            restart_dt_limit = std::max(scale * std::min(saved_delta, bp_gap),
                                        dt_min * 2.0);
        }

        // LTE-conditioned order promotion (ngspice 47 dctran.c:822-833). After
        // a Newton-failure cut ngspice tries order 2 again on the very next
        // accepted point; it has no cool-down.
        // ngspice applies the breakpoint order reduction after considering
        // promotion for the accepted step. Do not immediately undo that
        // reduction: the first step after the corner must use backward Euler.
        if (ctrl.order() == 1 && ckt.options.maxord > 1 && step_count >= 2 &&
            !ctrl.crossed_source_breakpoint()) {
            ckt.integrator_ctx.order = 2;
            double device_dt_order2 = 1e30;
            for (const Device* dev : cached.trunc)
                device_dt_order2 = std::min(device_dt_order2,
                    dev->compute_trunc(ckt.integrator_ctx, ckt.options));
            for (auto* tl : cached.tline)
                device_dt_order2 = std::min(device_dt_order2,
                    tl->trunc_timestep(ckt.integrator_ctx, solution));
            for (auto* ltl : cached.ltline)
                device_dt_order2 = std::min(device_dt_order2,
                    ltl->trunc_timestep(ckt.integrator_ctx, solution));
            // CKTtrunc's speculative order-two proposal becomes the next
            // interval even when its size is insufficient to promote order.
            device_dt = device_dt_order2;
            if (device_dt_order2 > 1.05 * dt) {
                ctrl.set_order(2);
            }
            ckt.integrator_ctx.order = ctrl.order();
        }

        // Rotate state history ring and accept on devices
        ckt.rotate_state();
        // traacct.c spaces the delay history by CKTminBreak.
        accept_step_on_devices(cached, ctrl.current_time(), solution,
                               ckt.integrator_ctx, ctrl, min_break);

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

        if (interp) {
            // Interpolated uniform grid output (.option interp)
            interpolate_and_store_outputs(ctrl, accepted_dt, tstep, tstop,
                                          n, solution, *sol_prev,
                                          next_output_index, store_point);
            // ngspice also emits the final accepted point when tstop is not
            // an integer multiple of the requested output interval.
            if (ctrl.current_time() == tstop &&
                (tran_result.time.empty() || tran_result.time.back() < tstop))
                store_point(tstop, solution);
        } else {
            // Raw adaptive timestep output (default)
            store_point(ctrl.current_time(), solution);
        }

        // Rotate ring buffer: oldest buffer gets current solution (1 copy instead of 3)
        {
            std::vector<double>* tmp = sol_prev3;
            *tmp = solution;
            sol_prev3 = sol_prev2;
            sol_prev2 = sol_prev;
            sol_prev = tmp;
        }

        // Propose next dt from device and global LTE
        if (step_count >= kLteMinStepCount) {
            double proposed = device_dt;
            if (ckt.options.newtrunc && steps_after_bp >= kGlobalLteMinStepsAfterBp) {
                proposed = std::min(proposed, ctrl.proposed_dt());
            }
            proposed = std::min(proposed, kMaxDtGrowthFactor * dt);
            proposed = std::min(proposed, restart_dt_limit);
            dt = std::max(proposed, dt_min);
        }
    }

    // ---------------------------------------------------------------
    // 6. Clean up
    // ---------------------------------------------------------------
    cleanup_transient_devices(ckt);
    flush_points();

    tran_result.rejected_steps = ctrl.rejected_count();

    auto t_end = std::chrono::steady_clock::now();
    tran_result.status.converged = loop_converged;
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
