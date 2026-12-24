#include "devices/mes/mes_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::mes {
    int MESsetup(Shim::Matrix*, MESModel*, Shim::Ckt*, int*);
    int MEStemp(MESModel*, Shim::Ckt*);
    int MESload(MESModel*, Shim::Ckt*);
}

namespace neospice::mes {
    int MESgetic(MESModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::mes;

// ---------------------------------------------------------------------------
// MESModelCard destructor
// ---------------------------------------------------------------------------
MESModelCard::~MESModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<MESDevice>
MESDevice::make(std::string name,
        int32_t n_drain, int32_t n_gate, int32_t n_source,
        const Geom& geom, MESModelCard& shared_card) {
    std::unique_ptr<MESDevice> dev(new MESDevice(std::move(name)));
    dev->model_ = &shared_card.ucb;
    dev->ext_nodes_ = {n_drain, n_gate, n_source};

    auto& inst = dev->inst_;
    inst.MESname = dev->name().c_str();
    inst.MESmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.MESdrainNode = neo_to_ucb(n_drain);
    inst.MESgateNode = neo_to_ucb(n_gate);
    inst.MESsourceNode = neo_to_ucb(n_source);

    // Geometry.
    inst.MESarea = geom.area;
    inst.MESareaGiven = (geom.area != 1.0) ? 1 : 0;
    inst.MESm = geom.m;
    inst.MESmGiven = (geom.m != 1.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.MESnextInstance = shared_card.ucb.MESinstances;
    shared_card.ucb.MESinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_drain, n_gate, n_source}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void MESDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(MES);
            int states = 0;
            int rc = MESsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(MES);
            return rc;
        },
        "MESsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void MESDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void MESDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(MESdrainDrainPrimePtr);
    RESOLVE(MESgateDrainPrimePtr);
    RESOLVE(MESgateSourcePrimePtr);
    RESOLVE(MESsourceSourcePrimePtr);
    RESOLVE(MESdrainPrimeDrainPtr);
    RESOLVE(MESdrainPrimeGatePtr);
    RESOLVE(MESdrainPrimeSourcePrimePtr);
    RESOLVE(MESsourcePrimeGatePtr);
    RESOLVE(MESsourcePrimeSourcePtr);
    RESOLVE(MESsourcePrimeDrainPrimePtr);
    RESOLVE(MESdrainDrainPtr);
    RESOLVE(MESgateGatePtr);
    RESOLVE(MESsourceSourcePtr);
    RESOLVE(MESdrainPrimeDrainPrimePtr);
    RESOLVE(MESsourcePrimeSourcePrimePtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void MESDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.MESstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void MESDevice::evaluate(const std::vector<double>& voltages,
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
            ckt.CKTdelta = ic->delta;
            for (int i = 0; i < 8; ++i) ckt.CKTag[i]       = ic->ag[i];
            for (int i = 0; i < 8; ++i) ckt.CKTdeltaOld[i] = ic->delta_old[i];
            ckt.CKTintegrateMethod = ic->integrate_method;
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

    // First-call MEStemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = MEStemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("MEStemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    MESInstance* saved_head      = model_->MESinstances;
    MESInstance* saved_next_inst = inst_.MESnextInstance;
    MESModel*    saved_next_mod  = model_->MESnextModel;
    model_->MESinstances  = &inst_;
    inst_.MESnextInstance = nullptr;
    model_->MESnextModel  = nullptr;
    int rc = MESload(model_, &ckt);
    model_->MESinstances  = saved_head;
    inst_.MESnextInstance = saved_next_inst;
    model_->MESnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("MESload failed with rc=" + std::to_string(rc));
    }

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
// ac_stamp — 8 G entries + 3 C entries extracted from ngspice AC load
// ---------------------------------------------------------------------------
void MESDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                           NumericMatrix& G,
                           NumericMatrix& C) {
    auto& here = inst_;
    auto* model = model_;
    const double m = here.MESm;
    if (!state0_) return;

    const int sb = here.MESstate;
    const double gdpr = model->MESdrainConduct * here.MESarea;
    const double gspr = model->MESsourceConduct * here.MESarea;
    const double gm   = state0_[sb + 5];
    const double gds  = state0_[sb + 6];
    const double ggs  = state0_[sb + 7];
    const double ggd  = state0_[sb + 8];
    const double xgs  = state0_[sb + 9];
    const double xgd  = state0_[sb + 11];

    // G matrix (conductance)
    G.add(here.MESdrainDrainPtr,             m * gdpr);
    G.add(here.MESgateGatePtr,               m * (ggd + ggs));
    G.add(here.MESsourceSourcePtr,           m * gspr);
    G.add(here.MESdrainPrimeDrainPrimePtr,   m * (gdpr + gds + ggd));
    G.add(here.MESsourcePrimeSourcePrimePtr, m * (gspr + gds + gm + ggs));
    G.add(here.MESdrainDrainPrimePtr,        m * (-gdpr));
    G.add(here.MESgateDrainPrimePtr,         m * (-ggd));
    G.add(here.MESgateSourcePrimePtr,        m * (-ggs));
    G.add(here.MESsourceSourcePrimePtr,      m * (-gspr));
    G.add(here.MESdrainPrimeDrainPtr,        m * (-gdpr));
    G.add(here.MESdrainPrimeGatePtr,         m * (-ggd + gm));
    G.add(here.MESdrainPrimeSourcePrimePtr,  m * (-gds - gm));
    G.add(here.MESsourcePrimeGatePtr,        m * (-ggs - gm));
    G.add(here.MESsourcePrimeSourcePtr,      m * (-gspr));
    G.add(here.MESsourcePrimeDrainPrimePtr,  m * (-gds));

    // C matrix (capacitance — ngspice stamps cap*omega; neospice multiplies by omega later)
    C.add(here.MESgateGatePtr,               m * (xgd + xgs));
    C.add(here.MESdrainPrimeDrainPrimePtr,   m * xgd);
    C.add(here.MESsourcePrimeSourcePrimePtr, m * xgs);
    C.add(here.MESgateDrainPrimePtr,         m * (-xgd));
    C.add(here.MESgateSourcePrimePtr,        m * (-xgs));
    C.add(here.MESdrainPrimeGatePtr,         m * (-xgd));
    C.add(here.MESsourcePrimeGatePtr,        m * (-xgs));
}

// ---------------------------------------------------------------------------
// compute_trunc
// ---------------------------------------------------------------------------
double MESDevice::compute_trunc(const IntegratorCtx& ctx,
                             const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 9, states, ctx, opts, dt_min);   // qgs
    ckt_terr(state_base_ + 11, states, ctx, opts, dt_min);  // qgd
    return dt_min;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void MESDevice::set_ic(double vds, bool vds_given,
                       double vgs, bool vgs_given) {
    if (vds_given) { inst_.MESicVDS = vds; inst_.MESicVDSGiven = 1; }
    if (vgs_given) { inst_.MESicVGS = vgs; inst_.MESicVGSGiven = 1; }
}

// ---------------------------------------------------------------------------
// set_instance_param -- ngspice 47 MESparam through MESpTable
//
// ngspice 47 INPdevParse looks the keyword up in MESpTable and calls MESparam
// without checking IF_SET, so OFF (an OPU entry) is applied as well.
// ---------------------------------------------------------------------------
bool MESDevice::set_instance_param(std::string_view key, double value) {
    for (int i = 0; i < MESpTSize; ++i) {
        if (key != MESpTable[i].keyword) continue;
        Shim::IfValue v{};
        const int dtype = MESpTable[i].dataType & 0x1F;
        if (dtype & 0x01) v.rValue = value;                     // IF_REAL
        else if (dtype & (0x02 | 0x08)) v.iValue = static_cast<int>(value);  // IF_INTEGER/IF_FLAG
        else return false;
        return MESparam(MESpTable[i].id, &v, &inst_, nullptr) == 0;
    }
    return false;
}

// ---------------------------------------------------------------------------
// device_converged
// ---------------------------------------------------------------------------
bool MESDevice::device_converged() const {
    return last_noncon_ == 0;
}

// ---------------------------------------------------------------------------
// query_param
// ---------------------------------------------------------------------------
std::optional<double> MESDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.MESm;

    if (state0_ && state_base_ >= 0) {
        int sb = inst_.MESstate;
        if (key == "vgs") return state0_[sb + 0];
        if (key == "vgd") return state0_[sb + 1];
        if (key == "cg")  return m * state0_[sb + 2];
        if (key == "cd")  return m * state0_[sb + 3];
        if (key == "cgd") return m * state0_[sb + 4];
        if (key == "gm")  return m * state0_[sb + 5];
        if (key == "gds") return m * state0_[sb + 6];
        if (key == "ggs") return m * state0_[sb + 7];
        if (key == "ggd") return m * state0_[sb + 8];
        if (key == "qgs") return m * state0_[sb + 9];
        if (key == "cqgs") return m * state0_[sb + 10];
        if (key == "qgd") return m * state0_[sb + 11];
        if (key == "cqgd") return m * state0_[sb + 12];
    }

    // ngspice 47 accepts independent AREA and M inputs, but its public
    // AREA and redundant M queries both report effective area (AREA*M).
    if (key == "area" || key == "m") return inst_.MESarea * m;
    if (key == "icvds") return inst_.MESicVDS;
    if (key == "icvgs") return inst_.MESicVGS;

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 mesnoise.c (N_CALC, N_DENS)
//
//   rd, rs: THERMNOISE of drainConduct/sourceConduct * area * m
//   id:     THERMNOISE drainPrime <-> sourcePrime, 2/3 * m * |gm|
//   1overf: m * KF * exp(AF * log(MAX(|cd|, N_MINLOG))) / f
//
// NevalSrc uses the circuit temperature. No source is skipped on KF, cd or
// the conductances, as in 47.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> MESDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0) return {};

    constexpr double N_MINLOG = 1e-38;  // noisedef.h
    const double m = inst_.MESm;
    const double fourkT = 4.0 * BOLTZMANN * sim_temp();

    const int32_t drain_node        = inst_.MESdrainNode       - 1;
    const int32_t source_node       = inst_.MESsourceNode      - 1;
    const int32_t drain_prime_node  = inst_.MESdrainPrimeNode  - 1;
    const int32_t source_prime_node = inst_.MESsourcePrimeNode - 1;

    const int sb = inst_.MESstate;
    const double gm = state0_[sb + 5];  // MESgm
    const double cd = state0_[sb + 3];  // MEScd

    std::vector<NoiseSource> ns;
    ns.reserve(4);
    ns.push_back({drain_prime_node, drain_node,
                  fourkT * model_->MESdrainConduct * inst_.MESarea * m});
    ns.push_back({source_prime_node, source_node,
                  fourkT * model_->MESsourceConduct * inst_.MESarea * m});
    ns.push_back({drain_prime_node, source_prime_node,
                  fourkT * (2.0 / 3.0 * m * std::fabs(gm))});
    ns.push_back({drain_prime_node, source_prime_node,
                  m * model_->MESfNcoef *
                      std::exp(model_->MESfNexp *
                               std::log(std::max(std::fabs(cd), N_MINLOG))) /
                      freq});
    return ns;
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (MESgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void MESDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(MES);
    MESgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(MES);
}

} // namespace neospice
