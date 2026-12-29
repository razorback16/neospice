/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(tfan.c) and derive from the earlier SPICE2G6 (1983) Fortran,
tracing to L. Nagel's SPICE, UC Berkeley ERL Memorandum M382 (1973).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/tf.hpp"
#include "core/dc.hpp"
#include "core/newton.hpp"
#include "core/convergence.hpp"
#include "core/neo_solver.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "core/ckt_mode.hpp"
#include "event/kernel.hpp"
#include "event/event_op.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace neospice {

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

// The G matrix of an AC analysis at `solution`: a CKTload in MODEINITSMSIG,
// then the real part of each device's AC load.
static NumericMatrix operating_point_conductances(Circuit& ckt,
                                                  const std::vector<double>& solution) {
    NumericMatrix G(ckt.pattern()), C(ckt.pattern());
    std::vector<double> rhs(ckt.num_vars(), 0.0);
    ckt.integrator_ctx.options = &ckt.options;
    ckt.integrator_ctx.mode = MODEAC_BIT | MODEINITSMSIG_BIT;
    struct ContextGuard {
        explicit ContextGuard(const IntegratorCtx& c) { tls_integrator_ctx = &c; }
        ~ContextGuard() { tls_integrator_ctx = nullptr; }
    } guard(ckt.integrator_ctx);
    for (Device* dev : ckt.device_load_order()) dev->evaluate(solution, G, rhs);
    G.clear();
    for (Device* dev : ckt.device_load_order()) dev->ac_stamp(solution, G, C);
    ckt.load_node_shunts(G);
    return G;
}

TFResult solve_tf(Circuit& ckt, const std::string& output_var,
                  const std::string& input_src) {
    auto t_start = std::chrono::steady_clock::now();
    const int32_t n = ckt.num_vars();
    const auto& pattern = ckt.pattern();

    // ---------------------------------------------------------------
    // 1. DC operating point: tfanal.c:44, CKTop(ckt, MODEDCOP|MODEINITJCT,
    //    MODEDCOP|MODEINITFLOAT, CKTdcMaxIter), once.
    // ---------------------------------------------------------------
    // TF has do_ic 0 (tfsetp.c), so CKTdoJob does not call CKTic and the
    // .nodeset and .ic values are not start values.  newton_solve still
    // enforces the nodesets in MODEINITJCT and MODEINITFIX, as CKTload does
    // once a do_ic analysis has created their diagonal elements.
    ckt.clear_operating_point();
    // Invalid model expressions are input errors, not nonconvergence.
    ckt.prepare_temperature(ckt.options.temp, ckt.options.tnom);
    // Without CKTic the start vector is the CKTrhsOld the previous analysis
    // of the job left, zeros for the first.
    std::vector<double> solution = ckt.job_start_vector();

    auto solver = std::make_unique<NeoSolver>();
    solver->symbolic(pattern);
    ckt.continue_job_matrix(*solver);

    // CKTdoJob runs EVTsetup before the analysis (cktdojob.c:188-205). TFan
    // has no XSPICE block (tfanal.c:44-47): its CKTop is the analog one, with
    // no EVTop, so the event instances keep the state EVTsetup left and the
    // hybrid instances load through CKTop's Newton iterations.
    if (ckt.has_event_instances()) {
        event::EventKernel& kernel = *ckt.event_kernel();
        for (int i = 0; i < kernel.counts().num_insts; ++i)
            if (kernel.instance(i).model == nullptr)
                throw UnsupportedInputError("TF analysis of XSPICE instance " +
                                            kernel.instance(i).name +
                                            ": it has no code model");
        kernel.setup("tf");
        event::apply_event_options(kernel, ckt.options);
    }

    SimStatus op_status;
    // tfanal.c:45 keeps the MODEUIC bit an earlier uic transient left.
    const int uic_bit = ckt.job_uic_bit();
    const auto result = ckt_op(ckt, *solver, solution, uic_bit | MODEDCOP_BIT | MODEINITJCT_BIT,
                               uic_bit | MODEDCOP_BIT | MODEINITFLOAT_BIT, op_status);
    // TFanal solves its two systems into CKTrhs (tfanal.c:87,150), so
    // CKTrhsOld stays at the operating point.
    ckt.set_job_rhs_old(solution);
    if (!result.converged) {
        SimStatus fail_status = op_status;
        if (!ckt.options.no_throw) {
            throw SimulationError("TF: DC operating point failed to converge",
                                  fail_status);
        }
        auto t_end = std::chrono::steady_clock::now();
        fail_status.elapsed_seconds =
            std::chrono::duration<double>(t_end - t_start).count();
        TFResult fail_result;
        fail_result.output_var = output_var;
        fail_result.input_src = input_src;
        fail_result.transfer_function = 0.0;
        fail_result.input_impedance = 0.0;
        fail_result.output_impedance = 0.0;
        fail_result.status = fail_status;
        return fail_result;
    }

    // ---------------------------------------------------------------
    // 3. tfanal.c:140-156 calls SMPsolve on the factorization CKTop left
    //    behind: the matrix of the last Newton iteration with only the
    //    CKTdiagGmin of that iteration added.  The solver already holds that
    //    factorization, so no Jacobian is rebuilt here, except for a circuit
    //    with a device whose load matrix is not the derivative of its currents
    //    (docs/source-compatibility.md).
    // ---------------------------------------------------------------
    NeoSolver exact;
    ISolver* factors = solver.get();
    if (std::any_of(ckt.devices().begin(), ckt.devices().end(),
                    [](const auto& dev) { return dev->approximate_jacobian(); })) {
        const NumericMatrix G = operating_point_conductances(ckt, solution);
        exact.symbolic(pattern);
        if (exact.numeric(pattern, G))  // true when singular
            throw SimulationError("TF: singular matrix", op_status);
        factors = &exact;
    }

    // ---------------------------------------------------------------
    // 4. Find the input source
    // ---------------------------------------------------------------
    std::string src_lower = to_lower(input_src);
    VSource* vsrc = nullptr;
    ISource* isrc = nullptr;

    for (auto& dev : ckt.devices()) {
        if (auto* vs = dynamic_cast<VSource*>(dev.get())) {
            if (to_lower(vs->name()) == src_lower) { vsrc = vs; break; }
        }
        if (auto* is = dynamic_cast<ISource*>(dev.get())) {
            if (to_lower(is->name()) == src_lower) { isrc = is; break; }
        }
    }

    if (!vsrc && !isrc) {
        throw std::invalid_argument("TF: input source '" + input_src + "' not found");
    }

    // ---------------------------------------------------------------
    // 5. Parse the output variable
    // ---------------------------------------------------------------
    std::string out_lower = to_lower(output_var);
    bool out_is_voltage = false;
    bool out_is_current = false;
    int32_t out_pos = -1;   // positive output node (for voltage)
    int32_t out_neg = -1;   // negative output node (for voltage)
    int32_t out_branch = -1;  // branch index (for current)

    if (out_lower.size() > 2 && out_lower[0] == 'v' && out_lower[1] == '(') {
        // Voltage output: v(node) or v(n+,n-)
        out_is_voltage = true;
        std::string inner = out_lower.substr(2, out_lower.size() - 3); // strip v( and )
        auto comma = inner.find(',');
        if (comma != std::string::npos) {
            std::string node_p = inner.substr(0, comma);
            std::string node_n = inner.substr(comma + 1);
            // Trim whitespace
            while (!node_p.empty() && node_p.back() == ' ') node_p.pop_back();
            while (!node_n.empty() && node_n.front() == ' ') node_n.erase(node_n.begin());
            out_pos = ckt.node_index(node_p);
            out_neg = ckt.node_index(node_n);
            if (out_pos < 0 && node_p != "0" && node_p != "gnd") {
                throw std::invalid_argument("TF: output node '" + node_p + "' not found");
            }
            if (out_neg < 0 && node_n != "0" && node_n != "gnd") {
                throw std::invalid_argument("TF: output node '" + node_n + "' not found");
            }
        } else {
            out_pos = ckt.node_index(inner);
            if (out_pos < 0 && inner != "0" && inner != "gnd") {
                throw std::invalid_argument("TF: output node '" + inner + "' not found");
            }
            out_neg = GROUND_INTERNAL;  // single-node: reference to ground
        }
    } else if (out_lower.size() > 2 && out_lower[0] == 'i' && out_lower[1] == '(') {
        // Current output: i(vsource)
        out_is_current = true;
        std::string dev_name = out_lower.substr(2, out_lower.size() - 3);
        // Find the device's branch index
        for (auto& dev : ckt.devices()) {
            if (to_lower(dev->name()) == dev_name) {
                out_branch = dev->branch_index();
                break;
            }
        }
        if (out_branch < 0) {
            throw std::invalid_argument("TF: output current source '" + dev_name + "' not found or has no branch");
        }
    } else {
        throw std::invalid_argument("TF: unrecognized output variable '" + output_var + "'");
    }

    // ---------------------------------------------------------------
    // 6. First solve: transfer function and input impedance
    //    (matches ngspice tfanal.c lines 74-88)
    // ---------------------------------------------------------------
    TFResult tf;
    tf.output_var = out_lower;
    tf.input_src = src_lower;

    std::vector<double> rhs1(n, 0.0);

    if (isrc) {
        // ISource input: inject unit current perturbation at the source nodes
        // ngspice: rhs[node1] -= 1; rhs[node2] += 1
        if (isrc->pos_node() >= 0) rhs1[isrc->pos_node()] -= 1.0;
        if (isrc->neg_node() >= 0) rhs1[isrc->neg_node()] += 1.0;
    } else {
        // VSource input: inject unit voltage excitation at the branch equation
        int32_t insrc = vsrc->branch_index();
        rhs1[insrc] += 1.0;
    }

    factors->solve(rhs1);

    // Transfer function
    if (out_is_voltage) {
        double vp = (out_pos >= 0) ? rhs1[out_pos] : 0.0;
        double vn = (out_neg >= 0) ? rhs1[out_neg] : 0.0;
        tf.transfer_function = vp - vn;
    } else {
        tf.transfer_function = rhs1[out_branch];
    }

    // Input impedance
    if (isrc) {
        // For ISource: Zin = V(node2) - V(node1) (voltage across the source per unit current)
        double vn2 = (isrc->neg_node() >= 0) ? rhs1[isrc->neg_node()] : 0.0;
        double vn1 = (isrc->pos_node() >= 0) ? rhs1[isrc->pos_node()] : 0.0;
        tf.input_impedance = vn2 - vn1;
    } else {
        // For VSource: Zin = -1 / rhs1[branch] (current response to unit voltage)
        int32_t insrc = vsrc->branch_index();
        if (std::abs(rhs1[insrc]) < 1e-20) {
            tf.input_impedance = 1e20;
        } else {
            tf.input_impedance = -1.0 / rhs1[insrc];
        }
    }

    // ---------------------------------------------------------------
    // 7. Second solve: output impedance
    //    (matches ngspice tfanal.c lines 140-157)
    // ---------------------------------------------------------------
    // Check if output source == input source (optimization from ngspice)
    if (out_is_current) {
        std::string out_dev = out_lower.substr(2, out_lower.size() - 3);
        if (out_dev == src_lower) {
            tf.output_impedance = tf.input_impedance;
            auto t_end = std::chrono::steady_clock::now();
            tf.status = op_status;
            tf.status.converged = true;
            tf.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
            ckt.keep_matrix(std::move(solver));
            return tf;
        }
    }

    std::vector<double> rhs2(n, 0.0);

    if (out_is_voltage) {
        // Inject unit current at output nodes
        // ngspice: rhs[outPos] -= 1; rhs[outNeg] += 1
        if (out_pos >= 0) rhs2[out_pos] -= 1.0;
        if (out_neg >= 0) rhs2[out_neg] += 1.0;
    } else {
        // Output is a branch current: inject unit excitation at that branch
        rhs2[out_branch] += 1.0;
    }

    factors->solve(rhs2);

    // Output impedance
    if (out_is_voltage) {
        // ngspice: outputs[2] = rhs[outNeg] - rhs[outPos]
        double vp = (out_pos >= 0) ? rhs2[out_pos] : 0.0;
        double vn = (out_neg >= 0) ? rhs2[out_neg] : 0.0;
        tf.output_impedance = vn - vp;
    } else {
        if (std::abs(rhs2[out_branch]) < 1e-20) {
            tf.output_impedance = 1e20;
        } else {
            tf.output_impedance = 1.0 / std::max(1e-20, rhs2[out_branch]);
        }
    }

    auto t_end = std::chrono::steady_clock::now();
    tf.status = op_status;
    tf.status.converged = true;
    tf.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
    ckt.keep_matrix(std::move(solver));
    return tf;
}

} // namespace neospice
