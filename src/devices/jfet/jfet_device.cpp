#include "devices/jfet/jfet_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::jfet {
    int JFETsetup(Shim::Matrix*, JFETModel*, Shim::Ckt*, int*);
    int JFETtemp(JFETModel*, Shim::Ckt*);
    int JFETload(JFETModel*, Shim::Ckt*);
}

namespace neospice::jfet {
    int JFETgetic(JFETModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::jfet;

// ---------------------------------------------------------------------------
// JFETModelCard destructor
// ---------------------------------------------------------------------------
JFETModelCard::~JFETModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<JFETDevice>
JFETDevice::make(std::string name,
        int32_t n_drain, int32_t n_gate, int32_t n_source,
        const Geom& geom, JFETModelCard& shared_card) {
    std::unique_ptr<JFETDevice> dev(new JFETDevice(std::move(name)));
    dev->model_ = &shared_card.ucb;
    dev->ext_nodes_ = {n_drain, n_gate, n_source};

    auto& inst = dev->inst_;
    inst.JFETname = dev->name().c_str();
    inst.JFETmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.JFETdrainNode = neo_to_ucb(n_drain);
    inst.JFETgateNode = neo_to_ucb(n_gate);
    inst.JFETsourceNode = neo_to_ucb(n_source);

    // Geometry.
    inst.JFETarea = geom.area;
    inst.JFETareaGiven = geom.area_given ? 1 : 0;
    inst.JFETm = geom.m;
    inst.JFETmGiven = geom.m_given ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.JFETnextInstance = shared_card.ucb.JFETinstances;
    shared_card.ucb.JFETinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_drain, n_gate, n_source}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void JFETDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(JFET);
            int states = 0;
            int rc = JFETsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(JFET);
            return rc;
        },
        "JFETsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void JFETDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void JFETDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(JFETdrainDrainPrimePtr);
    RESOLVE(JFETgateDrainPrimePtr);
    RESOLVE(JFETgateSourcePrimePtr);
    RESOLVE(JFETsourceSourcePrimePtr);
    RESOLVE(JFETdrainPrimeDrainPtr);
    RESOLVE(JFETdrainPrimeGatePtr);
    RESOLVE(JFETdrainPrimeSourcePrimePtr);
    RESOLVE(JFETsourcePrimeGatePtr);
    RESOLVE(JFETsourcePrimeSourcePtr);
    RESOLVE(JFETsourcePrimeDrainPrimePtr);
    RESOLVE(JFETdrainDrainPtr);
    RESOLVE(JFETgateGatePtr);
    RESOLVE(JFETsourceSourcePtr);
    RESOLVE(JFETdrainPrimeDrainPrimePtr);
    RESOLVE(JFETsourcePrimeSourcePrimePtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void JFETDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.JFETstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void JFETDevice::evaluate(const std::vector<double>& voltages,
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

    // First-call JFETtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = JFETtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("JFETtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    JFETInstance* saved_head      = model_->JFETinstances;
    JFETInstance* saved_next_inst = inst_.JFETnextInstance;
    JFETModel*    saved_next_mod  = model_->JFETnextModel;
    model_->JFETinstances  = &inst_;
    inst_.JFETnextInstance = nullptr;
    model_->JFETnextModel  = nullptr;
    int rc = JFETload(model_, &ckt);
    model_->JFETinstances  = saved_head;
    inst_.JFETnextInstance = saved_next_inst;
    model_->JFETnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("JFETload failed with rc=" + std::to_string(rc));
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
bool JFETDevice::device_converged() const {
    return last_noncon_ == 0;
}

// ---------------------------------------------------------------------------
// set_ic — Initial conditions for VDS and VGS
// ---------------------------------------------------------------------------
void JFETDevice::set_ic(double vds, bool vds_given,
                        double vgs, bool vgs_given) {
    if (vds_given) { inst_.JFETicVDS = vds; inst_.JFETicVDSGiven = 1; }
    if (vgs_given) { inst_.JFETicVGS = vgs; inst_.JFETicVGSGiven = 1; }
}

// ---------------------------------------------------------------------------
// ac_stamp — linearized small-signal AC stamp (G/C matrix split)
//
// Translates ngspice jfetacld.c complex-matrix stamping into separate
// G (conductance) and C (capacitance) matrices.  The AC solver combines
// them as (G + jwC) at each frequency point.
// ---------------------------------------------------------------------------
void JFETDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                          NumericMatrix& G, NumericMatrix& C) {
    auto& inst = inst_;
    const double m = inst.JFETm;

    // --- Conductance values ---
    const double gdpr = model_->JFETdrainConduct * inst.JFETarea;
    const double gspr = model_->JFETsourceConduct * inst.JFETarea;
    const double gm   = state0_[inst.JFETstate + 5];   // JFETgm
    const double gds  = state0_[inst.JFETstate + 6];   // JFETgds
    const double ggs  = state0_[inst.JFETstate + 7];   // JFETggs
    const double ggd  = state0_[inst.JFETstate + 8];   // JFETggd

    // --- Capacitance values (dQ/dV stored by NIintegrate) ---
    const double xgs  = state0_[inst.JFETstate + 9];   // JFETqgs (capacitance)
    const double xgd  = state0_[inst.JFETstate + 11];  // JFETqgd (capacitance)

    // --- G matrix stamps ---
    G.add(inst.JFETdrainDrainPtr,               m * gdpr);
    G.add(inst.JFETgateGatePtr,                 m * (ggd + ggs));
    G.add(inst.JFETsourceSourcePtr,             m * gspr);
    G.add(inst.JFETdrainPrimeDrainPrimePtr,     m * (gdpr + gds + ggd));
    G.add(inst.JFETsourcePrimeSourcePrimePtr,   m * (gspr + gds + gm + ggs));
    G.add(inst.JFETdrainDrainPrimePtr,          m * (-gdpr));
    G.add(inst.JFETgateDrainPrimePtr,           m * (-ggd));
    G.add(inst.JFETgateSourcePrimePtr,          m * (-ggs));
    G.add(inst.JFETsourceSourcePrimePtr,        m * (-gspr));
    G.add(inst.JFETdrainPrimeDrainPtr,          m * (-gdpr));
    G.add(inst.JFETdrainPrimeGatePtr,           m * (-ggd + gm));
    G.add(inst.JFETdrainPrimeSourcePrimePtr,    m * (-gds - gm));
    G.add(inst.JFETsourcePrimeGatePtr,          m * (-ggs - gm));
    G.add(inst.JFETsourcePrimeSourcePtr,        m * (-gspr));
    G.add(inst.JFETsourcePrimeDrainPrimePtr,    m * (-gds));

    // --- C matrix stamps ---
    C.add(inst.JFETgateGatePtr,                 m * (xgd + xgs));
    C.add(inst.JFETdrainPrimeDrainPrimePtr,     m * xgd);
    C.add(inst.JFETsourcePrimeSourcePrimePtr,   m * xgs);
    C.add(inst.JFETgateDrainPrimePtr,           m * (-xgd));
    C.add(inst.JFETgateSourcePrimePtr,          m * (-xgs));
    C.add(inst.JFETdrainPrimeGatePtr,           m * (-xgd));
    C.add(inst.JFETsourcePrimeGatePtr,          m * (-xgs));
}

// ---------------------------------------------------------------------------
// compute_trunc — device-specific local truncation error for time stepping
// ---------------------------------------------------------------------------
double JFETDevice::compute_trunc(const IntegratorCtx& ctx,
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
// noise_sources -- ngspice 47 jfetnoi.c (N_DENS)
//
// Sources, in jfetnoi.c order:
//   _rd     thermal, drain' <-> drain,   drainConduct*area*m
//   _rs     thermal, source' <-> source, sourceConduct*area*m
//   _id     thermal, drain' <-> source', 2/3*m*|gm| (NLEV<3) or the
//           NLEV=3 channel formula with GDSNOI
//   _1overf flicker, drain' <-> source', m*KF*|cd|^AF/f
// Thermal sources use NevalSrcInstanceTemp: 4k(T+dtemp)g, where dtemp is
// TEMP-T when the instance TEMP was given and DTEMP otherwise.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> JFETDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double kNMinLog = 1e-38;   // noisedef.h N_MINLOG
    std::vector<NoiseSource> sources;

    // Neospice node indices (ucb-1): -1 is ground.
    const int32_t drain_node        = inst_.JFETdrainNode        - 1;
    const int32_t source_node       = inst_.JFETsourceNode       - 1;
    const int32_t drain_prime_node  = inst_.JFETdrainPrimeNode   - 1;
    const int32_t source_prime_node = inst_.JFETsourcePrimeNode  - 1;

    const double ckt_temp = sim_temp();
    const double dtemp = inst_.JFETtempGiven ? inst_.JFETtemp - ckt_temp
                                             : inst_.JFETdtemp;
    const double four_kt = 4.0 * BOLTZMANN * (ckt_temp + dtemp);
    const double m = inst_.JFETm;
    const double area = inst_.JFETarea;

    sources.push_back({drain_prime_node, drain_node,
                       four_kt * model_->JFETdrainConduct * area * m});
    sources.push_back({source_prime_node, source_node,
                       four_kt * model_->JFETsourceConduct * area * m});

    double gchannel;
    if (model_->JFETnlev < 3) {
        gchannel = 2.0 / 3.0 * m * std::fabs(state0_[inst_.JFETgm]);
    } else {
        const double vgs = state0_[inst_.JFETvgs];
        const double vds = vgs - state0_[inst_.JFETvgd];
        const double vgst = vgs - inst_.JFETtThreshold;
        double alpha;
        if (vgst >= vds)
            alpha = 1 - vds / vgst; /* linear region */
        else
            alpha = 0; /* saturation region */
        const double beta = inst_.JFETtBeta * area * m;
        gchannel = 2.0 / 3.0 * beta * vgst * (1 + alpha + alpha * alpha) /
                   (1 + alpha) * model_->JFETgdsnoi;
    }
    sources.push_back({drain_prime_node, source_prime_node, four_kt * gchannel});

    if (freq > 0.0) {
        const double flicker = m * model_->JFETfNcoef *
            std::exp(model_->JFETfNexp *
                     std::log(std::max(std::fabs(state0_[inst_.JFETcd]), kNMinLog))) /
            freq;
        sources.push_back({drain_prime_node, source_prime_node, flicker});
    }

    return sources;
}

// ---------------------------------------------------------------------------
// query_param -- ngspice 47 jfetask.c
// ---------------------------------------------------------------------------
std::optional<double>
JFETDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.JFETm;

    if (key == "temp")   return inst_.JFETtemp - 273.15;  // CONSTCtoK
    if (key == "dtemp")  return inst_.JFETdtemp;
    if (key == "area")   return inst_.JFETarea * m;
    if (key == "m")      return m;
    if (key == "ic-vds") return inst_.JFETicVDS;
    if (key == "ic-vgs") return inst_.JFETicVGS;
    if (key == "off")    return static_cast<double>(inst_.JFEToff);

    if (state0_ && state_base_ >= 0) {
        const double* s0 = state0_;
        if (key == "vgs")  return s0[inst_.JFETvgs];
        if (key == "vgd")  return s0[inst_.JFETvgd];
        if (key == "ig")   return s0[inst_.JFETcg] * m;
        if (key == "id")   return s0[inst_.JFETcd] * m;
        if (key == "igd")  return s0[inst_.JFETcgd] * m;
        if (key == "gm")   return s0[inst_.JFETgm] * m;
        if (key == "gds")  return s0[inst_.JFETgds] * m;
        if (key == "ggs")  return s0[inst_.JFETggs] * m;
        if (key == "ggd")  return s0[inst_.JFETggd] * m;
        if (key == "qgs")  return s0[inst_.JFETqgs] * m;
        if (key == "cqgs") return s0[inst_.JFETcqgs] * m;
        if (key == "qgd")  return s0[inst_.JFETqgd] * m;
        if (key == "cqgd") return s0[inst_.JFETcqgd] * m;
        if (key == "is")   return (-s0[inst_.JFETcd] - s0[inst_.JFETcg]) * m;
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// set_instance_param -- ngspice 47 JFETparam through JFETpTable
// ---------------------------------------------------------------------------
bool JFETDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(jfet::JFETpTable, jfet::JFETpTSize, jfet::JFETparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (JFETgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void JFETDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(JFET);
    JFETgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(JFET);
}

} // namespace neospice
