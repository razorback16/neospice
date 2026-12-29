// Helpers of the transient drivers (core/transient.cpp, the analog loop, and
// core/transient_events.cpp, the event transient), moved unchanged from
// file-local statics of transient.cpp so that both drivers use the same code.
#pragma once

#include "core/circuit.hpp"
#include "core/transient.hpp"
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
#include "core/ngspice_vectors.hpp"
#include "core/ni_comcof.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace neospice {

// The event transient (core/transient_events.cpp): solve_transient's
// branch for a circuit with XSPICE event instances.
TransientResult solve_transient_events(Circuit& ckt, double tstep, double tstop, bool uic,
                                       double tstart, double tmax);

namespace tran_detail {

// ===================================================================
// Named constants
// ===================================================================

/// ngspice 47 traninit.c: CKTdelmin = 1e-11 * CKTmaxStep
inline constexpr double kMinTimeStepRatio = 1e-11;

// CKTmode bits (ngspice cktdefs.h)

// ===================================================================
// Small utility functions
// ===================================================================

inline std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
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
inline ExtractionSlots build_extraction_slots(const Circuit& ckt, int32_t num_nodes,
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
        else if (dev->ngspice_device_type() == NgspiceDeviceType::soi3)
            add_slot(dev->branch_index(), dev->branch_current_key());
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
        } else {
            for (const auto& [suffix, br] : dev->published_port_currents())
                add_slot(br, dev->branch_current_key(suffix));
        }
    }
    // The MIFsetup branches of the XSPICE MIF devices of an analog-only
    // circuit under their raw-file labels: i(<name>), v(<name>#ibranch_<c>_<p>)
    // (core/ngspice_vectors.hpp hybrid_result_vectors), as the DC sweep and
    // AC results key them.
    if (!ckt.has_event_instances()) {
        for (const HybridResultVector& hv : hybrid_result_vectors(ckt)) {
            if (hv.voltage)
                slots.v_slots.push_back({hv.key, hv.equation});
            else
                add_slot(hv.equation, hv.key);
        }
    }

    return slots;
}

// ===================================================================
// Helper: Enable transient mode and set integration method on devices
// ===================================================================
inline void enable_transient_on_devices(Circuit& ckt, double tstep, bool use_gear) {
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
        } else {
            dev->start_transient();
        }
    }
}

// ===================================================================
// Helper: Initialize DC state on reactive devices and apply UIC overrides
// ===================================================================
inline void initialize_device_dc_state(Circuit& ckt, std::vector<double>& solution,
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
inline void resolve_source_defaults(Circuit& ckt, double tstep, double tstop) {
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
inline void update_device_timestep(Circuit& ckt, double dt, int order = 1) {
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
inline void update_source_time(Circuit& ckt, double t) {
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
inline void fill_integrator_context(Circuit& ckt, double time, const double* delta_old,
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
        gear_coefficients(ckt.integrator_ctx);
        ckt.integrator_ctx.xmu_ratio = 0.0;  // Gear: no previous-derivative term
    }
}

// ===================================================================
// Helper: Clean up transient state on all devices
// ===================================================================
inline void cleanup_transient_devices(Circuit& ckt) {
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
    // V and I sources in CKTaccept order, in a circuit with random sources
    // only: they draw from one generator, so their order counts.
    std::vector<Device*> ordered_sources;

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
        if (ckt.random_generator())
            for (Device* dev : ckt.device_load_order())
                if (dynamic_cast<VSource*>(dev) || dynamic_cast<ISource*>(dev))
                    ordered_sources.push_back(dev);
    }
};

// ===================================================================
// Helper: Interpolate solution and store output points
// ===================================================================
inline void interpolate_and_store_outputs(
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

inline void update_device_timestep(const CachedDevicePtrs& c, double dt, int order = 1) {
    for (auto* cap : c.caps) { cap->set_transient(dt); cap->set_integrator_order(order); }
    for (auto* ind : c.inds) { ind->set_transient(dt); ind->set_integrator_order(order); }
}

inline void update_source_time(const CachedDevicePtrs& c, double t) {
    for (auto* vs : c.vsrc) vs->set_time(t);
    for (auto* is : c.isrc) is->set_time(t);
    for (auto* bs : c.asrc) bs->set_time(t);
}

// `at_break` is ngspice's CKTbreak: true at t = 0 and when the accepted step
// was cut to land on a breakpoint. ngspice 47 VSRCaccept ignores it;
// ISRCaccept only schedules PULSE corners when it is set. Each request goes
// through CKTsetBreak at the accepted time `t`. Returns false when a random
// source requests a breakpoint in the past, which ends the ngspice 47 run.
inline bool accept_pulse_breakpoints(const CachedDevicePtrs& c, double t,
                                      BreakpointTable& breaks, double min_break,
                                      bool at_break) {
    if (!c.ordered_sources.empty()) {
        const RandomWaveform::SetBreak set_break = [&](double next) {
            if (t > next && !almost_equal_ulps(next, t, 3)) return 1;
            breaks.set_break(next, t);
            return 0;
        };
        for (Device* dev : c.ordered_sources) {
            std::optional<double> next;
            if (auto* vs = dynamic_cast<VSource*>(dev)) {
                if (vs->accept_random(t, min_break, set_break)) return false;
                next = vs->accept_pulse_breakpoint(t, min_break);
            } else if (auto* is = dynamic_cast<ISource*>(dev)) {
                if (is->accept_random(t, at_break, set_break)) return false;
                next = is->accept_pulse_breakpoint(t, min_break, at_break);
            }
            if (next) breaks.set_break(*next, t);
        }
        return true;
    }
    for (auto* source : c.vsrc)
        if (const auto next = source->accept_pulse_breakpoint(t, min_break))
            breaks.set_break(*next, t);
    for (auto* source : c.isrc)
        if (const auto next = source->accept_pulse_breakpoint(t, min_break, at_break))
            breaks.set_break(*next, t);
    return true;
}

inline void accept_step_on_devices(const CachedDevicePtrs& c, double t,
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
inline double ckt_trunc(const Circuit& ckt, const CachedDevicePtrs& c,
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
} // namespace tran_detail
} // namespace neospice
