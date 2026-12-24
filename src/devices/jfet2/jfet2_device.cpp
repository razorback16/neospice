#include "devices/jfet2/jfet2_device.hpp"
#include <span>
#include "devices/jfet2/jfet2_psmodel.hpp"

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_ac_matrix.hpp"
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::jfet2 {
    int JFET2setup(Shim::Matrix*, JFET2Model*, Shim::Ckt*, int*);
    int JFET2temp(JFET2Model*, Shim::Ckt*);
    int JFET2load(JFET2Model*, Shim::Ckt*);
}

namespace neospice::jfet2 {
    int JFET2getic(JFET2Model*, Shim::Ckt*);
}

namespace neospice::jfet2 {
    int JFET2acLoad(JFET2Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::jfet2;

// ---------------------------------------------------------------------------
// JFET2ModelCard destructor
// ---------------------------------------------------------------------------
JFET2ModelCard::~JFET2ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<JFET2Device>
JFET2Device::make(std::string name,
        int32_t n_drain, int32_t n_gate, int32_t n_source,
        const Geom& geom, JFET2ModelCard& shared_card) {
    std::unique_ptr<JFET2Device> dev(new JFET2Device(std::move(name)));
    dev->model_ = &shared_card.ucb;
    dev->ext_nodes_ = {n_drain, n_gate, n_source};

    auto& inst = dev->inst_;
    inst.JFET2name = dev->name().c_str();
    inst.JFET2modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.JFET2drainNode = neo_to_ucb(n_drain);
    inst.JFET2gateNode = neo_to_ucb(n_gate);
    inst.JFET2sourceNode = neo_to_ucb(n_source);

    // Geometry.
    inst.JFET2area = geom.area;
    inst.JFET2areaGiven = geom.area_given ? 1 : 0;
    inst.JFET2m = geom.m;
    inst.JFET2mGiven = geom.m_given ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.JFET2nextInstance = shared_card.ucb.JFET2instances;
    shared_card.ucb.JFET2instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_drain, n_gate, n_source}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void JFET2Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(JFET2);
            int states = 0;
            int rc = JFET2setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(JFET2);
            return rc;
        },
        "JFET2setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void JFET2Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void JFET2Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(JFET2drainDrainPrimePtr);
    RESOLVE(JFET2gateDrainPrimePtr);
    RESOLVE(JFET2gateSourcePrimePtr);
    RESOLVE(JFET2sourceSourcePrimePtr);
    RESOLVE(JFET2drainPrimeDrainPtr);
    RESOLVE(JFET2drainPrimeGatePtr);
    RESOLVE(JFET2drainPrimeSourcePrimePtr);
    RESOLVE(JFET2sourcePrimeGatePtr);
    RESOLVE(JFET2sourcePrimeSourcePtr);
    RESOLVE(JFET2sourcePrimeDrainPrimePtr);
    RESOLVE(JFET2drainDrainPtr);
    RESOLVE(JFET2gateGatePtr);
    RESOLVE(JFET2sourceSourcePtr);
    RESOLVE(JFET2drainPrimeDrainPrimePtr);
    RESOLVE(JFET2sourcePrimeSourcePrimePtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void JFET2Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.JFET2state = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void JFET2Device::evaluate(const std::vector<double>& voltages,
                            NumericMatrix& mat,
                            std::span<double> rhs) {
    const int n_real = static_cast<int>(rhs.size());
    const int n_ghost = (max_neo_node_ >= 0 ? max_neo_node_ + 1 : 0) + 1;
    const OneBasedEvalArrays* shared_arrays = tls_one_based_eval_arrays;
    const bool use_shared_arrays = shared_arrays != nullptr &&
        shared_arrays->rhs_old != nullptr && shared_arrays->rhs != nullptr &&
        max_neo_node_ + 1 < shared_arrays->size;

    if (!use_shared_arrays) {
        ghost_voltages_.assign(n_ghost, 0.0);
        ghost_rhs_.assign(n_ghost, 0.0);
        for (int32_t k = 0; k <= max_neo_node_ && k < n_real; ++k) {
            ghost_voltages_[k + 1] = voltages[k];
        }
    }

    const IntegratorCtx* ic = tls_integrator_ctx;
    const SimOptions* sim_opts = (ic ? ic->options : nullptr);
    static const SimOptions fallback;
    if (!sim_opts) sim_opts = &fallback;

    // The integrator context and options are the same for every device of a
    // Newton load, so the first device of the load fills them in for all.
    static thread_local UcbLoadCkt<Shim::Ckt> load_ckt;
    Shim::Ckt& ckt = load_ckt.ckt;
    if (load_ckt.starts_load(use_shared_arrays ? shared_arrays->load_id : 0)) {
        if (ic) {
            ckt.CKTmode  = ic->mode;
            ckt.CKTorder = ic->order;
            ckt.CKTintegrateMethod = ic->integrate_method;
            ckt.CKTdelta = ic->delta;
            for (int i = 0; i < 8; ++i) ckt.CKTag[i]       = ic->ag[i];
            for (int i = 0; i < 8; ++i) ckt.CKTdeltaOld[i] = ic->delta_old[i];
            ckt.xmu_ratio = ic->xmu_ratio;
        } else {
            ckt.CKTmode  = 0x10 | 0x200;  // MODEDCOP | MODEINITJCT
            ckt.CKTorder = 1;
        }
        ckt.CKTtemp    = sim_opts->temp;
        ckt.CKTnomTemp = sim_opts->tnom;
        ckt.CKTgmin    = sim_opts->gmin;
        ckt.CKTreltol  = sim_opts->reltol;
        ckt.CKTabstol  = sim_opts->abstol;
        ckt.CKTvoltTol = sim_opts->vntol;
        ckt.CKTbypass  = 0;
    }
    ckt.CKTnoncon  = 0;

    // State ring.
    ckt.CKTstate0 = state0_;
    ckt.CKTstate1 = state1_;
    ckt.CKTstate2 = state2_;

    // RHS / old-iterate pointers. Prefer the shared Newton arrays;
    // they match ngspice's circuit-global CKTrhs/CKTrhsOld storage.
    if (use_shared_arrays) {
        ckt.CKTrhs    = shared_arrays->rhs;
        ckt.CKTrhsOld = shared_arrays->rhs_old;
    } else {
        ckt.CKTrhs    = ghost_rhs_.data();
        ckt.CKTrhsOld = ghost_voltages_.data();
    }
    ckt.mat       = &mat;

    // First-call JFET2temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = JFET2temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("JFET2temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    JFET2Instance* saved_head      = model_->JFET2instances;
    JFET2Instance* saved_next_inst = inst_.JFET2nextInstance;
    JFET2Model*    saved_next_mod  = model_->JFET2nextModel;
    model_->JFET2instances  = &inst_;
    inst_.JFET2nextInstance = nullptr;
    model_->JFET2nextModel  = nullptr;
    int rc = JFET2load(model_, &ckt);
    model_->JFET2instances  = saved_head;
    inst_.JFET2nextInstance = saved_next_inst;
    model_->JFET2nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("JFET2load failed with rc=" + std::to_string(rc));
    }

    // Capture the UCB convergence flag for device_converged().
    last_noncon_ = ckt.CKTnoncon;

    // Private ghost arrays need folding. Shared arrays are folded once
    // by the Newton driver after all UCB-style devices have stamped.
    if (!use_shared_arrays) {
        for (int32_t k = 1; k <= max_neo_node_ + 1 && k < n_ghost; ++k) {
            if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
        }
    }
}

// ---------------------------------------------------------------------------
// device_converged
// ---------------------------------------------------------------------------
bool JFET2Device::device_converged() const {
    return last_noncon_ == 0;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void JFET2Device::set_ic(double vds, bool vds_given,
                          double vgs, bool vgs_given) {
    if (vds_given) { inst_.JFET2icVDS = vds; inst_.JFET2icVDSGiven = 1; }
    if (vgs_given) { inst_.JFET2icVGS = vgs; inst_.JFET2icVGSGiven = 1; }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 JFET2acLoad (jfet2acld.c), translated by tools/ngspice_migrate into
// jfet2_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// PSacload() (psmodel.c) gives gm, gds and their imaginary parts from the
// TAUG and TAUD feedback terms, which depend on frequency.
// ---------------------------------------------------------------------------
void JFET2Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(JFET2);
    jfet2::JFET2acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(JFET2);
}

void JFET2Device::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — PSacload() (psmodel.c) gives gm, gds and their imaginary parts from the
// TAUG and TAUD feedback terms, which depend on frequency.
// The base G + jwC holds the omega = 1 split of ac_stamp(); it is replaced by
// JFET2acLoad at this omega.
// ---------------------------------------------------------------------------
bool JFET2Device::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                          std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (!state0_ || !(true)) return false;
    ucb_ac_stamp_exact(omega, ax,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — device-specific local truncation error
// From jfet2trun.c: CKTterr on qgs and qgd charges.
// ---------------------------------------------------------------------------
double JFET2Device::compute_trunc(const IntegratorCtx& ctx,
                                   const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    static const int charge_offsets[] = {9, 11};  // qgs, qgd
    for (int rel : charge_offsets)
        ckt_terr(state_base_ + rel, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 jfet2noi.c (N_CALC, N_DENS)
//
//   _rd:     THERMNOISE drainPrime <-> drain, drainConduct * area * m
//   _rs:     THERMNOISE sourcePrime <-> source, sourceConduct * area * m
//   _id:     THERMNOISE drainPrime <-> sourcePrime, 2/3 * m * |gm|
//   _1overf: m * KF * exp(AF * log(MAX(|cd|, N_MINLOG))) / f
//
// NevalSrc uses the circuit temperature. Every source is evaluated without a
// guard on KF, cd or the conductances, as 47 does, so AF = 0 with cd = 0 still
// gives m * KF / f.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> JFET2Device::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double N_MINLOG = 1e-38;  // noisedef.h
    const double fourkT = 4.0 * BOLTZMANN * sim_temp();
    const double m = inst_.JFET2m;

    // Neospice node indices (ucb-1): -1 is ground.
    const int32_t drain_node         = inst_.JFET2drainNode       - 1;
    const int32_t source_node        = inst_.JFET2sourceNode      - 1;
    const int32_t drain_prime_node   = inst_.JFET2drainPrimeNode  - 1;
    const int32_t source_prime_node  = inst_.JFET2sourcePrimeNode - 1;

    const double gm = state0_[inst_.JFET2state + 5];  // JFET2gm
    const double cd = state0_[inst_.JFET2state + 3];  // JFET2cd

    std::vector<NoiseSource> sources;
    sources.reserve(4);
    sources.push_back({drain_prime_node, drain_node,
                       fourkT * model_->JFET2drainConduct * inst_.JFET2area * m});
    sources.push_back({source_prime_node, source_node,
                       fourkT * model_->JFET2sourceConduct * inst_.JFET2area * m});
    sources.push_back({drain_prime_node, source_prime_node,
                       fourkT * (2.0 / 3.0 * m * std::fabs(gm))});
    sources.push_back({drain_prime_node, source_prime_node,
                       m * model_->JFET2fNcoef *
                           std::exp(model_->JFET2fNexp *
                                    std::log(std::max(std::fabs(cd), N_MINLOG))) /
                           freq});
    return sources;
}

// ---------------------------------------------------------------------------
// query_param — post-simulation parameter query
// ---------------------------------------------------------------------------
std::optional<double>
JFET2Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.JFET2m;

    // --- Operating-point parameters from state vector ---
    if (state0_ && state_base_ >= 0) {
        if (key == "vgs")  return state0_[inst_.JFET2state + 0];
        if (key == "vgd")  return state0_[inst_.JFET2state + 1];
        if (key == "vds")  return state0_[inst_.JFET2state + 0] - state0_[inst_.JFET2state + 1];
        if (key == "ig")   return state0_[inst_.JFET2state + 2] * m;
        if (key == "id")   return state0_[inst_.JFET2state + 3] * m;
        if (key == "igd")  return state0_[inst_.JFET2state + 4] * m;
        if (key == "gm")   return state0_[inst_.JFET2state + 5] * m;
        if (key == "gds")  return state0_[inst_.JFET2state + 6] * m;
        if (key == "ggs")  return state0_[inst_.JFET2state + 7] * m;
        if (key == "ggd")  return state0_[inst_.JFET2state + 8] * m;
        // jfet2ask.c JFET2_QGS / JFET2_QGD
        if (key == "qgs")  return state0_[inst_.JFET2qgs] * m;
        if (key == "qgd")  return state0_[inst_.JFET2qgd] * m;
    }

    // --- Geometry (not scaled by m) ---
    if (key == "area") return inst_.JFET2area;
    if (key == "m")    return inst_.JFET2m;

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// set_instance_param -- ngspice 47 JFET2param through JFET2pTable
// ---------------------------------------------------------------------------
bool JFET2Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(jfet2::JFET2pTable, jfet2::JFET2pTSize, jfet2::JFET2param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (JFET2getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void JFET2Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(JFET2);
    JFET2getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(JFET2);
}

} // namespace neospice
