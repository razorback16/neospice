#pragma once
#include "core/types.hpp"
#include "core/reuse_statistics.hpp"
#include "core/matrix.hpp"
#include "core/pz.hpp"
#include "devices/device.hpp"
#include "devices/random_waveform.hpp"
#include "neospice/types.hpp"
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace neospice::event {
class EventKernel;
class Elaboration;
}

namespace neospice {

class ISolver;
class NeoSolver;

// Forward declaration for DefinitionSet (defined in parser/parse_state.hpp)
struct DefinitionSet;
struct AnalysisCache;
struct ReuseStatistics;

struct DCSweepParam {
    std::string source_name;
    double start = 0.0;
    double stop  = 0.0;
    double step  = 0.0;
};

struct StepCommand {
    enum Kind { PARAM, SOURCE, TEMP };
    Kind kind = PARAM;
    std::string name;        // parameter or source name
    double start = 0.0;
    double stop  = 0.0;
    double step  = 0.0;
};

struct MeasureCommand {
    std::string name;           // result name
    std::string analysis_type;  // "tran", "ac", "dc"
    std::string measure_type;   // "trig_targ", "find_when", "avg", "rms", "min", "max", "pp", "integ", "param"

    // For TRIG/TARG:
    std::string trig_signal, targ_signal;
    double trig_val = 0, targ_val = 0;
    std::string trig_direction, targ_direction; // "rise", "fall", "cross"
    int trig_td_count = 1, targ_td_count = 1;  // which crossing (1st, 2nd, etc.)

    // For FIND/WHEN:
    std::string find_signal, when_signal;
    double when_val = 0;
    std::string when_direction; // "rise", "fall", "cross"
    int when_td_count = 1;
    bool at_given = false;      // true if AT= form was used
    double at_val = 0;

    // For statistical (AVG, RMS, MIN, MAX, PP, INTEG):
    std::string signal;
    double from_val = -1e30, to_val = 1e30;  // time/freq range

    // For PARAM:
    std::string param_expr;
};

struct PrintCommand {
    std::string analysis_type;              // "tran", "ac", "dc", "noise"
    std::vector<std::string> signals;       // e.g., {"v(out)", "i(v1)"}
    bool is_plot = false;                   // true for .plot, false for .print
};

struct FourierCommand {
    double fundamental_freq = 0.0;          // Hz — the fundamental frequency
    std::vector<std::string> signals;       // e.g., {"v(out)", "i(r1)"}
};

// Frequency-sweep mode shared by AC and noise analyses.
enum class ACMode { DEC, OCT, LIN };

// Per-analysis command structs — each holds only the fields relevant to that
// analysis type, replacing the old flat AnalysisCommand union-of-everything.
struct OpCmd {};

struct TranCmd {
    double tstep = 0;
    double tstop = 0;
    double tstart = 0;
    double tmax = 0;
    bool uic = false;   // Use Initial Conditions
};

struct ACCmd {
    ACMode mode = ACMode::DEC;
    int npoints = 10;
    double fstart = 1.0;
    double fstop = 1e6;
};

struct DCSweepCmd {
    std::vector<DCSweepParam> params;  // 1 or 2 entries for nested sweep
};

struct NoiseCmd {
    std::string output;      // e.g., "out" — the output voltage node
    std::string output_ref;  // reference node of V(out,ref); empty is ground
    std::string input_src;   // e.g., "vin" — the input voltage source name
    ACMode mode = ACMode::DEC;
    int npoints = 10;
    double fstart = 1.0;
    double fstop = 1e6;
    int pts_per_summary = 0;  // noisean.c NStpsSm: nonzero adds per-device vectors
};

struct TFCmd {
    std::string output;      // e.g., "v(out)" or "i(vout)"
    std::string input_src;   // e.g., "vin" — the input source name
};

struct SensCmd {
    std::string output;      // e.g., "v(out)" — the output variable
};

struct PZCmd {
    std::string in_pos, in_neg, out_pos, out_neg;
    PZTransferType transfer = PZTransferType::VOLTAGE;
    PZType type = PZType::BOTH;
};

// The variant-based analysis command type.
using AnalysisCmdVariant = std::variant<OpCmd, TranCmd, ACCmd, DCSweepCmd,
                                        NoiseCmd, TFCmd, SensCmd, PZCmd>;

// AnalysisCommand inherits from the variant so that std::visit works directly,
// while also providing backward-compatible nested type aliases (ACMode, DEC, etc.)
// used by neospice.hpp and test code.
struct AnalysisCommand : AnalysisCmdVariant {
    using AnalysisCmdVariant::AnalysisCmdVariant;
    using AnalysisCmdVariant::operator=;

    // Backward-compat nested type + constants so that existing code such as
    // AnalysisCommand::ACMode, AnalysisCommand::DEC, etc. keeps compiling.
    using ACMode = neospice::ACMode;
    static constexpr auto DEC = ACMode::DEC;
    static constexpr auto OCT = ACMode::OCT;
    static constexpr auto LIN = ACMode::LIN;
};

// Overloaded helper for std::visit with lambdas.
template<class... Ts> struct overloaded : Ts... { using Ts::operator()...; };
template<class... Ts> overloaded(Ts...) -> overloaded<Ts...>;

// IntegratorCtx is defined in core/types.hpp (included above) so that
// Device (which only includes types.hpp) can reference it for compute_trunc().

struct DeviceInfo {
    std::string name;
    std::string type;
    std::vector<std::string> nodes;
    std::optional<double> value;
};

class Circuit {
public:
    /// Map node name to typed handle. "0", "gnd", "GND" -> GND (-1)
    NodeId node(const std::string& name);

    int32_t num_nodes() const { return next_node_; }

    /// Remove the nodes created since num_nodes() was `count`, before
    /// finalize(). The parser uses it to take back a card it ignores after it
    /// has named the card's nodes; no device may refer to those nodes.
    void discard_nodes_from(int32_t count);
    int32_t num_vars() const  { return num_vars_; }
    bool is_voltage_variable(int32_t idx) const {
        return idx >= 0 && idx < next_node_ &&
               (idx >= static_cast<int32_t>(early_branch_variables_.size()) ||
                !early_branch_variables_[idx]);
    }
    int32_t num_states() const { return num_states_; }

    /// True if the circuit contains no nonlinear device — i.e. every device
    /// has a constant (voltage-independent) Jacobian, so the system has a
    /// unique solution and any correct LU ordering yields the identical result.
    /// Used by the solver-selection policy to gate AMD-LU (whose static pivot
    /// order is only provably safe on linear systems). O(num_devices), cheap.
    bool is_linear() const {
        for (const auto& dev : devices_)
            if (dev && dev->is_nonlinear()) return false;
        return true;
    }

    // --- Typed device construction methods ---
    // Passives
    DevId R(std::string_view name, NodeId a, NodeId b, double ohms);
    DevId C(std::string_view name, NodeId a, NodeId b, double farads,
            std::optional<double> ic = std::nullopt);
    DevId L(std::string_view name, NodeId a, NodeId b, double henries);
    DevId K(std::string_view name, DevId L1, DevId L2, double coupling);

    // Independent sources
    DevId V(std::string_view name, NodeId p, NodeId n, double dc);
    DevId V(std::string_view name, NodeId p, NodeId n,
            double dc, double ac_mag, double ac_phase = 0.0);
    DevId I(std::string_view name, NodeId p, NodeId n, double dc);
    DevId I(std::string_view name, NodeId p, NodeId n,
            double dc, double ac_mag, double ac_phase = 0.0);

    // Dependent sources
    DevId E(std::string_view name, NodeId op, NodeId on,
            NodeId cp, NodeId cn, double gain);
    DevId G(std::string_view name, NodeId op, NodeId on,
            NodeId cp, NodeId cn, double gm);
    DevId F(std::string_view name, NodeId op, NodeId on,
            DevId vsense, double gain);
    DevId H(std::string_view name, NodeId op, NodeId on,
            DevId vsense, double transresistance);

    // Behavioral source (arbitrary source)
    DevId B(std::string_view name, NodeId np, NodeId nn,
            const std::string& expr_spec,
            double tc1 = 0.0, double tc2 = 0.0,
            double temp = -1.0, double dtemp = 0.0);

    // Semiconductor devices
    DevId D(std::string_view name, NodeId anode, NodeId cathode,
            std::string_view model);
    DevId Q(std::string_view name, NodeId c, NodeId b, NodeId e,
            std::string_view model);
    DevId Q(std::string_view name, NodeId c, NodeId b, NodeId e, NodeId s,
            std::string_view model);
    DevId J(std::string_view name, NodeId d, NodeId g, NodeId s,
            std::string_view model);
    DevId M(std::string_view name, NodeId d, NodeId g, NodeId s, NodeId b,
            std::string_view model);
    DevId M(std::string_view name, NodeId d, NodeId g, NodeId s, NodeId b,
            std::string_view model, double w, double l);

    // Custom device injection (returns DevId)
    DevId add_dev(std::unique_ptr<Device> dev);

    void add_device(std::unique_ptr<Device> dev);

    /// Load subcircuit / model / function / parameter definitions from a
    /// SPICE file so that subsequent X() calls can instantiate them.
    void include(const std::string& filepath);

    /// Instantiate a subcircuit into this circuit.
    /// Requires a prior include() call that loaded the definition.
    void X(const std::string& instance_name,
           const std::string& subckt_name,
           const std::vector<std::string>& port_nodes,
           const std::unordered_map<std::string, std::string>& params = {});

    /// Take ownership of a model card so it outlives any device that holds
    /// a non-owning pointer to it.  T must be a complete type at the call
    /// site (the template captures the destructor via TypedModelCardHolder).
    template <typename T>
    ModelId add_model_card(std::unique_ptr<T> card,
                           std::string name = {},
                           std::string model_type = {}) {
        ModelId id{static_cast<int32_t>(model_cards_.size())};
        if (!name.empty()) {
            auto key = model_key(name);
            if (model_card_index_.find(key) != model_card_index_.end())
                throw std::invalid_argument("Model already exists: " + name);
            model_card_index_[std::move(key)] = static_cast<int32_t>(model_cards_.size());
        }
        model_cards_.push_back(
            std::make_unique<TypedModelCardHolder<T>>(
                std::move(card), std::move(name), std::move(model_type)));
        return id;
    }

    ModelId model(std::string_view model_text);

    template <typename T>
    T* find_model(std::string_view name) const {
        auto it = model_card_index_.find(model_key(name));
        if (it == model_card_index_.end()) return nullptr;
        auto idx = it->second;
        if (idx < 0 || idx >= static_cast<int32_t>(model_cards_.size()))
            return nullptr;
        auto* holder = dynamic_cast<TypedModelCardHolder<T>*>(model_cards_[idx].get());
        return holder ? holder->card.get() : nullptr;
    }

    /// Assign branch indices, build sparsity pattern, assign offsets.
    void finalize();

    /// Returns true if the circuit has been finalized.
    bool is_finalized() const { return finalized_; }

    /// Finalize the circuit if it hasn't been finalized yet (idempotent).
    void finalize_if_needed();

    /// True the first time after finalize(). The connections do not change
    /// after that, so the solvers check and report them once.
    bool needs_topology_check() { return !std::exchange(topology_checked_, true); }

    const SparsityPattern& pattern() const { return *pattern_; }
    const std::vector<std::unique_ptr<Device>>& devices() const { return devices_; }
    std::vector<std::unique_ptr<Device>>& devices()             { return devices_; }
    const std::vector<Device*>& device_load_order() const { return device_load_order_; }

    double* state0() { return state0_.data(); }
    double* state1() { return state1_.data(); }
    double* state2() { return state2_.data(); }
    double* state3() { return state3_.data(); }
    /// State slots that hold non-numeric data (Device::append_non_numeric_states),
    /// sorted. Node damping leaves them alone. Empty for analog-only circuits.
    const std::vector<int32_t>& non_numeric_states() const { return non_numeric_states_; }

    /// Rotate state history: state3 <- state2 <- state1 <- state0.
    void rotate_state();

    /// Reset all state buffers and device state for a fresh simulation pass.
    void reset_state();

    /// The run settings of a newly built circuit, for restart().
    struct StartState {
        SimOptions options;
        IntegratorCtx integrator;
    };
    StartState start_state() const { return {options, integrator_ctx}; }
    /// Put the circuit back to where it was before its first run, so that the
    /// next run gives the same bits as a run of a newly built circuit. Values
    /// set with set_param() stay. Simulator::run_sweep uses it to run many
    /// samples on one circuit. Returns false when a device cannot restart
    /// (Device::restart) or the circuit has event instances or random
    /// sources; do not use the circuit for another sample then.
    [[nodiscard]] bool restart(const StartState& start);

    /// The random number state of the TRNOISE and TRRANDOM sources, null in a
    /// circuit without them. It belongs to this circuit alone.
    const std::shared_ptr<RandomGenerator>& random_generator() const { return random_generator_; }
    void set_random_generator(std::shared_ptr<RandomGenerator> g) {
        random_generator_ = std::move(g);
    }
    /// Go back to the random number state after parsing, so that a repeated
    /// Simulator::run repeats its waveforms.
    void restart_random_sources();
    /// VSRCsetup's part for the random sources. ngspice 47 runs it once per
    /// job, so the sources of a second .tran of a deck miss the breakpoints up
    /// to the time the first one left, a defect that neospice does not copy:
    /// each transient calls it, as each `tran` command of ngspice 47 does.
    void setup_random_sources();
    /// The breakpoints requested in the last OPtran of a circuit with random
    /// sources (optran.c runs CKTaccept, which writes to the table of DCtran).
    std::vector<double> optran_breaks;

    /// Apply model expressions and invalidate device temperature caches when
    /// the simulation temperature or nominal temperature changes.
    void prepare_temperature(double temperature_kelvin, double nominal_kelvin);

    /// Cache the latest full DC operating-point vector for same-circuit reuse.
    void set_operating_point(const std::vector<double>& solution);
    const std::vector<double>* operating_point() const;
    void clear_operating_point();

    /// ngspice has one CKTmatrix for all analyses of a job. spOrderAndFactor
    /// keeps the pivots of the order it finds while they pass the threshold
    /// test, and the fill-ins of earlier orders stay in the matrix and count
    /// in the pivot search. keep_matrix() records the solver a stage or an
    /// analysis ends with; only a NeoSolver has such a matrix, and any other
    /// solver forgets the record, as forget_matrix() does.
    void keep_matrix(std::unique_ptr<ISolver> solver);
    void forget_matrix();
    /// Starts the solver of the next analysis from the matrix the previous
    /// analysis of the job left. No effect outside a job.
    void continue_job_matrix(ISolver& solver) const;
    /// Starts an AC or noise solver from the matrix of the operating point.
    void continue_operating_point_matrix(ISolver& solver) const;

    /// CKTrhsOld across the analyses of one ngspice 47 CKTdoJob.  NIreinit
    /// zeros it once per job and CKTic zeros only CKTrhs (cktic.c:22-24), so
    /// each analysis starts its operating point from the vector the analysis
    /// before it left.  Outside a job (begin_job .. end_job, one
    /// Simulator::run) the start vector is zero and nothing is carried.
    void begin_job();
    void end_job();
    /// The start vector of the next analysis: the carried CKTrhsOld inside a
    /// job, zeros otherwise (num_vars() entries).
    std::vector<double> job_start_vector() const;
    /// Record the CKTrhsOld an analysis leaves; ignored outside a job.
    void set_job_rhs_old(const std::vector<double>& rhs_old);
    /// TRANinit sets CKTmode to the transient's mode (traninit.c:37) and
    /// every later analysis keeps its MODEUIC bit, so a uic transient leaves
    /// MODEUIC in the operating points of the analyses after it in the job
    /// (pzan.c:41, tfanal.c:45, noisean.c:201, cktsens.c:175).
    void set_job_uic(bool uic) { job_uic_ = in_job_ && uic; }
    /// MODEUIC while the last transient of the current job had uic, else 0.
    int job_uic_bit() const;

    std::string node_name(int32_t idx) const;
    int32_t     node_index(const std::string& name) const;

    void mark_internal_node(int32_t idx);
    /// Mark the variable `idx` as a branch current: Newton compares it with
    /// ABSTOL, not VNTOL, and it takes no voltage damping and no diagonal
    /// gmin (a CKTmkCur node of ngspice). A device that allocates such a variable among its internal
    /// nodes calls this once, after setup.
    void mark_current_variable(int32_t idx);
    bool is_internal_node(int32_t idx) const;
    bool has_organic_diagonal(int32_t idx) const;

    /// Node variables whose diagonal is a structural placeholder only (no
    /// device stamped organic conductance there).  These "dead" nodes have no
    /// DC current path and would otherwise make the Jacobian structurally
    /// singular; the DC ladder pins them with a negligible gmin so they settle
    /// to 0 V, matching ngspice (whose per-node diagonal lets its direct solver
    /// resolve such nodes to 0 V instead of failing).  Valid after finalize().
    const std::vector<int32_t>& dead_node_indices() const { return dead_nodes_; }
    /// The 1.0 that Newton stamps for these nodes, in a small-signal matrix.
    void stamp_dead_nodes(NumericMatrix& G) const {
        for (int32_t i : dead_nodes_) G.add(pattern_->offset(i, i), 1.0);
    }
    /// The `.options rshunt` conductances (cktload.c:107-115, acan.c:441-448).
    /// The list is empty without the option.
    void load_node_shunts(NumericMatrix& mat) const {
        for (MatrixOffset off : node_shunt_offsets_) mat.add(off, options.node_shunt);
    }

    std::vector<std::string> node_names() const;
    std::vector<std::string> device_names() const;
    DeviceInfo device_info(const std::string& name) const;
    std::vector<std::string> devices_at_node(const std::string& node) const;
    Device* find_device_ptr(const std::string& name);
    const Device* find_device_ptr(const std::string& name) const;
    bool set_param(const std::string& device_name, double value);
    // Checked primary-value update; retains topology and reusable solvers.
    void update_param(const std::string& device_name, double value);
    void clear_reuse_cache();
    ReuseStatistics reuse_statistics() const;
    AnalysisCache& analysis_cache(); // analysis-engine workspace, not shared across threads


    // Handle-based introspection
    NodeId find_node(std::string_view name) const;
    DevId find_device(std::string_view name) const;
    std::string_view name(NodeId node) const;
    std::string_view name(DevId dev) const;
    DeviceInfo device_info(DevId dev) const;

    std::string                         title;
    SimOptions                          options;
    std::vector<AnalysisCommand>        analyses;
    std::unordered_map<NodeId, double, NodeIdHash> ic;       // .ic
    std::unordered_map<NodeId, double, NodeIdHash> nodeset;  // .nodeset
    std::vector<std::string>            save_signals;
    // A .save card names "all": every vector is kept, as 47's beginPlot
    // saveall (the other names on .save cards add nothing).
    bool                                save_all = false;
    std::vector<MeasureCommand>         measures;  // .meas / .measure
    std::vector<PrintCommand>           prints;    // .print / .plot
    std::vector<FourierCommand>         fourier_commands;  // .four
    std::vector<StepCommand>            step_commands;     // .step

    // Source text / path for re-parsing (needed by .step param)
    void set_source_text(const std::string& s) { source_text_ = s; }
    void set_source_path(const std::string& s) { source_path_ = s; }
    const std::string& source_text() const { return source_text_; }
    const std::string& source_path() const { return source_path_; }

    IntegratorCtx integrator_ctx;

    /// The XSPICE event kernel of the run (ckt->evt), not owned; null for a
    /// circuit without event instances. Its owner keeps it alive while the
    /// circuit runs analyses.
    void set_event_kernel(event::EventKernel* kernel) { event_kernel_ = kernel; }
    event::EventKernel* event_kernel() const { return event_kernel_; }
    /// The parsed deck's event side (event/elaborate.hpp), owner of the
    /// kernel set above; null for a deck without event A cards.
    void set_event_elaboration(std::shared_ptr<event::Elaboration> e) {
        event_elaboration_ = std::move(e);
    }
    const std::shared_ptr<event::Elaboration>& event_elaboration() const {
        return event_elaboration_;
    }
    /// ckt->evt->counts.num_insts != 0: the circuit has event instances, so
    /// the analysis drivers make the XSPICE event calls.
    bool has_event_instances() const;
    /// The circuit has a device that ngspice 47 loads with MIFload
    /// (Device::is_code_model_device).
    bool has_code_model_devices() const { return has_code_model_devices_; }
    /// The transient analyses run the XSPICE blocks of DCtran and OPtran
    /// (temporary breakpoints, the event calls): the circuit has event
    /// instances or code-model devices.
    bool runs_xspice_blocks() const;

    // Default construct / destruct / move defined in .cpp so that
    // ModelCardHolder's vtable is emitted in a single TU.
    Circuit();
    ~Circuit();
    Circuit(Circuit&&) noexcept;
    Circuit& operator=(Circuit&&) noexcept;
    Circuit(const Circuit&)            = delete;
    Circuit& operator=(const Circuit&) = delete;

    /// Type-erased wrapper so Circuit can own any model card type without
    /// needing the complete type in this header.  The virtual destructor
    /// ensures proper cleanup through the base pointer.
    struct ModelCardHolder {
        std::string name;
        std::string model_type;
        /// Set for a MOS model with the bin limits LMIN, LMAX, WMIN and WMAX
        /// that ngspice 47 can select by L and W (parser/mos_binning.hpp).
        struct MosBin {
            std::array<double, 4> limits;
            int order;  // of definition; the later bin wins
        };
        std::optional<MosBin> mos_bin;
        virtual ~ModelCardHolder() = default;
        virtual void prepare_model_temperature(double) {}
        /// Instance defaults from the .model line (ModelCardRuntime), or null.
        virtual const std::vector<std::pair<std::string, double>>* instance_defaults() const {
            return nullptr;
        }
    };

    template <typename T>
    struct TypedModelCardHolder : ModelCardHolder {
        std::unique_ptr<T> card;
        explicit TypedModelCardHolder(std::unique_ptr<T> c,
                                      std::string n = {},
                                      std::string type = {})
            : card(std::move(c)) {
            this->name = std::move(n);
            this->model_type = std::move(type);
        }
        void prepare_model_temperature(double temperature) override {
            if constexpr (requires(T& value) { value.prepare_model_temperature(temperature); })
                card->prepare_model_temperature(temperature);
        }
        const std::vector<std::pair<std::string, double>>* instance_defaults() const override {
            if constexpr (requires(const T& value) { value.instance_defaults; })
                return &card->instance_defaults;
            else
                return nullptr;
        }
    };

    /// Look up a model card holder by name (type-erased).
    ModelCardHolder* find_model_holder(std::string_view name) const;

    /// The model a typed device call names: one of model(), else a card of an
    /// include() file, which is converted here on first use. Null if none.
    ModelCardHolder* named_model(std::string_view name);

    /// The bin "<name>.<digits>" that holds a MOSFET of this L and W, or null.
    ModelCardHolder* mos_bin_model(std::string_view name, double l, double w);

    /// Add a pre-constructed model card holder directly.
    ModelId add_model_card_raw(std::unique_ptr<ModelCardHolder> holder,
                               std::string name, std::string model_type);

private:
    std::unique_ptr<AnalysisCache> analysis_cache_;
    std::optional<std::pair<double, double>> prepared_temperature_;
    std::optional<std::pair<double, double>> operating_point_temperature_;
    void rebind_device_states();  // re-invoke set_state_ptrs on every device
    void rebuild_device_load_order();
    static std::string model_key(std::string_view name);

    std::vector<std::unique_ptr<Device>> devices_;
    std::vector<Device*> device_load_order_;
    bool has_code_model_devices_ = false;
    // Owns model card instances for the lifetime of the Circuit so
    // device non-owning model_ pointers stay valid.
    std::vector<std::unique_ptr<ModelCardHolder>> model_cards_;
    std::unordered_map<std::string, int32_t> model_card_index_;
    std::unordered_map<std::string, int32_t> node_map_;
    std::vector<std::string>                 node_names_;
    std::vector<bool>                        internal_nodes_;
    std::vector<bool>                        early_branch_variables_;
    std::vector<bool>                        organic_diagonal_;
    std::vector<int32_t>                     dead_nodes_;
    std::vector<MatrixOffset> node_shunt_offsets_;
    int32_t next_node_ = 0;
    int32_t num_vars_  = 0;
    int32_t num_states_ = 0;
    std::vector<double> state0_, state1_, state2_, state3_;
    std::vector<int32_t> non_numeric_states_;
    std::vector<double> operating_point_;
    std::shared_ptr<const NeoSolver> matrix_;  // of keep_matrix()
    bool in_job_ = false;
    std::shared_ptr<RandomGenerator> random_generator_;
    bool job_matrix_ = false;  // matrix_ is of the current job
    bool job_uic_ = false;
    std::vector<double> job_rhs_old_;
    std::unique_ptr<SparsityPattern> pattern_;
    bool finalized_ = false;
    bool topology_checked_ = false;
    std::string source_text_;
    std::string source_path_;
    event::EventKernel* event_kernel_ = nullptr;
    std::shared_ptr<event::Elaboration> event_elaboration_;

    // Opaque store for definitions loaded via include().
    // Defined in circuit_include.cpp where DefinitionSet is complete.
    struct DefinitionStore;
    std::unique_ptr<DefinitionStore> def_store_;
    int next_model_order_ = 0;  // of the cards of model() and include()
};

// Thread-local pointer to the active IntegratorCtx, set by newton_solve
// around each stamp loop so state-storing devices (BSIM4v7) can read
// CKTmode/ag/delta/order during evaluate() without threading another
// parameter through the Device interface.  nullptr outside a Newton pass.
extern constinit thread_local const IntegratorCtx* tls_integrator_ctx;

// Set by a device whose load fails (a nonzero return of its ngspice DEVload,
// such as LTRAload's E_INTERN). NIiter returns that error at once, which the
// transient driver treats as non-convergence. newton_solve clears it.
extern constinit thread_local bool tls_device_load_error;

} // namespace neospice
