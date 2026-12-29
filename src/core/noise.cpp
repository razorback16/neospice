/**********
Portions of this file are translated from UC Berkeley SPICE3F5
(noisean.c, adjoint noise analysis) and derive from the earlier
SPICE2G6 (1983) Fortran, tracing to L. Nagel's SPICE, UC Berkeley
ERL Memorandum M382 (1973).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/noise.hpp"
#include "core/ac_events.hpp"
#include "event/event_op.hpp"
#include "event/event_result.hpp"
#include "core/ac.hpp"
#include "core/freq_utils.hpp"
#include "core/dc.hpp"
#include "core/neo_solver.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/inductor.hpp"
#include "core/ckt_mode.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <optional>
#include <stdexcept>
#include <unordered_map>

namespace neospice {

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

// ngspice 47 ninteg.c Nintegrate: the integral over one frequency step of the
// power law through (lastFreq, exp(lnLast)) and (freq, density).
static double nintegrate(double density, double ln_density, double ln_last_density,
                         double freq_step, double ln_freq, double ln_last_freq) {
    constexpr double kThreshold = 1e-10;  // N_INTFTHRESH, N_INTUSELOG
    auto limexp = [](double x) {
        return x > 700 ? std::exp(700.0) * (1.0 + x - 700.0) : std::exp(x);
    };
    double exponent = (ln_density - ln_last_density) / (ln_freq - ln_last_freq);
    if (std::fabs(exponent) < kThreshold) return density * freq_step;
    const double a = limexp(ln_density - exponent * ln_freq);
    exponent += 1.0;
    if (std::fabs(exponent) < kThreshold) return a * (ln_freq - ln_last_freq);
    return a * ((limexp(exponent * ln_freq) - limexp(exponent * ln_last_freq)) / exponent);
}

// noisean.c AlmostEqualUlps(start, stop, 3).
static bool almost_equal_ulps(double a, double b) {
    if (a == b) return true;
    if (std::signbit(a) != std::signbit(b)) return false;
    double lo = std::min(a, b);
    const double hi = std::max(a, b);
    for (int i = 0; i < 3; ++i) {
        lo = std::nextafter(lo, hi);
        if (lo == hi) return true;
    }
    return false;
}

NoiseResult solve_noise(Circuit& ckt,
                        const std::string& output_node,
                        const std::string& input_src,
                        ACMode mode,
                        int npoints, double fstart, double fstop,
                        int pts_per_summary,
                        const std::string& output_ref) {
    // With a hertz-dependent parameter ngspice 47 re-runs the operating
    // point at every frequency (noisean.c:373-413), for event circuits with
    // the AC analysis type still set (plan decision D5): refused for both.
    require_no_hertz_expressions(ckt, "Noise analysis");
    require_ac_loads(ckt, "Noise analysis");
    auto t_start = std::chrono::steady_clock::now();
    const int32_t n = ckt.num_vars();

    // ---------------------------------------------------------------
    // 1. Find the output node index
    // ---------------------------------------------------------------
    int32_t out_idx;
    try {
        out_idx = ckt.node_index(to_lower(output_node));
    } catch (const std::out_of_range&) {
        throw std::runtime_error("Noise analysis: output node '" + output_node + "' not found");
    }
    if (out_idx < 0) {
        throw std::runtime_error("Noise analysis: output node cannot be ground");
    }
    // noisean.c: the output is v(posOutNode) - v(negOutNode); NInzIter drives
    // the adjoint with +1 at the output and -1 at the reference node.
    int32_t ref_idx = -1;
    if (!output_ref.empty()) {
        try {
            ref_idx = ckt.node_index(to_lower(output_ref));
        } catch (const std::out_of_range&) {
            throw std::runtime_error("Noise analysis: output reference node '" + output_ref + "' not found");
        }
    }

    // ---------------------------------------------------------------
    // 2. Find the input source. ngspice 47 noisean.c accepts a Vsource or
    //    an Isource; under MODEACNOISE VSRCacLoad drives a unit value at the
    //    branch equation and ISRCacLoad drives a unit current times the
    //    source multiplier m between its nodes (isrcacld.c).
    // ---------------------------------------------------------------
    const VSource* input_vs = nullptr;
    const ISource* input_is = nullptr;
    for (const auto& dev : ckt.devices()) {
        if (to_lower(dev->name()) != to_lower(input_src)) continue;
        if (auto* vs = dynamic_cast<const VSource*>(dev.get())) {
            input_vs = vs;
            break;
        }
        if (auto* is = dynamic_cast<const ISource*>(dev.get())) {
            input_is = is;
            break;
        }
    }
    if (!input_vs && !input_is) {
        throw std::runtime_error("Noise analysis: input source '" + input_src + "' not found");
    }
    // noisean.c: E_NOACINPUT when the source card has no AC keyword.
    if (input_vs ? !input_vs->ac_given() : !input_is->ac_given()) {
        throw std::runtime_error("Noise analysis: input source '" + input_src + "' has no AC value");
    }
    int32_t input_branch = -1;
    if (input_vs) {
        input_branch = input_vs->branch_index();
        if (input_branch < 0 || input_branch >= n) {
            throw std::runtime_error("Noise analysis: input source '" + input_src +
                                     "' has invalid branch index");
        }
    }

    // ---------------------------------------------------------------
    // 3. DC operating point (same as AC analysis)
    // ---------------------------------------------------------------
    // Use the same operating-point implementation as .op and AC, including
    // reference-order true-gmin and transient continuation. A separate reduced
    // fallback chain can reject a bias point that .op successfully finds.
    std::vector<double> dc_solution;
    const bool event_circuit = ckt.has_event_instances();
    std::optional<event::EventResult> events;
    if (event_circuit) {
        // The XSPICE block of NOISEan (noisean.c:171-218, 333-343): EVTop,
        // EVTop_save and the MODEINITSMSIG CKTload, then the AC analysis
        // type. It replaces the analog operating point and the small-signal
        // pass below; the matrices and the frequency loop are shared. No
        // in-scope code model declares noise parameters (mif/mifnoise.c:
        // 461-715, D6), so the event instances add no noise source.
        auto op_solver = make_solver(n, ckt.is_linear());
        op_solver->symbolic(ckt.pattern());
        ckt.continue_job_matrix(*op_solver);
        SimStatus op_status;
        const int op_rc =
            event_small_signal_op(ckt, *op_solver, dc_solution, "noise", op_status);
        ckt.keep_matrix(std::move(op_solver));
        events = event::make_event_result(*ckt.event_kernel(), "noise");
        events->rc = op_rc;
        if (!op_status.converged) {
            NoiseResult fail_result;
            fail_result.status = op_status;
            fail_result.events = std::move(events);
            return fail_result;
        }
    } else if (ckt.options.noopac && ckt.options.deck_is_linear) {
        // noisean.c skips CKTop for a linear deck under noopac.
        dc_solution.assign(n, 0.0);
    } else {
        const auto dc = solve_dc(ckt);
        if (!dc.status.converged) {
            NoiseResult fail_result;
            fail_result.status = dc.status;
            return fail_result;
        }
        const auto* operating_point = ckt.operating_point();
        if (!operating_point || static_cast<int32_t>(operating_point->size()) != n)
            throw std::logic_error("Noise analysis: DC operating point cache missing");
        dc_solution = *operating_point;
    }

    // noisean.c:221-234: with keepopinfo, CKTdump of CKTrhsOld after the
    // MODEINITSMSIG CKTload (which leaves CKTrhsOld alone). Under noopac
    // CKTop did not run and CKTrhsOld is what the job's previous analysis
    // left.
    std::shared_ptr<const DCResult> keepopinfo_plot;
    if (ckt.options.keepopinfo)
        keepopinfo_plot = std::make_shared<const DCResult>(keepopinfo_operating_point(
            ckt, !event_circuit && ckt.options.noopac && ckt.options.deck_is_linear
                     ? ckt.job_start_vector()
                     : dc_solution));

    // ---------------------------------------------------------------
    // 4. MODEINITSMSIG pass — compute small-signal parameters
    // ---------------------------------------------------------------
    if (!event_circuit) {
        ckt.integrator_ctx.mode = MODEAC_BIT | MODEINITSMSIG_BIT;

        NumericMatrix smsig_mat(ckt.pattern());
        smsig_mat.clear();
        std::vector<double> smsig_rhs(n, 0.0);

        struct IntegratorCtxGuard {
            IntegratorCtxGuard(const IntegratorCtx& c) { tls_integrator_ctx = &c; }
            ~IntegratorCtxGuard()                      { tls_integrator_ctx = nullptr; }
        } guard(ckt.integrator_ctx);
        if (ckt.has_code_model_devices()) {
            // MIFload acts once per code-model type and once per CKTload.
            for (Device* dev : ckt.device_load_order())
                dev->evaluate(dc_solution, smsig_mat, smsig_rhs);
        } else {
            for (auto& dev : ckt.devices())
                dev->evaluate(dc_solution, smsig_mat, smsig_rhs);
        }
        event::publish_small_signal(ckt, true);
    }

    // ---------------------------------------------------------------
    // 4b. Build G and C matrices
    // ---------------------------------------------------------------
    const auto& pattern = ckt.pattern();
    NumericMatrix G(pattern);
    NumericMatrix C(pattern);
    G.clear();
    C.clear();

    if (event_circuit) {
        // CKTacLoad's order, by device type (cktacld.c): the hybrids'
        // MIFload calls come in the order ngspice 47 makes them.
        for (Device* dev : ckt.device_load_order()) dev->ac_stamp(dc_solution, G, C);
    } else {
        for (auto& dev : ckt.devices()) {
            dev->ac_stamp(dc_solution, G, C);
        }
    }
    ckt.stamp_dead_nodes(G);
    ckt.load_node_shunts(G);

    // ---------------------------------------------------------------
    // 4c. Propagate simulation temperature to all devices so that
    //     noise_sources() uses the correct temperature from SimOptions.
    // ---------------------------------------------------------------
    for (auto& dev : ckt.devices()) {
        dev->set_sim_temp(ckt.options.temp);
    }

    // ---------------------------------------------------------------
    // 5. Generate frequency points
    // ---------------------------------------------------------------
    auto freqs = generate_frequencies(mode, npoints, fstart, fstop, ckt.options.reltol, FrequencyAnalysis::Noise);
    if (freqs.empty()) {
        throw SimulationError("Noise analysis: invalid or empty frequency sweep", SimStatus{.converged = false});
    }

    // ---------------------------------------------------------------
    // 6. One complex solver for both systems, as in ngspice noisean.c:
    //    NIacIter factors Y and solves Y x = e_input for the gain, then
    //    NInzIter reuses that factorization to solve Y^T adj = e_out
    //    (SMPcaSolve -> spSolveTransposed).
    // ---------------------------------------------------------------
    auto solver = make_ac_solver(n);
    solver->symbolic(pattern);
    ckt.continue_operating_point_matrix(*solver);

    // ---------------------------------------------------------------
    // 7. Prepare result
    // ---------------------------------------------------------------
    NoiseResult noise_result;
    noise_result.frequency = freqs;
    noise_result.input_is_current = input_is != nullptr;
    noise_result.pts_per_summary = pts_per_summary;
    noise_result.keepopinfo_plot = std::move(keepopinfo_plot);
    noise_result.log_sweep = mode != ACMode::LIN;
    // noisean.c: a one-step LIN sweep, or equal start and stop, has no
    // integrated plot.
    noise_result.integrated_plot =
        !(mode == ACMode::LIN && npoints == 1) && !almost_equal_ulps(fstart, fstop);
    // Per-source history of ln(output density) for Nintegrate, and the
    // previous frequency (data->lstFreq starts at the start frequency).
    std::vector<std::vector<double>> last_ln(ckt.devices().size());
    double last_freq = freqs.front();
    constexpr double kMinLog = 1e-38;  // N_MINLOG
    for (const auto& dev : ckt.devices()) {
        // Correlated sources are not integrated generator by generator.
        if (!dev->correlated_noise_sources(1.0, dc_solution).empty())
            noise_result.integration_exact = false;
    }
    noise_result.output_noise_density.resize(freqs.size(), 0.0);
    noise_result.input_noise_density.resize(freqs.size(), 0.0);

    // Initialize per-device breakdown; remember each device's row so the
    // sweep does not look names up per frequency.
    std::vector<std::vector<double>*> device_rows(ckt.devices().size(), nullptr);
    for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
        const auto& dev = ckt.devices()[d];
        auto sources = dev->noise_sources(1.0, dc_solution);
        auto corr = dev->correlated_noise_sources(1.0, dc_solution);
        if (!sources.empty() || !corr.empty()) {
            auto& row = noise_result.device_noise[to_lower(dev->name())];
            row.resize(freqs.size(), 0.0);
            device_rows[d] = &row;
        }
    }

    // The summary vectors, by device type and then in load order (cktnoise.c).
    // summary_at[d] is the index of the first vector of device d; its last one
    // is the sum. A switch (swnoise.c) has one generator, named "", and no
    // other vector.
    constexpr std::size_t kNoSummary = static_cast<std::size_t>(-1);
    const auto is_total = [](std::span<const char* const> names) {
        return names.size() == 1 && names[0][0] == '\0';
    };
    const auto total_of = [&](std::span<const char* const> names) {
        return is_total(names) ? 0 : names.size();
    };
    std::vector<std::size_t> summary_at(ckt.devices().size(), kNoSummary);
    if (pts_per_summary != 0) {
        std::unordered_map<const Device*, std::size_t> position;
        for (std::size_t d = 0; d < ckt.devices().size(); ++d) position[ckt.devices()[d].get()] = d;
        for (const Device* dev : ckt.device_load_order()) {
            const std::size_t d = position.at(dev);
            if (!device_rows[d]) continue;
            const auto names = dev->noise_generator_names();
            if (names.size() < dev->noise_sources(1.0, dc_solution).size() || names.empty() ||
                !dev->correlated_noise_sources(1.0, dc_solution).empty()) {
                if (noise_result.unnamed_generators.empty())
                    noise_result.unnamed_generators = dev->name();
                continue;
            }
            // branch_current_key() is i(<47's instance name>).
            const std::string key = dev->branch_current_key();
            const std::string name = (names[0][0] == '.' ? "." : "_") + key.substr(2, key.size() - 3);
            summary_at[d] = noise_result.generators.size();
            for (const char* suffix : names)
                noise_result.generators.push_back({name + suffix, std::vector<double>(freqs.size())});
            if (!is_total(names))
                noise_result.generators.push_back({name, std::vector<double>(freqs.size())});
        }
    }

    // ---------------------------------------------------------------
    // 8. Frequency sweep
    // ---------------------------------------------------------------
    const int32_t nnz = pattern.nnz();
    std::vector<double> ax(2 * nnz);
    std::vector<std::complex<double>> device_rhs(n);
    // Interleaved (re, im) per variable.
    std::vector<double> rhs_gain(2 * n);
    std::vector<double> rhs_adj(2 * n);
    for (size_t fi = 0; fi < freqs.size(); ++fi) {
        double omega = 2.0 * M_PI * freqs[fi];

        ckt.integrator_ctx.ac_freq = freqs[fi];
        for (int32_t k = 0; k < nnz; ++k) {
            ax[2 * k] = G.data()[k];
            ax[2 * k + 1] = omega * C.data()[k];
        }
        std::fill(device_rhs.begin(), device_rhs.end(), std::complex<double>{});
        // Use the same frequency-dependent admittance as AC. Deterministic
        // AC-source amplitudes are excluded: noise gain uses its unit input
        // excitation and the adjoint uses a unit output excitation below.
        if (ckt.has_code_model_devices()) {
            for (Device* dev : ckt.device_load_order())
                dev->ac_stamp_freq(omega, ax, nnz, device_rhs);
        } else {
            for (auto& dev : ckt.devices()) dev->ac_stamp_freq(omega, ax, nnz, device_rhs);
        }

        if (fi == 0) {
            solver->numeric_complex(pattern, ax);
        } else {
            solver->refactorize_complex(ax);
        }

        // ---- Compute gain: Y * x = e_input ----
        // The unit input excitation of VSRCacLoad / ISRCacLoad under MODEACNOISE.
        std::fill(rhs_gain.begin(), rhs_gain.end(), 0.0);
        if (input_vs) {
            rhs_gain[2 * input_branch] = 1.0;
        } else {
            const double m = input_is->multiplier();
            const int32_t np = input_is->pos_node();
            const int32_t nn = input_is->neg_node();
            // Same orientation as ISource::apply_ac_excitation.
            if (np >= 0 && np < n) rhs_gain[2 * np] -= m * 1.0;
            if (nn >= 0 && nn < n) rhs_gain[2 * nn] += m * 1.0;
        }
        solver->solve_complex(rhs_gain);

        // Gain from input source to output node
        double gain_re = rhs_gain[2 * out_idx];
        double gain_im = rhs_gain[2 * out_idx + 1];
        if (ref_idx >= 0) {
            gain_re -= rhs_gain[2 * ref_idx];
            gain_im -= rhs_gain[2 * ref_idx + 1];
        }
        double gain_sq = gain_re * gain_re + gain_im * gain_im;

        // ---- Solve adjoint: Y^T * adj = e_out ----
        std::fill(rhs_adj.begin(), rhs_adj.end(), 0.0);
        rhs_adj[2 * out_idx] = 1.0;  // unit real excitation at output node
        if (ref_idx >= 0) rhs_adj[2 * ref_idx] = -1.0;  // NInzIter negDrive
        solver->solve_complex_transposed(rhs_adj);
        // rhs_adj[2i] = Re(adj[i]), rhs_adj[2i+1] = Im(adj[i])

        // Match ngspice noisean.c / noisedef.h: N_MINGAIN bounds squared
        // transfer gain, including zero gain, before referring noise to input.
        // It is an analysis convention, independent of comparison tolerances.
        constexpr double min_gain_squared = 1e-20;
        const double inverse_gain_squared = 1.0 / std::max(gain_sq, min_gain_squared);
        const double ln_gain_inverse = std::log(inverse_gain_squared);
        const double freq_step = freqs[fi] - last_freq;
        const double ln_freq = std::log(std::max(freqs[fi], kMinLog));
        const double ln_last_freq = std::log(std::max(last_freq, kMinLog));

        // ---- Accumulate noise from all devices ----
        double total_output_noise = 0.0;

        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            const auto& dev = ckt.devices()[d];
            auto sources = dev->noise_sources(freqs[fi], dc_solution);
            if (sources.empty()) continue;

            double device_contribution = 0.0;
            auto& history = last_ln[d];
            history.resize(sources.size(), 0.0);
            std::size_t source_index = 0;
            for (const auto& ns : sources) {
                // Adjoint values at the two noise source nodes
                double adj_i_re = 0.0, adj_i_im = 0.0;
                double adj_j_re = 0.0, adj_j_im = 0.0;

                if (ns.node_i >= 0 && ns.node_i < n) {
                    adj_i_re = rhs_adj[2 * ns.node_i];
                    adj_i_im = rhs_adj[2 * ns.node_i + 1];
                }
                if (ns.node_j >= 0 && ns.node_j < n) {
                    adj_j_re = rhs_adj[2 * ns.node_j];
                    adj_j_im = rhs_adj[2 * ns.node_j + 1];
                }

                // |adj[i] - adj[j]|^2
                double diff_re = adj_i_re - adj_j_re;
                double diff_im = adj_i_im - adj_j_im;
                double transfer_sq = diff_re * diff_re + diff_im * diff_im;

                // Output noise contribution: S * |H|^2
                const double density = ns.spectral_density * transfer_sq;
                device_contribution += density;

                // 47 integrates every generator separately (resnoise.c).
                const double ln_density = std::log(std::max(density, kMinLog));
                double output_part = 0.0, input_part = 0.0;
                if (freq_step != 0.0) {
                    output_part = nintegrate(density, ln_density, history[source_index],
                                             freq_step, ln_freq, ln_last_freq);
                    input_part = nintegrate(density * inverse_gain_squared,
                                            ln_density + ln_gain_inverse,
                                            history[source_index] + ln_gain_inverse, freq_step,
                                            ln_freq, ln_last_freq);
                    noise_result.integrated_output += output_part;
                    noise_result.integrated_input += input_part;
                }
                if (summary_at[d] != kNoSummary) {
                    auto* first = &noise_result.generators[summary_at[d]];
                    auto& own = first[source_index];
                    auto& sum = first[total_of(dev->noise_generator_names())];
                    own.density[fi] = density;
                    own.integrated_output += output_part;
                    own.integrated_input += input_part;
                    if (&sum != &own) {
                        sum.integrated_output += output_part;
                        sum.integrated_input += input_part;
                    }
                }
                history[source_index++] = ln_density;
            }

            total_output_noise += device_contribution;
            if (summary_at[d] != kNoSummary)
                noise_result.generators[summary_at[d] + total_of(dev->noise_generator_names())]
                    .density[fi] = device_contribution;

            // Per-device breakdown
            if (device_rows[d]) (*device_rows[d])[fi] = device_contribution;
        }

        // ---- Accumulate correlated noise from all devices ----
        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            const auto& dev = ckt.devices()[d];
            auto corr = dev->correlated_noise_sources(freqs[fi], dc_solution);
            if (corr.empty()) continue;

            double device_contribution = 0.0;
            for (const auto& cs : corr) {
                auto adj_val = [&](int32_t node, double& re, double& im) {
                    re = im = 0.0;
                    if (node >= 0 && node < n) {
                        re = rhs_adj[2 * node];
                        im = rhs_adj[2 * node + 1];
                    }
                };
                double h1_re_i, h1_im_i, h1_re_j, h1_im_j;
                double h2_re_i, h2_im_i, h2_re_j, h2_im_j;
                adj_val(cs.n1_i, h1_re_i, h1_im_i);
                adj_val(cs.n1_j, h1_re_j, h1_im_j);
                adj_val(cs.n2_i, h2_re_i, h2_im_i);
                adj_val(cs.n2_j, h2_re_j, h2_im_j);

                double h1_re = h1_re_i - h1_re_j;
                double h1_im = h1_im_i - h1_im_j;
                double h2_re = h2_re_i - h2_re_j;
                double h2_im = h2_im_i - h2_im_j;

                double s1_sq = std::sqrt(cs.psd1);
                double s2_sq = std::sqrt(cs.psd2);
                double cos_p = std::cos(cs.phase);
                double sin_p = std::sin(cs.phase);

                double re_out = s1_sq * h1_re + s2_sq * (cos_p * h2_re - sin_p * h2_im);
                double im_out = s1_sq * h1_im + s2_sq * (cos_p * h2_im + sin_p * h2_re);
                device_contribution += re_out * re_out + im_out * im_out;
            }

            total_output_noise += device_contribution;

            if (device_rows[d]) (*device_rows[d])[fi] += device_contribution;
        }

        // ---- Densities formed from the adjoint directly ----
        for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
            if (!device_rows[d]) continue;
            const double density = ckt.devices()[d]->adjoint_noise_density(
                freqs[fi], dc_solution, std::span<const double>(rhs_adj));
            if (density == 0.0) continue;
            // A density formed from the adjoint is not integrated per generator.
            noise_result.integration_exact = false;
            if (noise_result.unnamed_generators.empty())
                noise_result.unnamed_generators = ckt.devices()[d]->name();
            total_output_noise += density;
            (*device_rows[d])[fi] += density;
        }

        noise_result.output_noise_density[fi] = total_output_noise;
        noise_result.input_noise_density[fi] = total_output_noise * inverse_gain_squared;
        last_freq = freqs[fi];
    }

    // NIacIter leaves the real part of the unit-input solution in CKTrhsOld
    // (niaciter.c:108); NInzIter solves the adjoint into CKTrhs.
    if (!freqs.empty()) {
        std::vector<double> rhs_old(static_cast<std::size_t>(n));
        for (int32_t i = 0; i < n; ++i) rhs_old[i] = rhs_gain[2 * i];
        ckt.set_job_rhs_old(rhs_old);
    }
    ckt.keep_matrix(std::move(solver));

    auto t_end = std::chrono::steady_clock::now();
    noise_result.status.converged = true;
    if (event_circuit) noise_result.events = std::move(events);
    noise_result.status.elapsed_seconds = std::chrono::duration<double>(t_end - t_start).count();
    return noise_result;
}

} // namespace neospice
