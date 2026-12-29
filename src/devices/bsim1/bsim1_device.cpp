#include "devices/bsim1/bsim1_device.hpp"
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
namespace neospice::bsim1 {
    int B1setup(Shim::Matrix*, B1Model*, Shim::Ckt*, int*);
    int B1temp(B1Model*, Shim::Ckt*);
    int B1load(B1Model*, Shim::Ckt*);
    int B1convTest(B1Model*, Shim::Ckt*);
    int B1acLoad(B1Model*, Shim::Ckt*);
}

namespace neospice::bsim1 {
    int B1getic(B1Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim1;

// ---------------------------------------------------------------------------
// BSIM1ModelCard destructor
// ---------------------------------------------------------------------------
BSIM1ModelCard::~BSIM1ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<BSIM1Device>
BSIM1Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM1ModelCard& shared_card) {
    std::unique_ptr<BSIM1Device> dev(new BSIM1Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.B1name = dev->name().c_str();
    inst.B1modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.B1dNode = neo_to_ucb(n_d);
    inst.B1gNode = neo_to_ucb(n_g);
    inst.B1sNode = neo_to_ucb(n_s);
    inst.B1bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.B1w = geom.W;
    inst.B1wGiven = geom.wGiven ? 1 : 0;
    inst.B1l = geom.L;
    inst.B1lGiven = geom.lGiven ? 1 : 0;
    inst.B1drainArea = geom.AD;
    inst.B1drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.B1sourceArea = geom.AS;
    inst.B1sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.B1drainPerimeter = geom.PD;
    inst.B1drainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.B1sourcePerimeter = geom.PS;
    inst.B1sourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.B1drainSquares = geom.NRD;
    inst.B1drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.B1sourceSquares = geom.NRS;
    inst.B1sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    if (geom.M != 1.0) {
        inst.B1m = geom.M;
        inst.B1mGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.B1nextInstance = shared_card.ucb.B1instances;
    shared_card.ucb.B1instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BSIM1Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(B1);
            int states = 0;
            int rc = B1setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(B1);
            return rc;
        },
        "B1setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BSIM1Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BSIM1Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(B1DdPtr);
    RESOLVE(B1GgPtr);
    RESOLVE(B1SsPtr);
    RESOLVE(B1BbPtr);
    RESOLVE(B1DPdpPtr);
    RESOLVE(B1SPspPtr);
    RESOLVE(B1DdpPtr);
    RESOLVE(B1GbPtr);
    RESOLVE(B1GdpPtr);
    RESOLVE(B1GspPtr);
    RESOLVE(B1SspPtr);
    RESOLVE(B1BdpPtr);
    RESOLVE(B1BspPtr);
    RESOLVE(B1DPspPtr);
    RESOLVE(B1DPdPtr);
    RESOLVE(B1BgPtr);
    RESOLVE(B1DPgPtr);
    RESOLVE(B1SPgPtr);
    RESOLVE(B1SPsPtr);
    RESOLVE(B1DPbPtr);
    RESOLVE(B1SPbPtr);
    RESOLVE(B1SPdpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BSIM1Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.B1states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BSIM1Device::evaluate(const std::vector<double>& voltages,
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

    // First-call B1temp: the temperature routine runs over the whole shared
    // model once, as CKTtemp does.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = B1temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("B1temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    B1Instance* saved_head      = model_->B1instances;
    B1Instance* saved_next_inst = inst_.B1nextInstance;
    B1Model*    saved_next_mod  = model_->B1nextModel;
    model_->B1instances  = &inst_;
    inst_.B1nextInstance = nullptr;
    model_->B1nextModel  = nullptr;
    int rc = B1load(model_, &ckt);
    // ngspice 47 b3v0cvtest.c (B1convTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = B1convTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->B1instances  = saved_head;
    inst_.B1nextInstance = saved_next_inst;
    model_->B1nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("B1load/B1convTest failed with rc=" + std::to_string(rc));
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
bool BSIM1Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// AC -- ngspice 47 B1acLoad (b1acld.c), translated by
// tools/ngspice_migrate into bsim1_acld.cpp. ac_stamp() runs it at
// omega = 1: real parts into G and imaginary parts into C (see
// devices/ucb_ac_matrix.hpp). The admittance is linear in omega.
// ---------------------------------------------------------------------------
void BSIM1Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(B1);
    bsim1::B1acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B1);
}

void BSIM1Device::ac_stamp(const std::vector<double>& /*voltages*/,
                             NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc -- ngspice 47 B1trunc (b1trunc.c): CKTterr on the bulk, gate
// and drain charges, in that order.
//
// BSIM1 charge state variables:
//   qb  at offset 12 (iqb at 13)
//   qg  at offset 14 (iqg at 15)
//   qd  at offset 16 (iqd at 17)
// ---------------------------------------------------------------------------
double BSIM1Device::compute_trunc(const IntegratorCtx& ctx,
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
// query_param -- ngspice 47 B1ask (b1ask.c), reached through the instance
// table in b1.c. The table lists the input parameters only, so `gm`, `id`
// and the like are not queryable; `vds`, `vgs` and `vbs` are the initial
// conditions (BSIM1_IC_VDS, ...), not the operating point. The multiplier
// scales w, as, ad, ps, pd, nrs and nrd.
// ---------------------------------------------------------------------------
std::optional<double>
BSIM1Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.B1m;

    if (key == "l")   return inst_.B1l;
    if (key == "w")   return inst_.B1w * m;
    if (key == "m")   return m;
    if (key == "as")  return inst_.B1sourceArea * m;
    if (key == "ad")  return inst_.B1drainArea * m;
    if (key == "ps")  return inst_.B1sourcePerimeter * m;
    if (key == "pd")  return inst_.B1drainPerimeter * m;
    if (key == "nrs") return inst_.B1sourceSquares * m;
    if (key == "nrd") return inst_.B1drainSquares * m;
    if (key == "off") return static_cast<double>(inst_.B1off);
    if (key == "vbs") return inst_.B1icVBS;
    if (key == "vds") return inst_.B1icVDS;
    if (key == "vgs") return inst_.B1icVGS;

    return std::nullopt;  // not in the 47 instance table
}

// ---------------------------------------------------------------------------
// noise_sources -- ngspice 47 b1noi.c (B1noise, N_CALC / N_DENS)
//
// The four sources of 47: the drain and source resistances (thermal, with the
// multiplier), the channel thermal noise 4kT * 2/3 * |gm * m| between the
// internal drain and source, and the flicker noise
//   kf * m * |cd|^af / (f * (w - dw) * (l - dl) * Cox^2)
// on the same pair (the N_GAIN-scaled density). NevalSrc evaluates THERMNOISE
// at CKTtemp.
//
// 47 does not evaluate the gm and cd it means there. In bsim1def.h `B1gm` and
// `B1cd` are macros for the state-vector offsets (`B1states+ 7`, `B1states+
// 4`), and b1noi.c uses them as values: `fabs(inst->B1gm * inst->B1m)` is
// `fabs(inst->B1states+ 7 * inst->B1m)` and `(double)inst->B1cd` is the state
// index plus 4. The channel and flicker noise of 47 therefore depend on where
// the device sits in the state vector, not on its current. neospice uses the
// state values gm and cd.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource>
BSIM1Device::noise_sources(double freq,
                           const std::vector<double>& /*dc_solution*/) const {
    const B1Model *model = model_;
    const B1Instance *here = &inst_;

    // Setup has not run yet.
    if (!state0_ || state_base_ < 0) return {};

    constexpr double N_MINLOG = 1e-38;  // noisedef.h
    const double fourkT = 4.0 * BOLTZMANN * sim_temp_;  // NevalSrc THERMNOISE
    const double m = here->B1m;
    const double gm = state0_[state_base_ + 7];
    const double cd = state0_[state_base_ + 4];

    const int32_t dp = ucb_to_neo(here->B1dNodePrime);
    const int32_t sp = ucb_to_neo(here->B1sNodePrime);
    const int32_t d  = ucb_to_neo(here->B1dNode);
    const int32_t s  = ucb_to_neo(here->B1sNode);

    std::vector<NoiseSource> sources;
    sources.reserve(4);

    /* .rd, .rs */
    sources.push_back({dp, d, fourkT * (here->B1drainConductance * m)});
    sources.push_back({sp, s, fourkT * (here->B1sourceConductance * m)});

    /* .id */
    sources.push_back({dp, sp, fourkT * (2.0 / 3.0 * std::fabs(gm * m))});

    /* .1overf: the N_GAIN density times the factor below */
    double flicker = model->B1fNcoef * m *
        std::exp(model->B1fNexp * std::log(std::max(std::fabs(cd), N_MINLOG))) /
        (freq * (here->B1w - model->B1deltaW * 1e-6) *
         (here->B1l - model->B1deltaL * 1e-6) * model->B1Cox * model->B1Cox);
    sources.push_back({dp, sp, flicker});

    return sources;
}

bool BSIM1Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim1::B1pTable, bsim1::B1pTSize, bsim1::B1param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (B1getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BSIM1Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(B1);
    B1getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B1);
}

} // namespace neospice
