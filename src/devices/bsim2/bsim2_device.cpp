#include "devices/bsim2/bsim2_device.hpp"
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
namespace neospice::bsim2 {
    int B2setup(Shim::Matrix*, B2Model*, Shim::Ckt*, int*);
    int B2temp(B2Model*, Shim::Ckt*);
    int B2load(B2Model*, Shim::Ckt*);
    int B2convTest(B2Model*, Shim::Ckt*);
    int B2acLoad(B2Model*, Shim::Ckt*);
}

namespace neospice::bsim2 {
    int B2getic(B2Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim2;

// ---------------------------------------------------------------------------
// BSIM2ModelCard destructor
// ---------------------------------------------------------------------------
BSIM2ModelCard::~BSIM2ModelCard() {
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
std::unique_ptr<BSIM2Device>
BSIM2Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM2ModelCard& shared_card) {
    std::unique_ptr<BSIM2Device> dev(new BSIM2Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.B2name = dev->name().c_str();
    inst.B2modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.B2dNode = neo_to_ucb(n_d);
    inst.B2gNode = neo_to_ucb(n_g);
    inst.B2sNode = neo_to_ucb(n_s);
    inst.B2bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.B2w = geom.W;
    inst.B2wGiven = geom.wGiven ? 1 : 0;
    inst.B2l = geom.L;
    inst.B2lGiven = geom.lGiven ? 1 : 0;
    inst.B2drainArea = geom.AD;
    inst.B2drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.B2sourceArea = geom.AS;
    inst.B2sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.B2drainPerimeter = geom.PD;
    inst.B2drainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.B2sourcePerimeter = geom.PS;
    inst.B2sourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.B2drainSquares = geom.NRD;
    inst.B2drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.B2sourceSquares = geom.NRS;
    inst.B2sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    if (geom.M != 1.0) {
        inst.B2m = geom.M;
        inst.B2mGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.B2nextInstance = shared_card.ucb.B2instances;
    shared_card.ucb.B2instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BSIM2Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(B2);
            int states = 0;
            int rc = B2setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(B2);
            return rc;
        },
        "B2setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BSIM2Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BSIM2Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(B2DdPtr);
    RESOLVE(B2GgPtr);
    RESOLVE(B2SsPtr);
    RESOLVE(B2BbPtr);
    RESOLVE(B2DPdpPtr);
    RESOLVE(B2SPspPtr);
    RESOLVE(B2DdpPtr);
    RESOLVE(B2GbPtr);
    RESOLVE(B2GdpPtr);
    RESOLVE(B2GspPtr);
    RESOLVE(B2SspPtr);
    RESOLVE(B2BdpPtr);
    RESOLVE(B2BspPtr);
    RESOLVE(B2DPspPtr);
    RESOLVE(B2DPdPtr);
    RESOLVE(B2BgPtr);
    RESOLVE(B2DPgPtr);
    RESOLVE(B2SPgPtr);
    RESOLVE(B2SPsPtr);
    RESOLVE(B2DPbPtr);
    RESOLVE(B2SPbPtr);
    RESOLVE(B2SPdpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BSIM2Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.B2states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BSIM2Device::evaluate(const std::vector<double>& voltages,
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

    // First-call B2temp: the temperature routine runs over the whole shared
    // model once, as CKTtemp does. It frees and rebuilds the model's list of
    // size-dependent parameters.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = B2temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("B2temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    B2Instance* saved_head      = model_->B2instances;
    B2Instance* saved_next_inst = inst_.B2nextInstance;
    B2Model*    saved_next_mod  = model_->B2nextModel;
    model_->B2instances  = &inst_;
    inst_.B2nextInstance = nullptr;
    model_->B2nextModel  = nullptr;
    int rc = B2load(model_, &ckt);
    // ngspice 47 b3v0cvtest.c (B2convTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = B2convTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->B2instances  = saved_head;
    inst_.B2nextInstance = saved_next_inst;
    model_->B2nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("B2load/B2convTest failed with rc=" + std::to_string(rc));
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
bool BSIM2Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// AC -- ngspice 47 B2acLoad (b2acld.c), translated by
// tools/ngspice_migrate into bsim2_acld.cpp. ac_stamp() runs it at
// omega = 1: real parts into G and imaginary parts into C (see
// devices/ucb_ac_matrix.hpp). The admittance is linear in omega.
// ---------------------------------------------------------------------------
void BSIM2Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(B2);
    bsim2::B2acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B2);
}

void BSIM2Device::ac_stamp(const std::vector<double>& /*voltages*/,
                             NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc -- ngspice 47 B2trunc (b2trunc.c): CKTterr on the bulk, gate
// and drain charges, in that order.
//
// BSIM2 charge state variables:
//   qb  at offset 12 (iqb at 13)
//   qg  at offset 14 (iqg at 15)
//   qd  at offset 16 (iqd at 17)
// ---------------------------------------------------------------------------
double BSIM2Device::compute_trunc(const IntegratorCtx& ctx,
                                  const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    static const int charge_offsets[] = {12, 14, 16};  // qb, qg, qd
    for (int rel : charge_offsets)
        ckt_terr(state_base_ + rel, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param -- ngspice 47 B2ask (b2ask.c), reached through the instance
// table in b2.c. The table lists the input parameters only, so `gm`, `id`
// and the like are not queryable; `vds`, `vgs` and `vbs` are the initial
// conditions (BSIM2_IC_VDS, ...), not the operating point. The multiplier
// scales w, as, ad, ps, pd, nrs and nrd.
// ---------------------------------------------------------------------------
std::optional<double>
BSIM2Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.B2m;

    if (key == "l")   return inst_.B2l;
    if (key == "w")   return inst_.B2w * m;
    if (key == "m")   return m;
    if (key == "as")  return inst_.B2sourceArea * m;
    if (key == "ad")  return inst_.B2drainArea * m;
    if (key == "ps")  return inst_.B2sourcePerimeter * m;
    if (key == "pd")  return inst_.B2drainPerimeter * m;
    if (key == "nrs") return inst_.B2sourceSquares * m;
    if (key == "nrd") return inst_.B2drainSquares * m;
    if (key == "off") return static_cast<double>(inst_.B2off);
    if (key == "vbs") return inst_.B2icVBS;
    if (key == "vds") return inst_.B2icVDS;
    if (key == "vgs") return inst_.B2icVGS;

    return std::nullopt;  // not in the 47 instance table
}

// ---------------------------------------------------------------------------
// noise_sources -- ngspice 47 b2noi.c (B2noise, N_CALC / N_DENS)
//
// The four sources of 47: the drain and source resistances (thermal, with the
// multiplier), the channel thermal noise 4kT * 2/3 * |gm * m| between the
// internal drain and source, and the flicker noise
//   kf * m * |cd|^af / (f * (w - dw) * (l - dl) * Cox^2)
// on the same pair (the N_GAIN-scaled density). NevalSrc evaluates THERMNOISE
// at CKTtemp.
//
// 47 does not evaluate the gm and cd it means there. In bsim2def.h `B2gm` and
// `B2cd` are macros for the state-vector offsets (`B2states+ 7`, `B2states+
// 4`), and b2noi.c uses them as values: `fabs(inst->B2gm * inst->B2m)` is
// `fabs(inst->B2states+ 7 * inst->B2m)` and `(double)inst->B2cd` is the state
// index plus 4. The channel and flicker noise of 47 therefore depend on where
// the device sits in the state vector, not on its current. neospice uses the
// state values gm and cd.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource>
BSIM2Device::noise_sources(double freq,
                           const std::vector<double>& /*dc_solution*/) const {
    const B2Model *model = model_;
    const B2Instance *here = &inst_;

    // Setup has not run yet.
    if (!state0_ || state_base_ < 0) return {};

    constexpr double N_MINLOG = 1e-38;  // noisedef.h
    const double fourkT = 4.0 * BOLTZMANN * sim_temp_;  // NevalSrc THERMNOISE
    const double m = here->B2m;
    const double gm = state0_[state_base_ + 7];
    const double cd = state0_[state_base_ + 4];

    const int32_t dp = ucb_to_neo(here->B2dNodePrime);
    const int32_t sp = ucb_to_neo(here->B2sNodePrime);
    const int32_t d  = ucb_to_neo(here->B2dNode);
    const int32_t s  = ucb_to_neo(here->B2sNode);

    std::vector<NoiseSource> sources;
    sources.reserve(4);

    /* .rd, .rs */
    sources.push_back({dp, d, fourkT * (here->B2drainConductance * m)});
    sources.push_back({sp, s, fourkT * (here->B2sourceConductance * m)});

    /* .id */
    sources.push_back({dp, sp, fourkT * (2.0 / 3.0 * std::fabs(gm * m))});

    /* .1overf: the N_GAIN density times the factor below */
    double flicker = model->B2fNcoef * m *
        std::exp(model->B2fNexp * std::log(std::max(std::fabs(cd), N_MINLOG))) /
        (freq * (here->B2w - model->B2deltaW * 1e-6) *
         (here->B2l - model->B2deltaL * 1e-6) * model->B2Cox * model->B2Cox);
    sources.push_back({dp, sp, flicker});

    return sources;
}

bool BSIM2Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim2::B2pTable, bsim2::B2pTSize, bsim2::B2param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (B2getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BSIM2Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(B2);
    B2getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B2);
}

} // namespace neospice
