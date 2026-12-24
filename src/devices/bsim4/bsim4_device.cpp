#include "devices/bsim4/bsim4_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <variant>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::bsim4 {
    int BSIM4setup(Shim::Matrix*, BSIM4Model*, Shim::Ckt*, int*);
    int BSIM4temp(BSIM4Model*, Shim::Ckt*);
    int BSIM4load(BSIM4Model*, Shim::Ckt*);
    int BSIM4convTest(BSIM4Model*, Shim::Ckt*);
    int BSIM4acLoad(BSIM4Model*, Shim::Ckt*);
}

namespace neospice::bsim4 {
    int BSIM4getic(BSIM4Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim4;

// ---------------------------------------------------------------------------
// BSIM4ModelCard destructor
// ---------------------------------------------------------------------------
BSIM4ModelCard::~BSIM4ModelCard() {
    auto* p = ucb.pSizeDependParamKnot;
    while (p) {
        auto* next = p->pNext;
        delete[] p;  // TMALLOC in ucb_compat.hpp allocates a typed array.
        p = next;
    }
    ucb.pSizeDependParamKnot = nullptr;
}

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<BSIM4Device>
BSIM4Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM4ModelCard& shared_card) {
    std::unique_ptr<BSIM4Device> dev(new BSIM4Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.BSIM4name = dev->name().c_str();
    inst.BSIM4modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.BSIM4dNode = neo_to_ucb(n_d);
    inst.BSIM4gNodeExt = neo_to_ucb(n_g);
    inst.BSIM4sNode = neo_to_ucb(n_s);
    inst.BSIM4bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.BSIM4w = geom.W;
    inst.BSIM4wGiven = geom.wGiven ? 1 : 0;
    inst.BSIM4l = geom.L;
    inst.BSIM4lGiven = geom.lGiven ? 1 : 0;
    inst.BSIM4nf = geom.NF;
    inst.BSIM4nfGiven = 1;
    inst.BSIM4drainArea = geom.AD;
    inst.BSIM4drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.BSIM4sourceArea = geom.AS;
    inst.BSIM4sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.BSIM4drainPerimeter = geom.PD;
    inst.BSIM4drainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.BSIM4sourcePerimeter = geom.PS;
    inst.BSIM4sourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.BSIM4drainSquares = geom.NRD;
    inst.BSIM4drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.BSIM4sourceSquares = geom.NRS;
    inst.BSIM4sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.BSIM4sa = geom.SA;
    inst.BSIM4saGiven = (geom.SA != 0.0) ? 1 : 0;
    inst.BSIM4sb = geom.SB;
    inst.BSIM4sbGiven = (geom.SB != 0.0) ? 1 : 0;
    inst.BSIM4sd = geom.SD;
    inst.BSIM4sdGiven = (geom.SD != 0.0) ? 1 : 0;
    if (geom.M != 1.0) {
        inst.BSIM4m = geom.M;
        inst.BSIM4mGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.BSIM4nextInstance = shared_card.ucb.BSIM4instances;
    shared_card.ucb.BSIM4instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BSIM4Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            c.CKTnoiseAnalGiven = std::any_of(
                ckt.analyses.begin(), ckt.analyses.end(),
                [](const AnalysisCommand& a) { return std::holds_alternative<NoiseCmd>(a); });
            UCB_SPLICE_INSTANCE(BSIM4);
            int states = 0;
            int rc = BSIM4setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(BSIM4);
            return rc;
        },
        "BSIM4setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BSIM4Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BSIM4Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(BSIM4DPbpPtr);
    RESOLVE(BSIM4GPbpPtr);
    RESOLVE(BSIM4SPbpPtr);
    RESOLVE(BSIM4BPdpPtr);
    RESOLVE(BSIM4BPgpPtr);
    RESOLVE(BSIM4BPspPtr);
    RESOLVE(BSIM4BPbpPtr);
    RESOLVE(BSIM4DdPtr);
    RESOLVE(BSIM4GPgpPtr);
    RESOLVE(BSIM4SsPtr);
    RESOLVE(BSIM4DPdpPtr);
    RESOLVE(BSIM4SPspPtr);
    RESOLVE(BSIM4DdpPtr);
    RESOLVE(BSIM4GPdpPtr);
    RESOLVE(BSIM4GPspPtr);
    RESOLVE(BSIM4SspPtr);
    RESOLVE(BSIM4DPspPtr);
    RESOLVE(BSIM4DPdPtr);
    RESOLVE(BSIM4DPgpPtr);
    RESOLVE(BSIM4SPgpPtr);
    RESOLVE(BSIM4SPsPtr);
    RESOLVE(BSIM4SPdpPtr);
    RESOLVE(BSIM4QqPtr);
    RESOLVE(BSIM4QbpPtr);
    RESOLVE(BSIM4QdpPtr);
    RESOLVE(BSIM4QspPtr);
    RESOLVE(BSIM4QgpPtr);
    RESOLVE(BSIM4DPqPtr);
    RESOLVE(BSIM4SPqPtr);
    RESOLVE(BSIM4GPqPtr);
    RESOLVE(BSIM4GEgePtr);
    RESOLVE(BSIM4GEgpPtr);
    RESOLVE(BSIM4GPgePtr);
    RESOLVE(BSIM4GEdpPtr);
    RESOLVE(BSIM4GEspPtr);
    RESOLVE(BSIM4GEbpPtr);
    RESOLVE(BSIM4GMdpPtr);
    RESOLVE(BSIM4GMgpPtr);
    RESOLVE(BSIM4GMgmPtr);
    RESOLVE(BSIM4GMgePtr);
    RESOLVE(BSIM4GMspPtr);
    RESOLVE(BSIM4GMbpPtr);
    RESOLVE(BSIM4DPgmPtr);
    RESOLVE(BSIM4GPgmPtr);
    RESOLVE(BSIM4GEgmPtr);
    RESOLVE(BSIM4SPgmPtr);
    RESOLVE(BSIM4BPgmPtr);
    RESOLVE(BSIM4DPdbPtr);
    RESOLVE(BSIM4SPsbPtr);
    RESOLVE(BSIM4DBdpPtr);
    RESOLVE(BSIM4DBdbPtr);
    RESOLVE(BSIM4DBbpPtr);
    RESOLVE(BSIM4DBbPtr);
    RESOLVE(BSIM4BPdbPtr);
    RESOLVE(BSIM4BPbPtr);
    RESOLVE(BSIM4BPsbPtr);
    RESOLVE(BSIM4SBspPtr);
    RESOLVE(BSIM4SBbpPtr);
    RESOLVE(BSIM4SBbPtr);
    RESOLVE(BSIM4SBsbPtr);
    RESOLVE(BSIM4BdbPtr);
    RESOLVE(BSIM4BbpPtr);
    RESOLVE(BSIM4BsbPtr);
    RESOLVE(BSIM4BbPtr);
    RESOLVE(BSIM4DgpPtr);
    RESOLVE(BSIM4DspPtr);
    RESOLVE(BSIM4DbpPtr);
    RESOLVE(BSIM4SdpPtr);
    RESOLVE(BSIM4SgpPtr);
    RESOLVE(BSIM4SbpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BSIM4Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.BSIM4states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BSIM4Device::evaluate(const std::vector<double>& voltages,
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

    // Cache simulation temperature for noise_sources().
    sim_temp_ = sim_opts->temp;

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

    // First-call BSIM4temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            // The temperature routine rebuilds the shared model's entire list.
            // Release the previous list before it resets the owning head pointer.
            auto* old = model_->pSizeDependParamKnot;
            while (old) {
                auto* next = old->pNext;
                delete[] old;
                old = next;
            }
            model_->pSizeDependParamKnot = nullptr;
            int rc = BSIM4temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("BSIM4temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    BSIM4Instance* saved_head      = model_->BSIM4instances;
    BSIM4Instance* saved_next_inst = inst_.BSIM4nextInstance;
    BSIM4Model*    saved_next_mod  = model_->BSIM4nextModel;
    model_->BSIM4instances  = &inst_;
    inst_.BSIM4nextInstance = nullptr;
    model_->BSIM4nextModel  = nullptr;
    int rc = BSIM4load(model_, &ckt);
    // ngspice 47 b4cvtest.c (BSIM4convTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = BSIM4convTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->BSIM4instances  = saved_head;
    inst_.BSIM4nextInstance = saved_next_inst;
    model_->BSIM4nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("BSIM4load/BSIM4convTest failed with rc=" + std::to_string(rc));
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
// device_converged
// ---------------------------------------------------------------------------
bool BSIM4Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void BSIM4Device::set_ic(double vds, bool vds_given,
                            double vgs, bool vgs_given,
                            double vbs, bool vbs_given) {
    if (vds_given) { inst_.BSIM4icVDS = vds; inst_.BSIM4icVDSGiven = 1; }
    if (vgs_given) { inst_.BSIM4icVGS = vgs; inst_.BSIM4icVGSGiven = 1; }
    if (vbs_given) { inst_.BSIM4icVBS = vbs; inst_.BSIM4icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 BSIM4acLoad (b4acld.c), translated by tools/ngspice_migrate
// into bsim4_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// ---------------------------------------------------------------------------
void BSIM4Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(BSIM4);
    bsim4::BSIM4acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM4);
}

void BSIM4Device::ac_stamp(const std::vector<double>& /*voltages*/,
                           NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — with acnqsMod, b4acld.c scales the intrinsic conductances
// and charge derivatives by 1/(1 + (omega*taunet)^2) and stamps omega*taunet
// terms, so the admittance is not linear in omega. The base G + jwC holds the
// omega = 1 split of ac_stamp(); it is replaced by BSIM4acLoad at this omega.
// ---------------------------------------------------------------------------
bool BSIM4Device::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                                std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (!state0_ || !inst_.BSIM4acnqsMod) return false;
    ucb_ac_stamp_exact(omega, ax,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — device-specific local truncation error for time stepping
//
// Mirrors ngspice's CKTterr() called from BSIM4trunc().  For each charge
// state variable we:
//   1. Compute a tolerance from the derivative (ccap = qcap+1) and the charge.
//   2. Build divided differences from the state ring buffer.
//   3. Estimate a suggested timestep using the LTE bound.
//   4. Return the minimum across all charge variables.
// ---------------------------------------------------------------------------
double BSIM4Device::compute_trunc(const IntegratorCtx& ctx,
                                     const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 11, states, ctx, opts, dt_min);  // qb
    ckt_terr(state_base_ + 13, states, ctx, opts, dt_min);  // qg
    ckt_terr(state_base_ + 15, states, ctx, opts, dt_min);  // qd
    if (inst_.BSIM4rgateMod == 3)
        ckt_terr(state_base_ + 17, states, ctx, opts, dt_min);  // qgmid
    if (inst_.BSIM4rbodyMod) {
        ckt_terr(state_base_ + 19, states, ctx, opts, dt_min);  // qbs
        ckt_terr(state_base_ + 21, states, ctx, opts, dt_min);  // qbd
    }
    if (inst_.BSIM4trnqsMod)
        ckt_terr(state_base_ + 25, states, ctx, opts, dt_min);  // qcdump
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — post-simulation parameter query (ask/mask)
// ---------------------------------------------------------------------------
std::optional<double>
BSIM4Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    // b4ask.c scales currents and conductances by mult_i * m and charges and
    // capacitances by mult_q * m.
    const double mi = inst_.BSIM4mult_i * inst_.BSIM4m;
    const double mq = inst_.BSIM4mult_q * inst_.BSIM4m;

    // --- Operating-point parameters ---
    if (key == "gm")                        return inst_.BSIM4gm * mi;
    if (key == "gds")                       return inst_.BSIM4gds * mi;
    if (key == "gmbs")                      return inst_.BSIM4gmbs * mi;
    if (key == "vth" || key == "von")       return inst_.BSIM4von;
    if (key == "vdsat")                     return inst_.BSIM4vdsat;
    if (key == "id" || key == "cd")         return inst_.BSIM4cd * mi;
    if (key == "ibs" || key == "cbs")       return inst_.BSIM4cbs * mi;
    if (key == "ibd" || key == "cbd")       return inst_.BSIM4cbd * mi;
    if (key == "gbd")                       return inst_.BSIM4gbd * mi;
    if (key == "gbs")                       return inst_.BSIM4gbs * mi;

    // --- Capacitances ---
    if (key == "cgg")                       return inst_.BSIM4cggb * mq;
    if (key == "cgd")                       return inst_.BSIM4cgdb * mq;
    if (key == "cgs")                       return inst_.BSIM4cgsb * mq;
    if (key == "cdg")                       return inst_.BSIM4cdgb * mq;
    if (key == "cdd")                       return inst_.BSIM4cddb * mq;
    if (key == "cds")                       return inst_.BSIM4cdsb * mq;

    // --- Charges ---
    if (key == "qg")                        return inst_.BSIM4qgate * mq;
    if (key == "qd")                        return inst_.BSIM4qdrn * mq;
    if (key == "qb")                        return inst_.BSIM4qbulk * mq;
    if (key == "qs")                        return inst_.BSIM4qsrc * mq;

    // --- Junction capacitances ---
    if (key == "capbd")                     return inst_.BSIM4capbd * mq;
    if (key == "capbs")                     return inst_.BSIM4capbs * mq;

    // --- Terminal voltages from state vector (offsets 0-3) ---
    if (state0_ && state_base_ >= 0) {
        if (key == "vbd")                   return state0_[state_base_ + 0];
        if (key == "vbs")                   return state0_[state_base_ + 1];
        if (key == "vgs")                   return state0_[state_base_ + 2];
        if (key == "vds")                   return state0_[state_base_ + 3];
    }

    // --- Geometry (no multiplier) ---
    if (key == "w")                         return inst_.BSIM4w;
    if (key == "l")                         return inst_.BSIM4l;
    if (key == "nf")                        return inst_.BSIM4nf;
    if (key == "m")                         return inst_.BSIM4m;
    if (key == "mult_i")                    return inst_.BSIM4mult_i;
    if (key == "mult_q")                    return inst_.BSIM4mult_q;
    if (key == "mult_fn")                   return inst_.BSIM4mult_fn;

    return std::nullopt;  // unrecognized parameter
}

// ---------------------------------------------------------------------------
// noise_sources / correlated_noise_sources — ngspice 47 b4noi.c
// (BSIM4noise, N_CALC / N_DENS), translated line for line.
//
// bsim4_noise_eval evaluates every density the way BSIM4noise does,
// without guards that 47 does not have: THERMNOISE at CKTtemp, SHOTNOISE
// 2q|I|, the flicker source as the N_GAIN-scaled factor, and for tnoiMod 2
// the uncorrelated .id part plus the NevalSrc2 .corl pair (phase pi/2).
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

// WDL: 1/f noise model has been smoothed out and enhanced with
// bulk charge effect as well as physical N* equ. and necessary
// conversion into the SI unit system.
double Eval1ovFNoise(double Vds, const BSIM4Model *model,
                     const BSIM4Instance *here, double freq, double temp)
{
    const bsim4SizeDependParam *pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl, Leff, Leffsq;
    double T0=0.0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    pParam = here->pParam;
    cd = fabs(here->BSIM4cd);
    Leff = pParam->BSIM4leff - 2.0 * model->BSIM4lintnoi;
    Leffsq = Leff * Leff;
    esat = 2.0 * here->BSIM4vsattemp / here->BSIM4ueff;
    if(model->BSIM4em<=0.0) DelClm = 0.0; /* flicker noise modified -JX  */
    else {
            T0 = ((((Vds - here->BSIM4Vdseff) / pParam->BSIM4litl)
                       + model->BSIM4em) / esat);
            DelClm = pParam->BSIM4litl * log (std::max(T0, N_MINLOG));
            if (DelClm < 0.0)        DelClm = 0.0;  /* bugfix */
    }
    EffFreq = pow(freq, model->BSIM4ef);
    T1 = CHARGE_Q * CHARGE_Q * BOLTZMANN * cd * temp * here->BSIM4ueff;
    T2 = 1.0e10 * EffFreq * here->BSIM4Abulk * model->BSIM4coxe * Leffsq;
    N0 = model->BSIM4coxe * here->BSIM4Vgsteff / CHARGE_Q;
    Nl = model->BSIM4coxe * here->BSIM4Vgsteff
       * (1.0 - here->BSIM4AbovVgst2Vtm * here->BSIM4Vdseff) / CHARGE_Q;

    T3 = model->BSIM4oxideTrapDensityA
       * log(std::max(((N0 + here->BSIM4nstar) / (Nl + here->BSIM4nstar)), N_MINLOG));
    T4 = model->BSIM4oxideTrapDensityB * (N0 - Nl);
    T5 = model->BSIM4oxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = BOLTZMANN * temp * cd * cd;
    T7 = 1.0e10 * EffFreq * Leffsq * pParam->BSIM4weff * here->BSIM4nf;
    T8 = model->BSIM4oxideTrapDensityA + model->BSIM4oxideTrapDensityB * Nl
       + model->BSIM4oxideTrapDensityC * Nl * Nl;
    T9 = (Nl + here->BSIM4nstar) * (Nl + here->BSIM4nstar);
    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;
    return Ssi;
}

// One instance of BSIM4noise N_DENS. `params` receive the NevalSrc
// arguments (conductance, current or flicker factor); the caller turns them
// into densities.
void bsim4_noise_eval(const BSIM4Model *model, const BSIM4Instance *here,
                        const double *state0, double freq, double CKTtemp,
                        std::vector<Device::NoiseSource> *sources,
                        std::vector<Device::CorrelatedNoiseSource> *corr)
{
    const bsim4SizeDependParam *pParam = here->pParam;
    double T0, T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11;
    double Vds, Ssi, Swi;
    double tmp=0.0, gdpr, gspr, npart_theta=0.0, npart_beta=0.0, igsquare, bodymode;
    /* tnoiMod=2 (v4.7) */
    double eta, Leff, Lvsat, gamma, delta, epsilon, GammaGd0=0.0;
    double npart_c, sigrat=0.0, C0, omega, ctnoi=0.0;
    const double mult_i = here->BSIM4mult_i * here->BSIM4m;
    const double mult_fn = here->BSIM4mult_fn * here->BSIM4m;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double twoq = 2.0 * CHARGE_Q;

    const int32_t dNodePrime = ucb_to_neo(here->BSIM4dNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->BSIM4sNodePrime);
    const int32_t dNode      = ucb_to_neo(here->BSIM4dNode);
    const int32_t sNode      = ucb_to_neo(here->BSIM4sNode);
    const int32_t gNodePrime = ucb_to_neo(here->BSIM4gNodePrime);
    const int32_t gNodeExt   = ucb_to_neo(here->BSIM4gNodeExt);
    const int32_t gNodeMid   = ucb_to_neo(here->BSIM4gNodeMid);
    const int32_t bNodePrime = ucb_to_neo(here->BSIM4bNodePrime);
    const int32_t bNode      = ucb_to_neo(here->BSIM4bNode);
    const int32_t sbNode     = ucb_to_neo(here->BSIM4sbNode);
    const int32_t dbNode     = ucb_to_neo(here->BSIM4dbNode);

    auto therm = [&](int32_t n1, int32_t n2, double param) {
        if (sources) sources->push_back({n1, n2, fourkT * param});
    };
    auto shot = [&](int32_t n1, int32_t n2, double param) {
        if (sources) sources->push_back({n1, n2, twoq * fabs(param)});
    };

    if (model->BSIM4tnoiMod == 0)
    {   if (model->BSIM4rdsMod == 0)
        {   gspr = here->BSIM4sourceConductance;
            gdpr = here->BSIM4drainConductance;
            if (here->BSIM4grdsw > 0.0)
                tmp = 1.0 / here->BSIM4grdsw; /* tmp used below */
            else
                tmp = 0.0;
        }
        else
        {   gspr = here->BSIM4gstot;
            gdpr = here->BSIM4gdtot;
            tmp = 0.0;
        }
    }
    else if(model->BSIM4tnoiMod == 1)
    {   T5 = here->BSIM4Vgsteff / here->BSIM4EsatL;
        T5 *= T5;
        npart_beta = model->BSIM4rnoia * (1.0 + T5
                   * model->BSIM4tnoia * pParam->BSIM4leff);
        npart_theta = model->BSIM4rnoib * (1.0 + T5
                    * model->BSIM4tnoib * pParam->BSIM4leff);
        if(npart_theta > 0.9)
           npart_theta = 0.9;
        if(npart_theta > 0.9 * npart_beta)
           npart_theta = 0.9 * npart_beta; //4.6.2

        if (model->BSIM4rdsMod == 0)
        {   gspr = here->BSIM4sourceConductance;
            gdpr = here->BSIM4drainConductance;
        }
        else
        {   gspr = here->BSIM4gstot;
            gdpr = here->BSIM4gdtot;
        }

        if (state0[here->BSIM4vds] >= 0.0)
            gspr = gspr * (1.0 + npart_theta * npart_theta * gspr
                 / here->BSIM4IdovVds);
        else
            gdpr = gdpr * (1.0 + npart_theta * npart_theta * gdpr
                 / here->BSIM4IdovVds);
    }
    else
    {   /* tnoiMod=2 (v4.7) */
        if (model->BSIM4rdsMod == 0)
        {   gspr = here->BSIM4sourceConductance;
            gdpr = here->BSIM4drainConductance;
        }
        else
        {   gspr = here->BSIM4gstot;
            gdpr = here->BSIM4gdtot;
        }
    }

    therm(dNodePrime, dNode, gdpr * mult_i);
    therm(sNodePrime, sNode, gspr * mult_i);

    if (here->BSIM4rgateMod == 1)
    {   therm(gNodePrime, gNodeExt, here->BSIM4grgeltd * mult_i);
    }
    else if (here->BSIM4rgateMod == 2)
    {
      T0 = 1.0 + here->BSIM4grgeltd/here->BSIM4gcrg;
      T1 = T0 * T0;
        therm(gNodePrime, gNodeExt, here->BSIM4grgeltd * mult_i / T1);
    }
    else if (here->BSIM4rgateMod == 3)
    {   therm(gNodeMid, gNodeExt, here->BSIM4grgeltd * mult_i);
    }

    bodymode = 5;
    if (here->BSIM4rbodyMod == 2)
    {   if( ( !model->BSIM4rbps0Given) ||
          ( !model->BSIM4rbpd0Given) )
            bodymode = 1;
        else
        if( (!model->BSIM4rbsbx0Given && !model->BSIM4rbsby0Given) ||
            (!model->BSIM4rbdbx0Given && !model->BSIM4rbdby0Given) )
            bodymode = 3;
    }

    if (here->BSIM4rbodyMod)
    {
      if(bodymode == 5)
        {
          therm(bNodePrime, sbNode, here->BSIM4grbps * mult_i);
          therm(bNodePrime, dbNode, here->BSIM4grbpd * mult_i);
          therm(bNodePrime, bNode, here->BSIM4grbpb * mult_i);
          therm(bNode, sbNode, here->BSIM4grbsb * mult_i);
          therm(bNode, dbNode, here->BSIM4grbdb * mult_i);
        }
      if(bodymode == 3)
        {
          therm(bNodePrime, sbNode, here->BSIM4grbps * mult_i);
          therm(bNodePrime, dbNode, here->BSIM4grbpd * mult_i);
          therm(bNodePrime, bNode, here->BSIM4grbpb * mult_i);
        }
      if(bodymode == 1)
        {
          therm(bNodePrime, bNode, here->BSIM4grbpb * mult_i);
        }
    }

    if(model->BSIM4tnoiMod == 2)
    {
        eta = 1.0 - here->BSIM4Vdseff * here->BSIM4AbovVgst2Vtm;
        T0 = 1.0 - eta;
        T1 = 1.0 + eta;
        T2 = T1 + 2.0 * here->BSIM4Abulk * model->BSIM4vtm / here->BSIM4Vgsteff;
        Leff = pParam->BSIM4leff;
        Lvsat = Leff * (1.0 + here->BSIM4Vdseff / here->BSIM4EsatL);
        T6 = Leff / Lvsat;
        gamma = T6 * (0.5 * T1 + T0 * T0 / (6.0 * T2));
        T3 = T2 * T2;
        T4 = T0 * T0;
        T5 = T3 * T3;
        delta = (T1 / T3 - (5.0 * T1 + T2) * T4 / (15.0 * T5) + T4 * T4 / (9.0 * T5 * T2)) / (6.0 * T6 * T6 * T6);
        T7 = T0 / T2;
        epsilon = (T7 - T7 * T7 * T7 / 3.0) / (6.0 * T6);

        T8 = here->BSIM4Vgsteff / here->BSIM4EsatL;
        T8 *= T8;
        if (model->BSIM4v48intVersion<=BSIM4v48V480)
        {
        npart_c = model->BSIM4rnoic * (1.0 + T8
                * model->BSIM4tnoic * Leff);
        ctnoi = epsilon / sqrt(gamma * delta)
            * (2.5316 * npart_c);

        npart_beta = model->BSIM4rnoia * (1.0 + T8
            * model->BSIM4tnoia * Leff);
        npart_theta = model->BSIM4rnoib * (1.0 + T8
            * model->BSIM4tnoib * Leff);
        gamma = gamma * (3.0 * npart_beta * npart_beta);
        delta = delta * (3.75 * npart_theta * npart_theta);

        GammaGd0 = gamma * here->BSIM4noiGd0;
        C0 = here->BSIM4Coxeff * pParam->BSIM4weffCV * here->BSIM4nf * pParam->BSIM4leffCV;
        T0 = C0 / here->BSIM4noiGd0;
        sigrat = T0 * sqrt(delta / gamma);
        }
        else
        {npart_c = model->BSIM4rnoic * (1.0 + T8
                * model->BSIM4tnoic * Leff);
        /* Limits added for rnoia, rnoib, rnoic, tnoia, tnoib and tnoic in BSIM4.8.1 */
        T9 = gamma * delta ;
        if (T9 > 0)
            ctnoi   = epsilon / sqrt( gamma * delta) * (2.5316 * npart_c);
        else
            ctnoi   = 1.0 ;
        if (ctnoi > 1)
            ctnoi=1;
        if (ctnoi < 0)
            ctnoi=0;

        npart_beta = model->BSIM4rnoia * (1.0 + T8
            * model->BSIM4tnoia * Leff);
        npart_theta = model->BSIM4rnoib * (1.0 + T8
            * model->BSIM4tnoib * Leff);
        gamma = gamma * (3.0 * npart_beta * npart_beta);
        delta = delta * (3.75 * npart_theta * npart_theta);

        GammaGd0 = gamma * here->BSIM4noiGd0;
        C0 = here->BSIM4Coxeff * pParam->BSIM4weffCV * here->BSIM4nf * pParam->BSIM4leffCV;
        T0 = C0 / here->BSIM4noiGd0;

        if (gamma > 0 && delta > 0)
            sigrat = T0 * sqrt(delta / gamma);
        else
            sigrat = 0.0;
        }
    }
    switch(model->BSIM4tnoiMod)
    {  case 0:
            T0 = here->BSIM4ueff * fabs(here->BSIM4qinv);
            T1 = T0 * tmp + pParam->BSIM4leff
               * pParam->BSIM4leff;
            therm(dNodePrime, sNodePrime,
                  (T0 / T1) * model->BSIM4ntnoi * mult_i);
            break;
       case 1:
            T0 = here->BSIM4gm + here->BSIM4gmbs + here->BSIM4gds;
            T0 *= T0;
            igsquare = npart_theta * npart_theta * T0 / here->BSIM4IdovVds;
            T1 = npart_beta * (here->BSIM4gm
               + here->BSIM4gmbs) + here->BSIM4gds;
            T2 = T1 * T1 / here->BSIM4IdovVds;
            therm(dNodePrime, sNodePrime, (T2 - igsquare) * mult_i);
            break;
        case 2:
            T2 = GammaGd0;
            T3 = ctnoi * ctnoi;
            T4 = 1.0 - T3;
            therm(dNodePrime, sNodePrime, T2 * T4 * mult_i);

           /* Evaluate output noise due to two correlated noise sources */
           omega = 2.0 * M_PI * freq;
           T5 = omega * sigrat;
           T6 = T5 * T5;
           T7 = T6 / (1.0 + T6);

           // NevalSrc2 THERMNOISE: 4kT |sqrt(p1) H1 + sqrt(p2) e^(j phi) H2|^2,
           // which the solver forms from sqrt(4kT p1) and sqrt(4kT p2).
           if (corr) {
               if (here->BSIM4mode >= 0)  {
                   corr->push_back({dNodePrime, sNodePrime, gNodePrime, sNodePrime,
                                    fourkT * (T2 * T3 * mult_i), fourkT * (T2 * T7 * mult_i),
                                    0.5 * M_PI});
               }
               else
               {
                   corr->push_back({sNodePrime, dNodePrime, gNodePrime, dNodePrime,
                                    fourkT * (T2 * T3 * mult_i), fourkT * (T2 * T7 * mult_i),
                                    0.5 * M_PI});
               }
           }
           break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch(model->BSIM4fnoiMod)
    {  case 0:
            flicker *= mult_fn * model->BSIM4kf
                  * exp(model->BSIM4af
                  * log(std::max(fabs(here->BSIM4cd),
                  N_MINLOG)))
                  / (pow(freq, model->BSIM4ef)
                  * pParam->BSIM4leff
                  * pParam->BSIM4leff
                  * model->BSIM4coxe);
            break;
       case 1:
            Vds = state0[here->BSIM4vds];
            if (Vds < 0.0)
                Vds = -Vds;

            Ssi = Eval1ovFNoise(Vds, model, here,
                freq, CKTtemp);
            T10 = model->BSIM4oxideTrapDensityA
                * BOLTZMANN * CKTtemp;
            T11 = pParam->BSIM4weff * here->BSIM4nf * pParam->BSIM4leff
                * pow(freq, model->BSIM4ef) * 1.0e10
                * here->BSIM4nstar * here->BSIM4nstar;
            Swi = T10 / T11 * here->BSIM4cd
                * here->BSIM4cd;
            T1 = Swi + Ssi;
            if (T1 > 0.0)
                flicker *= mult_fn * (Ssi * Swi) / T1;
            else
                flicker *= 0.0;
            break;
    }
    if (sources) sources->push_back({dNodePrime, sNodePrime, flicker});

    if(here->BSIM4mode >= 0) {  /* bugfix  */
        shot(gNodePrime, sNodePrime, mult_i * (here->BSIM4Igs + here->BSIM4Igcs));
        shot(gNodePrime, dNodePrime, mult_i * (here->BSIM4Igd + here->BSIM4Igcd));
    } else {
        shot(gNodePrime, sNodePrime, mult_i * (here->BSIM4Igs + here->BSIM4Igcd));
        shot(gNodePrime, dNodePrime, mult_i * (here->BSIM4Igd + here->BSIM4Igcs));
    }
    shot(gNodePrime, bNodePrime, mult_i * here->BSIM4Igb);
}

} // namespace

std::vector<Device::NoiseSource>
BSIM4Device::noise_sources(double freq,
                              const std::vector<double>& /*dc_solution*/) const {
    if (!inst_.pParam || !state0_ || state_base_ < 0) return {};
    std::vector<NoiseSource> sources;
    sources.reserve(16);
    bsim4_noise_eval(model_, &inst_, state0_, freq, sim_temp_, &sources, nullptr);
    return sources;
}

std::vector<Device::CorrelatedNoiseSource>
BSIM4Device::correlated_noise_sources(double freq,
                                         const std::vector<double>& /*dc_solution*/) const {
    if (!inst_.pParam || !state0_ || state_base_ < 0) return {};
    if (model_->BSIM4tnoiMod != 2) return {};
    std::vector<CorrelatedNoiseSource> corr;
    bsim4_noise_eval(model_, &inst_, state0_, freq, sim_temp_, nullptr, &corr);
    return corr;
}

// ---------------------------------------------------------------------------
// check_soa — ngspice 47 b4soachk.c (the first exceeded limit is reported)
// ---------------------------------------------------------------------------
Device::SoaResult
BSIM4Device::check_soa(const std::vector<double>& solution) const {
    if (!model_)
        return {};

    // b4soachk.c reads CKTrhsOld at the internal (prime) nodes.
    auto v = [&](int ucb) -> double {
        const int k = ucb - 1;
        return (k >= 0 && k < static_cast<int>(solution.size())) ? solution[k] : 0.0;
    };
    const BSIM4Model* model = model_;
    const double vgs = v(inst_.BSIM4gNodePrime) - v(inst_.BSIM4sNodePrime);
    const double vgd = v(inst_.BSIM4gNodePrime) - v(inst_.BSIM4dNodePrime);
    const double vgb = v(inst_.BSIM4gNodePrime) - v(inst_.BSIM4bNodePrime);
    const double vds = v(inst_.BSIM4dNodePrime) - v(inst_.BSIM4sNodePrime);
    const double vbs = v(inst_.BSIM4bNodePrime) - v(inst_.BSIM4sNodePrime);
    const double vbd = v(inst_.BSIM4bNodePrime) - v(inst_.BSIM4dNodePrime);
    const bool nmos = model->BSIM4type > 0;

    if (!model->BSIM4vgsrMaxGiven) {
        if (std::fabs(vgs) > model->BSIM4vgsMax)
            return {false, "Vgs", vgs, model->BSIM4vgsMax};
        if (!model->BSIM4vgbMaxGiven) {
            if (std::fabs(vgb) > model->BSIM4vgsMax)
                return {false, "Vgb", vgb, model->BSIM4vgsMax};
        } else {
            if (std::fabs(vgb) > model->BSIM4vgbMax)
                return {false, "Vgb", vgb, model->BSIM4vgbMax};
        }
    } else if (nmos) {
        if (vgs > model->BSIM4vgsMax)
            return {false, "Vgs", vgs, model->BSIM4vgsMax};
        if (-1 * vgs > model->BSIM4vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4vgsrMax};
    } else {
        if (vgs > model->BSIM4vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4vgsrMax};
        if (-1 * vgs > model->BSIM4vgsMax)
            return {false, "Vgs", vgs, model->BSIM4vgsMax};
    }

    if (!model->BSIM4vgdrMaxGiven) {
        if (std::fabs(vgd) > model->BSIM4vgdMax)
            return {false, "Vgd", vgd, model->BSIM4vgdMax};
    } else if (nmos) {
        if (vgd > model->BSIM4vgdMax)
            return {false, "Vgd", vgd, model->BSIM4vgdMax};
        if (-1 * vgd > model->BSIM4vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4vgdrMax};
    } else {
        if (vgd > model->BSIM4vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4vgdrMax};
        if (-1 * vgd > model->BSIM4vgdMax)
            return {false, "Vgd", vgd, model->BSIM4vgdMax};
    }

    if (std::fabs(vds) > model->BSIM4vdsMax)
        return {false, "Vds", vds, model->BSIM4vdsMax};

    if (!model->BSIM4vgbrMaxGiven) {
        if (std::fabs(vgb) > model->BSIM4vgbMax)
            return {false, "Vgb", vgb, model->BSIM4vgbMax};
    } else if (nmos) {
        if (vgb > model->BSIM4vgbMax)
            return {false, "Vgb", vgb, model->BSIM4vgbMax};
        if (-1 * vgb > model->BSIM4vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4vgbrMax};
    } else {
        if (vgb > model->BSIM4vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4vgbrMax};
        if (-1 * vgb > model->BSIM4vgbMax)
            return {false, "Vgb", vgb, model->BSIM4vgbMax};
    }

    // Without vbs_max, 47 checks Vbs against vbd_max.
    const double vbs_max = model->BSIM4vbsMaxGiven ? model->BSIM4vbsMax
                                                     : model->BSIM4vbdMax;
    if (!model->BSIM4vbsrMaxGiven) {
        if (std::fabs(vbs) > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    } else if (nmos) {
        if (vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
        if (-1 * vbs > model->BSIM4vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4vbsrMax};
    } else {
        if (vbs > model->BSIM4vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4vbsrMax};
        if (-1 * vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    }

    if (!model->BSIM4vbdrMaxGiven) {
        if (std::fabs(vbd) > model->BSIM4vbdMax)
            return {false, "Vbd", vbd, model->BSIM4vbdMax};
    } else if (nmos) {
        if (vbd > model->BSIM4vbdMax)
            return {false, "Vbd", vbd, model->BSIM4vbdMax};
        if (-1 * vbd > model->BSIM4vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4vbdrMax};
    } else {
        if (vbd > model->BSIM4vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4vbdrMax};
        if (-1 * vbd > model->BSIM4vbdMax)
            return {false, "Vbd", vbd, model->BSIM4vbdMax};
    }

    return {};
}

bool BSIM4Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim4::BSIM4pTable, bsim4::BSIM4pTSize, bsim4::BSIM4param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (BSIM4getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BSIM4Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(BSIM4);
    BSIM4getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM4);
}

} // namespace neospice
