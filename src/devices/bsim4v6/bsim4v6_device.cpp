#include "devices/bsim4v6/bsim4v6_device.hpp"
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
namespace neospice::bsim4v6 {
    int BSIM4v6setup(Shim::Matrix*, BSIM4v6Model*, Shim::Ckt*, int*);
    int BSIM4v6temp(BSIM4v6Model*, Shim::Ckt*);
    int BSIM4v6load(BSIM4v6Model*, Shim::Ckt*);
    int BSIM4v6convTest(BSIM4v6Model*, Shim::Ckt*);
    int BSIM4v6acLoad(BSIM4v6Model*, Shim::Ckt*);
}

namespace neospice::bsim4v6 {
    int BSIM4v6getic(BSIM4v6Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim4v6;

// ---------------------------------------------------------------------------
// BSIM4v6ModelCard destructor
// ---------------------------------------------------------------------------
BSIM4v6ModelCard::~BSIM4v6ModelCard() {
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
std::unique_ptr<BSIM4v6Device>
BSIM4v6Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM4v6ModelCard& shared_card) {
    std::unique_ptr<BSIM4v6Device> dev(new BSIM4v6Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.BSIM4v6name = dev->name().c_str();
    inst.BSIM4v6modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.BSIM4v6dNode = neo_to_ucb(n_d);
    inst.BSIM4v6gNodeExt = neo_to_ucb(n_g);
    inst.BSIM4v6sNode = neo_to_ucb(n_s);
    inst.BSIM4v6bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.BSIM4v6w = geom.W;
    inst.BSIM4v6wGiven = geom.wGiven ? 1 : 0;
    inst.BSIM4v6l = geom.L;
    inst.BSIM4v6lGiven = geom.lGiven ? 1 : 0;
    inst.BSIM4v6nf = geom.NF;
    inst.BSIM4v6nfGiven = 1;
    inst.BSIM4v6drainArea = geom.AD;
    inst.BSIM4v6drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.BSIM4v6sourceArea = geom.AS;
    inst.BSIM4v6sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.BSIM4v6drainPerimeter = geom.PD;
    inst.BSIM4v6drainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.BSIM4v6sourcePerimeter = geom.PS;
    inst.BSIM4v6sourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.BSIM4v6drainSquares = geom.NRD;
    inst.BSIM4v6drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.BSIM4v6sourceSquares = geom.NRS;
    inst.BSIM4v6sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.BSIM4v6sa = geom.SA;
    inst.BSIM4v6saGiven = (geom.SA != 0.0) ? 1 : 0;
    inst.BSIM4v6sb = geom.SB;
    inst.BSIM4v6sbGiven = (geom.SB != 0.0) ? 1 : 0;
    inst.BSIM4v6sd = geom.SD;
    inst.BSIM4v6sdGiven = (geom.SD != 0.0) ? 1 : 0;
    if (geom.M != 1.0) {
        inst.BSIM4v6m = geom.M;
        inst.BSIM4v6mGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.BSIM4v6nextInstance = shared_card.ucb.BSIM4v6instances;
    shared_card.ucb.BSIM4v6instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BSIM4v6Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            c.CKTnoiseAnalGiven = std::any_of(
                ckt.analyses.begin(), ckt.analyses.end(),
                [](const AnalysisCommand& a) { return std::holds_alternative<NoiseCmd>(a); });
            UCB_SPLICE_INSTANCE(BSIM4v6);
            int states = 0;
            int rc = BSIM4v6setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(BSIM4v6);
            return rc;
        },
        "BSIM4v6setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BSIM4v6Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BSIM4v6Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(BSIM4v6DPbpPtr);
    RESOLVE(BSIM4v6GPbpPtr);
    RESOLVE(BSIM4v6SPbpPtr);
    RESOLVE(BSIM4v6BPdpPtr);
    RESOLVE(BSIM4v6BPgpPtr);
    RESOLVE(BSIM4v6BPspPtr);
    RESOLVE(BSIM4v6BPbpPtr);
    RESOLVE(BSIM4v6DdPtr);
    RESOLVE(BSIM4v6GPgpPtr);
    RESOLVE(BSIM4v6SsPtr);
    RESOLVE(BSIM4v6DPdpPtr);
    RESOLVE(BSIM4v6SPspPtr);
    RESOLVE(BSIM4v6DdpPtr);
    RESOLVE(BSIM4v6GPdpPtr);
    RESOLVE(BSIM4v6GPspPtr);
    RESOLVE(BSIM4v6SspPtr);
    RESOLVE(BSIM4v6DPspPtr);
    RESOLVE(BSIM4v6DPdPtr);
    RESOLVE(BSIM4v6DPgpPtr);
    RESOLVE(BSIM4v6SPgpPtr);
    RESOLVE(BSIM4v6SPsPtr);
    RESOLVE(BSIM4v6SPdpPtr);
    RESOLVE(BSIM4v6QqPtr);
    RESOLVE(BSIM4v6QbpPtr);
    RESOLVE(BSIM4v6QdpPtr);
    RESOLVE(BSIM4v6QspPtr);
    RESOLVE(BSIM4v6QgpPtr);
    RESOLVE(BSIM4v6DPqPtr);
    RESOLVE(BSIM4v6SPqPtr);
    RESOLVE(BSIM4v6GPqPtr);
    RESOLVE(BSIM4v6GEgePtr);
    RESOLVE(BSIM4v6GEgpPtr);
    RESOLVE(BSIM4v6GPgePtr);
    RESOLVE(BSIM4v6GEdpPtr);
    RESOLVE(BSIM4v6GEspPtr);
    RESOLVE(BSIM4v6GEbpPtr);
    RESOLVE(BSIM4v6GMdpPtr);
    RESOLVE(BSIM4v6GMgpPtr);
    RESOLVE(BSIM4v6GMgmPtr);
    RESOLVE(BSIM4v6GMgePtr);
    RESOLVE(BSIM4v6GMspPtr);
    RESOLVE(BSIM4v6GMbpPtr);
    RESOLVE(BSIM4v6DPgmPtr);
    RESOLVE(BSIM4v6GPgmPtr);
    RESOLVE(BSIM4v6GEgmPtr);
    RESOLVE(BSIM4v6SPgmPtr);
    RESOLVE(BSIM4v6BPgmPtr);
    RESOLVE(BSIM4v6DPdbPtr);
    RESOLVE(BSIM4v6SPsbPtr);
    RESOLVE(BSIM4v6DBdpPtr);
    RESOLVE(BSIM4v6DBdbPtr);
    RESOLVE(BSIM4v6DBbpPtr);
    RESOLVE(BSIM4v6DBbPtr);
    RESOLVE(BSIM4v6BPdbPtr);
    RESOLVE(BSIM4v6BPbPtr);
    RESOLVE(BSIM4v6BPsbPtr);
    RESOLVE(BSIM4v6SBspPtr);
    RESOLVE(BSIM4v6SBbpPtr);
    RESOLVE(BSIM4v6SBbPtr);
    RESOLVE(BSIM4v6SBsbPtr);
    RESOLVE(BSIM4v6BdbPtr);
    RESOLVE(BSIM4v6BbpPtr);
    RESOLVE(BSIM4v6BsbPtr);
    RESOLVE(BSIM4v6BbPtr);
    RESOLVE(BSIM4v6DgpPtr);
    RESOLVE(BSIM4v6DspPtr);
    RESOLVE(BSIM4v6DbpPtr);
    RESOLVE(BSIM4v6SdpPtr);
    RESOLVE(BSIM4v6SgpPtr);
    RESOLVE(BSIM4v6SbpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BSIM4v6Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.BSIM4v6states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BSIM4v6Device::evaluate(const std::vector<double>& voltages,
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

    // First-call BSIM4v6temp.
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
            int rc = BSIM4v6temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("BSIM4v6temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    BSIM4v6Instance* saved_head      = model_->BSIM4v6instances;
    BSIM4v6Instance* saved_next_inst = inst_.BSIM4v6nextInstance;
    BSIM4v6Model*    saved_next_mod  = model_->BSIM4v6nextModel;
    model_->BSIM4v6instances  = &inst_;
    inst_.BSIM4v6nextInstance = nullptr;
    model_->BSIM4v6nextModel  = nullptr;
    int rc = BSIM4v6load(model_, &ckt);
    // ngspice 47 b4v6cvtest.c (BSIM4v6convTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = BSIM4v6convTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->BSIM4v6instances  = saved_head;
    inst_.BSIM4v6nextInstance = saved_next_inst;
    model_->BSIM4v6nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("BSIM4v6load/BSIM4v6convTest failed with rc=" + std::to_string(rc));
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
bool BSIM4v6Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void BSIM4v6Device::set_ic(double vds, bool vds_given,
                            double vgs, bool vgs_given,
                            double vbs, bool vbs_given) {
    if (vds_given) { inst_.BSIM4v6icVDS = vds; inst_.BSIM4v6icVDSGiven = 1; }
    if (vgs_given) { inst_.BSIM4v6icVGS = vgs; inst_.BSIM4v6icVGSGiven = 1; }
    if (vbs_given) { inst_.BSIM4v6icVBS = vbs; inst_.BSIM4v6icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 BSIM4v6acLoad (b4v6acld.c), translated by tools/ngspice_migrate
// into bsim4v6_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// ---------------------------------------------------------------------------
void BSIM4v6Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(BSIM4v6);
    bsim4v6::BSIM4v6acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM4v6);
}

void BSIM4v6Device::ac_stamp(const std::vector<double>& /*voltages*/,
                           NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — with acnqsMod, b4v6acld.c scales the intrinsic conductances
// and charge derivatives by 1/(1 + (omega*taunet)^2) and stamps omega*taunet
// terms, so the admittance is not linear in omega. The base G + jwC holds the
// omega = 1 split of ac_stamp(); it is replaced by BSIM4v6acLoad at this omega.
// ---------------------------------------------------------------------------
bool BSIM4v6Device::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                                std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (!state0_ || !inst_.BSIM4v6acnqsMod) return false;
    ucb_ac_stamp_exact(omega, ax,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — device-specific local truncation error for time stepping
//
// Mirrors ngspice's CKTterr() called from BSIM4v6trunc().  For each charge
// state variable we:
//   1. Compute a tolerance from the derivative (ccap = qcap+1) and the charge.
//   2. Build divided differences from the state ring buffer.
//   3. Estimate a suggested timestep using the LTE bound.
//   4. Return the minimum across all charge variables.
// ---------------------------------------------------------------------------
double BSIM4v6Device::compute_trunc(const IntegratorCtx& ctx,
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
    if (inst_.BSIM4v6rgateMod == 3)
        ckt_terr(state_base_ + 17, states, ctx, opts, dt_min);  // qgmid
    if (inst_.BSIM4v6rbodyMod) {
        ckt_terr(state_base_ + 19, states, ctx, opts, dt_min);  // qbs
        ckt_terr(state_base_ + 21, states, ctx, opts, dt_min);  // qbd
    }
    if (inst_.BSIM4v6trnqsMod)
        ckt_terr(state_base_ + 25, states, ctx, opts, dt_min);  // qcdump
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — post-simulation parameter query (ask/mask)
// ---------------------------------------------------------------------------
std::optional<double>
BSIM4v6Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    // b4v6ask.c scales currents, conductances, charges and capacitances by m.
    const double m = inst_.BSIM4v6m;

    // --- Operating-point parameters ---
    if (key == "gm")                        return inst_.BSIM4v6gm * m;
    if (key == "gds")                       return inst_.BSIM4v6gds * m;
    if (key == "gmbs")                      return inst_.BSIM4v6gmbs * m;
    if (key == "vth" || key == "von")       return inst_.BSIM4v6von;
    if (key == "vdsat")                     return inst_.BSIM4v6vdsat;
    if (key == "id" || key == "cd")         return inst_.BSIM4v6cd * m;
    if (key == "ibs" || key == "cbs")       return inst_.BSIM4v6cbs * m;
    if (key == "ibd" || key == "cbd")       return inst_.BSIM4v6cbd * m;
    if (key == "gbd")                       return inst_.BSIM4v6gbd * m;
    if (key == "gbs")                       return inst_.BSIM4v6gbs * m;

    // --- Capacitances ---
    if (key == "cgg")                       return inst_.BSIM4v6cggb * m;
    if (key == "cgd")                       return inst_.BSIM4v6cgdb * m;
    if (key == "cgs")                       return inst_.BSIM4v6cgsb * m;
    if (key == "cdg")                       return inst_.BSIM4v6cdgb * m;
    if (key == "cdd")                       return inst_.BSIM4v6cddb * m;
    if (key == "cds")                       return inst_.BSIM4v6cdsb * m;

    // --- Charges ---
    if (key == "qg")                        return inst_.BSIM4v6qgate * m;
    if (key == "qd")                        return inst_.BSIM4v6qdrn * m;
    if (key == "qb")                        return inst_.BSIM4v6qbulk * m;
    if (key == "qs")                        return inst_.BSIM4v6qsrc * m;

    // --- Junction capacitances ---
    if (key == "capbd")                     return inst_.BSIM4v6capbd * m;
    if (key == "capbs")                     return inst_.BSIM4v6capbs * m;

    // --- Terminal voltages from state vector (offsets 0-3) ---
    if (state0_ && state_base_ >= 0) {
        if (key == "vbd")                   return state0_[state_base_ + 0];
        if (key == "vbs")                   return state0_[state_base_ + 1];
        if (key == "vgs")                   return state0_[state_base_ + 2];
        if (key == "vds")                   return state0_[state_base_ + 3];
    }

    // --- Geometry (no multiplier) ---
    if (key == "w")                         return inst_.BSIM4v6w;
    if (key == "l")                         return inst_.BSIM4v6l;
    if (key == "nf")                        return inst_.BSIM4v6nf;
    if (key == "m")                         return inst_.BSIM4v6m;

    return std::nullopt;  // unrecognized parameter
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 b4v6noi.c (BSIM4v6noise, N_CALC / N_DENS),
// translated line for line.
//
// bsim4v6_noise_eval evaluates every density the way BSIM4v6noise does,
// without guards that 47 does not have: THERMNOISE at CKTtemp, SHOTNOISE
// 2q|I| and the flicker source as the N_GAIN-scaled factor.
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

// WDL: 1/f noise model has been smoothed out and enhanced with
// bulk charge effect as well as physical N* equ. and necessary
// conversion into the SI unit system.
double Eval1ovFNoise(double Vds, const BSIM4v6Model *model,
                     const BSIM4v6Instance *here, double freq, double temp)
{
    const bsim4v6SizeDependParam *pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl, Leff, Leffsq;
    double T0=0.0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    pParam = here->pParam;
    cd = fabs(here->BSIM4v6cd);
    Leff = pParam->BSIM4v6leff - 2.0 * model->BSIM4v6lintnoi;
    Leffsq = Leff * Leff;
    esat = 2.0 * here->BSIM4v6vsattemp / here->BSIM4v6ueff;
    if(model->BSIM4v6em<=0.0) DelClm = 0.0; /* flicker noise modified -JX  */
    else {
            T0 = ((((Vds - here->BSIM4v6Vdseff) / pParam->BSIM4v6litl)
                       + model->BSIM4v6em) / esat);
            DelClm = pParam->BSIM4v6litl * log (std::max(T0, N_MINLOG));
            if (DelClm < 0.0)        DelClm = 0.0;  /* bugfix */
    }
    EffFreq = pow(freq, model->BSIM4v6ef);
    T1 = CHARGE_Q * CHARGE_Q * BOLTZMANN * cd * temp * here->BSIM4v6ueff;
    T2 = 1.0e10 * EffFreq * here->BSIM4v6Abulk * model->BSIM4v6coxe * Leffsq;
    N0 = model->BSIM4v6coxe * here->BSIM4v6Vgsteff / CHARGE_Q;
    Nl = model->BSIM4v6coxe * here->BSIM4v6Vgsteff
       * (1.0 - here->BSIM4v6AbovVgst2Vtm * here->BSIM4v6Vdseff) / CHARGE_Q;

    T3 = model->BSIM4v6oxideTrapDensityA
       * log(std::max(((N0 + here->BSIM4v6nstar) / (Nl + here->BSIM4v6nstar)), N_MINLOG));
    T4 = model->BSIM4v6oxideTrapDensityB * (N0 - Nl);
    T5 = model->BSIM4v6oxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = BOLTZMANN * temp * cd * cd;
    T7 = 1.0e10 * EffFreq * Leffsq * pParam->BSIM4v6weff * here->BSIM4v6nf;
    T8 = model->BSIM4v6oxideTrapDensityA + model->BSIM4v6oxideTrapDensityB * Nl
       + model->BSIM4v6oxideTrapDensityC * Nl * Nl;
    T9 = (Nl + here->BSIM4v6nstar) * (Nl + here->BSIM4v6nstar);
    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;
    return Ssi;
}

// One instance of BSIM4v6noise N_DENS. `params` receive the NevalSrc
// arguments (conductance, current or flicker factor); the caller turns them
// into densities.
void bsim4v6_noise_eval(const BSIM4v6Model *model, const BSIM4v6Instance *here,
                        const double *state0, double freq, double CKTtemp,
                        std::vector<Device::NoiseSource> &sources)
{
    const bsim4v6SizeDependParam *pParam = here->pParam;
    double T0, T1, T2, T5, T10, T11;
    double Vds, Ssi, Swi;
    double tmp=0.0, gdpr, gspr, npart_theta=0.0, npart_beta=0.0, igsquare, bodymode;
    const double m = here->BSIM4v6m;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double twoq = 2.0 * CHARGE_Q;

    const int32_t dNodePrime = ucb_to_neo(here->BSIM4v6dNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->BSIM4v6sNodePrime);
    const int32_t dNode      = ucb_to_neo(here->BSIM4v6dNode);
    const int32_t sNode      = ucb_to_neo(here->BSIM4v6sNode);
    const int32_t gNodePrime = ucb_to_neo(here->BSIM4v6gNodePrime);
    const int32_t gNodeExt   = ucb_to_neo(here->BSIM4v6gNodeExt);
    const int32_t gNodeMid   = ucb_to_neo(here->BSIM4v6gNodeMid);
    const int32_t bNodePrime = ucb_to_neo(here->BSIM4v6bNodePrime);
    const int32_t bNode      = ucb_to_neo(here->BSIM4v6bNode);
    const int32_t sbNode     = ucb_to_neo(here->BSIM4v6sbNode);
    const int32_t dbNode     = ucb_to_neo(here->BSIM4v6dbNode);

    auto therm = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, fourkT * param});
    };
    auto shot = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, twoq * fabs(param)});
    };

    if (model->BSIM4v6tnoiMod == 0)
    {   if (model->BSIM4v6rdsMod == 0)
        {   gspr = here->BSIM4v6sourceConductance;
            gdpr = here->BSIM4v6drainConductance;
            if (here->BSIM4v6grdsw > 0.0)
                tmp = 1.0 / here->BSIM4v6grdsw; /* tmp used below */
            else
                tmp = 0.0;
        }
        else
        {   gspr = here->BSIM4v6gstot;
            gdpr = here->BSIM4v6gdtot;
            tmp = 0.0;
        }
    }
    else
    {   T5 = here->BSIM4v6Vgsteff / here->BSIM4v6EsatL;
        T5 *= T5;
        npart_beta = model->BSIM4v6rnoia * (1.0 + T5
                   * model->BSIM4v6tnoia * pParam->BSIM4v6leff);
        npart_theta = model->BSIM4v6rnoib * (1.0 + T5
                    * model->BSIM4v6tnoib * pParam->BSIM4v6leff);
        if(npart_theta > 0.9)
           npart_theta = 0.9;
        if(npart_theta > 0.9 * npart_beta)
           npart_theta = 0.9 * npart_beta; //4.6.2

        if (model->BSIM4v6rdsMod == 0)
        {   gspr = here->BSIM4v6sourceConductance;
            gdpr = here->BSIM4v6drainConductance;
        }
        else
        {   gspr = here->BSIM4v6gstot;
            gdpr = here->BSIM4v6gdtot;
        }

        if (state0[here->BSIM4v6vds] >= 0.0)
            gspr = gspr * (1.0 + npart_theta * npart_theta * gspr
                 / here->BSIM4v6IdovVds);  /* bugfix */
        else
            gdpr = gdpr * (1.0 + npart_theta * npart_theta * gdpr
                 / here->BSIM4v6IdovVds);
    }

    therm(dNodePrime, dNode, gdpr * m);
    therm(sNodePrime, sNode, gspr * m);

    if (here->BSIM4v6rgateMod == 1)
    {   therm(gNodePrime, gNodeExt, here->BSIM4v6grgeltd * m);
    }
    else if (here->BSIM4v6rgateMod == 2)
    {
        T0 = 1.0 + here->BSIM4v6grgeltd / here->BSIM4v6gcrg;
        T1 = T0 * T0;
        therm(gNodePrime, gNodeExt, here->BSIM4v6grgeltd * m / T1);
    }
    else if (here->BSIM4v6rgateMod == 3)
    {   therm(gNodeMid, gNodeExt, here->BSIM4v6grgeltd * m);
    }

    bodymode = 5;
    if (here->BSIM4v6rbodyMod == 2)
    {   if( ( !model->BSIM4v6rbps0Given) ||
          ( !model->BSIM4v6rbpd0Given) )
            bodymode = 1;
        else
        if( (!model->BSIM4v6rbsbx0Given && !model->BSIM4v6rbsby0Given) ||
            (!model->BSIM4v6rbdbx0Given && !model->BSIM4v6rbdby0Given) )
            bodymode = 3;
    }

    if (here->BSIM4v6rbodyMod)
    {
      if(bodymode == 5)
        {
          therm(bNodePrime, sbNode, here->BSIM4v6grbps * m);
          therm(bNodePrime, dbNode, here->BSIM4v6grbpd * m);
          therm(bNodePrime, bNode, here->BSIM4v6grbpb * m);
          therm(bNode, sbNode, here->BSIM4v6grbsb * m);
          therm(bNode, dbNode, here->BSIM4v6grbdb * m);
        }
      if(bodymode == 3)
        {
          therm(bNodePrime, sbNode, here->BSIM4v6grbps * m);
          therm(bNodePrime, dbNode, here->BSIM4v6grbpd * m);
          therm(bNodePrime, bNode, here->BSIM4v6grbpb * m);
        }
      if(bodymode == 1)
        {
          therm(bNodePrime, bNode, here->BSIM4v6grbpb * m);
        }
    }

    switch(model->BSIM4v6tnoiMod)
    {  case 0:
            T0 = here->BSIM4v6ueff * fabs(here->BSIM4v6qinv);
            T1 = T0 * tmp + pParam->BSIM4v6leff
               * pParam->BSIM4v6leff;
            therm(dNodePrime, sNodePrime,
                  m * (T0 / T1) * model->BSIM4v6ntnoi);
            break;
       case 1:
            T0 = here->BSIM4v6gm + here->BSIM4v6gmbs + here->BSIM4v6gds;
            T0 *= T0;
            igsquare = npart_theta * npart_theta * T0 / here->BSIM4v6IdovVds;
            T1 = npart_beta * (here->BSIM4v6gm
               + here->BSIM4v6gmbs) + here->BSIM4v6gds;
            T2 = T1 * T1 / here->BSIM4v6IdovVds;
            therm(dNodePrime, sNodePrime, m * (T2 - igsquare));
            break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch(model->BSIM4v6fnoiMod)
    {  case 0:
            flicker *= m * model->BSIM4v6kf
                  * exp(model->BSIM4v6af
                  * log(std::max(fabs(here->BSIM4v6cd),
                  N_MINLOG)))
                  / (pow(freq, model->BSIM4v6ef)
                  * pParam->BSIM4v6leff
                  * pParam->BSIM4v6leff
                  * model->BSIM4v6coxe);
            break;
       case 1:
            Vds = state0[here->BSIM4v6vds];
            if (Vds < 0.0)
                Vds = -Vds;

            Ssi = Eval1ovFNoise(Vds, model, here,
                freq, CKTtemp);
            T10 = model->BSIM4v6oxideTrapDensityA
                * BOLTZMANN * CKTtemp;
            T11 = pParam->BSIM4v6weff * here->BSIM4v6nf * pParam->BSIM4v6leff
                * pow(freq, model->BSIM4v6ef) * 1.0e10
                * here->BSIM4v6nstar * here->BSIM4v6nstar;
            Swi = T10 / T11 * here->BSIM4v6cd
                * here->BSIM4v6cd;
            T1 = Swi + Ssi;
            if (T1 > 0.0)
                flicker *= m * (Ssi * Swi) / T1;
            else
                flicker *= 0.0;
            break;
    }
    sources.push_back({dNodePrime, sNodePrime, flicker});

    if(here->BSIM4v6mode >= 0) {  /* bugfix  */
        shot(gNodePrime, sNodePrime, m * (here->BSIM4v6Igs + here->BSIM4v6Igcs));
        shot(gNodePrime, dNodePrime, m * (here->BSIM4v6Igd + here->BSIM4v6Igcd));
    } else {
        shot(gNodePrime, sNodePrime, m * (here->BSIM4v6Igs + here->BSIM4v6Igcd));
        shot(gNodePrime, dNodePrime, m * (here->BSIM4v6Igd + here->BSIM4v6Igcs));
    }
    shot(gNodePrime, bNodePrime, m * here->BSIM4v6Igb);
}

} // namespace

std::vector<Device::NoiseSource>
BSIM4v6Device::noise_sources(double freq,
                              const std::vector<double>& /*dc_solution*/) const {
    if (!inst_.pParam || !state0_ || state_base_ < 0) return {};
    std::vector<NoiseSource> sources;
    sources.reserve(16);
    bsim4v6_noise_eval(model_, &inst_, state0_, freq, sim_temp_, sources);
    return sources;
}

// ---------------------------------------------------------------------------
// check_soa — ngspice 47 b4v6soachk.c (the first exceeded limit is reported)
// ---------------------------------------------------------------------------
Device::SoaResult
BSIM4v6Device::check_soa(const std::vector<double>& solution) const {
    if (!model_)
        return {};

    // b4v6soachk.c reads CKTrhsOld at the internal (prime) nodes.
    auto v = [&](int ucb) -> double {
        const int k = ucb - 1;
        return (k >= 0 && k < static_cast<int>(solution.size())) ? solution[k] : 0.0;
    };
    const BSIM4v6Model* model = model_;
    const double vgs = v(inst_.BSIM4v6gNodePrime) - v(inst_.BSIM4v6sNodePrime);
    const double vgd = v(inst_.BSIM4v6gNodePrime) - v(inst_.BSIM4v6dNodePrime);
    const double vgb = v(inst_.BSIM4v6gNodePrime) - v(inst_.BSIM4v6bNodePrime);
    const double vds = v(inst_.BSIM4v6dNodePrime) - v(inst_.BSIM4v6sNodePrime);
    const double vbs = v(inst_.BSIM4v6bNodePrime) - v(inst_.BSIM4v6sNodePrime);
    const double vbd = v(inst_.BSIM4v6bNodePrime) - v(inst_.BSIM4v6dNodePrime);
    const bool nmos = model->BSIM4v6type > 0;

    if (!model->BSIM4v6vgsrMaxGiven) {
        if (std::fabs(vgs) > model->BSIM4v6vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v6vgsMax};
        if (!model->BSIM4v6vgbMaxGiven) {
            if (std::fabs(vgb) > model->BSIM4v6vgsMax)
                return {false, "Vgb", vgb, model->BSIM4v6vgsMax};
        } else {
            if (std::fabs(vgb) > model->BSIM4v6vgbMax)
                return {false, "Vgb", vgb, model->BSIM4v6vgbMax};
        }
    } else if (nmos) {
        if (vgs > model->BSIM4v6vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v6vgsMax};
        if (-1 * vgs > model->BSIM4v6vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4v6vgsrMax};
    } else {
        if (vgs > model->BSIM4v6vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4v6vgsrMax};
        if (-1 * vgs > model->BSIM4v6vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v6vgsMax};
    }

    if (!model->BSIM4v6vgdrMaxGiven) {
        if (std::fabs(vgd) > model->BSIM4v6vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v6vgdMax};
    } else if (nmos) {
        if (vgd > model->BSIM4v6vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v6vgdMax};
        if (-1 * vgd > model->BSIM4v6vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4v6vgdrMax};
    } else {
        if (vgd > model->BSIM4v6vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4v6vgdrMax};
        if (-1 * vgd > model->BSIM4v6vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v6vgdMax};
    }

    if (std::fabs(vds) > model->BSIM4v6vdsMax)
        return {false, "Vds", vds, model->BSIM4v6vdsMax};

    if (!model->BSIM4v6vgbrMaxGiven) {
        if (std::fabs(vgb) > model->BSIM4v6vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v6vgbMax};
    } else if (nmos) {
        if (vgb > model->BSIM4v6vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v6vgbMax};
        if (-1 * vgb > model->BSIM4v6vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4v6vgbrMax};
    } else {
        if (vgb > model->BSIM4v6vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4v6vgbrMax};
        if (-1 * vgb > model->BSIM4v6vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v6vgbMax};
    }

    // Without vbs_max, 47 checks Vbs against vbd_max.
    const double vbs_max = model->BSIM4v6vbsMaxGiven ? model->BSIM4v6vbsMax
                                                     : model->BSIM4v6vbdMax;
    if (!model->BSIM4v6vbsrMaxGiven) {
        if (std::fabs(vbs) > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    } else if (nmos) {
        if (vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
        if (-1 * vbs > model->BSIM4v6vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4v6vbsrMax};
    } else {
        if (vbs > model->BSIM4v6vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4v6vbsrMax};
        if (-1 * vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    }

    if (!model->BSIM4v6vbdrMaxGiven) {
        if (std::fabs(vbd) > model->BSIM4v6vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v6vbdMax};
    } else if (nmos) {
        if (vbd > model->BSIM4v6vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v6vbdMax};
        if (-1 * vbd > model->BSIM4v6vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4v6vbdrMax};
    } else {
        if (vbd > model->BSIM4v6vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4v6vbdrMax};
        if (-1 * vbd > model->BSIM4v6vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v6vbdMax};
    }

    return {};
}

bool BSIM4v6Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim4v6::BSIM4v6pTable, bsim4v6::BSIM4v6pTSize, bsim4v6::BSIM4v6param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (BSIM4v6getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BSIM4v6Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(BSIM4v6);
    BSIM4v6getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM4v6);
}

} // namespace neospice
