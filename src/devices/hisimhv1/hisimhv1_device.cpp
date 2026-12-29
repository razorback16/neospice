#include "devices/hisimhv1/hisimhv1_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"
#include "devices/ckt_terr.hpp"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>

// Forward declarations for translated UCB functions.
namespace neospice::hisimhv1 {
    int HSMHVsetup(Shim::Matrix*, HSMHV1Model*, Shim::Ckt*, int*);
    int HSMHVtemp(HSMHV1Model*, Shim::Ckt*);
    int HSMHVload(HSMHV1Model*, Shim::Ckt*);
    int HSMHVconvTest(HSMHV1Model*, Shim::Ckt*);
}

namespace neospice::hisimhv1 {
    int HSMHVgetic(HSMHV1Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::hisimhv1;

// ---------------------------------------------------------------------------
// HSMHV1ModelCard destructor
// ---------------------------------------------------------------------------
HSMHV1ModelCard::~HSMHV1ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<HSMHV1Device>
HSMHV1Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b, int32_t n_sub, int32_t n_temp,
        const Geom& geom, HSMHV1ModelCard& shared_card) {
    std::unique_ptr<HSMHV1Device> dev(new HSMHV1Device(std::move(name)));
    dev->model_ = &shared_card.ucb;
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    if (n_sub >= GROUND_INTERNAL) dev->ext_nodes_.push_back(n_sub);
    if (n_temp >= GROUND_INTERNAL) dev->ext_nodes_.push_back(n_temp);

    auto& inst = dev->inst_;
    inst.HSMHVname = dev->name().c_str();
    inst.HSMHVmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.HSMHVdNode = neo_to_ucb(n_d);
    inst.HSMHVgNode = neo_to_ucb(n_g);
    inst.HSMHVsNode = neo_to_ucb(n_s);
    inst.HSMHVbNode = neo_to_ucb(n_b);
    // Substrate node: GROUND_INTERNAL-1 sentinel means "no substrate node"
    // (UCB -1 = unconnected).  Any real node uses the normal conversion.
    if (n_sub < GROUND_INTERNAL) {
        inst.HSMHVsubNode    = -1;  // UCB: unconnected
        inst.HSMHVsubNodeExt = -1;
    } else {
        inst.HSMHVsubNode    = neo_to_ucb(n_sub);
        inst.HSMHVsubNodeExt = neo_to_ucb(n_sub);
    }
    // Temperature node (the 6th terminal): the same sentinel means none.
    inst.HSMHVtempNodeExt = (n_temp < GROUND_INTERNAL) ? -1 : neo_to_ucb(n_temp);

    // Geometry.
    inst.HSMHV_w = geom.W;
    inst.HSMHV_w_Given = geom.wGiven ? 1 : 0;
    inst.HSMHV_l = geom.L;
    inst.HSMHV_l_Given = geom.lGiven ? 1 : 0;
    inst.HSMHV_m = geom.M;
    inst.HSMHV_m_Given = 1;
    inst.HSMHV_ad = geom.AD;
    inst.HSMHV_ad_Given = (geom.AD != 0.0) ? 1 : 0;
    inst.HSMHV_as = geom.AS;
    inst.HSMHV_as_Given = (geom.AS != 0.0) ? 1 : 0;
    inst.HSMHV_pd = geom.PD;
    inst.HSMHV_pd_Given = (geom.PD != 0.0) ? 1 : 0;
    inst.HSMHV_ps = geom.PS;
    inst.HSMHV_ps_Given = (geom.PS != 0.0) ? 1 : 0;
    inst.HSMHV_nrd = geom.NRD;
    inst.HSMHV_nrd_Given = (geom.NRD != 0.0) ? 1 : 0;
    inst.HSMHV_nrs = geom.NRS;
    inst.HSMHV_nrs_Given = (geom.NRS != 0.0) ? 1 : 0;
    inst.HSMHV_nf = geom.NF;
    inst.HSMHV_nf_Given = 1;

    // Thread onto the shared model's instance list.
    inst.HSMHVnextInstance = shared_card.ucb.HSMHVinstances;
    shared_card.ucb.HSMHVinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    for (int32_t n : {n_sub, n_temp}) if (n >= GROUND_INTERNAL && n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void HSMHV1Device::set_ic(double vds, bool vds_given,
                          double vgs, bool vgs_given,
                          double vbs, bool vbs_given) {
    if (vds_given) { inst_.HSMHV_icVDS = vds; inst_.HSMHV_icVDS_Given = 1; }
    if (vgs_given) { inst_.HSMHV_icVGS = vgs; inst_.HSMHV_icVGS_Given = 1; }
    if (vbs_given) { inst_.HSMHV_icVBS = vbs; inst_.HSMHV_icVBS_Given = 1; }
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void HSMHV1Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(HSMHV);
            int states = 0;
            int rc = HSMHVsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(HSMHV);
            return rc;
        },
        "HSMHVsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void HSMHV1Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void HSMHV1Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(HSMHVGgPtr);
    RESOLVE(HSMHVGgpPtr);
    RESOLVE(HSMHVGPgPtr);
    RESOLVE(HSMHVGPgpPtr);
    RESOLVE(HSMHVGPdpPtr);
    RESOLVE(HSMHVGPspPtr);
    RESOLVE(HSMHVGPbpPtr);
    RESOLVE(HSMHVDPdPtr);
    RESOLVE(HSMHVDPdpPtr);
    RESOLVE(HSMHVDPgpPtr);
    RESOLVE(HSMHVDPspPtr);
    RESOLVE(HSMHVDPbpPtr);
    RESOLVE(HSMHVDdPtr);
    RESOLVE(HSMHVDdpPtr);
    RESOLVE(HSMHVDspPtr);
    RESOLVE(HSMHVDdbPtr);
    RESOLVE(HSMHVSPsPtr);
    RESOLVE(HSMHVSPspPtr);
    RESOLVE(HSMHVSPgpPtr);
    RESOLVE(HSMHVSPdpPtr);
    RESOLVE(HSMHVSPbpPtr);
    RESOLVE(HSMHVSsPtr);
    RESOLVE(HSMHVSspPtr);
    RESOLVE(HSMHVSdpPtr);
    RESOLVE(HSMHVSsbPtr);
    RESOLVE(HSMHVBPgpPtr);
    RESOLVE(HSMHVBPbpPtr);
    RESOLVE(HSMHVBPdPtr);
    RESOLVE(HSMHVBPdpPtr);
    RESOLVE(HSMHVBPspPtr);
    RESOLVE(HSMHVBPsPtr);
    RESOLVE(HSMHVBPbPtr);
    RESOLVE(HSMHVBPdbPtr);
    RESOLVE(HSMHVBPsbPtr);
    RESOLVE(HSMHVDBdPtr);
    RESOLVE(HSMHVDBdbPtr);
    RESOLVE(HSMHVDBbpPtr);
    RESOLVE(HSMHVSBsPtr);
    RESOLVE(HSMHVSBbpPtr);
    RESOLVE(HSMHVSBsbPtr);
    RESOLVE(HSMHVBbpPtr);
    RESOLVE(HSMHVBbPtr);
    RESOLVE(HSMHVTemptempPtr);
    RESOLVE(HSMHVTempdPtr);
    RESOLVE(HSMHVTempdpPtr);
    RESOLVE(HSMHVTempsPtr);
    RESOLVE(HSMHVTempspPtr);
    RESOLVE(HSMHVTempgpPtr);
    RESOLVE(HSMHVTempbpPtr);
    RESOLVE(HSMHVGPtempPtr);
    RESOLVE(HSMHVDPtempPtr);
    RESOLVE(HSMHVSPtempPtr);
    RESOLVE(HSMHVBPtempPtr);
    RESOLVE(HSMHVDBtempPtr);
    RESOLVE(HSMHVSBtempPtr);
    RESOLVE(HSMHVDgpPtr);
    RESOLVE(HSMHVDsPtr);
    RESOLVE(HSMHVDbpPtr);
    RESOLVE(HSMHVDtempPtr);
    RESOLVE(HSMHVDPsPtr);
    RESOLVE(HSMHVGPdPtr);
    RESOLVE(HSMHVGPsPtr);
    RESOLVE(HSMHVSdPtr);
    RESOLVE(HSMHVSgpPtr);
    RESOLVE(HSMHVSbpPtr);
    RESOLVE(HSMHVStempPtr);
    RESOLVE(HSMHVSPdPtr);
    RESOLVE(HSMHVDPqiPtr);
    RESOLVE(HSMHVGPqiPtr);
    RESOLVE(HSMHVGPqbPtr);
    RESOLVE(HSMHVSPqiPtr);
    RESOLVE(HSMHVBPqbPtr);
    RESOLVE(HSMHVQIdpPtr);
    RESOLVE(HSMHVQIgpPtr);
    RESOLVE(HSMHVQIspPtr);
    RESOLVE(HSMHVQIbpPtr);
    RESOLVE(HSMHVQIqiPtr);
    RESOLVE(HSMHVQBdpPtr);
    RESOLVE(HSMHVQBgpPtr);
    RESOLVE(HSMHVQBspPtr);
    RESOLVE(HSMHVQBbpPtr);
    RESOLVE(HSMHVQBqbPtr);
    RESOLVE(HSMHVQItempPtr);
    RESOLVE(HSMHVQBtempPtr);
    RESOLVE(HSMHVDsubPtr);
    RESOLVE(HSMHVDPsubPtr);
    RESOLVE(HSMHVSsubPtr);
    RESOLVE(HSMHVSPsubPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void HSMHV1Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.HSMHVstates = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void HSMHV1Device::evaluate(const std::vector<double>& voltages,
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

    // First-call HSMHVtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = HSMHVtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("HSMHVtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    HSMHV1Instance* saved_head      = model_->HSMHVinstances;
    HSMHV1Instance* saved_next_inst = inst_.HSMHVnextInstance;
    HSMHV1Model*    saved_next_mod  = model_->HSMHVnextModel;
    model_->HSMHVinstances  = &inst_;
    inst_.HSMHVnextInstance = nullptr;
    model_->HSMHVnextModel  = nullptr;
    int rc = HSMHVload(model_, &ckt);
    // ngspice 47 hsmhvcvtest.c (HSMHVconvTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = HSMHVconvTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->HSMHVinstances  = saved_head;
    inst_.HSMHVnextInstance = saved_next_inst;
    model_->HSMHVnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("HSMHVload/HSMHVconvTest failed with rc=" + std::to_string(rc));
    }

    // Capture the UCB convergence flag for device_converged().
    last_noncon_ = load_noncon;

    // Private ghost arrays need folding. Shared arrays are folded once
    // by the Newton driver after all UCB-style devices have stamped.
    if (!use_shared_arrays) {
        for (int32_t k = 1; k <= max_neo_node_ + 1 && k < n_ghost; ++k) {
            if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
        }
    }
}

// ---------------------------------------------------------------------------
// ac_stamp — stamp G/C matrices using pre-computed ydc/ydyn arrays from DC load
// ---------------------------------------------------------------------------
void HSMHV1Device::ac_stamp(const std::vector<double>& /*voltages*/,
                             NumericMatrix& G,
                             NumericMatrix& C) {
    auto& here = inst_;
    auto* model = model_;
    int flg_subNode = here.HSMHVsubNode;
    int flg_nqs = model->HSMHV_conqs;

    // Local node index defines matching the load function.
#define dNode        0
#define dNodePrime   1
#define gNode        2
#define gNodePrime   3
#define sNode        4
#define sNodePrime   5
#define bNodePrime   6
#define bNode        7
#define dbNode       8
#define sbNode       9
#define subNode     10
#define tempNode    11
#define qiNode      12
#define qbNode      13

    // Drain
    G.add(here.HSMHVDdPtr, here.HSMHV_ydc_d[dNode]);
    C.add(here.HSMHVDdPtr, here.HSMHV_ydyn_d[dNode]);
    G.add(here.HSMHVDdpPtr, here.HSMHV_ydc_d[dNodePrime]);
    C.add(here.HSMHVDdpPtr, here.HSMHV_ydyn_d[dNodePrime]);
    G.add(here.HSMHVDgpPtr, here.HSMHV_ydc_d[gNodePrime]);
    C.add(here.HSMHVDgpPtr, here.HSMHV_ydyn_d[gNodePrime]);
    G.add(here.HSMHVDsPtr, here.HSMHV_ydc_d[sNode]);
    C.add(here.HSMHVDsPtr, here.HSMHV_ydyn_d[sNode]);
    G.add(here.HSMHVDbpPtr, here.HSMHV_ydc_d[bNodePrime]);
    C.add(here.HSMHVDbpPtr, here.HSMHV_ydyn_d[bNodePrime]);
    G.add(here.HSMHVDdbPtr, here.HSMHV_ydc_d[dbNode]);
    C.add(here.HSMHVDdbPtr, here.HSMHV_ydyn_d[dbNode]);
    if (flg_subNode > 0) G.add(here.HSMHVDsubPtr, here.HSMHV_ydc_d[subNode]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVDtempPtr, model->HSMHV_type * here.HSMHV_ydc_d[tempNode]);
        C.add(here.HSMHVDtempPtr, model->HSMHV_type * here.HSMHV_ydyn_d[tempNode]);
    }

    // Drain prime
    G.add(here.HSMHVDPdPtr, here.HSMHV_ydc_dP[dNode]);
    C.add(here.HSMHVDPdPtr, here.HSMHV_ydyn_dP[dNode]);
    G.add(here.HSMHVDPdpPtr, here.HSMHV_ydc_dP[dNodePrime]);
    C.add(here.HSMHVDPdpPtr, here.HSMHV_ydyn_dP[dNodePrime]);
    G.add(here.HSMHVDPgpPtr, here.HSMHV_ydc_dP[gNodePrime]);
    C.add(here.HSMHVDPgpPtr, here.HSMHV_ydyn_dP[gNodePrime]);
    G.add(here.HSMHVDPsPtr, here.HSMHV_ydc_dP[sNode]);
    C.add(here.HSMHVDPsPtr, here.HSMHV_ydyn_dP[sNode]);
    G.add(here.HSMHVDPspPtr, here.HSMHV_ydc_dP[sNodePrime]);
    C.add(here.HSMHVDPspPtr, here.HSMHV_ydyn_dP[sNodePrime]);
    G.add(here.HSMHVDPbpPtr, here.HSMHV_ydc_dP[bNodePrime]);
    C.add(here.HSMHVDPbpPtr, here.HSMHV_ydyn_dP[bNodePrime]);
    if (flg_subNode > 0) G.add(here.HSMHVDPsubPtr, here.HSMHV_ydc_dP[subNode]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVDPtempPtr, model->HSMHV_type * here.HSMHV_ydc_dP[tempNode]);
        C.add(here.HSMHVDPtempPtr, model->HSMHV_type * here.HSMHV_ydyn_dP[tempNode]);
    }
    if (flg_nqs) {
        G.add(here.HSMHVDPqiPtr, model->HSMHV_type * here.HSMHV_ydc_dP[qiNode]);
        C.add(here.HSMHVDPqiPtr, model->HSMHV_type * here.HSMHV_ydyn_dP[qiNode]);
    }

    // Gate
    G.add(here.HSMHVGgPtr, here.HSMHV_ydc_g[gNode]);
    C.add(here.HSMHVGgPtr, here.HSMHV_ydyn_g[gNode]);
    G.add(here.HSMHVGgpPtr, here.HSMHV_ydc_g[gNodePrime]);
    C.add(here.HSMHVGgpPtr, here.HSMHV_ydyn_g[gNodePrime]);

    // Gate prime
    G.add(here.HSMHVGPdPtr, here.HSMHV_ydc_gP[dNode]);
    C.add(here.HSMHVGPdPtr, here.HSMHV_ydyn_gP[dNode]);
    G.add(here.HSMHVGPdpPtr, here.HSMHV_ydc_gP[dNodePrime]);
    C.add(here.HSMHVGPdpPtr, here.HSMHV_ydyn_gP[dNodePrime]);
    G.add(here.HSMHVGPgPtr, here.HSMHV_ydc_gP[gNode]);
    C.add(here.HSMHVGPgPtr, here.HSMHV_ydyn_gP[gNode]);
    G.add(here.HSMHVGPgpPtr, here.HSMHV_ydc_gP[gNodePrime]);
    C.add(here.HSMHVGPgpPtr, here.HSMHV_ydyn_gP[gNodePrime]);
    G.add(here.HSMHVGPsPtr, here.HSMHV_ydc_gP[sNode]);
    C.add(here.HSMHVGPsPtr, here.HSMHV_ydyn_gP[sNode]);
    G.add(here.HSMHVGPspPtr, here.HSMHV_ydc_gP[sNodePrime]);
    C.add(here.HSMHVGPspPtr, here.HSMHV_ydyn_gP[sNodePrime]);
    G.add(here.HSMHVGPbpPtr, here.HSMHV_ydc_gP[bNodePrime]);
    C.add(here.HSMHVGPbpPtr, here.HSMHV_ydyn_gP[bNodePrime]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVGPtempPtr, model->HSMHV_type * here.HSMHV_ydc_gP[tempNode]);
        C.add(here.HSMHVGPtempPtr, model->HSMHV_type * here.HSMHV_ydyn_gP[tempNode]);
    }
    if (flg_nqs) {
        G.add(here.HSMHVGPqiPtr, model->HSMHV_type * here.HSMHV_ydc_gP[qiNode]);
        C.add(here.HSMHVGPqiPtr, model->HSMHV_type * here.HSMHV_ydyn_gP[qiNode]);
        G.add(here.HSMHVGPqbPtr, model->HSMHV_type * here.HSMHV_ydc_gP[qbNode]);
        C.add(here.HSMHVGPqbPtr, model->HSMHV_type * here.HSMHV_ydyn_gP[qbNode]);
    }

    // Source
    G.add(here.HSMHVSdPtr, here.HSMHV_ydc_s[dNode]);
    C.add(here.HSMHVSdPtr, here.HSMHV_ydyn_s[dNode]);
    G.add(here.HSMHVSgpPtr, here.HSMHV_ydc_s[gNodePrime]);
    C.add(here.HSMHVSgpPtr, here.HSMHV_ydyn_s[gNodePrime]);
    G.add(here.HSMHVSsPtr, here.HSMHV_ydc_s[sNode]);
    C.add(here.HSMHVSsPtr, here.HSMHV_ydyn_s[sNode]);
    G.add(here.HSMHVSspPtr, here.HSMHV_ydc_s[sNodePrime]);
    C.add(here.HSMHVSspPtr, here.HSMHV_ydyn_s[sNodePrime]);
    G.add(here.HSMHVSbpPtr, here.HSMHV_ydc_s[bNodePrime]);
    C.add(here.HSMHVSbpPtr, here.HSMHV_ydyn_s[bNodePrime]);
    G.add(here.HSMHVSsbPtr, here.HSMHV_ydc_s[sbNode]);
    C.add(here.HSMHVSsbPtr, here.HSMHV_ydyn_s[sbNode]);
    if (flg_subNode > 0) G.add(here.HSMHVSsubPtr, here.HSMHV_ydc_s[subNode]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVStempPtr, model->HSMHV_type * here.HSMHV_ydc_s[tempNode]);
        C.add(here.HSMHVStempPtr, model->HSMHV_type * here.HSMHV_ydyn_s[tempNode]);
    }

    // Source prime
    G.add(here.HSMHVSPdPtr, here.HSMHV_ydc_sP[dNode]);
    C.add(here.HSMHVSPdPtr, here.HSMHV_ydyn_sP[dNode]);
    G.add(here.HSMHVSPdpPtr, here.HSMHV_ydc_sP[dNodePrime]);
    C.add(here.HSMHVSPdpPtr, here.HSMHV_ydyn_sP[dNodePrime]);
    G.add(here.HSMHVSPgpPtr, here.HSMHV_ydc_sP[gNodePrime]);
    C.add(here.HSMHVSPgpPtr, here.HSMHV_ydyn_sP[gNodePrime]);
    G.add(here.HSMHVSPsPtr, here.HSMHV_ydc_sP[sNode]);
    C.add(here.HSMHVSPsPtr, here.HSMHV_ydyn_sP[sNode]);
    G.add(here.HSMHVSPspPtr, here.HSMHV_ydc_sP[sNodePrime]);
    C.add(here.HSMHVSPspPtr, here.HSMHV_ydyn_sP[sNodePrime]);
    G.add(here.HSMHVSPbpPtr, here.HSMHV_ydc_sP[bNodePrime]);
    C.add(here.HSMHVSPbpPtr, here.HSMHV_ydyn_sP[bNodePrime]);
    if (flg_subNode > 0) G.add(here.HSMHVSPsubPtr, here.HSMHV_ydc_sP[subNode]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVSPtempPtr, model->HSMHV_type * here.HSMHV_ydc_sP[tempNode]);
        C.add(here.HSMHVSPtempPtr, model->HSMHV_type * here.HSMHV_ydyn_sP[tempNode]);
    }
    if (flg_nqs) {
        G.add(here.HSMHVSPqiPtr, model->HSMHV_type * here.HSMHV_ydc_sP[qiNode]);
        C.add(here.HSMHVSPqiPtr, model->HSMHV_type * here.HSMHV_ydyn_sP[qiNode]);
    }

    // Bulk prime
    G.add(here.HSMHVBPdPtr, here.HSMHV_ydc_bP[dNode]);
    C.add(here.HSMHVBPdPtr, here.HSMHV_ydyn_bP[dNode]);
    G.add(here.HSMHVBPsPtr, here.HSMHV_ydc_bP[sNode]);
    C.add(here.HSMHVBPsPtr, here.HSMHV_ydyn_bP[sNode]);
    G.add(here.HSMHVBPdpPtr, here.HSMHV_ydc_bP[dNodePrime]);
    C.add(here.HSMHVBPdpPtr, here.HSMHV_ydyn_bP[dNodePrime]);
    G.add(here.HSMHVBPgpPtr, here.HSMHV_ydc_bP[gNodePrime]);
    C.add(here.HSMHVBPgpPtr, here.HSMHV_ydyn_bP[gNodePrime]);
    G.add(here.HSMHVBPspPtr, here.HSMHV_ydc_bP[sNodePrime]);
    C.add(here.HSMHVBPspPtr, here.HSMHV_ydyn_bP[sNodePrime]);
    G.add(here.HSMHVBPbpPtr, here.HSMHV_ydc_bP[bNodePrime]);
    C.add(here.HSMHVBPbpPtr, here.HSMHV_ydyn_bP[bNodePrime]);
    G.add(here.HSMHVBPbPtr, here.HSMHV_ydc_bP[bNode]);
    C.add(here.HSMHVBPbPtr, here.HSMHV_ydyn_bP[bNode]);
    G.add(here.HSMHVBPdbPtr, here.HSMHV_ydc_bP[dbNode]);
    C.add(here.HSMHVBPdbPtr, here.HSMHV_ydyn_bP[dbNode]);
    G.add(here.HSMHVBPsbPtr, here.HSMHV_ydc_bP[sbNode]);
    C.add(here.HSMHVBPsbPtr, here.HSMHV_ydyn_bP[sbNode]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVBPtempPtr, model->HSMHV_type * here.HSMHV_ydc_bP[tempNode]);
        C.add(here.HSMHVBPtempPtr, model->HSMHV_type * here.HSMHV_ydyn_bP[tempNode]);
    }
    if (flg_nqs) {
        G.add(here.HSMHVBPqbPtr, model->HSMHV_type * here.HSMHV_ydc_bP[qbNode]);
        C.add(here.HSMHVBPqbPtr, model->HSMHV_type * here.HSMHV_ydyn_bP[qbNode]);
    }

    // Bulk
    G.add(here.HSMHVBbpPtr, here.HSMHV_ydc_b[bNodePrime]);
    C.add(here.HSMHVBbpPtr, here.HSMHV_ydyn_b[bNodePrime]);
    G.add(here.HSMHVBbPtr, here.HSMHV_ydc_b[bNode]);
    C.add(here.HSMHVBbPtr, here.HSMHV_ydyn_b[bNode]);

    // Drain bulk
    G.add(here.HSMHVDBdPtr, here.HSMHV_ydc_db[dNode]);
    C.add(here.HSMHVDBdPtr, here.HSMHV_ydyn_db[dNode]);
    G.add(here.HSMHVDBbpPtr, here.HSMHV_ydc_db[bNodePrime]);
    C.add(here.HSMHVDBbpPtr, here.HSMHV_ydyn_db[bNodePrime]);
    G.add(here.HSMHVDBdbPtr, here.HSMHV_ydc_db[dbNode]);
    C.add(here.HSMHVDBdbPtr, here.HSMHV_ydyn_db[dbNode]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVDBtempPtr, model->HSMHV_type * here.HSMHV_ydc_db[tempNode]);
        C.add(here.HSMHVDBtempPtr, model->HSMHV_type * here.HSMHV_ydyn_db[tempNode]);
    }

    // Source bulk
    G.add(here.HSMHVSBsPtr, here.HSMHV_ydc_sb[sNode]);
    C.add(here.HSMHVSBsPtr, here.HSMHV_ydyn_sb[sNode]);
    G.add(here.HSMHVSBbpPtr, here.HSMHV_ydc_sb[bNodePrime]);
    C.add(here.HSMHVSBbpPtr, here.HSMHV_ydyn_sb[bNodePrime]);
    G.add(here.HSMHVSBsbPtr, here.HSMHV_ydc_sb[sbNode]);
    C.add(here.HSMHVSBsbPtr, here.HSMHV_ydyn_sb[sbNode]);
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVSBtempPtr, model->HSMHV_type * here.HSMHV_ydc_sb[tempNode]);
        C.add(here.HSMHVSBtempPtr, model->HSMHV_type * here.HSMHV_ydyn_sb[tempNode]);
    }

    // Temperature node
    if (here.HSMHVtempNode > 0) {
        G.add(here.HSMHVTempdPtr, model->HSMHV_type * here.HSMHV_ydc_t[dNode]);
        C.add(here.HSMHVTempdPtr, model->HSMHV_type * here.HSMHV_ydyn_t[dNode]);
        G.add(here.HSMHVTempdpPtr, model->HSMHV_type * here.HSMHV_ydc_t[dNodePrime]);
        C.add(here.HSMHVTempdpPtr, model->HSMHV_type * here.HSMHV_ydyn_t[dNodePrime]);
        G.add(here.HSMHVTempgpPtr, model->HSMHV_type * here.HSMHV_ydc_t[gNodePrime]);
        C.add(here.HSMHVTempgpPtr, model->HSMHV_type * here.HSMHV_ydyn_t[gNodePrime]);
        G.add(here.HSMHVTempsPtr, model->HSMHV_type * here.HSMHV_ydc_t[sNode]);
        C.add(here.HSMHVTempsPtr, model->HSMHV_type * here.HSMHV_ydyn_t[sNode]);
        G.add(here.HSMHVTempspPtr, model->HSMHV_type * here.HSMHV_ydc_t[sNodePrime]);
        C.add(here.HSMHVTempspPtr, model->HSMHV_type * here.HSMHV_ydyn_t[sNodePrime]);
        G.add(here.HSMHVTempbpPtr, model->HSMHV_type * here.HSMHV_ydc_t[bNodePrime]);
        C.add(here.HSMHVTempbpPtr, model->HSMHV_type * here.HSMHV_ydyn_t[bNodePrime]);
        G.add(here.HSMHVTemptempPtr, here.HSMHV_ydc_t[tempNode]);
        C.add(here.HSMHVTemptempPtr, here.HSMHV_ydyn_t[tempNode]);
    }

    // NQS nodes
    if (flg_nqs) {
        G.add(here.HSMHVQIdpPtr, model->HSMHV_type * here.HSMHV_ydc_qi[dNodePrime]);
        C.add(here.HSMHVQIdpPtr, model->HSMHV_type * here.HSMHV_ydyn_qi[dNodePrime]);
        G.add(here.HSMHVQIgpPtr, model->HSMHV_type * here.HSMHV_ydc_qi[gNodePrime]);
        C.add(here.HSMHVQIgpPtr, model->HSMHV_type * here.HSMHV_ydyn_qi[gNodePrime]);
        G.add(here.HSMHVQIspPtr, model->HSMHV_type * here.HSMHV_ydc_qi[sNodePrime]);
        C.add(here.HSMHVQIspPtr, model->HSMHV_type * here.HSMHV_ydyn_qi[sNodePrime]);
        G.add(here.HSMHVQIbpPtr, model->HSMHV_type * here.HSMHV_ydc_qi[bNodePrime]);
        C.add(here.HSMHVQIbpPtr, model->HSMHV_type * here.HSMHV_ydyn_qi[bNodePrime]);
        G.add(here.HSMHVQIqiPtr, here.HSMHV_ydc_qi[qiNode]);
        C.add(here.HSMHVQIqiPtr, here.HSMHV_ydyn_qi[qiNode]);
        if (here.HSMHVtempNode > 0) {
            G.add(here.HSMHVQItempPtr, here.HSMHV_ydc_qi[tempNode]);
            C.add(here.HSMHVQItempPtr, here.HSMHV_ydyn_qi[tempNode]);
        }
        G.add(here.HSMHVQBdpPtr, model->HSMHV_type * here.HSMHV_ydc_qb[dNodePrime]);
        C.add(here.HSMHVQBdpPtr, model->HSMHV_type * here.HSMHV_ydyn_qb[dNodePrime]);
        G.add(here.HSMHVQBgpPtr, model->HSMHV_type * here.HSMHV_ydc_qb[gNodePrime]);
        C.add(here.HSMHVQBgpPtr, model->HSMHV_type * here.HSMHV_ydyn_qb[gNodePrime]);
        G.add(here.HSMHVQBspPtr, model->HSMHV_type * here.HSMHV_ydc_qb[sNodePrime]);
        C.add(here.HSMHVQBspPtr, model->HSMHV_type * here.HSMHV_ydyn_qb[sNodePrime]);
        G.add(here.HSMHVQBbpPtr, model->HSMHV_type * here.HSMHV_ydc_qb[bNodePrime]);
        C.add(here.HSMHVQBbpPtr, model->HSMHV_type * here.HSMHV_ydyn_qb[bNodePrime]);
        G.add(here.HSMHVQBqbPtr, here.HSMHV_ydc_qb[qbNode]);
        C.add(here.HSMHVQBqbPtr, here.HSMHV_ydyn_qb[qbNode]);
        if (here.HSMHVtempNode > 0) {
            G.add(here.HSMHVQBtempPtr, here.HSMHV_ydc_qb[tempNode]);
            C.add(here.HSMHVQBtempPtr, here.HSMHV_ydyn_qb[tempNode]);
        }
    }

#undef dNode
#undef dNodePrime
#undef gNode
#undef gNodePrime
#undef sNode
#undef sNodePrime
#undef bNodePrime
#undef bNode
#undef dbNode
#undef sbNode
#undef subNode
#undef tempNode
#undef qiNode
#undef qbNode
}

// ---------------------------------------------------------------------------
// compute_trunc
// ---------------------------------------------------------------------------
double HSMHV1Device::compute_trunc(const IntegratorCtx& ctx,
                               const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0) return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_) return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    // Exactly the charges ngspice's HSMHVtrunc checks (hsmhvtrunc.c). The NQS
    // charge states exist only in NQS mode, so they must not be read here.
    ckt_terr(inst_.HSMHVqb, states, ctx, opts, dt_min);
    ckt_terr(inst_.HSMHVqg, states, ctx, opts, dt_min);
    ckt_terr(inst_.HSMHVqd, states, ctx, opts, dt_min);
    ckt_terr(inst_.HSMHVqbs, states, ctx, opts, dt_min);
    ckt_terr(inst_.HSMHVqbd, states, ctx, opts, dt_min);
    ckt_terr(inst_.HSMHVqfd, states, ctx, opts, dt_min);
    ckt_terr(inst_.HSMHVqfs, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// device_converged
// ---------------------------------------------------------------------------
bool HSMHV1Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 hsmhvask.c
// ---------------------------------------------------------------------------
std::optional<double> HSMHV1Device::query_param(const std::string& name) const {
    // ngspice 47 hisimhv1/hsmhvask.c (HSMHVask). The instance parameter table
    // gives the code of a name; the operating point comes from inst_ and
    // state0_.
    const std::string key = str_tolower(name);
    int which = -1;
    for (int i = 0; i < hisimhv1::HSMHVpTSize; ++i)
        if (key == str_tolower(hisimhv1::HSMHVpTable[i].keyword)) {
            which = hisimhv1::HSMHVpTable[i].id;
            break;
        }
    if (which < 0 || !state0_) return std::nullopt;
    HSMHV1Instance* here = &inst_;
    double rv = 0.0;
    int flg_nqs;
    double cggb_nqs, cgdb_nqs, cgsb_nqs, cdgb_nqs, cddb_nqs, cdsb_nqs, cbgb_nqs, cbdb_nqs, cbsb_nqs;
    double Qi_nqs, dQi_nqs_dVds, dQi_nqs_dVgs, dQi_nqs_dVbs,
           dQb_nqs_dVds, dQb_nqs_dVgs, dQb_nqs_dVbs;
    double Qdrat,  dQdrat_dVds,  dQdrat_dVgs,  dQdrat_dVbs,
           dQi_dVds,     dQi_dVgs,     dQi_dVbs,
           dQbulk_dVds,  dQbulk_dVgs,  dQbulk_dVbs;
    double dQd_nqs_dVds, dQd_nqs_dVgs, dQd_nqs_dVbs, dQd_nqs_dQi_nqs,
           dQg_nqs_dQi_nqs, dQg_nqs_dQb_nqs;


    here->HSMHV_csdo = - (here->HSMHV_cddo + here->HSMHV_cgdo + here->HSMHV_cbdo) ;
    here->HSMHV_csgo = - (here->HSMHV_cdgo + here->HSMHV_cggo + here->HSMHV_cbgo) ;
    here->HSMHV_csbo = - (here->HSMHV_cdbo + here->HSMHV_cgbo + here->HSMHV_cbbo) ;

    here->HSMHV_cdso = - (here->HSMHV_cddo + here->HSMHV_cdgo + here->HSMHV_cdbo) ;
    here->HSMHV_cgso = - (here->HSMHV_cgdo + here->HSMHV_cggo + here->HSMHV_cgbo) ;
    here->HSMHV_csso = - (here->HSMHV_csdo + here->HSMHV_csgo + here->HSMHV_csbo) ;

    /* NQS? */
    if (here->HSMHVQIqiPtr < 0) {
      flg_nqs = 0 ;
    } else {
      flg_nqs = 1 ;
    }
    /* printf("HSMHVask: flg_nqs = %d\n", flg_nqs) ; */

    if (flg_nqs) { /* collect data for NQS case (DC operating point only!) */
      Qi_nqs      = state0_[here->HSMHVqi_nqs] ;
      if ( here->HSMHV_mode > 0 ) { /* forward mode */
        Qdrat       = here->HSMHV_Xd         ;
        dQdrat_dVds = here->HSMHV_Xd_dVdsi   ;
        dQdrat_dVgs = here->HSMHV_Xd_dVgsi   ;
        dQdrat_dVbs = here->HSMHV_Xd_dVbsi   ;
        dQi_dVds    = here->HSMHV_Qi_dVdsi   ;
        dQi_dVgs    = here->HSMHV_Qi_dVgsi   ;
        dQi_dVbs    = here->HSMHV_Qi_dVbsi   ;
        dQbulk_dVds = here->HSMHV_Qbulk_dVdsi ;
        dQbulk_dVgs = here->HSMHV_Qbulk_dVgsi ;
        dQbulk_dVbs = here->HSMHV_Qbulk_dVbsi ;
      } else { /* reverse mode */
        Qdrat       =   1.0 - here->HSMHV_Xd         ;
        dQdrat_dVds = +(here->HSMHV_Xd_dVdsi + here->HSMHV_Xd_dVgsi + here->HSMHV_Xd_dVbsi) ;
        dQdrat_dVgs = - here->HSMHV_Xd_dVgsi   ;
        dQdrat_dVbs = - here->HSMHV_Xd_dVbsi   ;
        dQi_dVds    = -(here->HSMHV_Qi_dVdsi + here->HSMHV_Qi_dVgsi + here->HSMHV_Qi_dVbsi) ;
        dQi_dVgs    =   here->HSMHV_Qi_dVgsi   ;
        dQi_dVbs    =   here->HSMHV_Qi_dVbsi   ;
        dQbulk_dVds = -(here->HSMHV_Qbulk_dVdsi + here->HSMHV_Qbulk_dVgsi + here->HSMHV_Qbulk_dVbsi) ;
        dQbulk_dVgs =   here->HSMHV_Qbulk_dVgsi ;
        dQbulk_dVbs =   here->HSMHV_Qbulk_dVbsi ;
      }
      /* from Qg_nqs = - Qi_nqs - Qb_nqs: */
      dQg_nqs_dQi_nqs = - 1.0 ;
      dQg_nqs_dQb_nqs = - 1.0 ;
      /* from Qd_nqs = Qi_nqs * Qdrat: */
      dQd_nqs_dVds    = Qi_nqs * dQdrat_dVds ;
      dQd_nqs_dVgs    = Qi_nqs * dQdrat_dVgs ;
      dQd_nqs_dVbs    = Qi_nqs * dQdrat_dVbs ;
      dQd_nqs_dQi_nqs = Qdrat ;

      /* by implicit differentiation of the NQS equations (DC operating point only!): */
      dQi_nqs_dVds = dQi_dVds ;
      dQi_nqs_dVgs = dQi_dVgs ; 
      dQi_nqs_dVbs = dQi_dVbs ;
      dQb_nqs_dVds = dQbulk_dVds ; 
      dQb_nqs_dVgs = dQbulk_dVgs ; 
      dQb_nqs_dVbs = dQbulk_dVbs ;

      cggb_nqs =   dQg_nqs_dQi_nqs * dQi_nqs_dVgs + dQg_nqs_dQb_nqs * dQb_nqs_dVgs ;
      cgdb_nqs =   dQg_nqs_dQi_nqs * dQi_nqs_dVds + dQg_nqs_dQb_nqs * dQb_nqs_dVds ;
      cgsb_nqs = - dQg_nqs_dQi_nqs * (dQi_nqs_dVds + dQi_nqs_dVgs + dQi_nqs_dVbs)
                       - dQg_nqs_dQb_nqs * (dQb_nqs_dVds + dQb_nqs_dVgs + dQb_nqs_dVbs) ;
      cdgb_nqs =   dQd_nqs_dVgs + dQd_nqs_dQi_nqs * dQi_nqs_dVgs ; 
      cddb_nqs =   dQd_nqs_dVds + dQd_nqs_dQi_nqs * dQi_nqs_dVds ; 
      cdsb_nqs = -(dQd_nqs_dVds + dQd_nqs_dVgs + dQd_nqs_dVbs) - dQd_nqs_dQi_nqs * (dQi_nqs_dVds + dQi_nqs_dVgs + dQi_nqs_dVbs) ; 
      cbgb_nqs =   dQb_nqs_dVgs ;
      cbdb_nqs =   dQb_nqs_dVds ;
      cbsb_nqs = -(dQb_nqs_dVds + dQb_nqs_dVgs + dQb_nqs_dVbs) ;
    } else { /* QS case */
      cggb_nqs = cgdb_nqs = cgsb_nqs = cdgb_nqs = cddb_nqs = cdsb_nqs = cbgb_nqs = cbdb_nqs = cbsb_nqs = 0.0 ;
    }


    switch (which) {
    case HSMHV_COSELFHEAT:
      rv = here->HSMHV_coselfheat;
      return rv;
    case HSMHV_COSUBNODE:
      rv = here->HSMHV_cosubnode;
      return rv;
    case HSMHV_L:
      rv = here->HSMHV_l;
      return rv;
    case HSMHV_W:
      rv = here->HSMHV_w;
      return rv;
    case HSMHV_AS:
      rv = here->HSMHV_as;
      return rv;
    case HSMHV_AD:
      rv = here->HSMHV_ad;
      return rv;
    case HSMHV_PS:
      rv = here->HSMHV_ps;
      return rv;
    case HSMHV_PD:
      rv = here->HSMHV_pd;
      return rv;
    case HSMHV_NRS:
      rv = here->HSMHV_nrs;
      return rv;
    case HSMHV_NRD:
      rv = here->HSMHV_nrd;
      return rv;
    case HSMHV_DTEMP:
      rv = here->HSMHV_dtemp;
      return rv;
    case HSMHV_OFF:
      rv = here->HSMHV_off;
      return rv;
    case HSMHV_IC_VBS:
      rv = here->HSMHV_icVBS;
      return rv;
    case HSMHV_IC_VDS:
      rv = here->HSMHV_icVDS;
      return rv;
    case HSMHV_IC_VGS:
      rv = here->HSMHV_icVGS;
      return rv;
    case HSMHV_DNODE:
      rv = here->HSMHVdNode;
      return rv;
    case HSMHV_GNODE:
      rv = here->HSMHVgNode;
      return rv;
    case HSMHV_SNODE:
      rv = here->HSMHVsNode;
      return rv;
    case HSMHV_BNODE:
      rv = here->HSMHVbNode;
      return rv;
    case HSMHV_DNODEPRIME:
      rv = here->HSMHVdNodePrime;
      return rv;
    case HSMHV_SNODEPRIME:
      rv = here->HSMHVsNodePrime;
      return rv;
    case HSMHV_SOURCECONDUCT:
      rv = here->HSMHVsourceConductance;
      return rv;
    case HSMHV_DRAINCONDUCT:
      rv = here->HSMHVdrainConductance;
      return rv;
    case HSMHV_VBD:
      rv = state0_[here->HSMHVvbd];
      return rv;
    case HSMHV_VBS:
      rv = state0_[here->HSMHVvbs];
      return rv;
    case HSMHV_VGS:
      rv = state0_[here->HSMHVvgs];
      return rv;
    case HSMHV_VDS:
      rv = state0_[here->HSMHVvds];
      return rv;
    case HSMHV_CD:
      rv = here->HSMHV_ids;
      return rv;
    case HSMHV_ISUB:
      rv = here->HSMHV_isub;
      return rv;
    case HSMHV_IGIDL:
      rv = here->HSMHV_igidl;
      return rv;
    case HSMHV_IGISL:
      rv = here->HSMHV_igisl;
      return rv;
    case HSMHV_IGD:
      rv = here->HSMHV_igd;
      return rv;
    case HSMHV_IGS:
      rv = here->HSMHV_igs;
      return rv;
    case HSMHV_IGB:
      rv = here->HSMHV_igb;
      return rv;
    case HSMHV_CBS:
      rv = here->HSMHV_ibs;
      return rv;
    case HSMHV_CBD:
      rv = here->HSMHV_ibd;
      return rv;
    case HSMHV_GM:
      rv = here->HSMHV_dIds_dVgsi;
      return rv;
    case HSMHV_GMT:
      rv = here->HSMHV_dIds_dTi;
      return rv;
    case HSMHV_GDS:
      rv = here->HSMHV_dIds_dVdsi;
      return rv;
    case HSMHV_GMBS:
      rv = here->HSMHV_dIds_dVbsi;
      return rv;
    case HSMHV_GBD:
      rv = here->HSMHV_gbd;
      return rv;
    case HSMHV_GBS:
      rv = here->HSMHV_gbs;
      return rv;
    case HSMHV_QB:
      rv = state0_[here->HSMHVqb]; 
      return rv;
    case HSMHV_CQB:
      rv = state0_[here->HSMHVcqb]; 
      return rv;
    case HSMHV_QG:
      rv = state0_[here->HSMHVqg]; 
      return rv;
    case HSMHV_CQG:
      rv = state0_[here->HSMHVcqg]; 
      return rv;
    case HSMHV_QD:
      rv = state0_[here->HSMHVqd]; 
      return rv;
    case HSMHV_CQD:
      rv = state0_[here->HSMHVcqd]; 
      return rv;
    case HSMHV_CGG:
      rv = here->HSMHV_dQg_dVgsi - here->HSMHV_cggo;
      if (flg_nqs) rv += cggb_nqs;
      return rv;
    case HSMHV_CGD:
      rv = (here->HSMHV_mode > 0) ? here->HSMHV_dQg_dVdsi - here->HSMHV_cgdo 
                                             : - (here->HSMHV_dQg_dVdsi + here->HSMHV_dQg_dVgsi + here->HSMHV_dQg_dVbsi)
                                               - here->HSMHV_cgso;
      if (flg_nqs) rv += cgdb_nqs;
      return rv;
    case HSMHV_CGS:
      rv = (here->HSMHV_mode > 0) ? - (here->HSMHV_dQg_dVdsi + here->HSMHV_dQg_dVgsi + here->HSMHV_dQg_dVbsi)
                                               - here->HSMHV_cgso
                                             : here->HSMHV_dQg_dVdsi - here->HSMHV_cgdo;
      if (flg_nqs) rv += cgsb_nqs;
      return rv;
    case HSMHV_CDG:
      rv = (here->HSMHV_mode > 0) ? here->HSMHV_dQdi_dVgsi - here->HSMHV_cdgo
                                             : here->HSMHV_dQsi_dVgsi - here->HSMHV_csgo;
      if (flg_nqs) rv += cdgb_nqs; 
      return rv;
    case HSMHV_CDD:
      rv = (here->HSMHV_mode > 0) ? here->HSMHV_dQdi_dVdsi - here->HSMHV_cddo
                                             : - (here->HSMHV_dQsi_dVdsi + here->HSMHV_dQsi_dVgsi + here->HSMHV_dQsi_dVbsi)
                                               - here->HSMHV_csso;
      if (flg_nqs) rv += cddb_nqs; 
      return rv;
    case HSMHV_CDS:
      rv = (here->HSMHV_mode > 0) ? - (here->HSMHV_dQdi_dVdsi + here->HSMHV_dQdi_dVgsi + here->HSMHV_dQdi_dVbsi)
                                               - here->HSMHV_cdso
                                             : here->HSMHV_dQsi_dVdsi - here->HSMHV_csdo;
      if (flg_nqs) rv += cdsb_nqs; 
      return rv;
    case HSMHV_CBG:
      rv = here->HSMHV_dQb_dVgsi - here->HSMHV_cbgo;
      if (flg_nqs) rv += cbgb_nqs;
      return rv;
    case HSMHV_CBDB:
      rv = (here->HSMHV_mode > 0) ? here->HSMHV_dQb_dVdsi - here->HSMHV_cbdo
                                             : - (here->HSMHV_dQb_dVdsi + here->HSMHV_dQb_dVgsi + here->HSMHV_dQb_dVbsi)
                                               + (here->HSMHV_cbdo+here->HSMHV_cbgo+here->HSMHV_cbbo);
      if (flg_nqs) rv += cbdb_nqs;
      return rv;
    case HSMHV_CBSB:
      rv = (here->HSMHV_mode > 0) ? - (here->HSMHV_dQb_dVdsi + here->HSMHV_dQb_dVgsi + here->HSMHV_dQb_dVbsi)
                                               + (here->HSMHV_cbdo + here->HSMHV_cbgo + here->HSMHV_cbbo)
                                             : here->HSMHV_dQb_dVdsi - here->HSMHV_cbdo;
      if (flg_nqs) rv += cbsb_nqs;
      return rv;
    case HSMHV_CGDO:
      rv = (here->HSMHV_mode > 0) ? here->HSMHV_cgdo : here->HSMHV_cgso;

      return rv;
    case HSMHV_CGSO:
      rv = (here->HSMHV_mode > 0) ? here->HSMHV_cgso : here->HSMHV_cgdo;
      return rv;
    case HSMHV_CGBO:
      rv = here->HSMHV_cgbo;
      return rv;
    case HSMHV_CAPBD:
      rv = here->HSMHV_capbd;
      return rv;
    case HSMHV_CAPBS:
      rv = here->HSMHV_capbs;
      return rv;
    case HSMHV_VON:
      rv = here->HSMHV_von; 
      return rv;
    case HSMHV_VDSAT:
      rv = here->HSMHV_vdsat; 
      return rv;
    case HSMHV_QBS:
      rv = state0_[here->HSMHVqbs]; 
      return rv;
    case HSMHV_QBD:
      rv = state0_[here->HSMHVqbd]; 
      return rv;
    case  HSMHV_CORBNET: 
      rv = here->HSMHV_corbnet;
      return rv;
    case  HSMHV_RBPB:
      rv = here->HSMHV_rbpb;
      return rv;
    case  HSMHV_RBPD:
      rv = here->HSMHV_rbpd;
      return rv;
    case  HSMHV_RBPS:
      rv = here->HSMHV_rbps;
      return rv;
    case  HSMHV_RBDB:
      rv = here->HSMHV_rbdb;
      return rv;
    case  HSMHV_RBSB:
      rv = here->HSMHV_rbsb;
      return rv;
    case  HSMHV_CORG: 
      rv = here->HSMHV_corg;
      return rv;
    case  HSMHV_NGCON:
      rv = here->HSMHV_ngcon;
      return rv;
    case  HSMHV_XGW:
      rv = here->HSMHV_xgw;
      return rv;
    case  HSMHV_XGL:
      rv = here->HSMHV_xgl;
      return rv;
    case  HSMHV_NF:
      rv = here->HSMHV_nf;
      return rv;
    case  HSMHV_SA:
      rv = here->HSMHV_sa;
      return rv;
    case  HSMHV_SB:
      rv = here->HSMHV_sb;
      return rv;
    case  HSMHV_SD:
      rv = here->HSMHV_sd;
      return rv;
    case  HSMHV_NSUBCDFM:
      rv = here->HSMHV_nsubcdfm;
      return rv;
    case  HSMHV_M:
      rv = here->HSMHV_m;
      return rv;
    case  HSMHV_SUBLD1:
      rv = here->HSMHV_subld1;
      return rv;
    case  HSMHV_SUBLD2:
      rv = here->HSMHV_subld2;
      return rv;
    case  HSMHV_LOVER:
      rv = here->HSMHV_lover;
      return rv;
    case  HSMHV_LOVERS:
      rv = here->HSMHV_lovers;
      return rv;
    case  HSMHV_LOVERLD:
      rv = here->HSMHV_loverld;
      return rv;
    case  HSMHV_LDRIFT1:
      rv = here->HSMHV_ldrift1;
      return rv;
    case  HSMHV_LDRIFT2:
      rv = here->HSMHV_ldrift2;
      return rv;
    case  HSMHV_LDRIFT1S:
      rv = here->HSMHV_ldrift1s;
      return rv;
    case  HSMHV_LDRIFT2S:
      rv = here->HSMHV_ldrift2s;
      return rv;
    default:
      return std::nullopt;
    }
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 hisimhv1/hsmhvnoi.c (HSMHVnoise, N_CALC /
// N_DENS), translated line for line. 47 has only the .rd, .rs, .id, .1ovf
// and .ign sources; each is the N_GAIN density times the factor below, with
// HiSIM's C_KB (hsmhvevalenv.h). The noise temperature is CKTtemp, plus
// DTEMP when given, plus the self-heating rise in state0 deltemp. The
// instance quantities already include Mfactor (hsmhvld.c, hsmhveval.c).
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource>
HSMHV1Device::noise_sources(double freq,
                            const std::vector<double>& /*dc_solution*/) const {
    const HSMHV1Model *model = model_;
    const HSMHV1Instance *here = &inst_;
    if (!state0_ || state_base_ < 0) return {};

    constexpr double C_KB = 1.3806226e-23;  // hsmhvevalenv.h
    double G = 0.0 ;
    double TTEMP = 0.0 ;

    const int32_t dNodePrime = ucb_to_neo(here->HSMHVdNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->HSMHVsNodePrime);
    const int32_t dNode      = ucb_to_neo(here->HSMHVdNode);
    const int32_t sNode      = ucb_to_neo(here->HSMHVsNode);

    std::vector<NoiseSource> sources;
    sources.reserve(5);

    /* temperature */
    TTEMP = sim_temp_;  // CKTtemp
    if ( here->HSMHV_dtemp_Given ) { TTEMP = TTEMP + here->HSMHV_dtemp ; }
    TTEMP = TTEMP + state0_[here->HSMHVdeltemp] ;

    /* rs/rd thermal noise */
    if ( model->HSMHV_corsrd == 1 || model->HSMHV_corsrd == 3 ) {
      sources.push_back({dNodePrime, dNode, 4 * C_KB * TTEMP * here->HSMHVdrainConductance});
      sources.push_back({sNodePrime, sNode, 4 * C_KB * TTEMP * here->HSMHVsourceConductance});
    }

    switch( model->HSMHV_noise ) {
    case 1:
      /* channel thermal noise: HiSIMHV model */
      G = here->HSMHV_noithrml ;
      sources.push_back({dNodePrime, sNodePrime, 4 * C_KB * TTEMP * G});
      /* flicker noise: HiSIM model */
      sources.push_back({dNodePrime, sNodePrime,
                         here->HSMHV_noiflick / pow(freq, model->HSMHV_falph)});
      /* induced gate noise: HiSIM model */
      sources.push_back({dNodePrime, sNodePrime,
                         here->HSMHV_noiigate * here->HSMHV_noicross * here->HSMHV_noicross
                             * freq * freq});
      break;
    }  // HSMHVsetup always sets noise = 1.

    return sources;
}

bool HSMHV1Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(hisimhv1::HSMHVpTable, hisimhv1::HSMHVpTSize, hisimhv1::HSMHVparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (HSMHVgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void HSMHV1Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(HSMHV);
    HSMHVgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(HSMHV);
}

} // namespace neospice
