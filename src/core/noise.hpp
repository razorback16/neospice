#pragma once
#include "core/circuit.hpp"
#include "core/signal_lookup.hpp"
#include "core/sim_status.hpp"
#include "event/event_result.hpp"
#include <memory>
#include <optional>
#include <string>
#include <map>
#include <vector>
#include <cmath>
#include <algorithm>
#include <stdexcept>

namespace neospice {

struct DCResult;

struct NoiseResult {
    std::vector<double> frequency;
    std::vector<double> output_noise_density;  // V^2/Hz (output-referred, total)
    std::vector<double> input_noise_density;   // V^2/Hz (input-referred, total)
    // Per-device breakdown: device_name -> V^2/Hz contribution at each frequency
    std::map<std::string, std::vector<double>> device_noise;

    std::vector<double> output_noise_sqrt() const {
        std::vector<double> result(output_noise_density.size());
        for (std::size_t i = 0; i < result.size(); ++i)
            result[i] = std::sqrt(std::max(output_noise_density[i], 0.0));
        return result;
    }

    std::vector<double> input_noise_sqrt() const {
        std::vector<double> result(input_noise_density.size());
        for (std::size_t i = 0; i < result.size(); ++i)
            result[i] = std::sqrt(std::max(input_noise_density[i], 0.0));
        return result;
    }

    double integrated_output_noise(double fmin, double fmax) const {
        if (frequency.size() < 2) return 0.0;
        double sum = 0.0;
        for (std::size_t i = 1; i < frequency.size(); ++i) {
            if (frequency[i] < fmin) continue;
            if (frequency[i - 1] > fmax) break;
            double f0 = std::max(frequency[i - 1], fmin);
            double f1 = std::min(frequency[i], fmax);
            sum += 0.5 * (output_noise_density[i - 1] + output_noise_density[i]) * (f1 - f0);
        }
        return std::sqrt(std::max(sum, 0.0));
    }

    double integrated_input_noise(double fmin, double fmax) const {
        if (frequency.size() < 2) return 0.0;
        double sum = 0.0;
        for (std::size_t i = 1; i < frequency.size(); ++i) {
            if (frequency[i] < fmin) continue;
            if (frequency[i - 1] > fmax) break;
            double f0 = std::max(frequency[i - 1], fmin);
            double f1 = std::min(frequency[i], fmax);
            sum += 0.5 * (input_noise_density[i - 1] + input_noise_density[i]) * (f1 - f0);
        }
        return std::sqrt(std::max(sum, 0.0));
    }

    std::vector<std::string> device_names() const {
        std::vector<std::string> names;
        names.reserve(device_noise.size());
        for (const auto& [k, v] : device_noise) names.push_back(k);
        return names;
    }

    const std::vector<double>& device_noise_density(const std::string& name) const {
        auto it = device_noise.find(name);
        if (it == device_noise.end()) it = device_noise.find(ascii_lower(name));
        if (it != device_noise.end()) return it->second;
        throw std::out_of_range("Noise device not found: " + name);
    }

    std::vector<std::string> signal_names() const {
        std::vector<std::string> names = {"onoise", "inoise"};
        for (const auto& [k, v] : device_noise) names.push_back(k);
        return names;
    }

    // How ngspice 47 writes this analysis to a rawfile (noisean.c).
    bool input_is_current = false;  // the input source is an I source (inoise in A, not V)
    bool log_sweep = false;         // DEC or OCT: the frequency vector carries grid=3
    // 47 appends an "Integrated Noise" plot when the start and stop
    // frequencies differ and the sweep is not a one-step LIN sweep.
    bool integrated_plot = false;
    // Total output and input noise, squared (V^2 or A^2), from 47's Nintegrate
    // over each noise source (ninteg.c).
    double integrated_output = 0.0;
    double integrated_input = 0.0;
    // False when a device whose noise sources neospice has not verified
    // against 47's generators contributes; the integrated totals are then
    // not 47's.
    bool integration_exact = true;
    // .noise ... pts_per_summary != 0: 47 adds a vector per generator of every
    // device and one for the device ("" after the instance name), and writes
    // only every pts_per_summary-th point of the spectra.
    struct Generator {
        std::string name;             // "_r1_thermal", "_r1"; ".m1.rd" for BSIM3
        std::vector<double> density;  // V^2/Hz at the output
        double integrated_output = 0.0;
        double integrated_input = 0.0;
    };
    int pts_per_summary = 0;
    std::vector<Generator> generators;  // in ngspice 47's order
    // Devices whose generators neospice cannot name as 47 does.
    std::string unnamed_generators;
    // The deck has a .save card: 47's beginPlot then keeps only the saved
    // vectors of each plot (and fails a plot with none).
    bool save_given = false;

    SimStatus status;
    std::optional<event::EventResult> events;
    // .options keepopinfo: the "NOISE Operating Point" plot ngspice 47 writes
    // before the noise plots (noisean.c:221-234; keepopinfo_operating_point
    // in core/ac.hpp). A pointer, as in PZResult.
    std::shared_ptr<const DCResult> keepopinfo_plot;
};

/// Run noise analysis on the circuit.
///
/// Algorithm (adjoint method):
///  1. DC operating point (reuses convergence aids from AC)
///  2. Build G and C small-signal matrices
///  3. For each frequency point:
///     a. Form Y = G + jwC as a 2n x 2n real system
///     b. Solve the adjoint: Y^T * adj = e_out  (unit vector at output node)
///     c. For each device noise source (i,j,S):
///        output_noise += S * |adj[i] - adj[j]|^2
///     d. Compute gain from input source to output for input-referred noise
///  4. Return frequency-dependent noise spectral densities
///
/// @param ckt           The circuit (must be finalized)
/// @param output_node   Name of the output voltage node (lowercase)
/// @param input_src     Name of the input voltage source (lowercase)
/// @param mode          Frequency sweep mode (DEC/OCT/LIN)
/// @param npoints       Number of points per decade/octave, or total for LIN
/// @param fstart        Start frequency (Hz)
/// @param fstop         Stop frequency (Hz)
/// @param output_ref    Reference node of V(output,ref); empty is ground
NoiseResult solve_noise(Circuit& ckt,
                        const std::string& output_node,
                        const std::string& input_src,
                        ACMode mode,
                        int npoints, double fstart, double fstop,
                        int pts_per_summary = 0,
                        const std::string& output_ref = "");

} // namespace neospice
