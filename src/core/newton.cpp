/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(niiter.c, the NIiter Newton-Raphson iteration loop) and derive from
the earlier SPICE2G6 (1983) Fortran, tracing to L. Nagel's SPICE,
UC Berkeley ERL Memorandum M382 (1973).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "event/elaborate.hpp"
#include "core/newton.hpp"
#include "core/circuit.hpp"
#include "core/solver_iface.hpp"
#include "core/ckt_mode.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <span>
#include <limits>
#include <stdexcept>

namespace neospice {

constinit thread_local OneBasedEvalArrays* tls_one_based_eval_arrays = nullptr;

void seed_nodeset_ic(const Circuit& ckt, std::vector<double>& solution) {
    const int32_t n = static_cast<int32_t>(solution.size());
    auto seed = [&](const auto& values) {
        for (const auto& [node_id, value] : values) {
            const int32_t idx = static_cast<int32_t>(node_id);
            if (idx >= 0 && idx < n) solution[idx] = value;
        }
    };
    seed(ckt.nodeset);
    seed(ckt.ic);
}

namespace {

// OneBasedEvalArrays::load_id of this thread's latest load.
constinit thread_local uint64_t last_load_id = 0;

}  // namespace

uint64_t next_load_id() { return ++last_load_id; }

SmallSignalLoad::SmallSignalLoad(const IntegratorCtx& context,
                                 const std::vector<double>& solution)
    : solution_(solution.size() + 1, 0.0), rhs_(solution.size() + 1, 0.0) {
    std::copy(solution.begin(), solution.end(), solution_.begin() + 1);
    arrays_ = {solution_.data(), rhs_.data(),
               static_cast<int32_t>(solution_.size()), next_load_id()};
    tls_integrator_ctx = &context;
    tls_one_based_eval_arrays = &arrays_;
}

SmallSignalLoad::~SmallSignalLoad() {
    tls_one_based_eval_arrays = nullptr;
    tls_integrator_ctx = nullptr;
}

namespace {

// One row that ngspice 47 CKTload (cktload.c:121-175) may force: a node with
// a .nodeset or .ic.  ZeroNoncurRow walks the row's existing elements; those
// in a node-voltage column are zeroed, and an element in a branch-current
// column is kept and makes the row a "currents" row.
struct ForcedRow {
    int32_t row = -1;
    MatrixOffset diag = -1;
    bool currents = false;
    std::vector<MatrixOffset> voltage_columns;
};

struct ForcedValue {
    std::size_t slot;
    double value;
};

struct ForcedRows {
    std::vector<ForcedRow> rows;
    std::vector<ForcedValue> nodesets;
    std::vector<ForcedValue> ics;
};

ForcedRows build_forced_rows(const Circuit& ckt, const SparsityPattern& pattern) {
    ForcedRows forced;
    const int32_t num_nodes = ckt.num_nodes();
    std::vector<int32_t> slot_of(static_cast<std::size_t>(num_nodes), -1);
    auto add = [&](const auto& values, std::vector<ForcedValue>& out) {
        for (const auto& [node_id, value] : values) {
            const int32_t idx = static_cast<int32_t>(node_id);
            if (idx < 0 || idx >= num_nodes) continue;
            if (slot_of[idx] < 0) {
                // CKTic creates the diagonal element; Circuit::finalize adds
                // it to the pattern.  An entry added after finalize, for a
                // node with no diagonal, cannot be forced.
                ForcedRow row;
                row.row = idx;
                row.diag = pattern.find_offset(idx, idx);
                if (row.diag < 0) continue;
                slot_of[idx] = static_cast<int32_t>(forced.rows.size());
                forced.rows.push_back(std::move(row));
            }
            out.push_back({static_cast<std::size_t>(slot_of[idx]), value});
        }
    };
    add(ckt.nodeset, forced.nodesets);
    add(ckt.ic, forced.ics);
    if (forced.rows.empty()) return forced;
    const auto& entries = pattern.entries();
    for (std::size_t k = 0; k < entries.size(); ++k) {
        const auto [r, c] = entries[k];
        if (r < 0 || r >= num_nodes || slot_of[r] < 0) continue;
        ForcedRow& row = forced.rows[static_cast<std::size_t>(slot_of[r])];
        if (ckt.is_voltage_variable(c))
            row.voltage_columns.push_back(static_cast<MatrixOffset>(k));
        else
            row.currents = true;
    }
    return forced;
}

// ZeroNoncurRow (cktload.c): zero the row's node-voltage elements and report
// whether it holds a branch-current element.
bool zero_noncurrent_row(NumericMatrix& mat, const ForcedRow& row) {
    double* values = mat.data();
    for (MatrixOffset off : row.voltage_columns) values[off] = 0.0;
    return row.currents;
}

// The nodeset and .ic block at the end of CKTload (cktload.c:121-175).
void load_nodeset_ic(const ForcedRows& forced, int mode, double src_fact,
                     NumericMatrix& mat, std::vector<double>& rhs) {
    if (!(mode & MODEDC_BIT)) return;
    double* values = mat.data();
    if (mode & (MODEINITJCT_BIT | MODEINITFIX_BIT)) {
        for (const ForcedValue& ns : forced.nodesets) {
            const ForcedRow& row = forced.rows[ns.slot];
            if (zero_noncurrent_row(mat, row)) {
                rhs[row.row] = 1.0e10 * ns.value * src_fact;
                values[row.diag] = 1e10;
            } else {
                rhs[row.row] = ns.value * src_fact;
                values[row.diag] = 1;
            }
        }
    }
    if ((mode & MODETRANOP_BIT) && !(mode & MODEUIC_BIT)) {
        for (const ForcedValue& ic : forced.ics) {
            const ForcedRow& row = forced.rows[ic.slot];
            if (zero_noncurrent_row(mat, row)) {
                rhs[row.row] = 1.0e10 * ic.value * src_fact;
                values[row.diag] += 1.0e10;
            } else {
                rhs[row.row] = ic.value * src_fact;
                values[row.diag] = 1;
            }
        }
    }
}

// The device part of NIiter's convergence test for a circuit with
// code-model devices: CKTnoncon of the load must be zero, then CKTconvTest
// (cktop.c) calls each type's DEVconvTest in DEVices[] order and stops after
// the first type that leaves CKTnoncon nonzero. MIFconvTest makes the
// registered values of every instance of its type the last values also when
// one has failed (mifconvt.c), so a type is tested as a whole.
bool code_model_circuit_converged(const std::vector<Device*>& load_order,
                                  const std::vector<double>& solution, const SimOptions& opts) {
    for (const Device* dev : load_order)
        if (dev->last_load_noncon() != 0) return false;
    for (std::size_t i = 0; i < load_order.size();) {
        const NgspiceDeviceType type = load_order[i]->ngspice_device_type();
        bool ok = true;
        do {
            Device* dev = load_order[i];
            if (ok) ok = dev->device_converged(solution);
            if (dev->is_code_model_device())
                ok = dev->code_model_conv_test(opts.reltol, opts.abstol, ok) && ok;
            ++i;
        } while (i < load_order.size() && load_order[i]->ngspice_device_type() == type);
        if (!ok) return false;
    }
    return true;
}

} // namespace

NewtonWorkspace::NewtonWorkspace(const SparsityPattern& pattern)
    : mat(pattern),
      matrix_size(pattern.size()),
      matrix_nnz(pattern.nnz()) {
    ensure_size(pattern.size());
}

void NewtonWorkspace::ensure_size(int32_t n) {
    if (static_cast<int32_t>(rhs.size()) != n)
        rhs.resize(n);
    if (static_cast<int32_t>(old_solution.size()) != n)
        old_solution.resize(n);
    if (static_cast<int32_t>(one_based_solution.size()) != n + 1)
        one_based_solution.resize(n + 1);
    if (static_cast<int32_t>(one_based_rhs.size()) != n + 1)
        one_based_rhs.resize(n + 1);
}

NewtonResult newton_solve(Circuit& ckt, ISolver& solver,
                          std::vector<double>& solution,
                          const SimOptions& opts,
                          bool preserve_previous_on_convergence) {
    NewtonWorkspace workspace(ckt.pattern());
    return newton_solve(ckt, solver, solution, opts, workspace,
                        preserve_previous_on_convergence);
}

NewtonResult newton_solve(Circuit& ckt, ISolver& solver,
                          std::vector<double>& solution,
                          const SimOptions& opts,
                          NewtonWorkspace& workspace,
                          bool preserve_previous_on_convergence) {
    ckt.prepare_temperature(opts.temp, opts.tnom);
    const int32_t n = ckt.num_vars();
    const int32_t num_nodes = ckt.num_nodes();
    const auto& pattern = ckt.pattern();
    const auto& load_order = ckt.device_load_order();
    if (workspace.matrix_size != pattern.size() ||
        workspace.matrix_nnz != pattern.nnz()) {
        throw std::logic_error("NewtonWorkspace does not match circuit sparsity pattern");
    }
    workspace.ensure_size(n);
    solver.set_threads(opts.threads);

    // Dead nodes: a node with no matrix element at all (for example one
    // reached only by a current source).  47's sparse solver skips such an
    // empty row, leaving the node at its right-hand side.  Each one gets a
    // structural diagonal that is stamped with exactly 1.0 every iteration.
    const auto& dead_nodes = ckt.dead_node_indices();
    std::vector<MatrixOffset> dead_diag_offsets;
    dead_diag_offsets.reserve(dead_nodes.size());
    for (int32_t idx : dead_nodes)
        dead_diag_offsets.push_back(pattern.offset(idx, idx));

    // .nodeset and .ic rows forced by CKTload in MODEDC.  Transient time
    // steps never force them, so they skip the row scan.
    ForcedRows forced;
    if ((ckt.integrator_ctx.mode & MODEDC_BIT) &&
        (!ckt.nodeset.empty() || !ckt.ic.empty()))
        forced = build_forced_rows(ckt, pattern);
    // CKThadNodeset: CKTic sets it when any node has a .nodeset.
    const bool had_nodeset = !forced.nodesets.empty();
    // NIiter's ipass: after a MODEINITFIX iteration, a DC solve with
    // nodesets takes one more MODEINITFLOAT iteration (niiter.c:326-343).
    bool ipass = false;

    NumericMatrix& mat = workspace.mat;
    std::vector<double>& rhs = workspace.rhs;
    std::vector<double>& old_solution = workspace.old_solution;
    std::vector<double>& old_state0 = workspace.old_state0;
    std::vector<double>& one_based_solution = workspace.one_based_solution;
    std::vector<double>& one_based_rhs = workspace.one_based_rhs;

    if (opts.verbose) {
        std::cerr << "[newton] n=" << n << " nnz=" << pattern.nnz()
                  << " gmin=" << opts.gmin << " start:";
        for (int32_t i = 0; i < num_nodes; ++i)
            std::cerr << " " << ckt.node_name(i) << "=" << solution[i];
        std::cerr << "\n";
    }

    // CKTmode init-phase bits (mirrors ngspice cktdefs.h).  After each
    // Newton iteration the driver flips the init-phase flag following the
    // same cascade as ngspice's NIiter (niiter.c:234-269):
    //
    //   MODEINITFLOAT  -> check convergence, return if converged
    //   MODEINITJCT    -> flip to MODEINITFIX
    //   MODEINITFIX    -> if converged, flip to MODEINITFLOAT
    //   MODEINITSMSIG  -> flip to MODEINITFLOAT
    //   MODEINITTRAN   -> flip to MODEINITFLOAT  (first transient step)
    //   MODEINITPRED   -> flip to MODEINITFLOAT  (subsequent transient steps)
    //
    // The INITF mask clears all init-flag bits before setting the new one.

    // Retain the entry mode for analysis-type decisions. NIiter mutates
    // CKTmode in place and deliberately leaves the final init phase visible
    // to continuation callers, including after an iteration-limit failure.
    const int saved_mode = ckt.integrator_ctx.mode;

    // Start by reusing the existing pivot order whenever possible.
    // ngspice only forces a full reorder through NISHOULDREORDER
    // (not at every continuation step); MODEINITJCT and singular
    // refactors below set force_numeric when a fresh order is required.
    bool force_numeric = false;

    // Track residual norm and worst node across iterations.
    double max_residual = 0.0;
    int32_t worst_idx = -1;

    // Node damping (below) applies only to operating-point solves.
    const bool may_damp = opts.node_damping &&
        (saved_mode & (MODEDCOP_BIT | MODETRANOP_BIT));

    // NIiter checks its iteration limit only after loading and solving.  Thus
    // maxIter=N performs N normal iterations plus one final load/solve whose
    // proposal is discarded when the limit is reported.  The device state
    // produced by that final load is deliberately retained.
    for (int iter = 0; iter <= opts.max_iter; ++iter) {
        // Save old solution for convergence check
        std::copy(solution.begin(), solution.end(), old_solution.begin());

        // Clear matrix and RHS
        mat.clear();
        std::fill(rhs.begin(), rhs.end(), 0.0);

        // Evaluate all devices at the current guess.  Publish the
        // Circuit's IntegratorCtx and ngspice-style one-based RHS arrays
        // through thread-locals so UCB-port device loads can stamp into
        // circuit-global storage instead of private per-device copies.
        one_based_solution[0] = 0.0;
        std::copy(solution.begin(), solution.end(), one_based_solution.begin() + 1);
        std::fill(one_based_rhs.begin(), one_based_rhs.end(), 0.0);
        OneBasedEvalArrays eval_arrays{one_based_solution.data(),
                                        one_based_rhs.data(),
                                        static_cast<int32_t>(one_based_solution.size()),
                                        next_load_id()};
        struct EvalContextGuard {
            EvalContextGuard(const IntegratorCtx& c, OneBasedEvalArrays& arrays) {
                tls_integrator_ctx = &c;
                tls_one_based_eval_arrays = &arrays;
            }
            ~EvalContextGuard() {
                tls_one_based_eval_arrays = nullptr;
                tls_integrator_ctx = nullptr;
            }
        } guard(ckt.integrator_ctx, eval_arrays);
        // Native devices and translated ngspice shims share one buffer: the
        // shims stamp through one_based_rhs[1..n] (published via
        // tls_one_based_eval_arrays), while native devices get the same
        // storage as a zero-based view.  No bridging copies, and no way for a
        // device to be wired to the wrong convention.
        tls_device_load_error = false;
        if (opts.threads <= 1 ||
            !workspace.parallel_load.run(load_order, opts.threads, solution, mat, eval_arrays))
            for (Device* dev : load_order)
                dev->evaluate(solution, mat,
                              std::span<double>(one_based_rhs.data() + 1, n));
        // niiter.c:82-88: a CKTload error ends NIiter with that error.
        if (tls_device_load_error) {
            tls_device_load_error = false;
            return {false, iter + 1, 0.0, -1};
        }

        // NIiter's UIC preamble loads initial device states once, without
        // solving an operating point. Keep the prescribed initial voltages;
        // the first transient step will solve the circuit equations.
        if ((saved_mode & MODETRANOP_BIT) && (saved_mode & MODEUIC_BIT))
            return NewtonResult{true, 0, 0.0, -1};

        ckt.load_node_shunts(mat);

        // Hand the accumulated loads back to the zero-based vector the solver
        // takes.  One unconditional copy, versus the two-or-more the old
        // per-device convention switch performed on mixed circuits.
        std::copy(one_based_rhs.begin() + 1, one_based_rhs.end(), rhs.begin());

        // Dead nodes (see dead_diag_offsets above): ngspice 47 never
        // factors a matrix row that holds no element, so the node's solution
        // is its right-hand side unchanged (a 1u source gives -1u volts) and
        // gmin is not applied to it.  A unit diagonal reproduces that.
        for (MatrixOffset off : dead_diag_offsets)
            mat.add(off, 1.0);

        // Pseudo-transient companion current: inject G*V_old for each node
        // to complete the backward Euler companion model (C/dt shunt + source).
        if (opts.ptc_g > 0.0 && opts.ptc_prev != nullptr) {
            for (int32_t i = 0; i < opts.ptc_num_nodes; ++i) {
                rhs[i] += opts.ptc_g * opts.ptc_prev[i];
            }
        }

        // CKTload ends with the nodeset and .ic assignments, which replace
        // whatever the loads above wrote into those rows.
        if (!forced.rows.empty()) {
            const double src_fact = ckt.integrator_ctx.options
                                        ? ckt.integrator_ctx.options->src_fact
                                        : 1.0;
            load_nodeset_ic(forced, ckt.integrator_ctx.mode, src_fact, mat, rhs);
        }

        // Check if any device changed matrix structure this iteration
        // (e.g. a switch flipped state).  If so, force full numeric
        // factorization for this solve to re-establish valid pivot ordering.
        // Only relevant during DC — transient already handles this via the
        // warm-start path.
        if (!(saved_mode & MODETRAN_BIT)) {
            for (const Device* dev : load_order) {
                if (dev->matrix_structure_changed()) {
                    force_numeric = true;
                    break;
                }
            }
        }

        // Compute residual norm from the RHS before the solve overwrites it.
        max_residual = 0.0;
        worst_idx = -1;
        if (workspace.track_residual) {
            for (int32_t i = 0; i < num_nodes; ++i) {
                double r = std::abs(rhs[i]);
                if (r > max_residual) {
                    max_residual = r;
                    worst_idx = i;
                }
            }
        }

        // ngspice niiter.c:107-110: force full reorder when in MODEINITJCT.
        int cur_mode = ckt.integrator_ctx.mode;
        // NISHOULDREORDER is consumed by SMPreorder in this iteration.  Do
        // not latch the request across later MODEINITFLOAT iterations.
        const bool always_reorder =
            (cur_mode & MODEINITJCT_BIT) ||
            ((cur_mode & MODEINITTRAN_BIT) && iter == 0);

        // Factorize: try refactorize first (reuses pivot order).  If
        // refactorization finds a singular pivot, match ngspice NIiter: mark
        // the matrix for a full reorder and retry without solving the failed
        // factorization.  A singular full reorder means this Newton attempt
        // failed at the current continuation point.
        if (force_numeric || always_reorder) {
            bool singular = solver.numeric(pattern, mat, opts.diag_gmin);
            if (singular) {
                // niiter.c:127-140 (event circuits only, see elaborate.hpp).
                if (ckt.has_event_instances())
                    event::report_singular_matrix(ckt, solver.where_singular());
                return {false, iter + 1, max_residual, worst_idx};
            }
            // SMPreorder clears NISHOULDREORDER.  A mode transition below may
            // request another full reorder for the following iteration.
            force_numeric = false;
        } else {
            try {
                bool singular = solver.refactorize(mat, opts.diag_gmin);
                if (singular) {
                    force_numeric = true;
                    continue;
                }
            } catch (const std::exception&) {
                bool singular = solver.numeric(pattern, mat, opts.diag_gmin);
                if (singular) {
                    if (ckt.has_event_instances())
                        event::report_singular_matrix(ckt, solver.where_singular());
                    return {false, iter + 1, max_residual, worst_idx};
                }
                force_numeric = false;
            }
        }


        // Only node damping reads the pre-solve state.
        const int32_t num_states = ckt.num_states();
        if (may_damp) {
            if (static_cast<int32_t>(old_state0.size()) != num_states)
                old_state0.resize(num_states);
            if (num_states > 0)
                std::copy_n(ckt.state0(), num_states, old_state0.begin());
        }

        // Solve: rhs is overwritten with the new solution.  Devices limit
        // their junction voltages inside their own loads, as in ngspice.
        solver.solve(rhs);
        std::copy(rhs.begin(), rhs.end(), solution.begin());

        // ngspice niiter.c tests `iterno > maxIter` immediately after the
        // solve and before convergence testing, damping, or the RHS-buffer
        // swap.  Keep the iterate that was used for this load (CKTrhsOld),
        // while retaining the freshly evaluated device state0.
        if (iter == opts.max_iter) {
            std::copy(old_solution.begin(), old_solution.end(), solution.begin());
            if (opts.verbose)
                std::cerr << "[newton] NOT converged after " << (iter + 1)
                          << " iter (limit " << opts.max_iter << ")\n";
            return {false, iter + 1, max_residual, worst_idx};
        }

        // Check convergence
        bool converged = true;
        for (int32_t i = 0; i < n; ++i) {
            double v_new = solution[i];
            if (std::isnan(v_new) || std::isinf(v_new)) {
                converged = false;
                break;
            }
            double v_old = old_solution[i];
            double diff = std::abs(v_new - v_old);

            if (ckt.is_voltage_variable(i)) {
                // Node voltage convergence
                double tol = opts.reltol * std::max(std::abs(v_new), std::abs(v_old)) + opts.vntol;
                if (diff > tol) {
                    converged = false;
                    break;
                }
            } else {
                // Branch current convergence
                double tol = opts.reltol * std::max(std::abs(v_new), std::abs(v_old)) + opts.abstol;
                if (diff > tol) {
                    converged = false;
                    break;
                }
            }
        }

        if (opts.verbose) {
            double worst_ratio = 0.0;
            double worst_diff  = 0.0;
            int32_t worst      = -1;
            for (int32_t i = 0; i < n; ++i) {
                double v_new = solution[i];
                double v_old = old_solution[i];
                double diff  = std::abs(v_new - v_old);
                double other = ckt.is_voltage_variable(i) ? opts.vntol : opts.abstol;
                double tol   = opts.reltol * std::max(std::abs(v_new), std::abs(v_old)) + other;
                double ratio = (tol > 0.0) ? diff / tol : 0.0;
                if (ratio > worst_ratio) { worst_ratio = ratio; worst_diff = diff; worst = i; }
            }
            std::cerr << "[newton] iter=" << iter
                      << " max_diff=" << worst_diff
                      << " worst_idx=" << worst;
            if (worst >= 0 && worst < num_nodes)
                std::cerr << " (" << ckt.node_name(worst) << ")";
            std::cerr << (converged ? " (converged)" : "")
                      << "\n";
        }

        // ngspice NIiter does not accept convergence on the first iteration
        // of a call; it skips NIconvTest and forces CKTnoncon=1 for iterno==1.
        if (iter == 0)
            converged = false;

        // Device-specific convergence check (e.g. BSIM4v7 current-based
        // convergence).  Only evaluated when node/branch convergence passed,
        // so it is purely additive — both must pass.
        if (converged && ckt.has_code_model_devices()) {
            converged = code_model_circuit_converged(load_order, solution, opts);
        } else if (converged) {
            for (const Device* dev : load_order) {
                if (!dev->device_converged(solution)) {
                    converged = false;
                    if (opts.verbose)
                        std::cerr << "[newton] device '" << dev->name()
                                  << "' reports non-convergence\n";
                    break;
                }
            }
        }

        // Node damping (ngspice niiter.c:295-323) is applied only after the
        // iteration has already been found non-converged.  This keeps the
        // convergence test on the raw Newton proposal and damps only the value
        // carried into the next load.
        if (!converged && may_damp && iter > 0) {
            double max_diff = 0.0;
            for (int32_t i = 0; i < num_nodes; ++i) {
                if (!ckt.is_voltage_variable(i)) continue;
                double diff = std::abs(solution[i] - old_solution[i]);
                if (diff > max_diff)
                    max_diff = diff;
            }
            if (max_diff > 10.0) {
                double damp_factor = 10.0 / max_diff;
                if (damp_factor < 0.1)
                    damp_factor = 0.1;
                for (int32_t i = 0; i < num_nodes; ++i) {
                    if (!ckt.is_voltage_variable(i)) continue;
                    solution[i] = old_solution[i] + damp_factor * (solution[i] - old_solution[i]);
                }
                const std::vector<int32_t>& opaque = ckt.non_numeric_states();
                if (opaque.empty()) {
                    for (int32_t i = 0; i < num_states; ++i) {
                        ckt.state0()[i] = old_state0[i] + damp_factor * (ckt.state0()[i] - old_state0[i]);
                    }
                } else {
                    // Slots holding non-numeric data (an XSPICE hybrid's
                    // Digital_t) keep their loaded bytes.
                    std::size_t next_opaque = 0;
                    for (int32_t i = 0; i < num_states; ++i) {
                        if (next_opaque < opaque.size() && opaque[next_opaque] == i) {
                            ++next_opaque;
                            continue;
                        }
                        ckt.state0()[i] = old_state0[i] + damp_factor * (ckt.state0()[i] - old_state0[i]);
                    }
                }
            }
        }

        // -----------------------------------------------------------------
        // Post-iteration init-phase flip (matches ngspice NIiter.c:234-269).
        //
        // The mode is modified in-place on ckt.integrator_ctx.mode so that
        // the NEXT iteration and continuation calls see the updated phase.
        // -----------------------------------------------------------------
        int m = ckt.integrator_ctx.mode;

        if (m & MODEINITFLOAT_BIT) {
            // niiter.c:327-331: the first MODEINITFLOAT iteration after
            // MODEINITFIX is never accepted when the circuit has nodesets.
            if ((m & MODEDC_BIT) && had_nodeset) {
                if (ipass) converged = false;
                ipass = false;
            }
            // Corrector phase: convergence check is meaningful.  Continuation
            // callers retain CKTrhsOld, the iterate against which CKTrhs just
            // converged, so keep the same side of the NIiter buffer pair.
            if (converged) {
                if (preserve_previous_on_convergence)
                    std::copy(old_solution.begin(), old_solution.end(), solution.begin());
                return {true, iter + 1, max_residual, worst_idx};
            }
            // else: keep iterating in MODEINITFLOAT
        } else if (m & MODEINITJCT_BIT) {
            // Junction-init -> fix mode (try reading CKTrhsOld next iter)
            ckt.integrator_ctx.mode = (m & ~INITF_MASK) | MODEINITFIX_BIT;
            force_numeric = true;
        } else if (m & MODEINITFIX_BIT) {
            // Fix mode -> float once converged under FIX
            if (converged)
                ckt.integrator_ctx.mode = (m & ~INITF_MASK) | MODEINITFLOAT_BIT;
            // else: stay in MODEINITFIX and keep iterating
            ipass = true;
        } else if (m & MODEINITSMSIG_BIT) {
            ckt.integrator_ctx.mode = (m & ~INITF_MASK) | MODEINITFLOAT_BIT;
        } else if (m & MODEINITTRAN_BIT) {
            // First transient step: predictor/init -> corrector
            ckt.integrator_ctx.mode = (m & ~INITF_MASK) | MODEINITFLOAT_BIT;
            // niiter.c sets NISHOULDREORDER after the first MODEINITTRAN load,
            // so the first corrector receives its own full pivot search.
            force_numeric = true;
        } else if (m & MODEINITPRED_BIT) {
            // Subsequent transient steps: predictor -> corrector
            ckt.integrator_ctx.mode = (m & ~INITF_MASK) | MODEINITFLOAT_BIT;
        } else {
            // No init flag set (shouldn't happen in well-formed usage).
            // If already converged, return success.
            if (converged) {
                std::copy(old_solution.begin(), old_solution.end(), solution.begin());
                return {true, iter + 1, max_residual, worst_idx};
            }
        }
    }

    // Loop fell through the `iter <= max_iter` bound without a graceful return.
    // This happens when the final iteration ends in a singular-refactor `continue`
    // (above), which bumps iter past the limit before the iter==max_iter check at
    // the top of the body can return. Treat it as non-convergence — identical to
    // that check — so the DC continuation cascade (gmin, gain stepping, …) can
    // take over, rather than aborting the whole simulation with a logic_error.
    return {false, opts.max_iter + 1, max_residual, worst_idx};
}

} // namespace neospice
