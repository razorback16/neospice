/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(niconv.c / niiter.c, convergence aids and GMIN/source stepping) and
derive from the earlier SPICE2G6 (1983) Fortran, tracing to
L. Nagel's SPICE, UC Berkeley ERL Memorandum M382 (1973).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/ni_comcof.hpp"
#include "core/convergence.hpp"
#include "core/circuit.hpp"
#include "core/solver_iface.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/capacitor.hpp"
#include "devices/inductor.hpp"
#include "devices/tline.hpp"
#include "devices/ltra.hpp"
#include "devices/asrc/asrc_device.hpp"
#include "core/ckt_mode.hpp"
#include "core/timestep.hpp"
#include "core/tran_event_hooks.hpp"
#include "event/kernel.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

namespace neospice {

namespace {

struct StateCheckpoint {
    std::vector<double> state0;
    std::vector<double> state1;
    std::vector<double> state2;
    std::vector<double> state3;
};

StateCheckpoint save_state(Circuit& ckt) {
    StateCheckpoint saved;
    const int32_t n = ckt.num_states();
    if (n > 0) {
        saved.state0.assign(ckt.state0(), ckt.state0() + n);
        saved.state1.assign(ckt.state1(), ckt.state1() + n);
        saved.state2.assign(ckt.state2(), ckt.state2() + n);
        saved.state3.assign(ckt.state3(), ckt.state3() + n);
    }
    return saved;
}

void restore_state(Circuit& ckt, const StateCheckpoint& saved) {
    const int32_t n = ckt.num_states();
    if (n <= 0) return;
    std::copy_n(saved.state0.data(), n, ckt.state0());
    std::copy_n(saved.state1.data(), n, ckt.state1());
    std::copy_n(saved.state2.data(), n, ckt.state2());
    std::copy_n(saved.state3.data(), n, ckt.state3());
}

void clear_state(Circuit& ckt) {
    const int32_t n = ckt.num_states();
    if (n <= 0) return;
    std::fill_n(ckt.state0(), n, 0.0);
    std::fill_n(ckt.state1(), n, 0.0);
    std::fill_n(ckt.state2(), n, 0.0);
    std::fill_n(ckt.state3(), n, 0.0);
}

void clear_state0(Circuit& ckt) {
    const int32_t n = ckt.num_states();
    if (n > 0) std::fill_n(ckt.state0(), n, 0.0);
}

void restore_state0(Circuit& ckt, const StateCheckpoint& saved) {
    const int32_t n = ckt.num_states();
    if (n > 0) std::copy_n(saved.state0.data(), n, ckt.state0());
}

// CKTmaxStep during OPtran. The caller's value comes back when OPtran ends
// (optran.c:361-363, 485).
class MaxStepScope {
public:
    MaxStepScope(IntegratorCtx& ctx, double max_step) : ctx_(ctx), saved_(ctx.max_step) {
        ctx.max_step = max_step;
    }
    ~MaxStepScope() { ctx_.max_step = saved_; }
    MaxStepScope(const MaxStepScope&) = delete;
    MaxStepScope& operator=(const MaxStepScope&) = delete;

private:
    IntegratorCtx& ctx_;
    double saved_;
};

void enable_optran_devices(Circuit& ckt, double dt, int method) {
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
            cap->set_transient(dt);
            cap->set_integration_method(method);
            cap->set_integrator_order(1);
        } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
            ind->set_transient(dt);
            ind->set_integration_method(method);
            ind->set_integrator_order(1);
        } else if (auto* tl = dynamic_cast<TransmissionLine*>(dev.get())) {
            tl->set_transient(true);
        } else if (auto* ltl = dynamic_cast<LossyTransmissionLine*>(dev.get())) {
            ltl->set_transient(true);
        } else {
            dev->start_transient();
        }
    }
}

void update_optran_device_timestep(Circuit& ckt, double dt, int order) {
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

void cleanup_optran_devices(Circuit& ckt) {
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
            cap->clear_transient();
        } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
            ind->clear_transient();
        } else if (auto* tl = dynamic_cast<TransmissionLine*>(dev.get())) {
            tl->set_transient(false);
        } else if (auto* ltl = dynamic_cast<LossyTransmissionLine*>(dev.get())) {
            ltl->set_transient(false);
        }
    }
}

void init_optran_device_state(Circuit& ckt, const std::vector<double>& solution) {
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
            cap->init_dc_state(solution);
        } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
            ind->init_dc_state(solution);
        } else if (auto* tl = dynamic_cast<TransmissionLine*>(dev.get())) {
            tl->init_dc_state(solution);
        } else if (auto* ltl = dynamic_cast<LossyTransmissionLine*>(dev.get())) {
            ltl->init_dc_state(solution);
        }
    }
}

// `optime` is OPtran's own time; `ckt_time` is CKTtime, which OPtran never
// advances (see transient_operating_point).
void accept_optran_step(Circuit& ckt, double optime, double ckt_time,
                        double min_break, const std::vector<double>& solution) {
    for (auto& dev : ckt.devices()) {
        if (auto* cap = dynamic_cast<Capacitor*>(dev.get())) {
            cap->accept_step_from_solution(solution);
        } else if (auto* ind = dynamic_cast<Inductor*>(dev.get())) {
            ind->accept_step_from_solution(solution);
        } else if (auto* tl = dynamic_cast<TransmissionLine*>(dev.get())) {
            // TRAaccept stores its delay history at CKTtime and compares it
            // with CKTminBreak. Its breakpoints go to the transient table,
            // not to OPtran's.
            (void)tl->accept_step(ckt_time, solution, ckt.integrator_ctx, min_break);
        } else if (auto* ltl = dynamic_cast<LossyTransmissionLine*>(dev.get())) {
            // LTRAaccept stores the point at CKTtimePoints[CKTtimeIndex],
            // which OPtran fills with optime (optran.c nextTime).
            (void)ltl->accept_step(optime, solution, ckt.options.reltol, ckt.options.abstol);
        } else if (auto* asrc = dynamic_cast<ASRCDevice*>(dev.get())) {
            asrc->expression().accept_idt();
        }
    }
}

// The source part of CKTaccept at an OPtran point (optran.c:449): VSRCaccept
// and ISRCaccept in CKTaccept's order, device types in DEVices[] order and
// then models and instances as CKTload visits them (cktaccept.c:24-35,
// Circuit::device_load_order()). They run at CKTtime, which OPtran never
// advances, with CKTstep = opstepsize (optran.c:363) for the TR and TF
// defaults, CKTbreak as OPtran has it and CKTfinalTime as the analysis has
// it, and they request their breakpoints from the analysis' table through
// CKTsetBreak (`services`). Returns CKTsetBreak's first error, as
// CKTaccept does (vsrcacct.c:139-141, isrcacct.c:115-150).
int accept_optran_source_breaks(const Circuit& ckt, event::AnalogServices& services,
                                double ckt_time, double min_break, bool ckt_break,
                                double op_step) {
    const RandomWaveform::SetBreak set_break = [&](double t) { return services.set_break(t); };
    for (Device* dev : ckt.device_load_order()) {
        std::optional<double> next;
        if (auto* vs = dynamic_cast<VSource*>(dev)) {
            if (const int rc = vs->accept_random(ckt_time, min_break, set_break)) return rc;
            next = vs->accept_pulse_breakpoint(ckt_time, min_break, op_step);
        } else if (auto* is = dynamic_cast<ISource*>(dev)) {
            if (const int rc = is->accept_random(ckt_time, ckt_break, set_break)) return rc;
            next = is->accept_pulse_breakpoint(ckt_time, min_break, ckt_break, op_step);
        }
        if (next) {
            if (const int rc = services.set_break(*next)) return rc;
        }
    }
    return 0;
}

// The same for an analog circuit with random sources: each point of OPtran is
// accepted at a CKTtime of 0, where an RTS source draws new times. The
// requested breakpoints reach the table of DCtran afterwards. A circuit
// without random sources gets the same corners from DCtran's first point.
void accept_optran_random_sources(Circuit& ckt, double ckt_time, double min_break,
                                  double op_step) {
    if (!ckt.random_generator()) return;
    const RandomWaveform::SetBreak set_break = [&](double t) {
        ckt.optran_breaks.push_back(t);
        return 0;
    };
    bool& ckt_break = ckt.integrator_ctx.ckt_break;
    for (Device* dev : ckt.device_load_order()) {
        std::optional<double> next;
        if (auto* vs = dynamic_cast<VSource*>(dev)) {
            vs->accept_random(ckt_time, min_break, set_break);
            next = vs->accept_pulse_breakpoint(ckt_time, min_break, op_step);
        } else if (auto* is = dynamic_cast<ISource*>(dev)) {
            is->accept_random(ckt_time, ckt_break, set_break);
            next = is->accept_pulse_breakpoint(ckt_time, min_break, ckt_break, op_step);
        }
        if (next) ckt.optran_breaks.push_back(*next);
    }
    ckt_break = false;  // optran.c:466
}

void update_optran_source_time(Circuit& ckt, double t) {
    for (auto& dev : ckt.devices()) {
        if (auto* vs = dynamic_cast<VSource*>(dev.get())) {
            vs->set_time(t);
        } else if (auto* is = dynamic_cast<ISource*>(dev.get())) {
            is->set_time(t);
        } else if (auto* asrc = dynamic_cast<ASRCDevice*>(dev.get())) {
            asrc->set_time(t);
        }
    }
}

void fill_optran_integrator_context(Circuit& ckt, double t, double dt,
                                    double prev_dt, double prev_prev_dt,
                                    int order, bool first_step, int method) {

    ckt.integrator_ctx.order = order;
    ckt.integrator_ctx.delta = dt;
    ckt.integrator_ctx.current_time = t;
    ckt.integrator_ctx.delta_old[0] = dt;
    ckt.integrator_ctx.delta_old[1] = prev_dt > 0.0 ? prev_dt : dt;
    ckt.integrator_ctx.delta_old[2] = prev_prev_dt > 0.0 ? prev_prev_dt : ckt.integrator_ctx.delta_old[1];
    ckt.integrator_ctx.integrate_method = method;
    ckt.integrator_ctx.mode = MODETRAN_BIT | (first_step ? MODEINITTRAN_BIT : MODEINITPRED_BIT);

    if (order <= 1) {
        // optran.c initializes CKTag to zero before entering its time loop, but
        // NIcomCof recomputes these backward-Euler coefficients immediately
        // before the first NIiter call.  MODEINITTRAN makes state0 == state1,
        // so the initial companion current is zero while the conductance still
        // regularizes the operating-point matrix.
        ckt.integrator_ctx.ag[0] = 1.0 / dt;
        ckt.integrator_ctx.ag[1] = -1.0 / dt;
        ckt.integrator_ctx.ag[2] = 0.0;
        ckt.integrator_ctx.xmu_ratio = 0.0;
    } else if (method == 0) {
        double xmu = ckt.options.xmu;
        double one_minus_xmu = 1.0 - xmu;
        ckt.integrator_ctx.ag[0] = 1.0 / (dt * one_minus_xmu);
        // NIcomCof stores the previous-current coefficient in ag[1] for
        // second-order trapezoidal integration. NIintegrate then evaluates
        // ag0 * (q0 - q1), preserving ngspice's operation order.
        ckt.integrator_ctx.ag[1] = xmu / one_minus_xmu;
        ckt.integrator_ctx.ag[2] = 0.0;
        ckt.integrator_ctx.xmu_ratio = ckt.integrator_ctx.ag[1];
    } else {
        gear_coefficients(ckt.integrator_ctx);
        ckt.integrator_ctx.xmu_ratio = 0.0;
    }
}

} // namespace

namespace {

// Shared continuation loop behind gmin_stepping (ngspice cktop.c dynamic_gmin)
// and true_gmin_stepping (new_gmin). They sweep different conductances and
// configure different final solves. ngspice47 also uses distinct lower bounds
// when a successful step needs many iterations: 1.00005 for diagonal gmin,
// 3 for device gmin.
// `apply_step` publishes the current sweep value;
// `setup_final` configures the final solve at the target.
template <typename ApplyStep, typename SetupFinal>
NewtonResult gmin_continuation(Circuit& ckt, ISolver& solver,
                               std::vector<double>& solution,
                               const SimOptions& opts,
                               int firstmode, int continuemode,
                               double gtarget, const char* label, double slow_step_factor_floor,
                               ApplyStep apply_step, SetupFinal setup_final) {
    // CKTgminFactor (.options gminfactor) seeds and caps the step factor.
    const double gmin_factor = opts.gminfactor;
    double factor = gmin_factor;
    double OldGmin = 1e-2;
    double g = OldGmin / factor;  // starts at 1e-3

    int total_iterations = 0;
    bool done = false;

    SimOptions step_opts = opts;
    // NIiter floors every requested budget at 100 iterations
    // (ngspice maths/ni/niiter.c).  Keep itl2 for the continuation-step
    // adaptation thresholds, but honor that independent Newton floor.
    step_opts.max_iter = std::max(opts.itl2, 100);
    const int dc_trcv_max_iter = opts.itl2;

    // Start from zero initial guess (matching ngspice)
    solution.assign(solution.size(), 0.0);
    clear_state0(ckt);

    std::vector<double> saved_solution = solution;
    StateCheckpoint saved_state = save_state(ckt);

    // Set first mode (e.g. MODETRANOP|MODEINITJCT)
    ckt.integrator_ctx.mode = firstmode;

    while (!done) {
        apply_step(step_opts, g);
        if (opts.verbose)
            std::cerr << "[" << label << "] trying g=" << g
                      << " factor=" << factor << "\n";

        NewtonResult result;
        try {
            result = newton_solve(ckt, solver, solution, step_opts);
        } catch (const std::runtime_error&) {
            result.converged = false;
        }

        int iters = result.iterations;
        total_iterations += iters;
        if (opts.verbose)
            std::cerr << "[" << label << "] result converged=" << result.converged
                      << " iters=" << iters
                      << " residual=" << result.residual << "\n";

        if (result.converged) {
            // Switch to continuation mode (e.g. MODETRANOP|MODEINITFLOAT)
            ckt.integrator_ctx.mode = continuemode;

            if (g <= gtarget) {
                done = true;
            } else {
                // Save accepted solution and state
                saved_solution = solution;
                saved_state = save_state(ckt);

                // Adapt factor based on iteration count (ngspice cktop.c:187-194)
                if (iters <= dc_trcv_max_iter / 4) {
                    factor *= std::sqrt(factor);
                    if (factor > gmin_factor)
                        factor = gmin_factor;
                }
                if (iters > (3 * dc_trcv_max_iter / 4)) {
                    factor = std::max(std::sqrt(factor), slow_step_factor_floor);
                }

                OldGmin = g;

                // Reduce g, clamping to gtarget (ngspice cktop.c:198-203)
                if (g < factor * gtarget) {
                    factor = g / gtarget;
                    g = gtarget;
                } else {
                    g /= factor;
                }
            }
        } else {
            // Convergence failure at this level
            if (factor < 1.00005) {
                // ngspice still performs one final NIiter at the target.  That
                // solve can converge even when the last tiny increment did not.
                done = true;
            } else {
                // Reduce factor aggressiveness and retry (ngspice cktop.c:213-214)
                factor = std::sqrt(std::sqrt(factor));
                g = OldGmin / factor;

                // Restore last accepted solution
                solution = saved_solution;
                restore_state0(ckt, saved_state);
            }
        }
    }

    // ngspice always resets the swept knob and runs one final solve,
    // regardless of how the continuation loop terminated.  It is
    // NIiter(ckt, iterlim) with CKTop's CKTdcMaxIter, floored at 100. NIiter
    // returns on convergence before swapping its vectors, and DCop then
    // dumps CKTrhsOld (dcop.c CKTdump), the iterate the last solve converged
    // against, as after every other NIiter.
    SimOptions final_opts = opts;
    final_opts.max_iter = std::max(opts.itl1, 100);
    setup_final(final_opts);
    NewtonResult final_result;
    try {
        final_result = newton_solve(ckt, solver, solution, final_opts);
    } catch (const std::runtime_error&) {
        final_result.converged = false;
    }
    total_iterations += final_result.iterations;
    final_result.iterations = total_iterations;
    return final_result;
}

} // namespace

NewtonResult gmin_stepping(Circuit& ckt, ISolver& solver,
                           std::vector<double>& solution,
                           const SimOptions& opts,
                           int firstmode, int continuemode) {
    return gmin_continuation(
        ckt, solver, solution, opts, firstmode, continuemode,
        std::max(opts.gmin, opts.gshunt), "gmin", 1.00005,
        [](SimOptions& step_opts, double g) { step_opts.diag_gmin = g; },
        [&opts](SimOptions& final_opts) {
            final_opts.diag_gmin = std::max(opts.gshunt, 0.0);
        });
}

NewtonResult true_gmin_stepping(Circuit& ckt, ISolver& solver,
                                std::vector<double>& solution,
                                const SimOptions& opts,
                                int firstmode, int continuemode) {
    // new_gmin sweeps the device gmin itself, so each step must also be
    // published on ckt.options for devices reading it through
    // tls_integrator_ctx->options->gmin.  Note the target is taken from
    // ckt.options.gmin, not opts.gmin, and is deliberately left in place.
    const double gtarget = std::max(ckt.options.gmin, opts.gshunt);
    return gmin_continuation(
        ckt, solver, solution, opts, firstmode, continuemode, gtarget,
        "true_gmin", 3.0,
        [&ckt](SimOptions& step_opts, double g) {
            ckt.options.gmin = g;
            step_opts.gmin = g;
        },
        [&ckt, gtarget](SimOptions& final_opts) {
            ckt.options.gmin = gtarget;
            final_opts.gmin = gtarget;
        });
}

// spice3_gmin (ngspice 47 cktop.c), used for .options gminsteps > 1.
// CKTdiagGmin starts at CKTgshunt, or CKTgmin when CKTgshunt is zero,
// raised gminsteps times by CKTgminFactor.  Each of the gminsteps + 1 levels
// is one NIiter(ckt, CKTdcTrcvMaxIter) from the previous iterate (nothing is
// cleared and nothing is restored); a failure ends the levels.  CKTdiagGmin
// then returns to CKTgshunt for the final NIiter(ckt, iterlim).
NewtonResult spice3_gmin_stepping(Circuit& ckt, ISolver& solver,
                                  std::vector<double>& solution,
                                  const SimOptions& opts,
                                  int firstmode, int continuemode) {
    ckt.integrator_ctx.mode = firstmode;
    SimOptions step_opts = opts;
    step_opts.max_iter = std::max(opts.itl2, 100);
    double diag = (opts.gshunt == 0.0) ? opts.gmin : opts.gshunt;
    for (int i = 0; i < opts.gminsteps; ++i) diag *= opts.gminfactor;

    int total_iterations = 0;
    for (int i = 0; i <= opts.gminsteps; ++i) {
        step_opts.diag_gmin = diag;
        if (opts.verbose)
            std::cerr << "[spice3_gmin] trying gmin=" << diag << "\n";
        NewtonResult step;
        try {
            step = newton_solve(ckt, solver, solution, step_opts);
        } catch (const std::runtime_error&) {
            step.converged = false;
        }
        total_iterations += step.iterations;
        if (!step.converged) break;
        diag /= opts.gminfactor;
        ckt.integrator_ctx.mode = continuemode;
    }

    SimOptions final_opts = opts;
    final_opts.diag_gmin = opts.gshunt;
    final_opts.max_iter = std::max(opts.itl1, 100);
    NewtonResult result;
    try {
        // The final NIiter leaves CKTrhsOld as the result (see above).
        result = newton_solve(ckt, solver, solution, final_opts);
    } catch (const std::runtime_error&) {
        result.converged = false;
    }
    result.iterations += total_iterations;
    return result;
}

// spice3_src (ngspice 47 cktop.c), used for .options srcsteps > 1.
// CKTsrcFact takes i / srcsteps for i = 0 .. srcsteps, each level one
// NIiter(ckt, CKTdcTrcvMaxIter) from the previous iterate.  The first failure
// ends it with CKTsrcFact back at 1; otherwise the last level, at full
// sources, is the operating point.
NewtonResult spice3_source_stepping(Circuit& ckt, ISolver& solver,
                                    std::vector<double>& solution,
                                    const SimOptions& opts,
                                    int firstmode, int continuemode) {
    ckt.integrator_ctx.mode = firstmode;
    SimOptions step_opts = opts;
    step_opts.max_iter = std::max(opts.itl2, 100);
    NewtonResult result;
    int total_iterations = 0;
    for (int i = 0; i <= opts.srcsteps; ++i) {
        const double fact = static_cast<double>(i) / static_cast<double>(opts.srcsteps);
        step_opts.src_fact = fact;
        ckt.options.src_fact = fact;
        if (opts.verbose)
            std::cerr << "[spice3_src] source fraction=" << fact << "\n";
        try {
            result = newton_solve(ckt, solver, solution, step_opts);
        } catch (const std::runtime_error&) {
            result.converged = false;
        }
        total_iterations += result.iterations;
        ckt.integrator_ctx.mode = continuemode;
        if (!result.converged) break;
    }
    ckt.options.src_fact = 1.0;
    result.iterations = total_iterations;
    return result;
}

NewtonResult source_stepping(Circuit& ckt, ISolver& solver,
                             std::vector<double>& solution,
                             const SimOptions& opts) {
    double fraction = 0.0;
    double step = 0.001;
    const double min_step = 1e-7;
    const int dc_trcv_max_iter = opts.itl2;
    int total_iterations = 0;
    double last_residual = 0.0;
    int32_t last_worst_idx = -1;

    int base_mode = ckt.integrator_ctx.mode & ~INITF_MASK;
    ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;

    // gillespie_src clears CKTrhsOld for every CKTnode (both voltage and
    // current-equation nodes) and clears CKTstate0 only.  Deeper transient
    // histories are deliberately left untouched.
    solution.assign(solution.size(), 0.0);
    clear_state0(ckt);

    SimOptions step_opts = opts;
    // Every NIiter here is NIiter(ckt, CKTdcTrcvMaxIter), floored at 100.
    step_opts.max_iter = std::max(opts.itl2, 100);
    step_opts.src_fact = 0.0;
    ckt.options.src_fact = 0.0;

    NewtonResult result;
    try {
        result = newton_solve(ckt, solver, solution, step_opts);
    } catch (const std::runtime_error&) {
        result.converged = false;
    }
    if (!result.converged) {
        // Try gmin stepping at zero sources, from CKTgshunt when it is
        // positive and CKTgmin otherwise (cktop.c gillespie_src).
        double diag = (opts.gshunt <= 0.0) ? opts.gmin : opts.gshunt;
        for (int i = 0; i < 10; ++i) diag *= 10.0;
        SimOptions zg_opts = step_opts;
        bool zg_ok = false;
        for (int i = 0; i <= 10; ++i) {
            zg_opts.diag_gmin = diag;
            NewtonResult zr;
            try { zr = newton_solve(ckt, solver, solution, zg_opts); }
            catch (const std::runtime_error&) { zr.converged = false; }
            if (!zr.converged) break;
            total_iterations += zr.iterations;
            diag /= 10.0;
            ckt.integrator_ctx.mode = base_mode | MODEINITFLOAT_BIT;
            if (i == 10) zg_ok = true;
        }
        if (!zg_ok) {
            ckt.options.src_fact = 1.0;
            // gillespie_src resets a failed zero-source gmin attempt to the
            // ordinary shunt before returning to CKTop.
            ckt.options.diag_gmin = std::max(opts.gshunt, 0.0);
            return {false, total_iterations, result.residual, result.worst_node_idx};
        }
        // The stepping below runs with CKTdiagGmin back at CKTgshunt.
        step_opts.diag_gmin = opts.gshunt;
    }
    if (opts.verbose)
        std::cerr << "[source] fraction=0 converged=" << result.converged
                  << " iters=" << result.iterations << "\n";
    total_iterations += result.iterations;
    std::vector<double> accepted_solution = solution;
    StateCheckpoint accepted_state = save_state(ckt);

    ckt.integrator_ctx.mode = base_mode | MODEINITFLOAT_BIT;

    // gillespie_src keeps the scheduled source fraction separate from the
    // increment that it adapts after a successful solve.  In particular, the
    // next fraction is scheduled *before* `raise` is changed, and a failed
    // fraction is followed by one solve at the last accepted fraction.  Both
    // details affect which branch strongly nonlinear macromodels follow.
    double scheduled_fraction = step;
    while (step >= min_step && fraction < 1.0) {
        const double next_frac = std::min(scheduled_fraction, 1.0);

        solution = accepted_solution;
        restore_state0(ckt, accepted_state);

        step_opts.src_fact = next_frac;
        ckt.options.src_fact = next_frac;
        try {
            result = newton_solve(ckt, solver, solution, step_opts);
        } catch (const std::runtime_error&) {
            result.converged = false;
        }

        last_residual = result.residual;
        last_worst_idx = result.worst_node_idx;
        if (opts.verbose)
            std::cerr << "[source] fraction=" << next_frac
                      << " converged=" << result.converged
                      << " iters=" << result.iterations
                      << " step=" << step << "\n";

        if (result.converged) {
            total_iterations += result.iterations;
            fraction = next_frac;
            accepted_solution = solution;
            accepted_state = save_state(ckt);
            scheduled_fraction = fraction + step;
            // gillespie_src uses CKTdcTrcvMaxIter (itl2), not the ordinary
            // DC iteration budget, to adapt the source-fraction increment.
            if (result.iterations <= dc_trcv_max_iter / 4)
                step *= 1.5;
            if (result.iterations > 3 * dc_trcv_max_iter / 4)
                step *= 0.5;
        } else {
            if (next_frac - fraction < 1e-8)
                break;
            solution = accepted_solution;
            restore_state0(ckt, accepted_state);
            step *= 0.1;
            if (step > 0.01) step = 0.01;
            scheduled_fraction = fraction;
        }
    }

    ckt.options.src_fact = 1.0;
    // Once the zero-source point converged, gillespie_src exits its stepping
    // loop with both CKTdiagGmin and CKTgmin restored to gminstart.  OPtran is
    // called immediately afterward and therefore inherits this value.
    ckt.options.diag_gmin = opts.gmin;
    if (fraction != 1.0) {
        // When the final retry is already at the last accepted source
        // fraction, gillespie_src breaks before restoring its checkpoint.
        // CKTrhsOld and state0 from that failed NIiter therefore seed the
        // immediately following OPtran attempt.
        result.converged = false;
    }
    result.iterations = total_iterations;
    result.residual = last_residual;
    result.worst_node_idx = last_worst_idx;
    return result;
}

NewtonResult gain_stepping(Circuit& ckt, ISolver& solver,
                           std::vector<double>& solution,
                           const SimOptions& opts) {
    const double original_dep_src_fact = ckt.options.dep_src_fact;

    double fraction = 0.0;
    double step = 0.001;
    const double min_step = 1e-7;
    int total_iterations = 0;
    double last_residual = 0.0;
    int32_t last_worst_idx = -1;

    int base_mode = ckt.integrator_ctx.mode & ~INITF_MASK;
    ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;

    // Start with all dependent source gains at zero
    solution.assign(solution.size(), 0.0);
    clear_state(ckt);

    SimOptions step_opts = opts;
    step_opts.dep_src_fact = 0.0;
    ckt.options.dep_src_fact = 0.0;

    NewtonResult result;
    try {
        result = newton_solve(ckt, solver, solution, step_opts);
    } catch (const std::runtime_error&) {
        result.converged = false;
    }
    if (!result.converged) {
        // Try gmin stepping at zero gains
        double zg = std::max(opts.gmin, opts.gshunt);
        if (zg == 0.0) zg = opts.gmin;
        double diag = zg;
        for (int i = 0; i < 10; ++i) diag *= 10.0;
        solution.assign(solution.size(), 0.0);
        clear_state(ckt);
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        SimOptions zg_opts = step_opts;
        bool zg_ok = false;
        for (int i = 0; i <= 10; ++i) {
            zg_opts.diag_gmin = diag;
            NewtonResult zr;
            try { zr = newton_solve(ckt, solver, solution, zg_opts); }
            catch (const std::runtime_error&) { zr.converged = false; }
            if (!zr.converged) break;
            total_iterations += zr.iterations;
            diag /= 10.0;
            ckt.integrator_ctx.mode = base_mode | MODEINITFLOAT_BIT;
            if (i == 10) zg_ok = true;
        }
        if (!zg_ok) {
            ckt.options.dep_src_fact = original_dep_src_fact;
            return {false, total_iterations, result.residual, result.worst_node_idx};
        }
    }
    total_iterations += result.iterations;
    std::vector<double> accepted_solution = solution;
    StateCheckpoint accepted_state = save_state(ckt);

    ckt.integrator_ctx.mode = base_mode | MODEINITFLOAT_BIT;

    while (fraction < 1.0) {
        double next_frac = fraction + step;
        if (next_frac > 1.0) next_frac = 1.0;

        solution = accepted_solution;
        restore_state(ckt, accepted_state);

        step_opts.dep_src_fact = next_frac;
        ckt.options.dep_src_fact = next_frac;
        try {
            result = newton_solve(ckt, solver, solution, step_opts);
        } catch (const std::runtime_error&) {
            result.converged = false;
        }

        last_residual = result.residual;
        last_worst_idx = result.worst_node_idx;

        if (result.converged) {
            total_iterations += result.iterations;
            fraction = next_frac;
            accepted_solution = solution;
            accepted_state = save_state(ckt);
            if (result.iterations < opts.max_iter / 4) {
                step = std::min(0.1, step * 1.5);
            } else if (result.iterations > opts.max_iter / 2) {
                step = std::max(min_step, step * 0.5);
            }
        } else {
            if (step * (1.0 - fraction) < 1e-8)
                break;
            solution = accepted_solution;
            restore_state(ckt, accepted_state);
            step_opts.dep_src_fact = fraction;
            ckt.options.dep_src_fact = fraction;
            step *= 0.1;
            if (step > 0.01) step = 0.01;
            if (step < min_step) {
                ckt.options.dep_src_fact = original_dep_src_fact;
                return {false, total_iterations, last_residual, last_worst_idx};
            }
        }
    }

    ckt.options.dep_src_fact = original_dep_src_fact;
    result.iterations = total_iterations;
    return result;
}

// [3B] Variable-gain homotopy. Mirrors gain_stepping(), but ramps
// ckt.options.device_gain_fact (0->1) to scale *semiconductor device*
// nonlinearity (MOSFET channel/junction, BJT Gummel-Poon) instead of E/G/F/H
// controlled-source gains. At device_gain_fact=0 the semiconductor devices
// contribute ~nothing, so the circuit reduces to its passive network (a unique,
// easy linear solution); lambda then ramps to 1 and the solution deforms
// continuously to the true operating point. Realizes the homotopy
// H(x,lambda) = lambda*F_device(x) + F_passive(x) = 0, exact at lambda=1.
NewtonResult variable_gain_homotopy(Circuit& ckt, ISolver& solver,
                                    std::vector<double>& solution,
                                    const SimOptions& opts) {
    const double original_device_gain_fact = ckt.options.device_gain_fact;

    double fraction = 0.0;
    double step = 0.001;
    const double min_step = 1e-7;
    int total_iterations = 0;
    double last_residual = 0.0;
    int32_t last_worst_idx = -1;

    int base_mode = ckt.integrator_ctx.mode & ~INITF_MASK;
    ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;

    // Start with all semiconductor device nonlinearity at zero (passive net).
    solution.assign(solution.size(), 0.0);
    clear_state(ckt);

    SimOptions step_opts = opts;
    step_opts.device_gain_fact = 0.0;
    ckt.options.device_gain_fact = 0.0;

    NewtonResult result;
    try {
        result = newton_solve(ckt, solver, solution, step_opts);
    } catch (const std::runtime_error&) {
        result.converged = false;
    }
    if (!result.converged) {
        // Try gmin stepping with devices at zero gain (passive-network solve).
        double zg = std::max(opts.gmin, opts.gshunt);
        if (zg == 0.0) zg = opts.gmin;
        double diag = zg;
        for (int i = 0; i < 10; ++i) diag *= 10.0;
        solution.assign(solution.size(), 0.0);
        clear_state(ckt);
        ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;
        SimOptions zg_opts = step_opts;
        bool zg_ok = false;
        for (int i = 0; i <= 10; ++i) {
            zg_opts.diag_gmin = diag;
            NewtonResult zr;
            try { zr = newton_solve(ckt, solver, solution, zg_opts); }
            catch (const std::runtime_error&) { zr.converged = false; }
            if (!zr.converged) break;
            total_iterations += zr.iterations;
            diag /= 10.0;
            ckt.integrator_ctx.mode = base_mode | MODEINITFLOAT_BIT;
            if (i == 10) zg_ok = true;
        }
        if (!zg_ok) {
            ckt.options.device_gain_fact = original_device_gain_fact;
            return {false, total_iterations, result.residual, result.worst_node_idx};
        }
    }
    total_iterations += result.iterations;
    std::vector<double> accepted_solution = solution;
    StateCheckpoint accepted_state = save_state(ckt);

    ckt.integrator_ctx.mode = base_mode | MODEINITFLOAT_BIT;

    while (fraction < 1.0) {
        double next_frac = fraction + step;
        if (next_frac > 1.0) next_frac = 1.0;

        solution = accepted_solution;
        restore_state(ckt, accepted_state);

        step_opts.device_gain_fact = next_frac;
        ckt.options.device_gain_fact = next_frac;
        try {
            result = newton_solve(ckt, solver, solution, step_opts);
        } catch (const std::runtime_error&) {
            result.converged = false;
        }

        last_residual = result.residual;
        last_worst_idx = result.worst_node_idx;

        if (result.converged) {
            total_iterations += result.iterations;
            fraction = next_frac;
            accepted_solution = solution;
            accepted_state = save_state(ckt);
            if (result.iterations < opts.max_iter / 4) {
                step = std::min(0.1, step * 1.5);
            } else if (result.iterations > opts.max_iter / 2) {
                step = std::max(min_step, step * 0.5);
            }
        } else {
            if (step * (1.0 - fraction) < 1e-8)
                break;
            solution = accepted_solution;
            restore_state(ckt, accepted_state);
            step_opts.device_gain_fact = fraction;
            ckt.options.device_gain_fact = fraction;
            step *= 0.1;
            if (step > 0.01) step = 0.01;
            if (step < min_step) {
                ckt.options.device_gain_fact = original_device_gain_fact;
                return {false, total_iterations, last_residual, last_worst_idx};
            }
        }
    }

    ckt.options.device_gain_fact = original_device_gain_fact;
    result.iterations = total_iterations;
    return result;
}

namespace {

// OPtran for a circuit with XSPICE event instances or code-model devices
// (Circuit::runs_xspice_blocks): optran.c:320-830 with its XSPICE blocks.
// The control flow follows optran.c's labels (nextTime,
// resume and the retry loop) so that every event call happens at its site:
// EVTaccept after each accepted point (optran.c:472-477), the time-0
// EVTiter under noopalter and the dequeue loop with breakpoint cutting
// (596-631), evt_step and the hybrids after each NIiter, before its result
// is examined (695-727), and EVTbackup before every retry (826-827). The
// analog work of each step (device setup, NIiter, truncation, accept and
// state history) is that of transient_operating_point below; its
// simplifications that hold only without event breakpoints (the final time
// as the only breakpoint, `time < op_final - 1e-18` as the end test) are
// replaced by optran.c's breakpoint table and AlmostEqualUlps tests.
//
// OPtran inherits the analysis type (DC under .op) and keeps its time in a
// local; CKTtime, and so the models' TIME, stays as CKTop found it. On
// success and on failure CKTmode is left as optran.c leaves it;
// EVTop's trace reads it.
NewtonResult transient_operating_point_events(Circuit& ckt, ISolver& solver,
                                              std::vector<double>& solution,
                                              const SimOptions& opts, int old_converged) {
    event::EventKernel& evt = *ckt.event_kernel();
    event::MifInfo& mif = evt.mif();
    event::HostState& host = evt.host();
    event::EventTraceSink* trace = evt.trace_sink();
    if (trace) trace->marker(evt, "optran_begin", old_converged);

    const std::vector<double> entry_solution = solution;
    const StateCheckpoint entry_state = save_state(ckt);
    const double saved_time = ckt.integrator_ctx.current_time;
    const double saved_host_step = host.step;
    const double saved_host_delta = host.delta;
    // OPtran does not change CKTminBreak (optran.c:424 sets it only on its
    // restart path, which CKTop never takes): under DCtran the models keep
    // the transient's (dctran.c:161-164). Restored on every exit.
    const double saved_host_min_break = host.min_break;

    const double op_step = opts.optran_step_time();
    const double op_final = opts.optran_final_time();
    const int method = (opts.method == "gear") ? 1 : 0;
    // optran.c:363: CKTmaxStep = CKTstep = opstepsize.
    const double max_step = op_step;
    const MaxStepScope step_limit(ckt.integrator_ctx, max_step);
    const double delmin = ckt.integrator_ctx.delmin;
    const double min_break = opts.minbreak != 0.0 ? opts.minbreak : 10.0 * delmin;
    host.step = op_step;
    host.min_break = min_break;
    host.time = saved_time;

    // optran.c:384-421
    std::vector<double> opbreaks = {0.0, op_final};
    auto clr_break = [&] {  // OPclrBreak (optran.c:195-219)
        if (opbreaks.size() > 2) {
            opbreaks.erase(opbreaks.begin());
        } else {
            opbreaks[0] = opbreaks[1];
            opbreaks[1] = op_final;
        }
    };
    bool firsttime = true;
    mif.breakpoint.current = 1.0e30;
    mif.breakpoint.last = 1.0e30;
    int order = 1;
    // CKTdeltaOld[1] and [2] of the next attempt; optran.c seeds them with
    // CKTmaxStep.
    double prev_dt = max_step;
    double prev_prev_dt = max_step;
    double delta = std::min(op_final / 100.0, op_step) / 10.0;
    double save_delta = op_final / 50.0;

    ckt.integrator_ctx.options = &ckt.options;
    ckt.integrator_ctx.integrate_method = method;
    enable_optran_devices(ckt, delta, method);
    init_optran_device_state(ckt, solution);
    const int32_t ns = ckt.num_states();
    if (ns > 0) {
        std::copy_n(ckt.state0(), ns, ckt.state1());
        std::copy_n(ckt.state0(), ns, ckt.state2());
    }
    // optran.c:415: CKTmode = MODETRAN|MODEINITTRAN before nextTime, so the
    // event iterations of the first point see it (OPtran runs inside CKTop
    // only, without MODEUIC). fill_optran_integrator_context sets it again
    // for the first attempt.
    ckt.integrator_ctx.mode = MODETRAN_BIT | MODEINITTRAN_BIT;

    NewtonWorkspace workspace(ckt.pattern());
    SimOptions step_opts = opts;
    step_opts.max_iter = std::max(opts.itl4, 100);
    step_opts.diag_gmin = std::max(opts.diag_gmin, 0.0);

    double optime = 0.0;
    int total_iterations = 0;
    NewtonResult last_result;
    // CKTbreak: OPtran shares it with the analysis that called CKTop (DCtran
    // sets it before CKTop, dctran.c:195) and leaves it as it is on return.
    bool brk = ckt.integrator_ctx.ckt_break;

    auto finish = [&](bool ok, int rc) {
        ckt.integrator_ctx.ckt_break = brk;
        cleanup_optran_devices(ckt);
        ckt.integrator_ctx.current_time = saved_time;
        host.step = saved_host_step;
        host.min_break = saved_host_min_break;
        if (trace) trace->marker(evt, "optran_end", rc);
        if (ok) {
            // optran.c:483-487; CKTmode stays MODETRAN|MODEINITPRED.
            ckt.integrator_ctx.ag[0] = ckt.integrator_ctx.ag[1] = 0.0;
            return NewtonResult{true, total_iterations, last_result.residual,
                                last_result.worst_node_idx};
        }
        host.delta = saved_host_delta;
        // CKTmode stays as the last attempt left it (optran.c:714, 738,
        // 814-821); ckt_op restores its own context for the aids after it.
        solution = entry_solution;
        restore_state(ckt, entry_state);
        return NewtonResult{false, total_iterations + last_result.iterations,
                            last_result.residual, last_result.worst_node_idx};
    };

    for (;;) {
        // nextTime (optran.c:432-489). CKTaccept of the analog devices'
        // states ran when the point was accepted (see the retry loop); the
        // initial state is not re-accepted, as in transient_operating_point.
        // The sources' breakpoint requests of CKTaccept (optran.c:449) run
        // here, at every point and also at optime = 0, under DCtran only:
        // they go to the transient's CKTbreaks, which carries them into the
        // transient (with the sources' next-request times). Under DCop no
        // breakpoint services are attached and they are not made; ngspice
        // 47 would keep the sources' next-request times for a later .tran
        // of the same run, which neospice resets (resolve_defaults).
        if (event::AnalogServices* services = evt.analog_services()) {
            const int rc = accept_optran_source_breaks(ckt, *services, saved_time, min_break,
                                                       brk, op_step);
            if (rc != 0) return finish(false, rc);
        }
        // optran.c:451-452, 466
        if (optime > opbreaks[0]) clr_break();
        brk = false;
        host.mode = ckt.integrator_ctx.mode;
        evt.accept(optime);
        if (almost_equal_ulps(optime, op_final, 100)) return finish(true, event::kOk);

        // resume (optran.c:497-600)
        delta = std::min(delta, ckt.integrator_ctx.max_step);
        if (almost_equal_ulps(optime, mif.breakpoint.last, 100)) order = 1;
        if (almost_equal_ulps(optime, opbreaks[0], 100) || opbreaks[0] - optime <= delmin) {
            order = 1;
            delta = std::min(delta, .1 * std::min(save_delta, opbreaks[1] - opbreaks[0]));
            // The MODEUIC breakpoint of optran.c:526-527 is not reached:
            // OPtran runs only inside CKTop, without UIC.
            if (firsttime) delta /= 10;
        }
        // optran.c:550-560: the temporary (event) breakpoint.
        if (optime + delta >= mif.breakpoint.current) {
            save_delta = delta;
            delta = mif.breakpoint.current - optime;
            mif.breakpoint.last = optime + delta;
        } else {
            mif.breakpoint.last = 1.0e30;
        }
        // optran.c:564-585: drop permanent breakpoints at or before now,
        // then stop at the next one.
        for (;;) {
            if (almost_equal_ulps(opbreaks[0], optime, 100) ||
                opbreaks[0] <= optime + min_break)
                clr_break();
            else
                break;
        }
        if (optime + delta > opbreaks[0]) {
            brk = true;
            save_delta = delta;
            delta = opbreaks[0] - optime;
        }
        if (trace)
            trace->step_plan(evt, "optran", optime, delta, order, opbreaks[0], opbreaks[1],
                             save_delta, brk ? 1 : 0);

        // optran.c:603-636: the event solution up to the next analog time
        // (the code of dctran.c:607-645 on opbreaks).
        host.mode = ckt.integrator_ctx.mode;
        host.delta = delta;
        event_solution(evt, "optran", optime, min_break, opbreaks, delta, save_delta);

        // The retry loop (optran.c:672-830).
        for (;;) {
            const double olddelta = delta;
            optime += delta;
            const double attempt_time = optime;
            update_optran_device_timestep(ckt, delta, order);
            update_optran_source_time(ckt, saved_time);
            fill_optran_integrator_context(ckt, saved_time, delta, prev_dt, prev_prev_dt,
                                           order, firsttime, method);
            mif.breakpoint.current = 1.0e30;
            mif.circuit.evt_step = optime;
            host.delta = delta;
            const long attempt_mode = ckt.integrator_ctx.mode;

            try {
                last_result = newton_solve(ckt, solver, solution, step_opts, workspace);
            } catch (const std::runtime_error&) {
                last_result.converged = false;
            }
            // optran.c:719-723: the hybrids see the solve before its result
            // is examined.
            mif.circuit.evt_step = optime;
            host.mode = ckt.integrator_ctx.mode;
            evt.call_hybrids();
            const int conv = last_result.converged ? 0 : event::kErrIterLim;

            if (opts.verbose) {
                std::cerr << "[optran-evt] time=" << optime << " dt=" << delta
                          << " order=" << order << " converged=" << last_result.converged
                          << " iters=" << last_result.iterations << "\n";
            }

            const char* outcome = nullptr;
            if (!last_result.converged) {
                // optran.c:737-751: retry from the failed iterate with an
                // eighth of the delta.
                optime = optime - delta;
                delta = delta / 8;
                order = 1;
                outcome = "nonconv";
            } else if (mif.breakpoint.current < optime) {
                // optran.c:756-769: a hybrid asked for an earlier time.
                total_iterations += last_result.iterations;
                save_delta = delta;
                optime -= delta;
                delta = mif.breakpoint.current - optime;
                mif.breakpoint.last = optime + delta;
                order = 1;
                outcome = "past_breakpoint";
            } else {
                total_iterations += last_result.iterations;
                bool accept = false;
                double proposed = delta;
                if (firsttime) {
                    // optran.c:772-780: no truncation test on the first point.
                    firsttime = false;
                    if (ns > 0) {
                        std::copy_n(ckt.state1(), ns, ckt.state2());
                        std::copy_n(ckt.state1(), ns, ckt.state3());
                    }
                    accept = true;
                    outcome = "first";
                } else {
                    // CKTtrunc (ckttrunc.c:53, 223) bounds the proposal by
                    // 2 * delta only; CKTmaxStep is applied at resume.
                    proposed = 2.0 * delta;
                    for (const auto& dev : ckt.devices())
                        proposed = std::min(proposed, dev->compute_trunc(ckt.integrator_ctx, opts));
                    if (proposed > .9 * delta) {
                        if (order == 1 && opts.maxord > 1) {
                            const int saved_order = ckt.integrator_ctx.order;
                            ckt.integrator_ctx.order = 2;
                            double order2_dt = 2.0 * delta;
                            for (const auto& dev : ckt.devices())
                                order2_dt = std::min(order2_dt,
                                                     dev->compute_trunc(ckt.integrator_ctx, opts));
                            proposed = order2_dt;
                            order = 2;
                            if (order2_dt <= 1.05 * delta) order = 1;
                            ckt.integrator_ctx.order = saved_order;
                        }
                        accept = true;
                        outcome = "accept";
                    } else {
                        // optran.c:819-830
                        optime = optime - delta;
                        delta = proposed;
                        outcome = "trunc_reject";
                    }
                }
                if (accept) {
                    accept_optran_step(ckt, optime, saved_time, min_break, solution);
                    // The rotation of optran.c:657-661, not reached after the
                    // last point: the analysis starts from its state0.
                    if (!almost_equal_ulps(optime, op_final, 100)) ckt.rotate_state();
                    prev_prev_dt = prev_dt;
                    prev_dt = delta;
                    delta = proposed;
                    ckt.integrator_ctx.mode = MODETRAN_BIT | MODEINITPRED_BIT;
                    if (trace)
                        trace->step_outcome(evt, "optran", attempt_time, olddelta, attempt_mode,
                                            conv, outcome, optime, delta, order);
                    break;  // goto nextTime
                }
            }
            // optran.c:731, 743-745, 762-764: a retry of the first point
            // starts again in MODEINITTRAN.
            ckt.integrator_ctx.mode =
                MODETRAN_BIT | (firsttime ? MODEINITTRAN_BIT : MODEINITPRED_BIT);
            if (trace)
                trace->step_outcome(evt, "optran", attempt_time, olddelta, attempt_mode, conv,
                                    outcome, optime, delta, order);
            // optran.c:833-843
            if (delta <= delmin) {
                if (olddelta > delmin) {
                    delta = delmin;
                    if (trace)
                        trace->step_outcome(evt, "optran", attempt_time, olddelta, attempt_mode,
                                            conv, "delmin", optime, delta, order);
                } else {
                    if (trace)
                        trace->step_outcome(evt, "optran", attempt_time, olddelta, attempt_mode,
                                            conv, "too_small", optime, delta, order);
                    return finish(false, event::kErrTimestep);
                }
            }
            // optran.c:847-848
            host.mode = ckt.integrator_ctx.mode;
            host.delta = delta;
            if (evt.counts().num_insts > 0) evt.backup(optime + delta);
        }
    }
}

} // namespace

NewtonResult transient_operating_point(Circuit& ckt, ISolver& solver,
                                        std::vector<double>& solution,
                                        const SimOptions& opts, int old_converged) {
    // optran.c:320: with OPtran deselected ('optran' with step size 0)
    // CKTop's earlier failure stands and nothing is changed.
    if (!opts.optran) return {false, 0, 0.0, -1};
    if (ckt.runs_xspice_blocks())
        return transient_operating_point_events(ckt, solver, solution, opts, old_converged);

    const std::vector<double> entry_solution = solution;
    const StateCheckpoint entry_state = save_state(ckt);
    const int saved_mode = ckt.integrator_ctx.mode;
    const double saved_time = ckt.integrator_ctx.current_time;

    // ngspice's default optran setup in frontend/init.c: "1 1 1 100n 10u 0".
    // CKTop calls this after direct Newton, gmin stepping, and source stepping
    // have failed.  Unlike diagonal pseudo-transient continuation, OPtran runs
    // the real transient companion models and returns the final transient state
    // as the operating point; it does not require a final singular DC solve.
    const double op_step = opts.optran_step_time();
    const double op_final = opts.optran_final_time();
    constexpr double kNewtonFailureDtFactor = 8.0;
    constexpr int kMaxOptranSteps = 200000;

    const int method = (opts.method == "gear") ? 1 : 0;
    const double dt_max = op_step;
    const MaxStepScope step_limit(ckt.integrator_ctx, dt_max);
    // OPtran sets CKTmaxStep to its step but keeps the circuit's CKTdelmin:
    // 0 under .op, .dc, .ac, .tf and .pz, and 1e-11 * the .tran CKTmaxStep
    // in the transient operating point (IntegratorCtx::delmin).
    const double delmin = ckt.integrator_ctx.delmin;
    // CKTminBreak is .options minbreak; DCtran sets 10 * CKTdelmin when it
    // is 0 before it calls CKTop (dctran.c:161-164).
    const double min_break = opts.minbreak != 0.0 ? opts.minbreak : 10.0 * delmin;
    // OPtran keeps its time in a local (optime) and never sets CKTtime, which
    // stays at the value CKTop found (0 for .op and the transient operating
    // point). Sources, B sources and T lines are evaluated at that CKTtime
    // in every step; only LTRA's CKTtimePoints history records optime.
    double dt = std::min(op_final / 100.0, op_step) / 10.0;
    double save_delta = op_final / 50.0;

    // First optran point starts at the t=0 breakpoint.  Match optran.c's
    // breakpoint logic: limit by 0.1 * saveDelta, then divide once more for
    // the first point.  The 2*delmin floor that follows in optran.c is
    // compiled only without XSPICE, and the reference build has XSPICE.
    dt = std::min(dt, 0.1 * std::min(save_delta, op_final));
    dt /= 10.0;

    ckt.integrator_ctx.options = &ckt.options;
    ckt.integrator_ctx.integrate_method = method;
    enable_optran_devices(ckt, dt, method);
    init_optran_device_state(ckt, solution);

    const int32_t ns = ckt.num_states();
    if (ns > 0) {
        std::copy_n(ckt.state0(), ns, ckt.state1());
        // ngspice rotates once before its first MODEINITTRAN load, putting
        // this same entry state into state2 for the device predictor.
        std::copy_n(ckt.state0(), ns, ckt.state2());
    }

    NewtonWorkspace workspace(ckt.pattern());
    SimOptions step_opts = opts;
    // OPtran passes CKTtranMaxIter to NIiter; NIiter then applies its global
    // floor of 100 iterations (niiter.c).  Preserve larger explicit budgets.
    step_opts.max_iter = std::max(opts.itl4, 100);
    // OPtran inherits CKTdiagGmin from the immediately preceding CKTop path.
    // In particular, failed Gillespie source stepping leaves it at gminstart.
    step_opts.diag_gmin = std::max(opts.diag_gmin, 0.0);

    double time = 0.0;
    // optran.c seeds CKTdeltaOld with CKTmaxStep, then shifts the
    // attempted interval into slot zero. Startup subdivision must not
    // replace the older intervals used by device truncation.
    double prev_dt = dt_max;
    double prev_prev_dt = dt_max;
    int order = 1;
    int total_iterations = 0;
    bool first_step = true;
    NewtonResult last_result;

    accept_optran_random_sources(ckt, saved_time, min_break, op_step);
    for (int step = 0; step < kMaxOptranSteps && time < op_final - 1e-18; ) {
        dt = std::min(dt, ckt.integrator_ctx.max_step);
        // optran.c:582-586: CKTbreak for a step cut at the final time.
        if (ckt.random_generator() && time + dt > op_final)
            ckt.integrator_ctx.ckt_break = true;
        dt = std::min(dt, op_final - time);
        if (dt <= 0.0) break;

        const double olddelta = dt;
        const double t = time + dt;
        update_optran_device_timestep(ckt, dt, order);
        update_optran_source_time(ckt, saved_time);
        fill_optran_integrator_context(ckt, saved_time, dt, prev_dt, prev_prev_dt,
                                       order, first_step, method);

        try {
            last_result = newton_solve(ckt, solver, solution, step_opts, workspace);
        } catch (const std::runtime_error&) {
            last_result.converged = false;
        }

        if (opts.verbose) {
            std::cerr << "[optran] step=" << step
                      << " time=" << time
                      << " trial_time=" << t
                      << " dt=" << dt
                      << " order=" << order
                      << " converged=" << last_result.converged
                      << " iters=" << last_result.iterations
                      << " residual=" << last_result.residual << "\n";
        }

        // optran.c: after a failed NIiter or a truncation rejection, a
        // delta at or below CKTdelmin is raised to CKTdelmin once; when the
        // rejected delta was already there OPtran fails with E_TIMESTEP.
        // With CKTdelmin = 0 the delta keeps shrinking until NIiter
        // converges or the delta reaches zero.
        auto below_delmin_fails = [&] {
            if (dt > delmin) return false;
            if (olddelta > delmin) {
                dt = delmin;
                return false;
            }
            return true;
        };
        auto fail_timestep = [&] {
            cleanup_optran_devices(ckt);
            solution = entry_solution;
            restore_state(ckt, entry_state);
            ckt.integrator_ctx.mode = saved_mode;
            ckt.integrator_ctx.current_time = saved_time;
            return NewtonResult{false, total_iterations + last_result.iterations,
                                last_result.residual, last_result.worst_node_idx};
        };

        if (!last_result.converged) {
            // optran.c retains CKTrhsOld and state0 from the failed NIiter as
            // the seed for its smaller-delta retry; it backs up time only.
            dt /= kNewtonFailureDtFactor;
            order = 1;
            first_step = (step == 0);
            if (below_delmin_fails()) return fail_timestep();
            continue;
        }

        total_iterations += last_result.iterations;

        // optran.c skips LTE testing only for its first successfully solved
        // point.  Later candidates whose CKTtrunc proposal is below 90% of the
        // attempted interval are rejected and repeated from the last accepted
        // state; accepting them first changes the nonlinear trajectory.
        // CKTtrunc permits at most 2x growth, then each device may reduce it;
        // CKTmaxStep is applied at the top of the loop.
        // The first successful point jumps directly to optran.c's nextTime
        // label before CKTtrunc runs, so the second point uses the same delta.
        // Growth (up to 2x) starts only after that second successful solve.
        double proposed = first_step ? dt : 2.0 * dt;
        if (!first_step) {
            for (const auto& dev : ckt.devices()) {
                proposed = std::min(
                    proposed, dev->compute_trunc(ckt.integrator_ctx, opts));
            }
            if (proposed <= 0.9 * dt) {
                // A truncation rejection likewise keeps the converged trial
                // iterate/state and retries it against the prior history with
                // a smaller delta (optran.c's 650 loop).
                dt = proposed;
                if (below_delmin_fails()) return fail_timestep();
                continue;
            }

            // optran.c:779 does not raise the order when maxord is 1.
            if (order == 1 && opts.maxord > 1) {
                const int saved_order = ckt.integrator_ctx.order;
                ckt.integrator_ctx.order = 2;
                double order2_dt = 2.0 * dt;
                for (const auto& dev : ckt.devices()) {
                    order2_dt = std::min(
                        order2_dt,
                        dev->compute_trunc(ckt.integrator_ctx, opts));
                }
                // OPtran uses the second-order truncation proposal for the
                // next interval, even if it subsequently restores order one.
                // Keeping the first-order proposal discards the LTE estimate
                // that was used to choose the next integration order.
                proposed = order2_dt;
                if (order2_dt > 1.05 * dt)
                    order = 2;
                ckt.integrator_ctx.order = saved_order;
            }
        } else if (ns > 0) {
            // ngspice initializes the deeper history only after the first
            // NIiter, when MODEINITTRAN has made state1 equal the solved state.
            std::copy_n(ckt.state1(), ns, ckt.state2());
            std::copy_n(ckt.state1(), ns, ckt.state3());
        }

        time = t;
        step++;

        accept_optran_step(ckt, time, saved_time, min_break, solution);
        accept_optran_random_sources(ckt, saved_time, min_break, op_step);
        // optran.c rotates the history when it starts the next point
        // (optran.c:657-661) and returns before that after the last one, so
        // the analysis starts from the last point's state0.
        if (time < op_final - 1e-18) ckt.rotate_state();

        prev_prev_dt = prev_dt;
        prev_dt = dt;
        first_step = false;
        ckt.integrator_ctx.mode = MODETRAN_BIT | MODEINITPRED_BIT;
        dt = proposed;
    }

    cleanup_optran_devices(ckt);
    ckt.integrator_ctx.mode = saved_mode;
    ckt.integrator_ctx.current_time = saved_time;

    if (time >= op_final - 1e-18) {
        // optran.c:487 clears CKTag when the transient OP has finished.
        ckt.integrator_ctx.ag[0] = ckt.integrator_ctx.ag[1] = 0.0;
        return {true, total_iterations, last_result.residual, last_result.worst_node_idx};
    }

    solution = entry_solution;
    restore_state(ckt, entry_state);
    return {false, total_iterations, last_result.residual, last_result.worst_node_idx};
}

NewtonResult pseudo_transient(Circuit& ckt, ISolver& solver,
                              std::vector<double>& solution,
                              const SimOptions& opts) {
    const std::vector<double> entry_solution = solution;
    const StateCheckpoint entry_state = save_state(ckt);

    const double C_pseudo = 1e-3;
    double dt_pseudo      = 1e-6;
    const int max_steps   = 200;
    const double target_gmin = std::max(opts.gshunt, 0.0);
    double final_probe_g = std::max(1e-6, target_gmin * 1e6);

    SimOptions step_opts = opts;
    step_opts.max_iter = std::min(opts.max_iter, 100);

    solution.assign(solution.size(), 0.0);
    clear_state(ckt);

    int base_mode = ckt.integrator_ctx.mode & ~INITF_MASK;
    ckt.integrator_ctx.mode = base_mode | MODEINITJCT_BIT;

    int total_iterations = 0;
    double prev_residual = -1.0;

    std::vector<double> accepted_solution = solution;
    StateCheckpoint accepted_state = save_state(ckt);

    for (int step = 0; step < max_steps; ++step) {
        double G_pseudo = C_pseudo / dt_pseudo;
        step_opts.diag_gmin = target_gmin + G_pseudo;

        NewtonResult result;
        try {
            result = newton_solve(ckt, solver, solution, step_opts);
        } catch (const std::runtime_error&) {
            result.converged = false;
        }

        if (result.converged) {
            total_iterations += result.iterations;
            accepted_solution = solution;
            accepted_state = save_state(ckt);
            double curr_residual = result.residual;

            ckt.integrator_ctx.mode = base_mode | MODEINITFLOAT_BIT;

            if (prev_residual > 0.0 && curr_residual > 0.0) {
                double ratio = prev_residual / curr_residual;
                ratio = std::min(ratio, 4.0);
                ratio = std::max(ratio, 0.25);
                dt_pseudo *= ratio;
            } else {
                dt_pseudo *= 2.0;
            }
            dt_pseudo = std::max(dt_pseudo, 1e-15);
            dt_pseudo = std::min(dt_pseudo, 1e6);

            prev_residual = curr_residual;

            if (G_pseudo <= final_probe_g) {
                std::vector<double> probe_solution = solution;
                StateCheckpoint probe_state = save_state(ckt);
                step_opts.diag_gmin = target_gmin;
                NewtonResult final_result;
                try {
                    final_result = newton_solve(ckt, solver, solution, step_opts);
                } catch (const std::runtime_error&) {
                    final_result.converged = false;
                }
                if (final_result.converged) {
                    total_iterations += final_result.iterations;
                    final_result.iterations = total_iterations;
                    return final_result;
                }
                solution = probe_solution;
                restore_state(ckt, probe_state);
                final_probe_g *= 1e-3;
            }
        } else {
            solution = accepted_solution;
            restore_state(ckt, accepted_state);
            dt_pseudo /= 4.0;
            prev_residual = -1.0;
            if (dt_pseudo < 1e-15) {
                break;
            }
        }
    }

    // Final attempt at target gmin
    step_opts.diag_gmin = target_gmin;
    NewtonResult final_result;
    try {
        final_result = newton_solve(ckt, solver, solution, step_opts);
    } catch (const std::runtime_error&) {
        final_result.converged = false;
    }
    if (final_result.converged) {
        total_iterations += final_result.iterations;
        final_result.iterations = total_iterations;
        return final_result;
    }

    solution = entry_solution;
    restore_state(ckt, entry_state);
    return {false, total_iterations, final_result.residual, final_result.worst_node_idx};
}

} // namespace neospice
