#include "devices/bsim4v5/bsim4v5_device.hpp"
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
namespace neospice::bsim4v5 {
    int BSIM4v5setup(Shim::Matrix*, BSIM4v5Model*, Shim::Ckt*, int*);
    int BSIM4v5temp(BSIM4v5Model*, Shim::Ckt*);
    int BSIM4v5load(BSIM4v5Model*, Shim::Ckt*);
    int BSIM4v5convTest(BSIM4v5Model*, Shim::Ckt*);
    int BSIM4v5acLoad(BSIM4v5Model*, Shim::Ckt*);
}

namespace neospice::bsim4v5 {
    int BSIM4v5getic(BSIM4v5Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim4v5;

// ---------------------------------------------------------------------------
// BSIM4v5ModelCard destructor
// ---------------------------------------------------------------------------
BSIM4v5ModelCard::~BSIM4v5ModelCard() {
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
std::unique_ptr<BSIM4v5Device>
BSIM4v5Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM4v5ModelCard& shared_card) {
    std::unique_ptr<BSIM4v5Device> dev(new BSIM4v5Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.BSIM4v5name = dev->name().c_str();
    inst.BSIM4v5modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.BSIM4v5dNode = neo_to_ucb(n_d);
    inst.BSIM4v5gNodeExt = neo_to_ucb(n_g);
    inst.BSIM4v5sNode = neo_to_ucb(n_s);
    inst.BSIM4v5bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.BSIM4v5w = geom.W;
    inst.BSIM4v5wGiven = geom.wGiven ? 1 : 0;
    inst.BSIM4v5l = geom.L;
    inst.BSIM4v5lGiven = geom.lGiven ? 1 : 0;
    inst.BSIM4v5nf = geom.NF;
    inst.BSIM4v5nfGiven = 1;
    inst.BSIM4v5drainArea = geom.AD;
    inst.BSIM4v5drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.BSIM4v5sourceArea = geom.AS;
    inst.BSIM4v5sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.BSIM4v5drainPerimeter = geom.PD;
    inst.BSIM4v5drainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.BSIM4v5sourcePerimeter = geom.PS;
    inst.BSIM4v5sourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.BSIM4v5drainSquares = geom.NRD;
    inst.BSIM4v5drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.BSIM4v5sourceSquares = geom.NRS;
    inst.BSIM4v5sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.BSIM4v5sa = geom.SA;
    inst.BSIM4v5saGiven = (geom.SA != 0.0) ? 1 : 0;
    inst.BSIM4v5sb = geom.SB;
    inst.BSIM4v5sbGiven = (geom.SB != 0.0) ? 1 : 0;
    inst.BSIM4v5sd = geom.SD;
    inst.BSIM4v5sdGiven = (geom.SD != 0.0) ? 1 : 0;
    if (geom.M != 1.0) {
        inst.BSIM4v5m = geom.M;
        inst.BSIM4v5mGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.BSIM4v5nextInstance = shared_card.ucb.BSIM4v5instances;
    shared_card.ucb.BSIM4v5instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BSIM4v5Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            c.CKTnoiseAnalGiven = std::any_of(
                ckt.analyses.begin(), ckt.analyses.end(),
                [](const AnalysisCommand& a) { return std::holds_alternative<NoiseCmd>(a); });
            UCB_SPLICE_INSTANCE(BSIM4v5);
            int states = 0;
            int rc = BSIM4v5setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(BSIM4v5);
            return rc;
        },
        "BSIM4v5setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BSIM4v5Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BSIM4v5Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(BSIM4v5DPbpPtr);
    RESOLVE(BSIM4v5GPbpPtr);
    RESOLVE(BSIM4v5SPbpPtr);
    RESOLVE(BSIM4v5BPdpPtr);
    RESOLVE(BSIM4v5BPgpPtr);
    RESOLVE(BSIM4v5BPspPtr);
    RESOLVE(BSIM4v5BPbpPtr);
    RESOLVE(BSIM4v5DdPtr);
    RESOLVE(BSIM4v5GPgpPtr);
    RESOLVE(BSIM4v5SsPtr);
    RESOLVE(BSIM4v5DPdpPtr);
    RESOLVE(BSIM4v5SPspPtr);
    RESOLVE(BSIM4v5DdpPtr);
    RESOLVE(BSIM4v5GPdpPtr);
    RESOLVE(BSIM4v5GPspPtr);
    RESOLVE(BSIM4v5SspPtr);
    RESOLVE(BSIM4v5DPspPtr);
    RESOLVE(BSIM4v5DPdPtr);
    RESOLVE(BSIM4v5DPgpPtr);
    RESOLVE(BSIM4v5SPgpPtr);
    RESOLVE(BSIM4v5SPsPtr);
    RESOLVE(BSIM4v5SPdpPtr);
    RESOLVE(BSIM4v5QqPtr);
    RESOLVE(BSIM4v5QbpPtr);
    RESOLVE(BSIM4v5QdpPtr);
    RESOLVE(BSIM4v5QspPtr);
    RESOLVE(BSIM4v5QgpPtr);
    RESOLVE(BSIM4v5DPqPtr);
    RESOLVE(BSIM4v5SPqPtr);
    RESOLVE(BSIM4v5GPqPtr);
    RESOLVE(BSIM4v5GEgePtr);
    RESOLVE(BSIM4v5GEgpPtr);
    RESOLVE(BSIM4v5GPgePtr);
    RESOLVE(BSIM4v5GEdpPtr);
    RESOLVE(BSIM4v5GEspPtr);
    RESOLVE(BSIM4v5GEbpPtr);
    RESOLVE(BSIM4v5GMdpPtr);
    RESOLVE(BSIM4v5GMgpPtr);
    RESOLVE(BSIM4v5GMgmPtr);
    RESOLVE(BSIM4v5GMgePtr);
    RESOLVE(BSIM4v5GMspPtr);
    RESOLVE(BSIM4v5GMbpPtr);
    RESOLVE(BSIM4v5DPgmPtr);
    RESOLVE(BSIM4v5GPgmPtr);
    RESOLVE(BSIM4v5GEgmPtr);
    RESOLVE(BSIM4v5SPgmPtr);
    RESOLVE(BSIM4v5BPgmPtr);
    RESOLVE(BSIM4v5DPdbPtr);
    RESOLVE(BSIM4v5SPsbPtr);
    RESOLVE(BSIM4v5DBdpPtr);
    RESOLVE(BSIM4v5DBdbPtr);
    RESOLVE(BSIM4v5DBbpPtr);
    RESOLVE(BSIM4v5DBbPtr);
    RESOLVE(BSIM4v5BPdbPtr);
    RESOLVE(BSIM4v5BPbPtr);
    RESOLVE(BSIM4v5BPsbPtr);
    RESOLVE(BSIM4v5SBspPtr);
    RESOLVE(BSIM4v5SBbpPtr);
    RESOLVE(BSIM4v5SBbPtr);
    RESOLVE(BSIM4v5SBsbPtr);
    RESOLVE(BSIM4v5BdbPtr);
    RESOLVE(BSIM4v5BbpPtr);
    RESOLVE(BSIM4v5BsbPtr);
    RESOLVE(BSIM4v5BbPtr);
    RESOLVE(BSIM4v5DgpPtr);
    RESOLVE(BSIM4v5DspPtr);
    RESOLVE(BSIM4v5DbpPtr);
    RESOLVE(BSIM4v5SdpPtr);
    RESOLVE(BSIM4v5SgpPtr);
    RESOLVE(BSIM4v5SbpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BSIM4v5Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.BSIM4v5states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BSIM4v5Device::evaluate(const std::vector<double>& voltages,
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

    // First-call BSIM4v5temp.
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
            int rc = BSIM4v5temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("BSIM4v5temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    BSIM4v5Instance* saved_head      = model_->BSIM4v5instances;
    BSIM4v5Instance* saved_next_inst = inst_.BSIM4v5nextInstance;
    BSIM4v5Model*    saved_next_mod  = model_->BSIM4v5nextModel;
    model_->BSIM4v5instances  = &inst_;
    inst_.BSIM4v5nextInstance = nullptr;
    model_->BSIM4v5nextModel  = nullptr;
    int rc = BSIM4v5load(model_, &ckt);
    // ngspice 47 b4v5cvtest.c (BSIM4v5convTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = BSIM4v5convTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->BSIM4v5instances  = saved_head;
    inst_.BSIM4v5nextInstance = saved_next_inst;
    model_->BSIM4v5nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("BSIM4v5load/BSIM4v5convTest failed with rc=" + std::to_string(rc));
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
bool BSIM4v5Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void BSIM4v5Device::set_ic(double vds, bool vds_given,
                            double vgs, bool vgs_given,
                            double vbs, bool vbs_given) {
    if (vds_given) { inst_.BSIM4v5icVDS = vds; inst_.BSIM4v5icVDSGiven = 1; }
    if (vgs_given) { inst_.BSIM4v5icVGS = vgs; inst_.BSIM4v5icVGSGiven = 1; }
    if (vbs_given) { inst_.BSIM4v5icVBS = vbs; inst_.BSIM4v5icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 BSIM4v5acLoad (b4v5acld.c), translated by tools/ngspice_migrate
// into bsim4v5_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// ---------------------------------------------------------------------------
void BSIM4v5Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(BSIM4v5);
    bsim4v5::BSIM4v5acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM4v5);
}

void BSIM4v5Device::ac_stamp(const std::vector<double>& /*voltages*/,
                           NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — with acnqsMod, b4v5acld.c scales the intrinsic conductances
// and charge derivatives by 1/(1 + (omega*taunet)^2) and stamps omega*taunet
// terms, so the admittance is not linear in omega. The base G + jwC holds the
// omega = 1 split of ac_stamp(); it is replaced by BSIM4v5acLoad at this omega.
// ---------------------------------------------------------------------------
bool BSIM4v5Device::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                                std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (!state0_ || !inst_.BSIM4v5acnqsMod) return false;
    ucb_ac_stamp_exact(omega, ax,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — device-specific local truncation error for time stepping
//
// Mirrors ngspice's CKTterr() called from BSIM4v5trunc().  For each charge
// state variable we:
//   1. Compute a tolerance from the derivative (ccap = qcap+1) and the charge.
//   2. Build divided differences from the state ring buffer.
//   3. Estimate a suggested timestep using the LTE bound.
//   4. Return the minimum across all charge variables.
// ---------------------------------------------------------------------------
double BSIM4v5Device::compute_trunc(const IntegratorCtx& ctx,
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
    if (inst_.BSIM4v5rgateMod == 3)
        ckt_terr(state_base_ + 17, states, ctx, opts, dt_min);  // qgmid
    if (inst_.BSIM4v5rbodyMod) {
        ckt_terr(state_base_ + 19, states, ctx, opts, dt_min);  // qbs
        ckt_terr(state_base_ + 21, states, ctx, opts, dt_min);  // qbd
    }
    if (inst_.BSIM4v5trnqsMod)
        ckt_terr(state_base_ + 25, states, ctx, opts, dt_min);  // qcdump
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — post-simulation parameter query (ask/mask)
// ---------------------------------------------------------------------------
std::optional<double>
BSIM4v5Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    // b4v5ask.c scales currents, conductances, charges and capacitances by m.
    const double m = inst_.BSIM4v5m;

    // --- Operating-point parameters ---
    if (key == "gm")                        return inst_.BSIM4v5gm * m;
    if (key == "gds")                       return inst_.BSIM4v5gds * m;
    if (key == "gmbs")                      return inst_.BSIM4v5gmbs * m;
    if (key == "vth" || key == "von")       return inst_.BSIM4v5von;
    if (key == "vdsat")                     return inst_.BSIM4v5vdsat;
    if (key == "id" || key == "cd")         return inst_.BSIM4v5cd * m;
    if (key == "ibs" || key == "cbs")       return inst_.BSIM4v5cbs * m;
    if (key == "ibd" || key == "cbd")       return inst_.BSIM4v5cbd * m;
    if (key == "gbd")                       return inst_.BSIM4v5gbd * m;
    if (key == "gbs")                       return inst_.BSIM4v5gbs * m;

    // --- Capacitances ---
    if (key == "cgg")                       return inst_.BSIM4v5cggb * m;
    if (key == "cgd")                       return inst_.BSIM4v5cgdb * m;
    if (key == "cgs")                       return inst_.BSIM4v5cgsb * m;
    if (key == "cdg")                       return inst_.BSIM4v5cdgb * m;
    if (key == "cdd")                       return inst_.BSIM4v5cddb * m;
    if (key == "cds")                       return inst_.BSIM4v5cdsb * m;

    // --- Charges ---
    if (key == "qg")                        return inst_.BSIM4v5qgate * m;
    if (key == "qd")                        return inst_.BSIM4v5qdrn * m;
    if (key == "qb")                        return inst_.BSIM4v5qbulk * m;
    if (key == "qs")                        return inst_.BSIM4v5qsrc * m;

    // --- Junction capacitances ---
    if (key == "capbd")                     return inst_.BSIM4v5capbd * m;
    if (key == "capbs")                     return inst_.BSIM4v5capbs * m;

    // --- Terminal voltages from state vector (offsets 0-3) ---
    if (state0_ && state_base_ >= 0) {
        if (key == "vbd")                   return state0_[state_base_ + 0];
        if (key == "vbs")                   return state0_[state_base_ + 1];
        if (key == "vgs")                   return state0_[state_base_ + 2];
        if (key == "vds")                   return state0_[state_base_ + 3];
    }

    // --- Geometry (no multiplier) ---
    if (key == "w")                         return inst_.BSIM4v5w;
    if (key == "l")                         return inst_.BSIM4v5l;
    if (key == "nf")                        return inst_.BSIM4v5nf;
    if (key == "m")                         return inst_.BSIM4v5m;

    return std::nullopt;  // unrecognized parameter
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 b4v5noi.c (BSIM4v5noise, N_CALC / N_DENS),
// translated line for line.
//
// bsim4v5_noise_eval evaluates every density the way BSIM4v5noise does,
// without guards that 47 does not have: THERMNOISE at CKTtemp, SHOTNOISE
// 2q|I| and the flicker source as the N_GAIN-scaled factor.
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

// WDL: 1/f noise model has been smoothed out and enhanced with
// bulk charge effect as well as physical N* equ. and necessary
// conversion into the SI unit system.
double Eval1ovFNoise(double Vds, const BSIM4v5Model *model,
                     const BSIM4v5Instance *here, double freq, double temp)
{
    const bsim4v5SizeDependParam *pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl, Leff, Leffsq;
    double T0=0.0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    pParam = here->pParam;
    cd = fabs(here->BSIM4v5cd);
    Leff = pParam->BSIM4v5leff - 2.0 * model->BSIM4v5lintnoi;
    Leffsq = Leff * Leff;
    esat = 2.0 * here->BSIM4v5vsattemp / here->BSIM4v5ueff;
    if(model->BSIM4v5em<=0.0) DelClm = 0.0; /* flicker noise modified -JX  */
    else {
            T0 = ((((Vds - here->BSIM4v5Vdseff) / pParam->BSIM4v5litl)
                       + model->BSIM4v5em) / esat);
            DelClm = pParam->BSIM4v5litl * log (std::max(T0, N_MINLOG));
            if (DelClm < 0.0)        DelClm = 0.0;  /* bugfix */
    }
    EffFreq = pow(freq, model->BSIM4v5ef);
    T1 = CHARGE_Q * CHARGE_Q * BOLTZMANN * cd * temp * here->BSIM4v5ueff;
    T2 = 1.0e10 * EffFreq * here->BSIM4v5Abulk * model->BSIM4v5coxe * Leffsq;
    N0 = model->BSIM4v5coxe * here->BSIM4v5Vgsteff / CHARGE_Q;
    Nl = model->BSIM4v5coxe * here->BSIM4v5Vgsteff
       * (1.0 - here->BSIM4v5AbovVgst2Vtm * here->BSIM4v5Vdseff) / CHARGE_Q;

    T3 = model->BSIM4v5oxideTrapDensityA
       * log(std::max(((N0 + here->BSIM4v5nstar) / (Nl + here->BSIM4v5nstar)), N_MINLOG));
    T4 = model->BSIM4v5oxideTrapDensityB * (N0 - Nl);
    T5 = model->BSIM4v5oxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = BOLTZMANN * temp * cd * cd;
    T7 = 1.0e10 * EffFreq * Leffsq * pParam->BSIM4v5weff * here->BSIM4v5nf;
    T8 = model->BSIM4v5oxideTrapDensityA + model->BSIM4v5oxideTrapDensityB * Nl
       + model->BSIM4v5oxideTrapDensityC * Nl * Nl;
    T9 = (Nl + here->BSIM4v5nstar) * (Nl + here->BSIM4v5nstar);
    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;
    return Ssi;
}

// One instance of BSIM4v5noise N_DENS. `params` receive the NevalSrc
// arguments (conductance, current or flicker factor); the caller turns them
// into densities.
void bsim4v5_noise_eval(const BSIM4v5Model *model, const BSIM4v5Instance *here,
                        const double *state0, double freq, double CKTtemp,
                        std::vector<Device::NoiseSource> &sources)
{
    const bsim4v5SizeDependParam *pParam = here->pParam;
    double T0, T1, T2, T5, T10, T11;
    double Vds, Ssi, Swi;
    double tmp=0.0, gdpr, gspr, npart_theta=0.0, npart_beta=0.0, igsquare, bodymode;
    const double m = here->BSIM4v5m;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double twoq = 2.0 * CHARGE_Q;

    const int32_t dNodePrime = ucb_to_neo(here->BSIM4v5dNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->BSIM4v5sNodePrime);
    const int32_t dNode      = ucb_to_neo(here->BSIM4v5dNode);
    const int32_t sNode      = ucb_to_neo(here->BSIM4v5sNode);
    const int32_t gNodePrime = ucb_to_neo(here->BSIM4v5gNodePrime);
    const int32_t gNodeExt   = ucb_to_neo(here->BSIM4v5gNodeExt);
    const int32_t gNodeMid   = ucb_to_neo(here->BSIM4v5gNodeMid);
    const int32_t bNodePrime = ucb_to_neo(here->BSIM4v5bNodePrime);
    const int32_t bNode      = ucb_to_neo(here->BSIM4v5bNode);
    const int32_t sbNode     = ucb_to_neo(here->BSIM4v5sbNode);
    const int32_t dbNode     = ucb_to_neo(here->BSIM4v5dbNode);

    auto therm = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, fourkT * param});
    };
    auto shot = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, twoq * fabs(param)});
    };

    if (model->BSIM4v5tnoiMod == 0)
    {   if (model->BSIM4v5rdsMod == 0)
        {   gspr = here->BSIM4v5sourceConductance;
            gdpr = here->BSIM4v5drainConductance;
            if (here->BSIM4v5grdsw > 0.0)
                tmp = 1.0 / here->BSIM4v5grdsw; /* tmp used below */
            else
                tmp = 0.0;
        }
        else
        {   gspr = here->BSIM4v5gstot;
            gdpr = here->BSIM4v5gdtot;
            tmp = 0.0;
        }
    }
    else
    {   T5 = here->BSIM4v5Vgsteff / here->BSIM4v5EsatL;
        T5 *= T5;
        npart_beta = model->BSIM4v5rnoia * (1.0 + T5
                   * model->BSIM4v5tnoia * pParam->BSIM4v5leff);
        npart_theta = model->BSIM4v5rnoib * (1.0 + T5
                    * model->BSIM4v5tnoib * pParam->BSIM4v5leff);

        if (model->BSIM4v5rdsMod == 0)
        {   gspr = here->BSIM4v5sourceConductance;
            gdpr = here->BSIM4v5drainConductance;
        }
        else
        {   gspr = here->BSIM4v5gstot;
            gdpr = here->BSIM4v5gdtot;
        }

        if (state0[here->BSIM4v5vds] >= 0.0)
            gspr = gspr / (1.0 + npart_theta * npart_theta * gspr
                 / here->BSIM4v5IdovVds);  /* bugfix */
        else
            gdpr = gdpr / (1.0 + npart_theta * npart_theta * gdpr
                 / here->BSIM4v5IdovVds);
    }

    therm(dNodePrime, dNode, gdpr * m);
    therm(sNodePrime, sNode, gspr * m);

    if ((here->BSIM4v5rgateMod == 1) || (here->BSIM4v5rgateMod == 2))
    {   therm(gNodePrime, gNodeExt, here->BSIM4v5grgeltd * m);
    }
    else if (here->BSIM4v5rgateMod == 3)
    {   therm(gNodeMid, gNodeExt, here->BSIM4v5grgeltd * m);
    }

    bodymode = 5;
    if (here->BSIM4v5rbodyMod == 2)
    {   if( ( !model->BSIM4v5rbps0Given) ||
          ( !model->BSIM4v5rbpd0Given) )
            bodymode = 1;
        else
        if( (!model->BSIM4v5rbsbx0Given && !model->BSIM4v5rbsby0Given) ||
            (!model->BSIM4v5rbdbx0Given && !model->BSIM4v5rbdby0Given) )
            bodymode = 3;
    }

    if (here->BSIM4v5rbodyMod)
    {
      if(bodymode == 5)
        {
          therm(bNodePrime, sbNode, here->BSIM4v5grbps * m);
          therm(bNodePrime, dbNode, here->BSIM4v5grbpd * m);
          therm(bNodePrime, bNode, here->BSIM4v5grbpb * m);
          therm(bNode, sbNode, here->BSIM4v5grbsb * m);
          therm(bNode, dbNode, here->BSIM4v5grbdb * m);
        }
      if(bodymode == 3)
        {
          therm(bNodePrime, sbNode, here->BSIM4v5grbps * m);
          therm(bNodePrime, dbNode, here->BSIM4v5grbpd * m);
          therm(bNodePrime, bNode, here->BSIM4v5grbpb * m);
        }
      if(bodymode == 1)
        {
          therm(bNodePrime, bNode, here->BSIM4v5grbpb * m);
        }
    }

    switch(model->BSIM4v5tnoiMod)
    {  case 0:
            T0 = here->BSIM4v5ueff * fabs(here->BSIM4v5qinv);
            T1 = T0 * tmp + pParam->BSIM4v5leff
               * pParam->BSIM4v5leff;
            therm(dNodePrime, sNodePrime,
                  m * (T0 / T1) * model->BSIM4v5ntnoi);
            break;
       case 1:
            T0 = here->BSIM4v5gm + here->BSIM4v5gmbs + here->BSIM4v5gds;
            T0 *= T0;
            igsquare = npart_theta * npart_theta * T0 / here->BSIM4v5IdovVds;
            T1 = npart_beta * (here->BSIM4v5gm
               + here->BSIM4v5gmbs) + here->BSIM4v5gds;
            T2 = T1 * T1 / here->BSIM4v5IdovVds;
            therm(dNodePrime, sNodePrime, m * (T2 - igsquare));
            break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch(model->BSIM4v5fnoiMod)
    {  case 0:
            flicker *= m * model->BSIM4v5kf
                  * exp(model->BSIM4v5af
                  * log(std::max(fabs(here->BSIM4v5cd),
                  N_MINLOG)))
                  / (pow(freq, model->BSIM4v5ef)
                  * pParam->BSIM4v5leff
                  * pParam->BSIM4v5leff
                  * model->BSIM4v5coxe);
            break;
       case 1:
            Vds = state0[here->BSIM4v5vds];
            if (Vds < 0.0)
                Vds = -Vds;

            Ssi = Eval1ovFNoise(Vds, model, here,
                freq, CKTtemp);
            T10 = model->BSIM4v5oxideTrapDensityA
                * BOLTZMANN * CKTtemp;
            T11 = pParam->BSIM4v5weff * here->BSIM4v5nf * pParam->BSIM4v5leff
                * pow(freq, model->BSIM4v5ef) * 1.0e10
                * here->BSIM4v5nstar * here->BSIM4v5nstar;
            Swi = T10 / T11 * here->BSIM4v5cd
                * here->BSIM4v5cd;
            T1 = Swi + Ssi;
            if (T1 > 0.0)
                flicker *= m * (Ssi * Swi) / T1;
            else
                flicker *= 0.0;
            break;
    }
    sources.push_back({dNodePrime, sNodePrime, flicker});

    if(here->BSIM4v5mode >= 0) {  /* bugfix  */
        shot(gNodePrime, sNodePrime, m * (here->BSIM4v5Igs + here->BSIM4v5Igcs));
        shot(gNodePrime, dNodePrime, m * (here->BSIM4v5Igd + here->BSIM4v5Igcd));
    } else {
        shot(gNodePrime, sNodePrime, m * (here->BSIM4v5Igs + here->BSIM4v5Igcd));
        shot(gNodePrime, dNodePrime, m * (here->BSIM4v5Igd + here->BSIM4v5Igcs));
    }
    shot(gNodePrime, bNodePrime, m * here->BSIM4v5Igb);
}

} // namespace

std::vector<Device::NoiseSource>
BSIM4v5Device::noise_sources(double freq,
                              const std::vector<double>& /*dc_solution*/) const {
    if (!inst_.pParam || !state0_ || state_base_ < 0) return {};
    std::vector<NoiseSource> sources;
    sources.reserve(16);
    bsim4v5_noise_eval(model_, &inst_, state0_, freq, sim_temp_, sources);
    return sources;
}

// ---------------------------------------------------------------------------
// check_soa — ngspice 47 b4v5soachk.c (the first exceeded limit is reported)
// ---------------------------------------------------------------------------
Device::SoaResult
BSIM4v5Device::check_soa(const std::vector<double>& solution) const {
    if (!model_)
        return {};

    // b4v5soachk.c reads CKTrhsOld at the internal (prime) nodes.
    auto v = [&](int ucb) -> double {
        const int k = ucb - 1;
        return (k >= 0 && k < static_cast<int>(solution.size())) ? solution[k] : 0.0;
    };
    const BSIM4v5Model* model = model_;
    const double vgs = v(inst_.BSIM4v5gNodePrime) - v(inst_.BSIM4v5sNodePrime);
    const double vgd = v(inst_.BSIM4v5gNodePrime) - v(inst_.BSIM4v5dNodePrime);
    const double vgb = v(inst_.BSIM4v5gNodePrime) - v(inst_.BSIM4v5bNodePrime);
    const double vds = v(inst_.BSIM4v5dNodePrime) - v(inst_.BSIM4v5sNodePrime);
    const double vbs = v(inst_.BSIM4v5bNodePrime) - v(inst_.BSIM4v5sNodePrime);
    const double vbd = v(inst_.BSIM4v5bNodePrime) - v(inst_.BSIM4v5dNodePrime);
    const bool nmos = model->BSIM4v5type > 0;

    if (!model->BSIM4v5vgsrMaxGiven) {
        if (std::fabs(vgs) > model->BSIM4v5vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v5vgsMax};
        if (!model->BSIM4v5vgbMaxGiven) {
            if (std::fabs(vgb) > model->BSIM4v5vgsMax)
                return {false, "Vgb", vgb, model->BSIM4v5vgsMax};
        } else {
            if (std::fabs(vgb) > model->BSIM4v5vgbMax)
                return {false, "Vgb", vgb, model->BSIM4v5vgbMax};
        }
    } else if (nmos) {
        if (vgs > model->BSIM4v5vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v5vgsMax};
        if (-1 * vgs > model->BSIM4v5vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4v5vgsrMax};
    } else {
        if (vgs > model->BSIM4v5vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4v5vgsrMax};
        if (-1 * vgs > model->BSIM4v5vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v5vgsMax};
    }

    if (!model->BSIM4v5vgdrMaxGiven) {
        if (std::fabs(vgd) > model->BSIM4v5vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v5vgdMax};
    } else if (nmos) {
        if (vgd > model->BSIM4v5vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v5vgdMax};
        if (-1 * vgd > model->BSIM4v5vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4v5vgdrMax};
    } else {
        if (vgd > model->BSIM4v5vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4v5vgdrMax};
        if (-1 * vgd > model->BSIM4v5vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v5vgdMax};
    }

    if (std::fabs(vds) > model->BSIM4v5vdsMax)
        return {false, "Vds", vds, model->BSIM4v5vdsMax};

    if (!model->BSIM4v5vgbrMaxGiven) {
        if (std::fabs(vgb) > model->BSIM4v5vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v5vgbMax};
    } else if (nmos) {
        if (vgb > model->BSIM4v5vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v5vgbMax};
        if (-1 * vgb > model->BSIM4v5vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4v5vgbrMax};
    } else {
        if (vgb > model->BSIM4v5vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4v5vgbrMax};
        if (-1 * vgb > model->BSIM4v5vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v5vgbMax};
    }

    // Without vbs_max, 47 checks Vbs against vbd_max.
    const double vbs_max = model->BSIM4v5vbsMaxGiven ? model->BSIM4v5vbsMax
                                                     : model->BSIM4v5vbdMax;
    if (!model->BSIM4v5vbsrMaxGiven) {
        if (std::fabs(vbs) > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    } else if (nmos) {
        if (vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
        if (-1 * vbs > model->BSIM4v5vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4v5vbsrMax};
    } else {
        if (vbs > model->BSIM4v5vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4v5vbsrMax};
        if (-1 * vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    }

    if (!model->BSIM4v5vbdrMaxGiven) {
        if (std::fabs(vbd) > model->BSIM4v5vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v5vbdMax};
    } else if (nmos) {
        if (vbd > model->BSIM4v5vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v5vbdMax};
        if (-1 * vbd > model->BSIM4v5vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4v5vbdrMax};
    } else {
        if (vbd > model->BSIM4v5vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4v5vbdrMax};
        if (-1 * vbd > model->BSIM4v5vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v5vbdMax};
    }

    return {};
}

bool BSIM4v5Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim4v5::BSIM4v5pTable, bsim4v5::BSIM4v5pTSize, bsim4v5::BSIM4v5param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (BSIM4v5getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BSIM4v5Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(BSIM4v5);
    BSIM4v5getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM4v5);
}

} // namespace neospice
