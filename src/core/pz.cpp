/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(pzan.c / pzsetup.c, pole-zero analysis) and derive from the earlier
SPICE2G6 (1983) Fortran, tracing to L. Nagel's SPICE, UC Berkeley
ERL Memorandum M382 (1973).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/pz.hpp"
#include "devices/ltra.hpp"
#include "devices/tline.hpp"
#include "core/circuit.hpp"
#include "core/ac.hpp"
#include "core/dc.hpp"
#include "core/newton.hpp"
#include "core/convergence.hpp"
#include "core/neo_solver.hpp"
#include "core/ckt_mode.hpp"
#include "event/event_op.hpp"
#include "devices/vsource.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <stdexcept>
#include <vector>

extern "C" void dggev_(char* jobvl, char* jobvr, int* n,
                       double* a, int* lda, double* b, int* ldb,
                       double* alphar, double* alphai, double* beta,
                       double* vl, int* ldvl, double* vr, int* ldvr,
                       double* work, int* lwork, int* info);

namespace neospice {

PZResult solve_pz(Circuit& ckt,
                  const std::string& in_pos, const std::string& in_neg,
                  const std::string& out_pos, const std::string& out_neg,
                  PZTransferType transfer, PZType type)
{
    auto t_start = std::chrono::steady_clock::now();
    const int32_t n = ckt.num_vars();

    // PZan has no XSPICE block (pzan.c:17-80): the event kernel is not set
    // up for it here, so a circuit with event instances is refused.
    event::refuse_event_analysis(ckt, "PZ analysis");
    // The code models have no DEVpzLoad (cmpp/writ_ifs.c:1100): ngspice 47
    // leaves their equations empty and finds no root.
    if (ckt.has_code_model_devices())
        throw UnsupportedInputError(
            "PZ analysis of a circuit with XSPICE code models is not supported: ngspice 47 has "
            "no pole-zero load for them");

    require_ac_loads(ckt, "PZ analysis");

    // PZinit (pzan.c:93-127) runs before the operating point.
    for (const auto& dev : ckt.devices()) {
        if (dynamic_cast<const TransmissionLine*>(dev.get()) ||
            dynamic_cast<const LossyTransmissionLine*>(dev.get()))
            throw std::runtime_error("PZ analysis: transmission lines not supported");
    }
    {
        auto index_of = [&](const std::string& name) -> int32_t {
            try {
                return ckt.node_index(name);
            } catch (const std::out_of_range&) {
                throw std::runtime_error("PZ analysis: node '" + name + "' not found");
            }
        };
        const int32_t ip = index_of(in_pos), in = index_of(in_neg);
        const int32_t op = index_of(out_pos), on = index_of(out_neg);
        if (ip == in) throw std::runtime_error("PZ analysis: input is shorted");
        if (op == on) throw std::runtime_error("PZ analysis: output is shorted");
        if (transfer == PZTransferType::VOLTAGE && ip == op && in == on)
            throw std::runtime_error("PZ analysis: transfer function is unity");
        if (transfer == PZTransferType::VOLTAGE && ip == on && in == op)
            throw std::runtime_error("PZ analysis: transfer function is -1");
    }

    // 1. DC operating point (same approach as ac.cpp)
    // The start vector is the CKTrhsOld the previous analysis of the job
    // left (zeros for the first).  PZ has do_ic set: CKTic seeds .nodeset,
    // then .ic (cktic.c).  CKTpzSetup's NIreinit (cktpzset.c:153) then
    // allocates zeroed vectors, so PZ leaves CKTrhsOld at zero.
    std::vector<double> dc_solution = ckt.job_start_vector();
    seed_nodeset_ic(ckt, dc_solution);

    auto dc_solver = std::make_unique<NeoSolver>();
    dc_solver->symbolic(ckt.pattern());
    ckt.continue_job_matrix(*dc_solver);
    ckt.integrator_ctx.options = &ckt.options;


    // pzan.c:41: CKTop(ckt, MODEDCOP|MODEINITJCT, MODEDCOP|MODEINITFLOAT,
    // CKTdcMaxIter).
    SimStatus op_status;
    // pzan.c:41 keeps the MODEUIC bit an earlier uic transient left.
    const int uic_bit = ckt.job_uic_bit();
    const auto dc_result = ckt_op(ckt, *dc_solver, dc_solution,
                                  uic_bit | MODEDCOP_BIT | MODEINITJCT_BIT,
                                  uic_bit | MODEDCOP_BIT | MODEINITFLOAT_BIT, op_status);
    ckt.set_job_rhs_old(dc_result.converged
                            ? std::vector<double>(static_cast<std::size_t>(n), 0.0)
                            : dc_solution);
    if (!dc_result.converged) {
        SimStatus fail_status = op_status;
        if (!ckt.options.no_throw) {
            throw SimulationError(
                "PZ analysis: DC operating point failed to converge",
                fail_status);
        }
        auto t_end = std::chrono::steady_clock::now();
        fail_status.elapsed_seconds =
            std::chrono::duration<double>(t_end - t_start).count();
        PZResult fail_result;
        fail_result.type = type;
        fail_result.transfer_type = transfer;
        fail_result.input_pos = in_pos;
        fail_result.input_neg = in_neg;
        fail_result.output_pos = out_pos;
        fail_result.output_neg = out_neg;
        fail_result.status = fail_status;
        return fail_result;
    }

    // CKTpzSetup destroys the circuit matrix (cktpzset.c:27-28).
    ckt.forget_matrix();

    // pzan.c:53-65: with keepopinfo, CKTdump of CKTrhsOld (the operating
    // point; the MODEINITSMSIG CKTload leaves it alone) before CKTpzSetup.
    std::shared_ptr<const DCResult> keepopinfo_plot;
    if (ckt.options.keepopinfo)
        keepopinfo_plot = std::make_shared<const DCResult>(keepopinfo_operating_point(ckt, dc_solution));

    // 2. MODEINITSMSIG pass — compute small-signal parameters at DC operating point
    {
        ckt.integrator_ctx.mode = MODEAC_BIT | MODEINITSMSIG_BIT;

        NumericMatrix smsig_mat(ckt.pattern());
        smsig_mat.clear();
        std::vector<double> smsig_rhs(n, 0.0);

        struct IntegratorCtxGuard {
            IntegratorCtxGuard(const IntegratorCtx& c) { tls_integrator_ctx = &c; }
            ~IntegratorCtxGuard()                      { tls_integrator_ctx = nullptr; }
        } guard(ckt.integrator_ctx);
        for (auto& dev : ckt.devices()) {
            dev->evaluate(dc_solution, smsig_mat, smsig_rhs);
        }
    }

    // 3. Build sparse G and C matrices
    const auto& pattern = ckt.pattern();
    NumericMatrix G(pattern);
    NumericMatrix C(pattern);
    G.clear();
    C.clear();
    for (auto& dev : ckt.devices()) {
        dev->ac_stamp(dc_solution, G, C);
    }
    ckt.stamp_dead_nodes(G);
    // CKTpzLoad (cktpzld.c) has no `rshunt` conductances.

    // 4. Convert to dense column-major matrices (LAPACK format)
    std::vector<double> Gdense(n * n, 0.0);
    std::vector<double> Cdense(n * n, 0.0);
    const auto& entries = pattern.entries();
    for (int32_t k = 0; k < pattern.nnz(); ++k) {
        int32_t row = entries[k].first;
        int32_t col = entries[k].second;
        Gdense[col * n + row] = G.data()[k];   // column-major
        Cdense[col * n + row] = C.data()[k];
    }

    // vsrcpzld.c: a V source with an AC keyword has no effective
    // contribution, its branch equation reading I = 0 (an open circuit); a DC
    // source shorts its nodes as in AC.
    for (auto& dev : ckt.devices()) {
        const auto* vs = dynamic_cast<const VSource*>(dev.get());
        if (!vs || !vs->ac_given()) continue;
        const int32_t branch = vs->branch_index();
        if (branch < 0 || branch >= n) continue;
        for (int col = 0; col < n; ++col) Gdense[col * n + branch] = 0.0;
        Gdense[branch * n + branch] = 1.0;
    }

    // The unknown u = scale*u' and its equation divided by the scale: the same
    // roots from a pencil whose entries are of comparable size.
    for (auto& dev : ckt.devices())
        for (const auto& [var, scale] : dev->small_unknowns()) {
            if (var < 0 || var >= n) continue;
            for (int row = 0; row < n; ++row) {
                Gdense[var * n + row] *= scale;
                Cdense[var * n + row] *= scale;
            }
            for (int col = 0; col < n; ++col) {
                Gdense[col * n + var] /= scale;
                Cdense[col * n + var] /= scale;
            }
        }

    PZResult result;
    result.type = type;
    result.keepopinfo_plot = std::move(keepopinfo_plot);
    result.transfer_type = transfer;
    result.input_pos = in_pos;
    result.input_neg = in_neg;
    result.output_pos = out_pos;
    result.output_neg = out_neg;

    // 5. Roots by generalized eigenvalue: det(G + sC) with an optional
    //    border, G*x = lambda*C*x => s = -lambda.  cktpzset.c builds the
    //    function whose roots 47 finds: for the zeros Vo/Ii, with the unit
    //    current injected between the input nodes and the voltage read between
    //    the output nodes; for the poles of a voltage-input transfer function
    //    Vi/Ii (the input nodes held, as if shorted); for a current input the
    //    plain determinant.  The border [[Y, b], [c^T, 0]] has the same
    //    determinant as Y * (c^T Y^-1 b), so its finite eigenvalues are the
    //    roots of that function.
    auto node_var = [&](const std::string& name) -> int32_t {
        try {
            return ckt.node_index(name);
        } catch (const std::out_of_range&) {
            throw std::runtime_error("PZ analysis: node '" + name + "' not found");
        }
    };
    const int32_t ip = node_var(in_pos), in = node_var(in_neg);
    const int32_t op = node_var(out_pos), on = node_var(out_neg);

    auto roots_of = [&](bool bordered, int32_t c_pos, int32_t c_neg) {
        const int m = bordered ? n + 1 : n;
        std::vector<double> A(static_cast<std::size_t>(m) * m, 0.0);
        std::vector<double> B(static_cast<std::size_t>(m) * m, 0.0);
        for (int col = 0; col < n; ++col)
            for (int row = 0; row < n; ++row) {
                A[static_cast<std::size_t>(col) * m + row] = Gdense[col * n + row];
                B[static_cast<std::size_t>(col) * m + row] = Cdense[col * n + row];
            }
        if (bordered) {
            auto set = [&](int row, int col, double v) {
                if (row >= 0 && col >= 0) A[static_cast<std::size_t>(col) * m + row] += v;
            };
            if (ip >= 0 && ip < n) set(ip, n, 1.0);
            if (in >= 0 && in < n) set(in, n, -1.0);
            if (c_pos >= 0 && c_pos < n) set(n, c_pos, 1.0);
            if (c_neg >= 0 && c_neg < n) set(n, c_neg, -1.0);
        }
        double norm_a = 0.0, norm_b = 0.0;
        for (double v : A) norm_a = std::max(norm_a, std::abs(v));
        for (double v : B) norm_b = std::max(norm_b, std::abs(v));

        char jobvl = 'N', jobvr = 'N';
        int mm = m, lda = m, ldb = m, ldvl = 1, ldvr = 1, info = 0, lwork = -1;
        std::vector<double> alphar(m), alphai(m), beta(m);
        double vl_dummy, vr_dummy, work_opt;
        std::vector<double> Aw = A, Bw = B;
        dggev_(&jobvl, &jobvr, &mm, Aw.data(), &lda, Bw.data(), &ldb,
               alphar.data(), alphai.data(), beta.data(),
               &vl_dummy, &ldvl, &vr_dummy, &ldvr, &work_opt, &lwork, &info);
        lwork = static_cast<int>(work_opt);
        std::vector<double> work(lwork);
        Aw = A;
        Bw = B;
        dggev_(&jobvl, &jobvr, &mm, Aw.data(), &lda, Bw.data(), &ldb,
               alphar.data(), alphai.data(), beta.data(),
               &vl_dummy, &ldvl, &vr_dummy, &ldvr, work.data(), &lwork, &info);

        std::vector<std::complex<double>> roots;
        if (info != 0) return roots;
        for (int i = 0; i < mm; ++i) {
            // beta == 0 (to rounding, scaled by the matrix norms) is an
            // infinite eigenvalue: not a physical root.
            const double magnitude = std::hypot(alphar[i], alphai[i]);
            if (std::abs(beta[i]) * norm_a <= 1e-13 * magnitude * norm_b) continue;
            roots.emplace_back(-alphar[i] / beta[i], -alphai[i] / beta[i]);
        }
        std::sort(roots.begin(), roots.end(),
                  [](const auto& a, const auto& b) { return a.real() < b.real(); });
        return roots;
    };

    if (type == PZType::POLES || type == PZType::BOTH) {
        result.poles = transfer == PZTransferType::VOLTAGE ? roots_of(true, ip, in)
                                                           : roots_of(false, -1, -1);
    }
    if (type == PZType::ZEROS || type == PZType::BOTH) {
        result.zeros = roots_of(true, op, on);
    }

    auto t_end = std::chrono::steady_clock::now();
    result.status = op_status;
    result.status.converged = true;
    result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
    return result;
}

} // namespace neospice
