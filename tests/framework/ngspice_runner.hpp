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

// One column of an operating-point plot. Columns keep the library's vector
// order and are never merged: ngspice 47 can list two vectors that normalize to
// the same display name, for example "auto_dac3#branch_1_0" and
// "auto_dac4#branch_1_0" both become "i(auto_dac3)"-style names once the
// XSPICE branch suffix is cut (see normalize_name).
struct OpColumn {
    std::string full_name;     // the library's name, lowercase ("auto_dac3#branch_1_0")
    std::string display_name;  // normalize_name(full_name) ("i(auto_dac3)")
    int occurrence = 0;        // raw-file ordinal among columns with this display name
                               // (the library lists vectors newest first, the raw file oldest first)
    double value = 0.0;        // last point
};

// A plot other than the selected operating-point plot (for example the
// transient of an analysis card inside an included library).
struct ExtraAnalysis {
    std::string plot;          // plot name from ngSpice_AllPlots ("tran1")
    int vectors = 0;
    int points = 0;            // longest vector
};

// Operating point read by plot name, with the facts about the run kept apart.
struct OpPlotResult {
    std::string plot;                  // selected plot name ("op1"); empty if none
    bool plot_found = false;
    bool plot_complete = false;        // found, every vector has at least one point
    std::vector<OpColumn> columns;     // may be empty (pure digital circuit)
    std::vector<ExtraAnalysis> extra_analyses;
    NgspiceLib::OperationRecord run;   // the "run" command: status, stage, diagnostics
    NgspiceLib::OperationRecord load;  // the "source" command
};

class NgspiceRunner {
public:
    NgspiceRunner();
    DCResult run_dc(const std::string& cir_path);
    // Load and run a deck, then read its operating-point plot by plot name.
    // Definition errors that do not stop the run are recorded, not thrown; a
    // failed or aborted run still throws. The result is complete only if the
    // plot is.
    OpPlotResult run_op_columns(const std::string& cir_path);
    OpPlotResult read_op_columns();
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
    NgspiceLib::OperationRecord last_operation() const { return ng_.last_operation(); }
    DCResult read_dc();
    // Every column of the plot read by the last read_dc(), in the library's
    // order, repeated display names included. read_dc()'s maps are unchanged.
    const std::vector<OpColumn>& last_dc_columns() const { return last_dc_columns_; }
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
    std::vector<OpColumn> last_dc_columns_;
    std::string find_plot(const std::string& prefix);
    std::vector<std::string> vec_names(const std::string& plot);
    static std::string normalize_name(const std::string& name);
};

} // namespace neospice
