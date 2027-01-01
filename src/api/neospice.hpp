#pragma once
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "core/transient.hpp"
#include "core/ac.hpp"
#include "core/noise.hpp"
#include "core/tf.hpp"
#include "core/sens.hpp"
#include "core/gradient.hpp"
#include "core/pz.hpp"
#include "core/measure.hpp"
#include "event/eprint.hpp"
#include "parser/front_end_variables.hpp"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace neospice {

class NetlistParser;

struct StepResult;  // forward declaration

using AnalysisResult = std::variant<std::monostate,
                                    DCResult, TransientResult, ACResult,
                                    DCSweepResult, NoiseResult, TFResult,
                                    SensResult, PZResult>;

struct SimulationResult {
    // The analysis that ran last.  A deck's analyses run in ngspice 47's
    // CKTdoJob order: by type (AC, DC sweep, .op, transient, .pz, .tf,
    // .noise, .sens), and within one type from the last card to the first.
    AnalysisResult analysis;
    // The analyses that ran before `analysis`, in run order.
    std::vector<AnalysisResult> earlier_analyses;

    // Orthogonal to the main analysis:
    std::optional<MeasureResult> measures;
    std::vector<std::string> print_output;  // formatted .print/.plot output
    std::unique_ptr<StepResult> step;       // non-null when .step sweep ran
};

// The event-node results of a run's operating point:
// the DCResult::events of the .op, whether it ran last or before another
// analysis; nullptr when the run has no .op of a circuit with XSPICE event
// instances. With .step, the result of one step is passed.
const event::EventResult* operating_point_events(const SimulationResult& result);

// The event-node results of a run's transient: the
// TransientResult::events of the transient that ran, whether it ran last or
// before another analysis; nullptr when the run has no transient of a circuit
// with XSPICE event instances. With .step, the result of one step is passed.
const event::EventResult* transient_events(const SimulationResult& result);

// Every analysis' event results in run order (earlier analyses first, the
// last analysis at the end): the `events` of a .op (DCResult), .dc
// (DCSweepResult), .ac (ACResult), .noise (NoiseResult) and transient
// (TransientResult). Used by `neospice --events` (one line each). With .step,
// the result of one step is passed.
std::vector<const event::EventResult*> analysis_events(const SimulationResult& result);

// The event results `eprint` prints: those of the last analysis
// with event results in run order, as ngspice prints only the latest job's
// data (evtprint.c:84; EVTsetup starts a job per analysis, cktdojob.c:188-205).
// With .step, the last step's. nullptr when no analysis has event results.
const event::EventResult* eprint_events(const SimulationResult& result);

/// A code model ended the run with cm_cexit(code) (d_state with a missing or
/// bad state file). ngspice 47 calls controlled_exit(code), which
/// prints "ERROR: fatal error in ngspice, exit(<code>)" and ends the process
/// (frontend/error.c:28-44); neospice ends the analysis instead and reports
/// a failed status: status().converged is false and status().warnings holds
/// the text of every message the run's event code printed before the exit
/// (the model's own messages last). messages() keeps each message with the
/// stream ngspice prints it to.
class RunTerminatedError : public SimulationError {
public:
    struct Message {
        bool to_stderr = false;
        std::string text;
    };
    RunTerminatedError(int exit_code, std::vector<Message> messages);
    int exit_code() const { return exit_code_; }
    const std::vector<Message>& messages() const { return messages_; }

private:
    int exit_code_;
    std::vector<Message> messages_;
};

struct StepResult {
    std::vector<double> step_values;
    std::string step_variable;
    std::vector<SimulationResult> results;
};

// Each point gives the result of a fresh circuit. Values override declared top-level .param
// definitions; device_values changes supported primitive values after parsing.
struct SweepPoint {
    std::map<std::string, double> parameters;
    std::map<std::string, double> device_values;
    std::optional<double> temperature_celsius;
};

struct SweepOptions {
    unsigned workers = 0; // 0: hardware concurrency, bounded by job count
    std::uint64_t seed = 0;
};

struct SweepSample {
    SweepPoint point;
    std::optional<SimulationResult> result;
    std::string error; // nonempty on parse, simulation, or convergence failure
};

struct SweepResult {
    std::vector<SweepSample> samples; // always in input order, including failures
    unsigned workers_used = 0;
};

enum class VariationDistribution { Gaussian, Uniform };

struct ParameterVariation {
    std::string parameter;
    double nominal = 0;
    double spread = 0; // absolute standard deviation (Gaussian) or half-width (uniform)
    VariationDistribution distribution = VariationDistribution::Gaussian;
};

struct MonteCarloOptions {
    std::size_t samples = 100;
    SweepOptions execution;
    // Optional symmetric positive-semidefinite correlation matrix. Correlated
    // variation currently requires all parameters to be Gaussian.
    std::vector<std::vector<double>> correlation;
};

struct SampleStatistics {
    std::size_t count = 0;
    double mean = 0, standard_deviation = 0, minimum = 0, maximum = 0;
    double yield = 0; // fraction inside inclusive limits
    std::vector<std::size_t> histogram;
    std::vector<double> bin_edges;
};

// Rejects empty/nonfinite data; reports sample standard deviation (n-1).
SampleStatistics summarize_samples(const std::vector<double>& values,
    double lower, double upper, std::size_t bins = 10);

struct ModelMatcher {
    std::optional<std::string> model_type;
    std::optional<int> level;
};

class Simulator {
public:
    using DeviceFactory = std::function<
        std::unique_ptr<Device>(std::string_view name,
                                std::span<const int32_t> nodes,
                                const std::map<std::string, double>& params)>;

    Simulator() = default;

    /// The deck path is kept as given: file-backed code models (d_source,
    /// d_state) look for relative data files in its ngdirname, as ngspice 47
    /// does with the path on its command line (Infile_Path).
    Circuit load(const std::string& filepath);
    /// Text input has no deck directory, as in ngspice 47's API text path:
    /// relative data files of file-backed code models resolve against the
    /// process working directory only.
    Circuit parse(const std::string& netlist_text);
    /// parse() with `input_dir` as the deck directory (plan U4): relative
    /// data files of file-backed code models are looked for in `input_dir`,
    /// then in NGSPICE_INPUT_DIR, then in the working directory, as for a
    /// deck loaded from `input_dir` (event/run_files.hpp).
    Circuit parse_with_input_dir(const std::string& netlist_text, const std::string& input_dir);

    /// Force PSpice/LTspice compatibility mode for subsequent load()/parse()
    /// calls, overriding netlist-dialect auto-detection. Mirrors ngspice's
    /// `-D ngbehavior=ps/lt/psa`. std::nullopt (default) = auto-detect.
    void set_pspice_compat(std::optional<bool> v) { pspice_compat_override_ = v; }

    /// Force ngspice 47 newcompat.ps for the gnd rule of subcircuit ports.
    /// std::nullopt (default) = follow set_pspice_compat().
    void set_ps_mode(std::optional<bool> v) { ps_mode_override_ = v; }

    /// The `a`, `lt` and `hs` parts of `ngbehavior`, which numparam reads for
    /// the PSpice function macros and the `^` operator. std::nullopt (default):
    /// `a` follows set_pspice_compat(), `lt` and `hs` are off.
    /// Apply an ngspice 47 `ngbehavior` value as set_compat_mode() reads it
    /// (inpcompat.c: each flag is a substring of the value). Implemented:
    /// ps, a, ll (no effect), xs (PULSE phase) and mc (clears the others).
    /// Throws UnsupportedInputError naming the mode for hs, lt, ki, s3, eg
    /// and spe, whose effects neospice does not reproduce.
    void set_ngbehavior(const std::string& value);

    /// ngspice 47 newcompat.xs: PULSE reads its eighth value as a phase.
    void set_xs_mode(std::optional<bool> v) { xs_mode_override_ = v; }

    /// Typed front-end variables, the ngspice 47 `set` variables that the
    /// front end reads (front_end_variables.hpp), e.g. the ps_* options of
    /// the PSpice U-device translator. set_command() is a `set name=value`
    /// line of spinit or .spiceinit (typed as cp_setparse types it);
    /// define_variable() is the command line's `-D name=value` (always a
    /// string, so a numeric option ignores it, as in ngspice 47). Either form
    /// with the name `ngbehavior` also applies set_ngbehavior().
    void set_variable(const std::string& name, const FrontEndVariable& value);
    void set_command(const std::string& assignment);
    void define_variable(const std::string& assignment);
    const FrontEndVariables& variables() const { return variables_; }

    /// Allow the code models d_process, which starts the program that the
    /// netlist names, and d_cosim, which loads the shared library that it
    /// names, in circuits that this Simulator loads or parses from now on.
    /// Off by default: such a circuit then stops with UnsupportedInputError.
    /// ngspice 47 always allows both. A netlist cannot switch it on. Turn it
    /// on only for netlists you trust: the program or library runs with the
    /// rights of this process. Never available on WebAssembly and Windows.
    void set_allow_external_code(bool allow) { allow_external_code_ = allow; }
    bool allow_external_code() const { return allow_external_code_; }

    /// The ngspice 47 `eprint <nodes>` command: the text
    /// EVTprint prints for the event results of the run's last analysis with
    /// event results (eprint_events). Without such results (an analog
    /// circuit) every node is "not an event node", as in ngspice. The
    /// precision is cp_numdgt: `set numdgt=N` (set_command), else 9.
    event::EprintText eprint(const SimulationResult& result,
                             const std::vector<std::string>& nodes) const;
    /// eprint on the circuit's current event job, as ngspice reads
    /// ckt->evt->data after a run: also after an analysis that failed (its
    /// partial history, e.g. a .dc stopped by maxopalter). Before any
    /// analysis: "ERROR - No node data: simulation not yet run?".
    event::EprintText eprint(const Circuit& ckt, const std::vector<std::string>& nodes) const;
    /// cp_numdgt as `set numdgt` leaves it (frontend/options.c:355-363): a
    /// CP_NUM value as is, a CP_REAL one rounded (floor(x + 0.5)); -1 when
    /// unset or of another type.
    int numdgt() const;

    /// The deck after one front-end stage, for `neospice --dump-stage`.
    /// Translate: the translated subcircuits in the TRANS_OUT form of the
    /// ngspice 47 text goldens (udevices.c:853-904), before the plain-gate
    /// $d_hi correction. Expand: the expanded cards in the `listing expand`
    /// layout (frontend/inp.c:239-290). Autobridge: not available yet.
    enum class FrontEndStage { Translate, Expand, Autobridge };
    std::string dump_stage(const std::string& filepath, FrontEndStage stage);

    void set_ngbehavior_flags(std::optional<bool> a, std::optional<bool> lt,
                              std::optional<bool> hs) {
        a_mode_override_ = a;
        lt_mode_override_ = lt;
        hs_mode_override_ = hs;
    }

    DCResult run_dc(Circuit& ckt);
    DCResult re_solve(Circuit& ckt);
    ACResult re_solve_ac(Circuit& ckt, ACMode mode, int npoints, double fstart, double fstop);
    TransientResult run_transient(Circuit& ckt, double tstep, double tstop);
    TransientResult run_transient(Circuit& ckt, double tstep, double tstop,
                                  const TransientOptions& opts);
    ACResult run_ac(Circuit& ckt, ACMode mode,
                    int npoints, double fstart, double fstop);
    ACResult run_ac(Circuit& ckt, ACMode mode,
                    int npoints, double fstart, double fstop,
                    const ACOptions& opts);
    NoiseResult run_noise(Circuit& ckt, const std::string& output_node,
                          const std::string& input_src,
                          ACMode mode,
                          int npoints, double fstart, double fstop);
    DCSweepResult run_dc_sweep(Circuit& ckt, const std::vector<DCSweepParam>& params);
    TFResult run_tf(Circuit& ckt, const std::string& output_var,
                    const std::string& input_src);
    SensResult run_sens(Circuit& ckt, const std::string& output_var);
    GradientResult sensitivity(Circuit& ckt, const std::vector<std::string>& outputs,
                               const std::vector<std::string>& parameters = {});
    ACGradientResult sensitivity_ac(Circuit& ckt, const std::vector<std::string>& outputs,
                                    const std::vector<std::string>& parameters,
                                    const std::vector<double>& frequencies);

    SimulationResult run(Circuit& ckt);
    SimulationResult run_step_sweep(Circuit& ckt);

    // netlist is text by default; from_file preserves relative .include paths.
    SweepResult run_sweep(const std::string& netlist,
                         const std::vector<SweepPoint>& points,
                         const SweepOptions& options = {}, bool from_file = false) const;
    SweepResult monte_carlo(const std::string& netlist,
                           const std::vector<ParameterVariation>& variations,
                           const MonteCarloOptions& options = {}, bool from_file = false) const;

    void register_device(std::string_view prefix, ModelMatcher matcher,
                         DeviceFactory factory);

private:
    struct RegistryEntry {
        std::string prefix;
        ModelMatcher matcher;
        DeviceFactory factory;
    };
    std::vector<RegistryEntry> registry_;
    std::optional<bool> pspice_compat_override_;
    std::optional<bool> ps_mode_override_;
    std::optional<bool> a_mode_override_;
    std::optional<bool> lt_mode_override_;
    std::optional<bool> hs_mode_override_;
    std::optional<bool> xs_mode_override_;
    FrontEndVariables variables_;
    bool allow_external_code_ = false;
    void configure_parser(NetlistParser& parser) const;
};

} // namespace neospice
