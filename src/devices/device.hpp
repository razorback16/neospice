#pragma once
#include "devices/instance_name.hpp"
#include "core/types.hpp"
#include <span>
#include "core/matrix.hpp"
#include "neospice/types.hpp"
#include <cctype>
#include <complex>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace neospice {

struct OneBasedEvalArrays {
    double* rhs_old = nullptr;
    double* rhs = nullptr;
    int32_t size = 0;
    // Identifies one pass over the devices: IntegratorCtx, SimOptions and these
    // arrays stay fixed while it is current. 0 promises nothing.
    uint64_t load_id = 0;
    // Set while the additions of a device are recorded (core/parallel_load.hpp).
    StampLog* log = nullptr;
};

extern constinit thread_local OneBasedEvalArrays* tls_one_based_eval_arrays;

class Circuit;  // forward decl for declare_internal_nodes

/// The ngspice 47 device type (DEVices[] entry) whose setup and load code a
/// neospice device instance reproduces. Circuit::rebuild_device_load_order()
/// maps it to the DEVices[] index (see ngspice_devices_index in
/// circuit.cpp). A family that 47 selects by model level or VERSION (the M
/// card, Q levels) is resolved per model card as 47 INPdomodel does.
enum class NgspiceDeviceType {
    unknown,
    asrc, bjt, bsim1, bsim2, bsim3, bsim3v0, bsim3v1, bsim3v32, b3soidd, b3soifd, b3soipd, b4soi,
    bsim4, bsim4v5,
    bsim4v6, bsim4v7, cap, cccs, ccvs, cpl, csw, dio, hfeta, hfet2, hicum2, hsm2,
    hsmhv, hsmhv2, ind, mut, isrc, jfet, jfet2, ltra, mes, mesa, mos1, mos2, mos3, mos6,
    mos9, res, soi3, sw, tra, txl, urc, vbic, vccs, vcvs, vsrc, vdmos,
    // XSPICE code models the front end lowers cards to.
    xspice_spice2poly,  // POLY E/F/G/H
    xspice_pwl,         // E/G TABLE
    xspice_xfer,        // E/G FREQ
    xspice_aswitch,     // PSpice-mode ISWITCH
    xspice_pswitch,     // PSpice-mode VSWITCH
    // XSPICE analog code models built from A cards (devices/xspice_analog),
    // analog.cm then xtradev.cm in modpath.lst order.
    xspice_climit, xspice_divide, xspice_d_dt, xspice_gain, xspice_hyst,
    xspice_ilimit, xspice_int, xspice_limit, xspice_mult,
    xspice_multi_input_pwl, xspice_oneshot, xspice_sine, xspice_slew,
    xspice_square, xspice_summer, xspice_s_xfer, xspice_triangle,
    xspice_file_source, xspice_delay, xspice_pwlts, xspice_astate, xspice_ota,
    xspice_capacitor, xspice_cmeter, xspice_core, xspice_inductor,
    xspice_lcouple, xspice_lmeter, xspice_potentiometer, xspice_zener,
    xspice_memristor, xspice_sidiode, xspice_seegenerator,
    // table.cm and tlines.cm, which spinit loads after xtraevt.cm.
    xspice_table2d, xspice_table3d, xspice_mlin, xspice_tline, xspice_cpline,
    xspice_cpmlin, xspice_msopen,
    // XSPICE hybrid code models (devices/xspice_hybrid).
    xspice_adc_bridge,
    xspice_dac_bridge,
    xspice_bidi_bridge,
    xspice_d_osc,
    xspice_d_pwm,
    xspice_real_to_v,
};

constexpr int32_t GROUND_INTERNAL = static_cast<int32_t>(GND);  // internal index for ground node

class Device {
public:
    explicit Device(std::string name) : name_(std::move(name)) {}
    virtual ~Device() = default;
    const std::string& name() const { return name_; }

    /// Position in name() of the device designator. Non-zero only for a device
    /// from a subcircuit, where it skips the instance hierarchy.
    std::size_t designator_pos() const { return designator_pos_; }
    /// `name_groups` as in expanded_instance_name.
    void set_designator_pos(std::size_t pos, std::vector<std::uint32_t> name_groups = {}) {
        designator_pos_ = pos;
        name_groups_ = std::move(name_groups);
    }

    /// Output key for a branch current, optionally of a named port (#i1).
    /// ngspice 47 names a device in a subcircuit r.x1.r1 (expanded_instance_name)
    /// and leaves a top-level name as it is, dots included.
    std::string branch_current_key(const std::string& suffix = {}) const {
        std::string out = "i(" + expanded_instance_name(name_, designator_pos_, name_groups_) +
                          suffix + ")";
        for (char& c : out)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    }

    virtual std::string device_type() const {
        if (name_.empty()) return "unknown";
        // The designator position is recorded by subcircuit expansion. Dots
        // inside an instance name (R_1.5) are part of the name.
        const std::size_t pos = designator_pos_ < name_.size() ? designator_pos_ : 0;
        switch (static_cast<unsigned char>(std::toupper(name_[pos]))) {
            case 'R': return "R"; case 'C': return "C"; case 'L': return "L";
            case 'V': return "V"; case 'I': return "I"; case 'K': return "K";
            case 'D': return "D"; case 'Q': return "Q"; case 'J': return "J";
            case 'M': return "M"; case 'E': return "E"; case 'G': return "G";
            case 'F': return "F"; case 'H': return "H"; case 'S': return "S";
            case 'W': return "W"; case 'B': return "B"; case 'T': return "T";
            case 'O': return "O"; case 'X': return "X";
            default: return "unknown";
        }
    }

    virtual std::vector<int32_t> external_nodes() const { return ext_nodes_; }

    virtual std::optional<double> primary_value() const { return std::nullopt; }

    virtual bool set_value(double /*value*/) { return false; }

    /// True if the device contributes a voltage-dependent (nonlinear) Jacobian
    /// that requires Newton iteration to converge: diodes, BJT/JFET/MOSFET,
    /// switches, behavioral (B) sources, and nonlinear/table controlled sources.
    /// Linear devices (R/L/C, independent sources, linear controlled sources,
    /// transmission lines) keep the default false.  Used by the solver-selection
    /// policy: AMD-LU's static pivot order is only provably safe (identical
    /// result) on circuits with a unique solution, i.e. fully linear ones.
    virtual bool is_nonlinear() const { return false; }

    /// True when the matrix that evaluate() loads leaves out or changes a
    /// derivative of the device's currents, as ngspice 47 does for the
    /// temperature derivatives of a self-heating device. Newton still ends at
    /// the right solution, but a result read from that matrix (.tf) would be
    /// wrong: .tf then uses the G matrix of ac_stamp().
    virtual bool approximate_jacobian() const { return false; }

    /// ngspice stores modeled devices under model lists and links instances
    /// at the list head. Circuit::finalize() uses these keys to mirror that
    /// setup/load traversal without changing neospice's ownership order.
    void set_ngspice_setup_order(int model_order, int instance_order) {
        ngspice_model_order_ = model_order;
        ngspice_instance_order_ = instance_order;
    }
    int ngspice_model_order() const { return ngspice_model_order_; }
    int ngspice_instance_order() const { return ngspice_instance_order_; }

    /// The ngspice 47 device type this instance belongs to; it decides the
    /// position of the instance in the setup/load traversal. Every concrete
    /// device reports it. `unknown` keeps netlist order after every known
    /// type.
    virtual NgspiceDeviceType ngspice_device_type() const {
        return NgspiceDeviceType::unknown;
    }

    /// True for devices ngspice realizes as XSPICE A instances (PSpice POLY
    /// controlled sources, smooth VSWITCH models).  Kept separate from the
    /// device type above: cktdojob.c's trtol=1 rule keys off the device being
    /// an A instance, not off its static_devices[] slot, so retuning the slot
    /// for load-ordering reasons must not silently change the trtol rule.
    virtual bool is_xspice_a_device() const { return false; }

    /// True for a device that ngspice 47 loads with MIFload and tests with
    /// MIFconvTest (devices/xspice_hybrid, devices/xspice_analog). Its loads
    /// follow the device load order (once per code-model type, once per
    /// CKTload), and Newton runs its convergence test per type.
    virtual bool is_code_model_device() const { return false; }
    /// The device's part of MIFconvTest (mifconvt.c:86-131): tests the
    /// states registered with cm_analog_converge against their last values
    /// and makes the current values the last ones. `test` is false once an
    /// earlier state of the same type has failed; the values still rotate.
    /// Returns false when a tested state has not converged.
    virtual bool code_model_conv_test(double /*reltol*/, double /*abstol*/, bool /*test*/) {
        return true;
    }
    /// MIFunsetup and MIFsetup of a new job (CKTdoJob): the next load is the
    /// INIT call again.
    virtual void code_model_restart() {}

    /// Called by Circuit::finalize() before branch assignment and sparsity
    /// build. Devices that need internal MNA nodes (e.g. BSIM4 resistance
    /// models) override this to allocate them via ckt.node().
    virtual void declare_internal_nodes(Circuit& /*ckt*/) {}

    // Behavioral voltage sources in ngspice allocate their current equation
    // while the parsed device is created, before model setup adds hidden
    // semiconductor nodes.  Devices may opt into that early allocation phase.
    virtual void assign_early_branch_index(int32_t& /*next*/) {}

    /// ngspice 47 DEVsetic, which CKTic (cktic.c) calls for every device when
    /// a transient runs with UIC, before the first device load. The device
    /// fills each initial condition not given on its card (diode IC, BJT
    /// ICVBE/ICVCE, MOSFET ICVDS/ICVGS/ICVBS, ...) from the initial node
    /// values. `rhs` is the one-based CKTrhs array CKTic builds: index 0 is
    /// ground, and node i holds its .ic value, else its .nodeset value, else 0.
    virtual void set_uic_initial_conditions(double* /*rhs*/) {}

    virtual void stamp_pattern(SparsityBuilder& builder) const = 0;
    virtual void assign_offsets(const SparsityPattern& pattern) = 0;
    virtual void evaluate(const std::vector<double>& voltages,
                          NumericMatrix& mat, std::span<double> rhs) = 0;

    /// How evaluate() may share a load with other threads:
    /// > 0: a helper thread may run it; the value is its time in about
    ///      nanoseconds. It changes only this device, reads only what no
    ///      evaluate() changes, and adds to the matrix through
    ///      NumericMatrix::add() and to the right-hand side through RhsPointer.
    /// 0:   only the calling thread may run it, in load order.
    /// < 0: it changes data that other devices read, so this load uses one
    ///      thread.
    virtual int parallel_load_cost() const { return 0; }

    virtual void ac_stamp(const std::vector<double>& /*voltages*/,
                          NumericMatrix& /*G*/, NumericMatrix& /*C*/) {}

    /// Per-frequency AC stamp for devices with frequency-dependent matrix
    /// entries (e.g. transmission lines with propagation delay).
    /// Called once per frequency point, AFTER the base G+jωC matrix is built.
    /// Returns true if the device handled the stamp (caller skips G+jωC
    /// fallback for this device's entries); false means no action taken.
    /// ax is the interleaved complex NNZ array: ax[2*k]=real, ax[2*k+1]=imag.
    virtual bool ac_stamp_freq(double /*omega*/,
                               std::vector<double>& /*ax*/, int32_t /*nnz*/,
                               std::vector<std::complex<double>>& /*ac_rhs*/) {
        return false;  // not handled; caller falls back to G + jwC
    }

    /// Internal unknowns that are not voltages and whose matrix entries are
    /// far from the size of the others, for the eigenvalue solution of .pz.
    /// Each entry is a node and a power of two of the size of the unknown.
    virtual std::vector<std::pair<int32_t, double>> small_unknowns() const { return {}; }

    virtual int32_t extra_vars() const { return 0; }

    /// Assign the branch (extra MNA variable) index during finalize().
    /// Devices with extra_vars() > 0 override this to store their branch
    /// index and advance `next` by extra_vars().
    virtual void assign_branch_index(int32_t& /*next*/) {}

    /// The branch variables that ngspice 47's setup makes with CKTmkVolt, as
    /// voltage nodes. `.options rshunt` counts them.
    virtual std::vector<int32_t> voltage_type_branches() const { return {}; }
    virtual std::vector<std::string> output_currents() const { return {}; }

    /// The current unknowns of a device with several of them (the lines O, Y
    /// and P), as the results publish them: the suffix that follows the
    /// instance name ("#i1", "#branch1") and the variable.
    virtual std::vector<std::pair<std::string, int32_t>> published_port_currents() const {
        return {};
    }

    /// Called when a transient run (or the pseudo-transient of an operating
    /// point) starts, before its first load. A line empties its history.
    virtual void start_transient() {}

    /// Why the device cannot take part in a small-signal analysis, or null.
    virtual const char* no_ac_load_reason() const { return nullptr; }

    /// Return the MNA branch variable index for devices that carry an extra
    /// branch current variable (voltage sources, inductors, controlled
    /// sources, ASRC in voltage mode).  Returns -1 when the device has no
    /// branch variable.  Subclasses that call assign_branch_index() should
    /// override this.
    virtual int32_t branch_index() const { return -1; }

    /// Apply temperature-dependent parameter adjustments.
    /// Called during Circuit::finalize() with the simulation temperature and
    /// nominal temperature.  Subclasses that have temperature coefficients
    /// (resistors, capacitors, inductors, ASRC) override this.
    virtual void process_temperature(double /*sim_temp*/, double /*sim_tnom*/) {}

    /// Stamp this device's AC excitation into the complex RHS vector.
    /// Called during AC analysis to build the AC stimulus.  Only independent
    /// sources (VSource, ISource) with non-zero AC magnitude override this.
    /// @param n  total number of MNA variables (size of ac_rhs)
    virtual void apply_ac_excitation(std::vector<std::complex<double>>& /*ac_rhs*/,
                                     int32_t /*n*/) {}

    /// Number of BSIM-style state slots per instance (0 for stateless devices).
    /// Summed by Circuit during finalize() to size the per-circuit state buffers.
    virtual int32_t state_vars() const { return 0; }

    /// Bind three rotating state buffers and the per-instance base offset.
    /// state0 is the latest iterate; state1/state2 are previous timesteps
    /// (for PREDICTOR and integrator history). Default is a no-op.
    virtual void set_state_ptrs(double* /*state0*/, double* /*state1*/,
                                double* /*state2*/, double* /*state3*/,
                                int32_t /*base*/) {}

    /// Append the indices (base + local slot) of this device's state slots
    /// that hold non-numeric data, such as the Digital_t an XSPICE hybrid
    /// keeps in its analog state. Node damping and any other arithmetic on
    /// the state vectors leave them alone. Default: none.
    virtual void append_non_numeric_states(std::vector<int32_t>& /*out*/,
                                           int32_t /*base*/) const {}

    /// Compute device-specific timestep limit from local truncation error.
    /// Returns suggested maximum timestep (or a very large value if no
    /// constraint).  Called after Newton convergence during transient analysis.
    virtual double compute_trunc(const IntegratorCtx& /*ctx*/,
                                 const SimOptions& /*opts*/) const {
        return 1e30;  // no constraint by default
    }
    /// False only for device types that keep the default compute_trunc(), so
    /// the transient loop can skip them.
    virtual bool has_trunc() const { return true; }

    /// Device-specific convergence check.  Called by Newton after node-voltage
    /// convergence passes.  Returns true if the device considers itself
    /// converged (e.g. all internal current checks pass).  The default is
    /// true — only devices with their own convergence criteria override this.
    virtual bool device_converged() const { return true; }
    virtual bool device_converged(const std::vector<double>& solution) const {
        (void)solution;
        return device_converged();
    }

    /// The CKTnoncon increments of the last evaluate(), as the device's
    /// ngspice 47 *load.c makes them (e.g. dioload.c:713-724). Reporting
    /// only: the event trace's analog_call records carry CKTnoncon, which
    /// NIiter zeroes before CKTload (niiter.c:71) and the devices loaded so
    /// far have incremented. Newton does not read it (device_converged).
    virtual int last_load_noncon() const { return 0; }

    /// Query a device operating-point or geometry parameter by name.
    /// Returns the parameter value, or std::nullopt if the name is
    /// unrecognized.  Case-insensitive.  Populated after a DC solve or
    /// during transient evaluation.
    virtual std::optional<double> query_param(const std::string& /*name*/) const {
        return std::nullopt;
    }

    /// Returns true if the device's matrix contributions changed drastically
    /// enough during this iteration that the pivot ordering might be invalid
    /// (e.g. a switch flipped state).  Default is false — most devices never
    /// change matrix structure between Newton iterations.
    virtual bool matrix_structure_changed() const { return false; }

    /// Reset device state for a fresh simulation pass (e.g. between .step
    /// sweep iterations).  Subclasses override to clear internal caches.
    virtual void reset() {}

    /// Put the device back to where it was when its circuit was built, for the
    /// next sample of a study (Circuit::restart). The circuit clears the state
    /// vectors and applies the temperature again; the device clears what it
    /// keeps itself. Returns false, the default, when the device type cannot do
    /// this exactly; the study then builds a new circuit. A type may return
    /// true only when a restarted circuit gives the same bits as a new one
    /// (tests/unit/test_study_reuse.cpp).
    virtual bool restart() { return false; }

    /// Clear any cached temperature-dependent parameters so they will be
    /// recomputed on the next evaluate() call.  Must be called whenever the
    /// simulation temperature changes (e.g. temperature sweep).
    virtual void reset_temp() {}

    /// Set one instance parameter by its ngspice keyword (for example
    /// "temp", "dtemp" or "off"), as ngspice's DEVparam does after parsing.
    /// Returns false when the keyword is not a settable instance parameter of
    /// this device, which ngspice 47 reports as "unknown parameter".
    virtual bool set_instance_param(std::string_view /*key*/, double /*value*/) {
        return false;
    }

    /// Set the simulation temperature used for noise calculations.
    /// Called by the noise solver before the frequency loop so that
    /// noise_sources() uses the correct temperature from SimOptions.
    void set_sim_temp(double t) { sim_temp_ = t; }
    double sim_temp() const { return sim_temp_; }

    /// Noise source descriptor: a current noise source between two nodes.
    struct NoiseSource {
        int32_t node_i;           // first node (GROUND_INTERNAL = -1 for ground)
        int32_t node_j;           // second node (GROUND_INTERNAL = -1 for ground)
        double spectral_density;  // A²/Hz (current noise spectral density)
    };

    /// Return the noise current sources for this device at the given
    /// frequency and DC operating point.  Default: no noise.
    /// Devices that generate noise (resistors, diodes, MOSFETs, BJTs)
    /// override this to return their noise contributions.
    virtual std::vector<NoiseSource> noise_sources(
        double /*freq*/, const std::vector<double>& /*dc_solution*/) const {
        return {};
    }

    /// The names ngspice 47 gives the generators of noise_sources(), in the
    /// same order, as they follow the instance name in a noise summary
    /// ("onoise_r1_thermal"). A device with more names than sources has no
    /// noise from the last ones. Empty: neospice does not write a summary of
    /// this device.
    virtual std::span<const char* const> noise_generator_names() const { return {}; }

    /// Correlated noise source: two current noise sources with a phase
    /// relationship.  The combined output noise contribution is
    ///   S1*|H1|^2 + S2*|H2|^2 + 2*sqrt(S1*S2)*Re(conj(H1)*e^(j*phase)*H2)
    /// where H1 = adj[n1_i]-adj[n1_j], H2 = adj[n2_i]-adj[n2_j].
    struct CorrelatedNoiseSource {
        int32_t n1_i, n1_j;   // first source nodes
        int32_t n2_i, n2_j;   // second source nodes
        double psd1;           // spectral density of first source (A²/Hz)
        double psd2;           // spectral density of second source (A²/Hz)
        double phase;          // phase of source 2 relative to source 1 (radians)
    };

    virtual std::vector<CorrelatedNoiseSource> correlated_noise_sources(
        double /*freq*/, const std::vector<double>& /*dc_solution*/) const {
        return {};
    }

    /// Output noise density (V^2/Hz) of terms that read the adjoint solution
    /// directly, as an ngspice noise routine does with CKTrhs/CKTirhs and
    /// CKTomega (for example the HiSIM2 induced gate noise of hsm2noi.c).
    /// `adjoint` holds (re, im) per variable, as the solver returns it.
    virtual double adjoint_noise_density(
        double /*freq*/, const std::vector<double>& /*dc_solution*/,
        std::span<const double> /*adjoint*/) const {
        return 0.0;
    }

    struct SoaResult {
        bool ok = true;
        const char* param_name = "";  // static string
        double value = 0.0;
        double limit = 0.0;
    };

    virtual SoaResult check_soa(const std::vector<double>& /*solution*/) const {
        return {};
    }

protected:
    std::string name_;
    std::size_t designator_pos_ = 0;
    std::vector<std::uint32_t> name_groups_;
    std::vector<int32_t> ext_nodes_;
    double sim_temp_ = T_NOMINAL;  ///< simulation temperature for noise (K)
    int ngspice_model_order_ = std::numeric_limits<int>::max();
    int ngspice_instance_order_ = -1;

    // Helpers for ground-aware stamping
    static void stamp_if_not_ground(SparsityBuilder& builder, int32_t r, int32_t c) {
        if (r >= 0 && c >= 0) builder.add(r, c);
    }
    static MatrixOffset offset_if_not_ground(const SparsityPattern& pattern, int32_t r, int32_t c) {
        if (r >= 0 && c >= 0) return pattern.offset(r, c);
        return -1;
    }
    // add_if_valid is the preferred stamp helper for new code.  NOTE: raw
    // `mat.add(off, val)` is also accepted with sentinel-only semantics —
    // NumericMatrix::add no-ops on off == -1 (ground) and asserts on any
    // other negative offset (see core/matrix.cpp). The translated UCB
    // BSIM4v7 load path relies on that sentinel behaviour.
    static void add_if_valid(NumericMatrix& mat, MatrixOffset off, double val) {
        if (off >= 0) mat.add(off, val);
    }
    static void add_rhs_if_valid(std::span<double> rhs, int32_t node, double val) {
        if (node >= 0) rhs[node] += val;
    }
};

} // namespace neospice
