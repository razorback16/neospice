/**********
Some structures and MODE-bit conventions follow UC Berkeley SPICE3
(cktsetup.c / cktdefs.h). The CKT MODE bits and related circuit-state
conventions trace, via SPICE3, to L. Nagel's SPICE, UC Berkeley ERL
Memorandum M382 (1973).

Copyright 1990 Regents of the University of California. All rights reserved.
(Permissive BSD-style "Berkeley Spice3" license.)
See NOTICE and CREDITS.md for full attribution.
**********/

#include "core/circuit.hpp"
#include "core/neo_solver.hpp"
#include "core/signal_lookup.hpp"
#include "core/analysis_cache.hpp"
#include "core/ckt_mode.hpp"
#include <cmath>
#include "core/circuit_defs.hpp"  // DefinitionStore must be complete for defaulted dtor/move
#include "devices/isource.hpp"
#include "devices/vsource.hpp"
#include "event/kernel.hpp"
#include <algorithm>
#include <cassert>
#include <cctype>
#include <stdexcept>

namespace neospice {

std::string Circuit::model_key(std::string_view name) {
    std::string key(name);
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return key;
}

// Out-of-line special members so ModelCardHolder's vtable is emitted here.
Circuit::Circuit() = default;
Circuit::~Circuit() = default;
Circuit::Circuit(Circuit&&) noexcept = default;
Circuit& Circuit::operator=(Circuit&&) noexcept = default;

bool Circuit::has_event_instances() const {
    return event_kernel_ != nullptr && event_kernel_->counts().num_insts != 0;
}

bool Circuit::runs_xspice_blocks() const {
    return event_kernel_ != nullptr && (has_code_model_devices_ || has_event_instances());
}

// Position of a device type in the ngspice 47 DEVices[] array, which
// CKTsetup (cktsetup.c) and CKTload (cktload.c) walk in index order. The
// native types take their static_devices[] index in
// src/spicelib/devices/dev.c; the reference build defines neither CIDER nor
// NDEV, whose entries follow vdmos at the end of the array. XSPICE code
// models are appended after the 52 native entries in the order spinit's
// `codemodel` commands load them: spice2poly.cm, analog.cm, digital.cm,
// xtradev.cm, xtraevt.cm, table.cm, tlines.cm (add_device in dev.c). The
// code-model indices below are the ones an instrumented 47 CKTsetup printed
// with the stock spinit. Sparse 1.3 numbers the internal rows and columns
// in first-touch order of the stamps, so this order decides pivot
// tie-breaks as well as summation order.
static int ngspice_devices_index(NgspiceDeviceType type) {
    using T = NgspiceDeviceType;
    switch (type) {
    case T::urc:       return 0;
    case T::asrc:      return 1;
    case T::bjt:       return 2;
    case T::bsim1:     return 3;
    case T::bsim2:     return 4;
    case T::bsim3:     return 5;
    case T::bsim3v0:   return 6;
    case T::bsim3v1:   return 7;
    case T::bsim3v32:  return 8;
    case T::b4soi:     return 9;
    case T::bsim4:     return 10;
    case T::bsim4v5:   return 11;
    case T::bsim4v6:   return 12;
    case T::bsim4v7:   return 13;
    case T::b3soipd:   return 14;
    case T::b3soifd:   return 15;
    case T::b3soidd:   return 16;
    case T::cap:       return 17;
    case T::cccs:      return 18;
    case T::ccvs:      return 19;
    case T::cpl:       return 20;
    case T::csw:       return 21;
    case T::dio:       return 22;
    case T::hfeta:     return 23;
    case T::hfet2:     return 24;
    case T::hicum2:    return 25;
    case T::hsm2:      return 26;
    case T::hsmhv:     return 27;
    case T::hsmhv2:    return 28;
    case T::ind:       return 29;
    case T::mut:       return 30;
    case T::isrc:      return 31;
    case T::jfet:      return 32;
    case T::jfet2:     return 33;
    case T::ltra:      return 34;
    case T::mes:       return 35;
    case T::mesa:      return 36;
    case T::mos1:      return 37;
    case T::mos2:      return 38;
    case T::mos3:      return 39;
    case T::mos6:      return 40;
    case T::mos9:      return 41;
    case T::res:       return 42;
    case T::soi3:      return 43;
    case T::sw:        return 44;
    case T::tra:       return 45;
    case T::txl:       return 46;
    case T::vbic:      return 47;
    case T::vccs:      return 48;
    case T::vcvs:      return 49;
    case T::vsrc:      return 50;
    case T::vdmos:     return 51;
    case T::xspice_spice2poly: return 52;   // spice2poly.cm
    // analog.cm in xspice/icm/analog/modpath.lst order.
    case T::xspice_climit:          return 53;
    case T::xspice_divide:          return 54;
    case T::xspice_d_dt:            return 55;
    case T::xspice_gain:            return 56;
    case T::xspice_hyst:            return 57;
    case T::xspice_ilimit:          return 58;
    case T::xspice_int:             return 59;
    case T::xspice_limit:           return 60;
    case T::xspice_mult:            return 61;
    case T::xspice_multi_input_pwl: return 62;
    case T::xspice_oneshot:         return 63;
    case T::xspice_pwl:             return 64;
    case T::xspice_sine:            return 65;
    case T::xspice_slew:            return 66;
    case T::xspice_square:          return 67;
    case T::xspice_summer:          return 68;
    case T::xspice_xfer:            return 69;
    case T::xspice_s_xfer:          return 70;
    case T::xspice_triangle:        return 71;
    case T::xspice_file_source:     return 72;
    case T::xspice_delay:           return 73;
    case T::xspice_pwlts:           return 74;
    case T::xspice_astate:          return 75;
    case T::xspice_ota:             return 76;
    // digital.cm follows the 24 analog.cm models (xspice/icm/digital/
    // modpath.lst order: adc_bridge, dac_bridge, bidi_bridge, ...).
    case T::xspice_adc_bridge:  return 77;  // digital.cm
    case T::xspice_dac_bridge:  return 78;  // digital.cm
    case T::xspice_bidi_bridge: return 79;  // digital.cm
    case T::xspice_d_osc:       return 94;  // digital.cm, modpath.lst line 18
    case T::xspice_d_pwm:       return 98;  // digital.cm
    // xtradev.cm in xspice/icm/xtradev/modpath.lst order.
    case T::xspice_aswitch:         return 109;
    case T::xspice_capacitor:       return 110;
    case T::xspice_cmeter:          return 111;
    case T::xspice_core:            return 112;
    case T::xspice_inductor:        return 113;
    case T::xspice_lcouple:         return 114;
    case T::xspice_lmeter:          return 115;
    case T::xspice_potentiometer:   return 116;
    case T::xspice_zener:           return 117;
    case T::xspice_memristor:       return 118;
    case T::xspice_sidiode:         return 119;
    case T::xspice_pswitch:         return 120;
    case T::xspice_seegenerator:    return 121;
    case T::xspice_real_to_v:   return 125; // xtraevt.cm
    // table.cm and tlines.cm in modpath.lst order.
    case T::xspice_table2d:         return 126;
    case T::xspice_table3d:         return 127;
    case T::xspice_mlin:            return 128;
    case T::xspice_tline:           return 129;
    case T::xspice_cpline:          return 130;
    case T::xspice_cpmlin:          return 131;
    case T::xspice_msopen:          return 132;
    case T::unknown:   break;
    }
    return 1000;
}

void Circuit::rebuild_device_load_order() {
    struct OrderedDevice {
        Device* device;
        std::size_t index;
        int rank;
        int model_order;
        int instance_order;
    };

    std::vector<OrderedDevice> ordered;
    ordered.reserve(devices_.size());
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        Device* dev = devices_[i].get();
        ordered.push_back({dev, i, ngspice_devices_index(dev->ngspice_device_type()),
                           dev->ngspice_model_order(),
                           dev->ngspice_instance_order()});
    }

    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const OrderedDevice& a, const OrderedDevice& b) {
                         if (a.rank != b.rank)
                             return a.rank < b.rank;
                         if (a.rank >= 1000 && a.instance_order < 0 &&
                             b.instance_order < 0)
                             return a.index < b.index;
                         // CKTmodCrt inserts every newly encountered model at
                         // the head of its per-device-type list.  Setup/load
                         // therefore traverses modeled devices in reverse
                         // model-creation order (instances within each model
                         // are likewise head-inserted below).
                         if (a.model_order != b.model_order)
                             return a.model_order > b.model_order;
                         const int a_instance = (a.instance_order >= 0)
                             ? a.instance_order
                             : static_cast<int>(a.index);
                         const int b_instance = (b.instance_order >= 0)
                             ? b.instance_order
                             : static_cast<int>(b.index);
                         if (a_instance != b_instance)
                             return a_instance > b_instance;
                         return a.index > b.index;
                     });

    has_code_model_devices_ = std::any_of(
        devices_.begin(), devices_.end(),
        [](const auto& dev) { return dev->is_code_model_device(); });

    device_load_order_.clear();
    device_load_order_.reserve(ordered.size());
    for (const auto& item : ordered)
        device_load_order_.push_back(item.device);
}

Circuit::ModelCardHolder* Circuit::find_model_holder(std::string_view name) const {
    auto it = model_card_index_.find(model_key(name));
    if (it == model_card_index_.end()) return nullptr;
    auto idx = it->second;
    if (idx < 0 || idx >= static_cast<int32_t>(model_cards_.size()))
        return nullptr;
    return model_cards_[idx].get();
}

ModelId Circuit::add_model_card_raw(std::unique_ptr<ModelCardHolder> holder,
                                     std::string name, std::string model_type) {
    ModelId id{static_cast<int32_t>(model_cards_.size())};
    if (!name.empty()) {
        auto key = model_key(name);
        if (model_card_index_.find(key) != model_card_index_.end())
            throw std::invalid_argument("Model already exists: " + name);
        model_card_index_[std::move(key)] = static_cast<int32_t>(model_cards_.size());
    }
    holder->name = std::move(name);
    holder->model_type = std::move(model_type);
    model_cards_.push_back(std::move(holder));
    return id;
}

// Definition of the thread-local integrator-context pointer declared in
// circuit.hpp.  newton_solve sets this before the per-device stamping
// loop and clears it (via RAII) on the way out.
constinit thread_local const IntegratorCtx* tls_integrator_ctx = nullptr;
constinit thread_local bool tls_device_load_error = false;

NodeId Circuit::node(const std::string& name) {
    // Treat "0", "gnd", "GND" as ground
    if (name == "0" || name == "gnd" || name == "GND") {
        return GND;
    }

    auto it = node_map_.find(name);
    if (it != node_map_.end()) {
        return NodeId{it->second};
    }

    if (finalized_)
        throw std::logic_error("Cannot add node after circuit is finalized");

    int32_t idx = next_node_++;
    node_map_[name] = idx;
    node_names_.push_back(name);
    internal_nodes_.push_back(false);
    early_branch_variables_.push_back(false);
    return NodeId{idx};
}

void Circuit::discard_nodes_from(int32_t count) {
    if (finalized_)
        throw std::logic_error("Cannot remove nodes after circuit is finalized");
    if (count < 0 || count > next_node_)
        throw std::out_of_range("Circuit::discard_nodes_from: count out of range");
    for (int32_t i = count; i < next_node_; ++i) node_map_.erase(node_names_[i]);
    node_names_.resize(count);
    internal_nodes_.resize(count);
    early_branch_variables_.resize(count);
    next_node_ = count;
}

std::string Circuit::node_name(int32_t idx) const {
    if (idx < 0 || idx >= static_cast<int32_t>(node_names_.size())) {
        throw std::out_of_range("Circuit::node_name: index out of range");
    }
    return node_names_[idx];
}

void Circuit::mark_internal_node(int32_t idx) {
    if (idx >= 0 && idx < static_cast<int32_t>(internal_nodes_.size()))
        internal_nodes_[idx] = true;
}

void Circuit::mark_current_variable(int32_t idx) {
    if (idx >= 0 && idx < static_cast<int32_t>(early_branch_variables_.size()))
        early_branch_variables_[idx] = true;
}

bool Circuit::is_internal_node(int32_t idx) const {
    if (idx < 0 || idx >= static_cast<int32_t>(internal_nodes_.size()))
        return false;
    return internal_nodes_[idx];
}

bool Circuit::has_organic_diagonal(int32_t idx) const {
    if (idx < 0 || idx >= static_cast<int32_t>(organic_diagonal_.size()))
        return false;
    return organic_diagonal_[idx];
}

int32_t Circuit::node_index(const std::string& name) const {
    if (name == "0" || name == "gnd" || name == "GND") {
        return GROUND_INTERNAL;
    }
    auto it = node_map_.find(name);
    if (it == node_map_.end()) it = node_map_.find(ascii_lower(name));
    if (it == node_map_.end()) {
        throw std::out_of_range("Circuit::node_index: unknown node '" + name + "'");
    }
    return it->second;
}

void Circuit::add_device(std::unique_ptr<Device> dev) {
    if (finalized_)
        throw std::logic_error("Cannot add device after circuit is finalized");
    devices_.push_back(std::move(dev));
}

void Circuit::finalize_if_needed() {
    if (finalized_) return;
    finalize();
}

void Circuit::finalize() {
    assert(!finalized_ && "Circuit::finalize() called twice");

    rebuild_device_load_order();
    // Expressions must be applied before setup decides which internal nodes
    // and parameter defaults the model needs.
    prepare_temperature(options.temp, options.tnom);

    // ngspice cktdojob.c lowers trtol to 1 whenever the circuit contains an
    // XSPICE A device.  Under PSpice compatibility this includes POLY
    // controlled sources and smooth VSWITCH models (static device slot 118).
    // Apply the same job-level rule before any DC OPtran or transient solve.
    // With event instances every A card counts (CKTadevFlag), and the
    // front-end variable xtrtol replaces the 1 (cktdojob.c:81-90).
    if (options.trtol > 1.0) {
        const bool has_xspice_a_device = has_event_instances() || std::any_of(
            device_load_order_.begin(), device_load_order_.end(),
            [](const Device* dev) { return dev->is_xspice_a_device(); });
        if (has_xspice_a_device)
            options.trtol = (options.event_options_active && options.xtrtol)
                                ? static_cast<double>(*options.xtrtol)
                                : 1.0;
    }

    // ngspice's voltage-mode behavioral sources own current equations before
    // device setup allocates hidden model nodes.  Reserve those equation slots
    // now so MNA preordering sees the same deterministic variable order.
    int32_t early_idx = next_node_;
    for (Device* dev : device_load_order_)
        dev->assign_early_branch_index(early_idx);
    while (next_node_ < early_idx) {
        node_names_.push_back("__early_branch_" + std::to_string(next_node_));
        internal_nodes_.push_back(true);
        early_branch_variables_.push_back(true);
        ++next_node_;
    }

    // 0. Let devices declare internal nodes. These get allocated from
    //    next_node_ via the normal Circuit::node() path, so they appear
    //    before branch indices in the MNA variable numbering.
    for (Device* dev : device_load_order_) {
        dev->declare_internal_nodes(*this);
    }

    // 1. Assign branch indices for devices that carry extra MNA variables.
    //    Branch indices start right after ALL node variables (external +
    //    internal, since internal nodes were just allocated above).
    int32_t branch_idx = next_node_;

    for (Device* dev : device_load_order_) {
        dev->assign_branch_index(branch_idx);
    }

    // 2. Total number of MNA variables.
    num_vars_ = branch_idx;

    // 3. Build sparsity pattern.
    SparsityBuilder builder(num_vars_);
    for (Device* dev : device_load_order_) {
        dev->stamp_pattern(builder);
    }

    // CKTsetup makes the diagonal of every voltage node, internal ones
    // included, for `.options rshunt` (cktsetup.c:120-149).
    std::vector<int32_t> shunted;
    if (options.node_shunt != 0.0) {
        for (int32_t i = 0; i < next_node_; ++i)
            if (is_voltage_variable(i)) shunted.push_back(i);
        for (const Device* dev : device_load_order_)
            for (int32_t i : dev->voltage_type_branches()) shunted.push_back(i);
        for (int32_t i : shunted) builder.add(i, i);
    }

    // Record which diagonals are stamped by devices before adding structural
    // placeholders.  ngspice's LoadGmin only touches existing diagonal
    // elements, not later-created placeholders.
    organic_diagonal_ = builder.diagonal_mask();

    // ngspice always allocates a per-node diagonal element (CKTsetup binds one
    // for every node, independent of which devices stamp it).  Mirror that for
    // STRUCTURALLY ISOLATED node variables only: a "dead" node has NO entry at
    // all in the device-stamped pattern — neither a diagonal nor any off-diagonal
    // coupling (e.g. a node connected solely to a zero-valued current source or
    // an open DC capacitor).  Such a node has no DC current path, so without a
    // diagonal the Jacobian is structurally singular.  We add a diagonal
    // placeholder and record it so the Newton loop can pin it with a negligible
    // gmin, settling it to exactly 0 V like ngspice's direct solver.  Nodes that
    // ARE coupled to the system — including a node pinned only by a voltage
    // source, which owns off-diagonal (node,branch) entries — are NOT dead and
    // are left untouched, so legitimate solutions are never perturbed.
    dead_nodes_.clear();
    const std::vector<bool> coupled = builder.entry_mask();
    for (int32_t i = 0; i < next_node_; ++i)
        if (!coupled[i]) {
            builder.add(i, i);
            dead_nodes_.push_back(i);
        }
    // An XSPICE output branch whose terminals are both ground (an event node
    // "0" auto-bridged to analog ground) has no matrix element: Sparse
    // (TRANSLATE) never sees the equation, and the in-place spSolve
    // (spsmp.c SMPsolve, spsolve.c:149-188) leaves its right-hand side, the
    // loaded output, as its solution. The dead-node diagonal of 1.0 gives
    // the same.
    if (has_event_instances())
        for (int32_t i = next_node_; i < num_vars_; ++i)
            if (!coupled[i]) {
                builder.add(i, i);
                dead_nodes_.push_back(i);
            }

    // ngspice 47 CKTic (cktic.c) creates the diagonal element of every node
    // that has a .nodeset or .ic (SMPmakeElt, after CKTsetup), which CKTload
    // later forces.  A node already stamped on its diagonal keeps it.
    auto add_forced_diagonal = [&](NodeId id) {
        const int32_t i = static_cast<int32_t>(id);
        if (i >= 0 && i < next_node_) builder.add(i, i);
    };
    for (const auto& [id, value] : nodeset) add_forced_diagonal(id);
    for (const auto& [id, value] : ic) add_forced_diagonal(id);

    pattern_ = std::make_unique<SparsityPattern>(builder.build());
    node_shunt_offsets_.clear();
    for (int32_t i : shunted) node_shunt_offsets_.push_back(pattern_->offset(i, i));

    // 4. Assign offsets into the pattern for each device.
    for (Device* dev : device_load_order_) {
        dev->assign_offsets(*pattern_);
    }

    // 5. Process temperature-dependent parameters for R/C/L/B devices.
    //    This mirrors ngspice's REStemp/CAPtemp/INDtemp calls.
    //    Device::process_temperature() is a no-op by default; subclasses
    //    with temperature coefficients override it.
    for (Device* dev : device_load_order_) {
        dev->process_temperature(options.temp, options.tnom);
    }

    // 6. Allocate state ring buffers and bind per-device base offsets.
    num_states_ = 0;
    for (Device* dev : device_load_order_) num_states_ += dev->state_vars();
    state0_.assign(num_states_, 0.0);
    state1_.assign(num_states_, 0.0);
    state2_.assign(num_states_, 0.0);
    state3_.assign(num_states_, 0.0);

    rebind_device_states();

    // State slots with non-numeric data, at the bases rebind_device_states
    // assigned.
    non_numeric_states_.clear();
    {
        int32_t base = 0;
        for (Device* dev : device_load_order_) {
            const int32_t n = dev->state_vars();
            if (n > 0) {
                dev->append_non_numeric_states(non_numeric_states_, base);
                base += n;
            }
        }
        std::sort(non_numeric_states_.begin(), non_numeric_states_.end());
    }

    topology_checked_ = false;
    finalized_ = true;
}

void Circuit::rebind_device_states() {
    int32_t base = 0;
    auto bind_device = [&](Device* dev) {
        int32_t n = dev->state_vars();
        if (n > 0) {
            dev->set_state_ptrs(state0_.data(), state1_.data(),
                                state2_.data(), state3_.data(), base);
            base += n;
        }
    };

    if (!device_load_order_.empty()) {
        for (Device* dev : device_load_order_)
            bind_device(dev);
    } else {
        for (auto& dev : devices_)
            bind_device(dev.get());
    }
}

void Circuit::reset_state() {
    std::fill(state0_.begin(), state0_.end(), 0.0);
    std::fill(state1_.begin(), state1_.end(), 0.0);
    std::fill(state2_.begin(), state2_.end(), 0.0);
    std::fill(state3_.begin(), state3_.end(), 0.0);
    clear_operating_point();
    for (auto& dev : devices_) {
        dev->reset();
    }
}

bool Circuit::restart(const StartState& start) {
    if (random_generator_ || event_elaboration_ || has_code_model_devices_) return false;
    options = start.options;
    integrator_ctx = start.integrator;
    analysis_cache_.reset();
    prepared_temperature_.reset();
    optran_breaks.clear();
    forget_matrix();
    reset_state();
    bool exact = true;
    for (auto& device : devices_) exact = device->restart() && exact;
    return exact;
}

static RandomWaveform* random_waveform_of(Device* dev) {
    if (auto* vs = dynamic_cast<VSource*>(dev)) return vs->random_waveform();
    if (auto* is = dynamic_cast<ISource*>(dev)) return is->random_waveform();
    return nullptr;
}

void Circuit::restart_random_sources() {
    if (!random_generator_) return;
    random_generator_->rewind();
    for (auto& dev : devices_)
        if (RandomWaveform* w = random_waveform_of(dev.get())) w->restart();
}

void Circuit::setup_random_sources() {
    if (!random_generator_) return;
    for (auto& dev : devices_)
        if (RandomWaveform* w = random_waveform_of(dev.get())) w->setup();
}

void Circuit::begin_job() {
    // CKTdoJob's CKTunsetup and CKTsetup (cktdojob.c) around the job.
    if (has_code_model_devices_)
        for (Device* dev : device_load_order_) dev->code_model_restart();
    in_job_ = true;
    job_matrix_ = false;
    job_uic_ = false;
    job_rhs_old_.clear();
}

void Circuit::end_job() {
    in_job_ = false;
    job_matrix_ = false;
    job_uic_ = false;
    job_rhs_old_.clear();
}

int Circuit::job_uic_bit() const {
    return in_job_ && job_uic_ ? MODEUIC_BIT : 0;
}

std::vector<double> Circuit::job_start_vector() const {
    const auto n = static_cast<std::size_t>(num_vars());
    if (in_job_ && job_rhs_old_.size() == n) return job_rhs_old_;
    return std::vector<double>(n, 0.0);
}

void Circuit::set_job_rhs_old(const std::vector<double>& rhs_old) {
    if (in_job_) job_rhs_old_ = rhs_old;
}

void Circuit::set_operating_point(const std::vector<double>& solution) {
    operating_point_ = solution;
    operating_point_temperature_ = std::pair{options.temp, options.tnom};
}

const std::vector<double>* Circuit::operating_point() const {
    return operating_point_.empty() || operating_point_temperature_ != std::pair{options.temp, options.tnom}
        ? nullptr : &operating_point_;
}

void Circuit::clear_operating_point() {
    operating_point_.clear();
    operating_point_temperature_.reset();
}

void Circuit::keep_matrix(std::unique_ptr<ISolver> solver) {
    std::shared_ptr<ISolver> shared = std::move(solver);
    matrix_ = std::dynamic_pointer_cast<const NeoSolver>(shared);
    job_matrix_ = in_job_ && matrix_;
}

void Circuit::forget_matrix() {
    matrix_.reset();
    job_matrix_ = false;
}

void Circuit::continue_job_matrix(ISolver& solver) const {
    auto* neo = dynamic_cast<NeoSolver*>(&solver);
    if (neo && in_job_ && job_matrix_) neo->continue_from(*matrix_);
}

void Circuit::continue_operating_point_matrix(ISolver& solver) const {
    auto* neo = dynamic_cast<NeoSolver*>(&solver);
    if (neo && matrix_ && operating_point()) neo->continue_from(*matrix_);
}

void Circuit::prepare_temperature(double temperature, double nominal) {
    const auto requested = std::pair{temperature, nominal};
    if (prepared_temperature_ == requested) return;
    // A failed expression may leave earlier models updated. Never advertise
    // the old preparation or operating point as reusable after that failure.
    prepared_temperature_.reset();
    clear_operating_point();
    for (auto& model : model_cards_)
        model->prepare_model_temperature(temperature);
    for (auto& device : devices_) {
        device->reset_temp();
        device->process_temperature(temperature, nominal);
    }
    prepared_temperature_ = requested;
}

void Circuit::rotate_state() {
    // Rotate state history exactly like ngspice's CKTstates pointer ring:
    // state3 <- state2 <- state1 <- state0, with the old spare state3 buffer
    // becoming the new writable state0.  Copying state0 into state1 while
    // retaining state0 aliases the newest history logically and breaks LTE
    // estimates after rejected transient points.
    state3_.swap(state2_);
    state2_.swap(state1_);
    state1_.swap(state0_);
    rebind_device_states();
}

std::vector<std::string> Circuit::node_names() const {
    std::vector<std::string> names;
    for (int32_t i = 0; i < next_node_; ++i) {
        if (!is_internal_node(i))
            names.push_back(node_names_[i]);
    }
    return names;
}

std::vector<std::string> Circuit::device_names() const {
    std::vector<std::string> names;
    names.reserve(devices_.size());
    for (const auto& dev : devices_)
        names.push_back(dev->name());
    return names;
}

Device* Circuit::find_device_ptr(const std::string& name) {
    std::string lower_name = name;
    std::transform(lower_name.begin(), lower_name.end(), lower_name.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    for (auto& dev : devices_) {
        std::string dev_lower = dev->name();
        std::transform(dev_lower.begin(), dev_lower.end(), dev_lower.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        if (dev_lower == lower_name) return dev.get();
    }
    return nullptr;
}

const Device* Circuit::find_device_ptr(const std::string& name) const {
    return const_cast<Circuit*>(this)->find_device_ptr(name);
}

DeviceInfo Circuit::device_info(const std::string& name) const {
    const Device* dev = find_device_ptr(name);
    if (!dev) throw std::out_of_range("Device not found: " + name);

    DeviceInfo info;
    info.name = dev->name();
    info.type = dev->device_type();
    info.value = dev->primary_value();
    for (int32_t idx : dev->external_nodes()) {
        if (idx == GROUND_INTERNAL)
            info.nodes.push_back("0");
        else if (idx >= 0 && idx < next_node_)
            info.nodes.push_back(node_names_[idx]);
    }
    return info;
}

std::vector<std::string> Circuit::devices_at_node(const std::string& node) const {
    int32_t target;
    if (node == "0" || node == "gnd" || node == "GND")
        target = GROUND_INTERNAL;
    else {
        auto it = node_map_.find(node);
        if (it == node_map_.end()) it = node_map_.find(ascii_lower(node));
        if (it == node_map_.end()) return {};
        target = it->second;
    }

    std::vector<std::string> result;
    for (const auto& dev : devices_) {
        auto nodes = dev->external_nodes();
        for (int32_t n : nodes) {
            if (n == target) {
                result.push_back(dev->name());
                break;
            }
        }
    }
    return result;
}

void Circuit::update_param(const std::string& name, double value) {
    if (!std::isfinite(value)) throw std::invalid_argument("Parameter must be finite: " + name);
    auto* device = find_device_ptr(name);
    if (!device) throw std::invalid_argument("Unknown device: " + name);
    const auto type = device->device_type();
    if ((type == "R" && value == 0) || (type == "L" && value <= 0) || (type == "C" && value < 0))
        throw std::invalid_argument("Invalid passive value: " + name);
    if (!set_param(name,value)) throw std::invalid_argument("Unsupported primary-value update: " + name);
}

AnalysisCache& Circuit::analysis_cache() {
    if (!analysis_cache_) analysis_cache_ = std::make_unique<AnalysisCache>();
    return *analysis_cache_;
}
void Circuit::clear_reuse_cache() { analysis_cache_.reset(); }
ReuseStatistics Circuit::reuse_statistics() const {
    return analysis_cache_ ? analysis_cache_->statistics : ReuseStatistics{};
}

bool Circuit::set_param(const std::string& device_name, double value) {
    Device* dev = find_device_ptr(device_name);
    if (!dev) return false;
    bool changed = dev->set_value(value);
    if (changed) {
        clear_operating_point();
        prepared_temperature_.reset();
    }
    return changed;
}

NodeId Circuit::find_node(std::string_view name) const {
    std::string sname(name);
    if (sname == "0" || sname == "gnd" || sname == "GND")
        return GND;
    auto it = node_map_.find(sname);
    if (it == node_map_.end()) it = node_map_.find(ascii_lower(sname));
    if (it == node_map_.end())
        throw std::out_of_range("Node not found: " + sname);
    return NodeId{it->second};
}

DevId Circuit::find_device(std::string_view name) const {
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        std::string dev_lower = devices_[i]->name();
        std::transform(dev_lower.begin(), dev_lower.end(), dev_lower.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        if (dev_lower == lower) return DevId{static_cast<int32_t>(i)};
    }
    throw std::out_of_range("Device not found: " + std::string(name));
}

std::string_view Circuit::name(NodeId node) const {
    auto idx = static_cast<int32_t>(node);
    if (idx < 0 || idx >= static_cast<int32_t>(node_names_.size()))
        throw std::out_of_range("Invalid NodeId");
    return node_names_[idx];
}

std::string_view Circuit::name(DevId dev) const {
    auto idx = static_cast<int32_t>(dev);
    if (idx < 0 || idx >= static_cast<int32_t>(devices_.size()))
        throw std::out_of_range("Invalid DevId");
    return devices_[idx]->name();
}

DeviceInfo Circuit::device_info(DevId dev) const {
    auto idx = static_cast<int32_t>(dev);
    if (idx < 0 || idx >= static_cast<int32_t>(devices_.size()))
        throw std::out_of_range("Invalid DevId");
    return device_info(devices_[idx]->name());
}

} // namespace neospice
