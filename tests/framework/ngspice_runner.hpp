#pragma once
#include "core/dc.hpp"
#include "core/transient.hpp"
#include "core/ac.hpp"
#include "framework/ngspice_lib.hpp"
#include <complex>
#include <map>
#include <string>
#include <vector>

namespace neospice {

struct NgspiceNoiseResult {
    std::vector<double> frequency;
    std::vector<double> onoise_spectrum;  // V/sqrt(Hz)
    std::vector<double> inoise_spectrum;  // V/sqrt(Hz)
};

class NgspiceRunner {
public:
    NgspiceRunner();
    DCResult run_dc(const std::string& cir_path);
    DCSweepResult run_dc_sweep(const std::string& cir_path);
    TransientResult run_transient(const std::string& cir_path);
    ACResult run_ac(const std::string& cir_path);
    NgspiceNoiseResult run_noise(const std::string& cir_path);

    // Explicit phases for paired benchmarks. Results own their copied vectors;
    // callers may reset the reference after extraction. The library is global.
    void load(const std::string& path) { ng_.load_circuit(path); }
    void command(const std::string& text) { ng_.command(text); }
    void reset() { ng_.reset(); }
    std::string diagnostics() const { return ng_.diagnostics(); }
    DCResult read_dc();
    DCSweepResult read_dc_sweep();
    TransientResult read_transient();
    ACResult read_ac();
    NgspiceNoiseResult read_noise();
    // The last real value of every vector in the newest plot whose name
    // starts with `prefix` (for example "tf"), keyed by the lowercase
    // vector name as ngspice gives it.
    std::map<std::string, double> read_last_values(const std::string& prefix);

private:
    NgspiceLib ng_;
    std::string find_plot(const std::string& prefix);
    std::vector<std::string> vec_names(const std::string& plot);
    static std::string normalize_name(const std::string& name);
};

} // namespace neospice
