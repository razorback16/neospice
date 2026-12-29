#include "devices/bsim3v1/bsim3v1_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::bsim3v1 {
    int BSIM3v1setup(Shim::Matrix*, BSIM3v1Model*, Shim::Ckt*, int*);
    int BSIM3v1temp(BSIM3v1Model*, Shim::Ckt*);
    int BSIM3v1load(BSIM3v1Model*, Shim::Ckt*);
    int BSIM3v1convTest(BSIM3v1Model*, Shim::Ckt*);
    int BSIM3v1acLoad(BSIM3v1Model*, Shim::Ckt*);
}

namespace neospice::bsim3v1 {
    int BSIM3v1getic(BSIM3v1Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim3v1;

// ---------------------------------------------------------------------------
// BSIM3v1ModelCard destructor
// ---------------------------------------------------------------------------
BSIM3v1ModelCard::~BSIM3v1ModelCard() {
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
std::unique_ptr<BSIM3v1Device>
BSIM3v1Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM3v1ModelCard& shared_card) {
    std::unique_ptr<BSIM3v1Device> dev(new BSIM3v1Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;
    dev->ngspice_type_ = shared_card.ngspice_type;

    auto& inst = dev->inst_;
    inst.BSIM3v1name = dev->name().c_str();
    inst.BSIM3v1modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.BSIM3v1dNode = neo_to_ucb(n_d);
    inst.BSIM3v1gNode = neo_to_ucb(n_g);
    inst.BSIM3v1sNode = neo_to_ucb(n_s);
    inst.BSIM3v1bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.BSIM3v1w = geom.W;
    inst.BSIM3v1wGiven = geom.wGiven ? 1 : 0;
    inst.BSIM3v1l = geom.L;
    inst.BSIM3v1lGiven = geom.lGiven ? 1 : 0;
    inst.BSIM3v1drainArea = geom.AD;
    inst.BSIM3v1drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.BSIM3v1sourceArea = geom.AS;
    inst.BSIM3v1sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.BSIM3v1drainPerimeter = geom.PD;
    inst.BSIM3v1drainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.BSIM3v1sourcePerimeter = geom.PS;
    inst.BSIM3v1sourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.BSIM3v1drainSquares = geom.NRD;
    inst.BSIM3v1drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.BSIM3v1sourceSquares = geom.NRS;
    inst.BSIM3v1sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    if (geom.M != 1.0) {
        inst.BSIM3v1m = geom.M;
        inst.BSIM3v1mGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.BSIM3v1nextInstance = shared_card.ucb.BSIM3v1instances;
    shared_card.ucb.BSIM3v1instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BSIM3v1Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(BSIM3v1);
            int states = 0;
            int rc = BSIM3v1setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(BSIM3v1);
            return rc;
        },
        "BSIM3v1setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BSIM3v1Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BSIM3v1Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(BSIM3v1DdPtr);
    RESOLVE(BSIM3v1GgPtr);
    RESOLVE(BSIM3v1SsPtr);
    RESOLVE(BSIM3v1BbPtr);
    RESOLVE(BSIM3v1DPdpPtr);
    RESOLVE(BSIM3v1SPspPtr);
    RESOLVE(BSIM3v1DdpPtr);
    RESOLVE(BSIM3v1GbPtr);
    RESOLVE(BSIM3v1GdpPtr);
    RESOLVE(BSIM3v1GspPtr);
    RESOLVE(BSIM3v1SspPtr);
    RESOLVE(BSIM3v1BdpPtr);
    RESOLVE(BSIM3v1BspPtr);
    RESOLVE(BSIM3v1DPspPtr);
    RESOLVE(BSIM3v1DPdPtr);
    RESOLVE(BSIM3v1BgPtr);
    RESOLVE(BSIM3v1DPgPtr);
    RESOLVE(BSIM3v1SPgPtr);
    RESOLVE(BSIM3v1SPsPtr);
    RESOLVE(BSIM3v1DPbPtr);
    RESOLVE(BSIM3v1SPbPtr);
    RESOLVE(BSIM3v1SPdpPtr);
    RESOLVE(BSIM3v1QqPtr);
    RESOLVE(BSIM3v1QdpPtr);
    RESOLVE(BSIM3v1QgPtr);
    RESOLVE(BSIM3v1QspPtr);
    RESOLVE(BSIM3v1QbPtr);
    RESOLVE(BSIM3v1DPqPtr);
    RESOLVE(BSIM3v1GqPtr);
    RESOLVE(BSIM3v1SPqPtr);
    RESOLVE(BSIM3v1BqPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BSIM3v1Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.BSIM3v1states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BSIM3v1Device::evaluate(const std::vector<double>& voltages,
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

    // First-call BSIM3v1temp.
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
            int rc = BSIM3v1temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("BSIM3v1temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    BSIM3v1Instance* saved_head      = model_->BSIM3v1instances;
    BSIM3v1Instance* saved_next_inst = inst_.BSIM3v1nextInstance;
    BSIM3v1Model*    saved_next_mod  = model_->BSIM3v1nextModel;
    model_->BSIM3v1instances  = &inst_;
    inst_.BSIM3v1nextInstance = nullptr;
    model_->BSIM3v1nextModel  = nullptr;
    int rc = BSIM3v1load(model_, &ckt);
    // ngspice 47 b3v1cvtest.c (BSIM3v1convTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = BSIM3v1convTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->BSIM3v1instances  = saved_head;
    inst_.BSIM3v1nextInstance = saved_next_inst;
    model_->BSIM3v1nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("BSIM3v1load/BSIM3v1convTest failed with rc=" + std::to_string(rc));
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
bool BSIM3v1Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void BSIM3v1Device::set_ic(double vds, bool vds_given,
                              double vgs, bool vgs_given,
                              double vbs, bool vbs_given) {
    if (vds_given) { inst_.BSIM3v1icVDS = vds; inst_.BSIM3v1icVDSGiven = 1; }
    if (vgs_given) { inst_.BSIM3v1icVGS = vgs; inst_.BSIM3v1icVGSGiven = 1; }
    if (vbs_given) { inst_.BSIM3v1icVBS = vbs; inst_.BSIM3v1icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// AC -- ngspice 47 BSIM3v1acLoad (b3v1acld.c), translated by
// tools/ngspice_migrate into bsim3v1_acld.cpp. ac_stamp() runs it at
// omega = 1: real parts into G and imaginary parts into C (see
// devices/ucb_ac_matrix.hpp). The admittance is linear in omega.
// ---------------------------------------------------------------------------
void BSIM3v1Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(BSIM3v1);
    bsim3v1::BSIM3v1acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM3v1);
}

void BSIM3v1Device::ac_stamp(const std::vector<double>& /*voltages*/,
                             NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc -- device-specific local truncation error
//
// BSIM3v1 charge state variables:
//   qb  at offset 4  (cqb at 5)
//   qg  at offset 6  (cqg at 7)
//   qd  at offset 8  (cqd at 9)
// ---------------------------------------------------------------------------
double BSIM3v1Device::compute_trunc(const IntegratorCtx& ctx,
                                      const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    static const int charge_offsets[] = {4, 6, 8};  // qb, qg, qd
    for (int rel : charge_offsets)
        ckt_terr(state_base_ + rel, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param -- post-simulation parameter query
// ---------------------------------------------------------------------------
std::optional<double>
BSIM3v1Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    // b3v1ask.c scales the currents and conductances by m. The instance
    // table (b3v1.c) lists only these output parameters.
    const double m = inst_.BSIM3v1m;

    if (key == "gm")                        return inst_.BSIM3v1gm * m;
    if (key == "gds")                       return inst_.BSIM3v1gds * m;
    if (key == "gmbs")                      return inst_.BSIM3v1gmbs * m;
    if (key == "vth")                       return inst_.BSIM3v1von;
    if (key == "vdsat")                     return inst_.BSIM3v1vdsat;
    if (key == "id")                        return inst_.BSIM3v1cd * m;

    // Terminal voltages from the state vector.
    if (state0_ && state_base_ >= 0) {
        if (key == "vbs")                   return state0_[state_base_ + 1];
        if (key == "vgs")                   return state0_[state_base_ + 2];
        if (key == "vds")                   return state0_[state_base_ + 3];
    }

    // Geometry (no multiplier).
    if (key == "w")                         return inst_.BSIM3v1w;
    if (key == "l")                         return inst_.BSIM3v1l;
    if (key == "m")                         return inst_.BSIM3v1m;
    if (key == "ad")                        return inst_.BSIM3v1drainArea;
    if (key == "as")                        return inst_.BSIM3v1sourceArea;
    if (key == "pd")                        return inst_.BSIM3v1drainPerimeter;
    if (key == "ps")                        return inst_.BSIM3v1sourcePerimeter;
    if (key == "nrd")                       return inst_.BSIM3v1drainSquares;
    if (key == "nrs")                       return inst_.BSIM3v1sourceSquares;

    return std::nullopt;  // not in the 47 instance table
}

// ---------------------------------------------------------------------------
// noise_sources -- ngspice 47 b3v1noi.c (BSIM3v1noise, N_CALC / N_DENS)
//
// Translated line for line. NevalSrc evaluates THERMNOISE at CKTtemp; the
// flicker source is the N_GAIN-scaled density. Unlike BSIM3v32, the multiplier
// m enters through cd, qinv and the weff of the flicker formulas.
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

double StrongInversionNoiseEval_b3(double vgs, double vds, const BSIM3v1Model *model,
                                   const BSIM3v1Instance *here, double freq, double temp)
{
    const bsim3v1SizeDependParam *pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl, Vgst;
    double T0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    pParam = here->pParam;
    cd = fabs(here->BSIM3v1cd) * here->BSIM3v1m;
    if (vds > here->BSIM3v1vdsat)
    {   esat = 2.0 * pParam->BSIM3v1vsattemp / here->BSIM3v1ueff;
        T0 = ((((vds - here->BSIM3v1vdsat) / pParam->BSIM3v1litl) + model->BSIM3v1em)
           / esat);
        DelClm = pParam->BSIM3v1litl * log (std::max(T0, N_MINLOG));
    }
    else
        DelClm = 0.0;
    EffFreq = pow(freq, model->BSIM3v1ef);
    T1 = CHARGE_Q * CHARGE_Q * 8.62e-5 * cd * temp * here->BSIM3v1ueff;
    T2 = 1.0e8 * EffFreq * model->BSIM3v1cox
       * pParam->BSIM3v1leff * pParam->BSIM3v1leff;
    Vgst = vgs - here->BSIM3v1von;
    N0 = model->BSIM3v1cox * Vgst / CHARGE_Q;
    if (N0 < 0.0)
        N0 = 0.0;
    Nl = model->BSIM3v1cox * (Vgst - std::min(vds, here->BSIM3v1vdsat)) / CHARGE_Q;
    if (Nl < 0.0)
        Nl = 0.0;

    T3 = model->BSIM3v1oxideTrapDensityA
       * log(std::max(((N0 + 2.0e14) / (Nl + 2.0e14)), N_MINLOG));
    T4 = model->BSIM3v1oxideTrapDensityB * (N0 - Nl);
    T5 = model->BSIM3v1oxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = 8.62e-5 * temp * cd * cd;
    T7 = 1.0e8 * EffFreq * pParam->BSIM3v1leff
       * pParam->BSIM3v1leff * pParam->BSIM3v1weff * here->BSIM3v1m;
    T8 = model->BSIM3v1oxideTrapDensityA + model->BSIM3v1oxideTrapDensityB * Nl
       + model->BSIM3v1oxideTrapDensityC * Nl * Nl;
    T9 = (Nl + 2.0e14) * (Nl + 2.0e14);

    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;
    return Ssi;
}

} // namespace

std::vector<Device::NoiseSource>
BSIM3v1Device::noise_sources(double freq,
                               const std::vector<double>& /*dc_solution*/) const {
    const BSIM3v1Model *model = model_;
    const BSIM3v1Instance *here = &inst_;
    const bsim3v1SizeDependParam *pParam = here->pParam;

    // Setup has not run yet.
    if (!pParam || !state0_ || state_base_ < 0) return {};

    const double CKTtemp = sim_temp_;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;  // NevalSrc THERMNOISE
    double vgs, vds, Slimit;
    double T1, T10, T11;
    double Ssi, Swi;

    const int32_t dp = ucb_to_neo(here->BSIM3v1dNodePrime);
    const int32_t sp = ucb_to_neo(here->BSIM3v1sNodePrime);
    const int32_t d  = ucb_to_neo(here->BSIM3v1dNode);
    const int32_t s  = ucb_to_neo(here->BSIM3v1sNode);

    std::vector<NoiseSource> sources;
    sources.reserve(4);

    /* .rd, .rs */
    sources.push_back({dp, d, fourkT * (here->BSIM3v1drainConductance * here->BSIM3v1m)});
    sources.push_back({sp, s, fourkT * (here->BSIM3v1sourceConductance * here->BSIM3v1m)});

    /* .id */
    switch( model->BSIM3v1noiMod )
    {  case 1:
       case 3:
            sources.push_back({dp, sp, fourkT *
                               (2.0 / 3.0 * fabs(here->BSIM3v1gm
                               + here->BSIM3v1gds
                               + here->BSIM3v1gmbs) * here->BSIM3v1m)});
            break;
       case 2:
       case 4:
            sources.push_back({dp, sp, fourkT *
                               (here->BSIM3v1ueff
                               * fabs((here->BSIM3v1qinv * here->BSIM3v1m)
                               / (pParam->BSIM3v1leff
                               * pParam->BSIM3v1leff)))});
            break;
       // 47 has no other case and leaves the .id density unset.
    }

    /* .1overf: the N_GAIN density times the factor below */
    double flicker = 1.0;
    switch( model->BSIM3v1noiMod )
    {  case 1:
       case 4:
            flicker *= model->BSIM3v1kf
                  * exp(model->BSIM3v1af
                  * log(std::max(fabs(here->BSIM3v1cd * here->BSIM3v1m),
                  N_MINLOG)))
                  / (pow(freq, model->BSIM3v1ef)
                  * pParam->BSIM3v1leff
                  * pParam->BSIM3v1leff
                  * model->BSIM3v1cox);
            break;
       case 2:
       case 3:
            vgs = state0_[here->BSIM3v1vgs];
            vds = state0_[here->BSIM3v1vds];
            if (vds < 0.0)
            {   vds = -vds;
                vgs = vgs + vds;
            }
            if (vgs >= here->BSIM3v1von + 0.1)
            {   Ssi = StrongInversionNoiseEval_b3(vgs, vds, model, here, freq, CKTtemp);
                flicker *= Ssi;
            }
            else
            {   T10 = model->BSIM3v1oxideTrapDensityA
                    * 8.62e-5 * CKTtemp;
                T11 = pParam->BSIM3v1weff * here->BSIM3v1m
                    * pParam->BSIM3v1leff
                    * pow(freq, model->BSIM3v1ef)
                    * 4.0e36;
                Swi = T10 / T11 * here->BSIM3v1cd * here->BSIM3v1m
                    * here->BSIM3v1cd * here->BSIM3v1m;
                Slimit = StrongInversionNoiseEval_b3(
                         here->BSIM3v1von + 0.1, vds, model,
                         here, freq, CKTtemp);
                T1 = Swi + Slimit;
                if (T1 > 0.0)
                    flicker *= (Slimit * Swi) / T1;
                else
                    flicker *= 0.0;
            }
            break;
    }
    sources.push_back({dp, sp, flicker});

    return sources;
}

bool BSIM3v1Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim3v1::BSIM3v1pTable, bsim3v1::BSIM3v1pTSize, bsim3v1::BSIM3v1param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (BSIM3v1getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BSIM3v1Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(BSIM3v1);
    BSIM3v1getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM3v1);
}

} // namespace neospice
