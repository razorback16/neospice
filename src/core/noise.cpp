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
#include "core/frequency_sweep.hpp"
#include "core/dc.hpp"
#include "core/newton.hpp"
#include "core/neo_solver.hpp"
#include "core/thread_team.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include "devices/inductor.hpp"
#include "core/ckt_mode.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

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

        SmallSignalLoad load(ckt.integrator_ctx, dc_solution);
        if (ckt.has_code_model_devices()) {
            // MIFload acts once per code-model type and once per CKTload.
            for (Device* dev : ckt.device_load_order())
                dev->evaluate(dc_solution, smsig_mat, load.rhs());
        } else {
            for (auto& dev : ckt.devices())
                dev->evaluate(dc_solution, smsig_mat, load.rhs());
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
    // The solutions of a block of frequencies, interleaved (re, im) per variable.
    // Threads find them, and then the noise of each device. With code models only the
    // factorization has threads (see ac.cpp).
    const int threads = ckt.has_code_model_devices() ? 1 : std::max(ckt.options.threads, 1);
    const std::size_t block = threads > 1 ? 4 * static_cast<std::size_t>(threads) : 1;
    struct Solutions {
        std::vector<double> gain, adjoint;
    };
    std::vector<Solutions> solutions(block);
    std::size_t block_begin = 0;
    struct Workspace {
        std::vector<double> ax;
        std::vector<std::complex<double>> device_rhs;
    };
    std::vector<Workspace> workspaces(static_cast<std::size_t>(threads));
    std::mutex device_mutex;  // ac_stamp_freq() is for one thread at a time
    const auto solve_at = [&](std::size_t fi, ISolver& solver, bool keep_pivots, int thread) {
        auto& [ax, device_rhs] = workspaces[static_cast<std::size_t>(thread)];
        auto& [rhs_gain, rhs_adj] = solutions[fi - block_begin];
        const double omega = 2.0 * M_PI * freqs[fi];

        ax.resize(2 * static_cast<std::size_t>(nnz));
        for (int32_t k = 0; k < nnz; ++k) {
            ax[2 * k] = G.data()[k];
            ax[2 * k + 1] = omega * C.data()[k];
        }
        device_rhs.assign(static_cast<std::size_t>(n), std::complex<double>{});
        // Use the same frequency-dependent admittance as AC. Deterministic
        // AC-source amplitudes are excluded: noise gain uses its unit input
        // excitation and the adjoint uses a unit output excitation below.
        {
            std::lock_guard lock(device_mutex);
            ckt.integrator_ctx.ac_freq = freqs[fi];
            if (ckt.has_code_model_devices()) {
                for (Device* dev : ckt.device_load_order())
                    dev->ac_stamp_freq(omega, ax, nnz, device_rhs);
            } else {
                for (auto& dev : ckt.devices()) dev->ac_stamp_freq(omega, ax, nnz, device_rhs);
            }
        }

        if (keep_pivots) {
            if (!solver.refactorize_complex_with_pivots(ax)) return false;
        } else if (fi == 0) {
            solver.numeric_complex(pattern, ax);
        } else {
            solver.refactorize_complex(ax);
        }

        // ---- Compute gain: Y * x = e_input ----
        // The unit input excitation of VSRCacLoad / ISRCacLoad under MODEACNOISE.
        rhs_gain.assign(2 * static_cast<std::size_t>(n), 0.0);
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
        solver.solve_complex(rhs_gain);

        // ---- Solve adjoint: Y^T * adj = e_out ----
        rhs_adj.assign(2 * static_cast<std::size_t>(n), 0.0);
        rhs_adj[2 * out_idx] = 1.0;  // unit real excitation at output node
        if (ref_idx >= 0) rhs_adj[2 * ref_idx] = -1.0;  // NInzIter negDrive
        solver.solve_complex_transposed(rhs_adj);
        // rhs_adj[2i] = Re(adj[i]), rhs_adj[2i+1] = Im(adj[i])
        return true;
    };
    FrequencySweep sweep(*solver, threads, solve_at);
    if (threads == 1) solver->set_threads(ckt.options.threads);

    const double ln_min_log = std::log(kMinLog);

    struct Terms {  // of one frequency
        double inverse_gain_squared, ln_gain_inverse, freq_step, ln_freq, ln_last_freq;
    };
    struct Part {  // of one generator at one frequency
        double density, output, input;
    };
    struct Sums {  // of one device at one frequency
        std::size_t parts = 0;
        double sources = 0.0, correlated = 0.0, adjoint = 0.0;
    };
    struct DeviceParts {  // of one device in a block
        std::vector<Part> all;
        std::size_t next = 0;  // part to add
    };
    std::vector<Terms> terms(block);
    std::vector<DeviceParts> device_parts(ckt.devices().size());
    std::vector<Sums> device_sums(ckt.devices().size() * block);  // by device, then frequency

    std::atomic<bool> other_noise{false};  // than that of noise_sources(), in a block

    // The noise of device d at the frequencies begin..end-1. Each generator's
    // integral needs its density at the frequency before, so one thread does a
    // device. Nothing here depends on another device.
    const auto device_block = [&](std::size_t d, std::size_t begin, std::size_t end,
                                  std::size_t& fi) {
        const auto& dev = ckt.devices()[d];
        auto& all = device_parts[d].all;
        all.clear();
        device_parts[d].next = 0;
        for (fi = begin; fi < end; ++fi) {
            const Terms& at = terms[fi - begin];
            const auto& rhs_adj = solutions[fi - begin].adjoint;
            auto& sums = device_sums[d * block + fi - begin];
            sums = {};

            const auto sources = dev->noise_sources(freqs[fi], dc_solution);
            sums.parts = sources.size();
            all.resize(all.size() + sources.size());
            Part* parts = all.data() + all.size() - sources.size();
            auto& history = last_ln[d];
            if (!sources.empty()) history.resize(sources.size(), 0.0);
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
                sums.sources += density;

                // 47 integrates every generator separately (resnoise.c).
                // A generator without noise is common, and needs no logarithm.
                const double ln_density = density <= kMinLog ? ln_min_log : std::log(density);
                double output_part = 0.0, input_part = 0.0;
                if (at.freq_step != 0.0) {
                    output_part = nintegrate(density, ln_density, history[source_index],
                                             at.freq_step, at.ln_freq, at.ln_last_freq);
                    input_part = nintegrate(density * at.inverse_gain_squared,
                                            ln_density + at.ln_gain_inverse,
                                            history[source_index] + at.ln_gain_inverse,
                                            at.freq_step, at.ln_freq, at.ln_last_freq);
                }
                parts[source_index] = {density, output_part, input_part};
                history[source_index++] = ln_density;
            }

            for (const auto& cs : dev->correlated_noise_sources(freqs[fi], dc_solution)) {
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
                sums.correlated += re_out * re_out + im_out * im_out;
            }

            // Densities formed from the adjoint directly
            if (device_rows[d])
                sums.adjoint = dev->adjoint_noise_density(freqs[fi], dc_solution,
                                                          std::span<const double>(rhs_adj));
            if (sums.correlated != 0.0 || sums.adjoint != 0.0)
                other_noise.store(true, std::memory_order_relaxed);
        }
    };

    // All devices at the frequencies begin..end-1, with several threads. An error
    // is that of the first frequency, and there of the first device.
    const auto all_devices = [&](std::size_t begin, std::size_t end, int use) {
        struct Pass {
            const decltype(device_block)& block;
            std::size_t begin, end, count;
            std::atomic<std::size_t> next{0};
            std::mutex mutex{};
            std::pair<std::size_t, std::size_t> where{};
            std::exception_ptr error{};

            void run() {
                constexpr std::size_t kGroup = 16;
                for (std::size_t d; (d = next.fetch_add(kGroup)) < count;) {
                    for (const std::size_t stop = std::min(d + kGroup, count); d < stop; ++d) {
                        std::size_t fi = begin;
                        try {
                            block(d, begin, end, fi);
                        } catch (...) {
                            std::lock_guard lock(mutex);
                            if (!error || std::pair(fi, d) < where) {
                                where = {fi, d};
                                error = std::current_exception();
                            }
                        }
                    }
                }
            }
        } pass{device_block, begin, end, ckt.devices().size()};
        if (use > 1) {
            ThreadTeam::Job job(ThreadTeam::of_this_thread(use - 1), use - 1,
                                [](void* p) { static_cast<Pass*>(p)->run(); }, &pass);
            pass.run();
        } else {
            pass.run();
        }
        if (pass.error) std::rethrow_exception(pass.error);
    };

    double device_seconds = 0.0;  // of one frequency, with one thread
    for (std::size_t begin = 0, end; begin < freqs.size(); begin = end) {
        // The first block is one frequency, to see what the devices cost.
        end = begin == 0 ? 1 : std::min(begin + block, freqs.size());
        block_begin = begin;
        sweep.run(begin, end);

        for (std::size_t fi = begin; fi < end; ++fi) {
            // Gain from input source to output node
            const auto& rhs_gain = solutions[fi - begin].gain;
            double gain_re = rhs_gain[2 * out_idx];
            double gain_im = rhs_gain[2 * out_idx + 1];
            if (ref_idx >= 0) {
                gain_re -= rhs_gain[2 * ref_idx];
                gain_im -= rhs_gain[2 * ref_idx + 1];
            }
            double gain_sq = gain_re * gain_re + gain_im * gain_im;

            // Match ngspice noisean.c / noisedef.h: N_MINGAIN bounds squared
            // transfer gain, including zero gain, before referring noise to input.
            // It is an analysis convention, independent of comparison tolerances.
            constexpr double min_gain_squared = 1e-20;
            Terms& at = terms[fi - begin];
            at.inverse_gain_squared = 1.0 / std::max(gain_sq, min_gain_squared);
            at.ln_gain_inverse = std::log(at.inverse_gain_squared);
            at.freq_step = freqs[fi] - last_freq;
            at.ln_freq = std::log(std::max(freqs[fi], kMinLog));
            at.ln_last_freq = std::log(std::max(last_freq, kMinLog));
            last_freq = freqs[fi];
        }

        if (threads == 1) {
            all_devices(begin, end, 1);
        } else {
            const auto start = std::chrono::steady_clock::now();
            const int use = ThreadTeam::worthwhile(
                device_seconds * static_cast<double>(end - begin), begin == 0 ? 1 : threads);
            all_devices(begin, end, use);
            const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - start;
            if (use == 1) device_seconds = spent.count() / static_cast<double>(end - begin);
        }

        // The sums, in the order of one thread.
        const bool others = other_noise.exchange(false);
        for (std::size_t fi = begin; fi < end; ++fi) {
            double total_output_noise = 0.0;

            // ---- Accumulate noise from all devices ----
            for (std::size_t d = 0; d < ckt.devices().size(); ++d) {
                const auto& sums = device_sums[d * block + fi - begin];
                if (sums.parts == 0) continue;
                DeviceParts& found = device_parts[d];
                const Part* parts = &found.all[found.next];
                found.next += sums.parts;
                for (std::size_t k = 0; k < sums.parts; ++k) {
                    noise_result.integrated_output += parts[k].output;
                    noise_result.integrated_input += parts[k].input;
                }
                total_output_noise += sums.sources;
                if (summary_at[d] != kNoSummary) {
                    auto* first = &noise_result.generators[summary_at[d]];
                    auto& sum = first[total_of(ckt.devices()[d]->noise_generator_names())];
                    for (std::size_t k = 0; k < sums.parts; ++k) {
                        auto& own = first[k];
                        own.density[fi] = parts[k].density;
                        own.integrated_output += parts[k].output;
                        own.integrated_input += parts[k].input;
                        if (&sum != &own) {
                            sum.integrated_output += parts[k].output;
                            sum.integrated_input += parts[k].input;
                        }
                    }
                    sum.density[fi] = sums.sources;
                }

                // Per-device breakdown
                if (device_rows[d]) (*device_rows[d])[fi] = sums.sources;
            }

            // ---- Accumulate correlated noise from all devices ----
            for (std::size_t d = 0; others && d < ckt.devices().size(); ++d) {
                const double density = device_sums[d * block + fi - begin].correlated;
                if (density == 0.0) continue;
                total_output_noise += density;
                if (device_rows[d]) (*device_rows[d])[fi] += density;
            }

            // ---- Densities formed from the adjoint directly ----
            for (std::size_t d = 0; others && d < ckt.devices().size(); ++d) {
                const double density = device_sums[d * block + fi - begin].adjoint;
                if (density == 0.0) continue;
                // A density formed from the adjoint is not integrated per generator.
                noise_result.integration_exact = false;
                if (noise_result.unnamed_generators.empty())
                    noise_result.unnamed_generators = ckt.devices()[d]->name();
                total_output_noise += density;
                (*device_rows[d])[fi] += density;
            }

            noise_result.output_noise_density[fi] = total_output_noise;
            noise_result.input_noise_density[fi] =
                total_output_noise * terms[fi - begin].inverse_gain_squared;
        }
    }

    // NIacIter leaves the real part of the unit-input solution in CKTrhsOld
    // (niaciter.c:108); NInzIter solves the adjoint into CKTrhs.
    if (!freqs.empty()) {
        std::vector<double> rhs_old(static_cast<std::size_t>(n));
        const auto& rhs_gain = solutions[freqs.size() - 1 - block_begin].gain;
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
