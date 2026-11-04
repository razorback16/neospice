#include "devices/dio/dio_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::dio {
    int DIOsetup(Shim::Matrix*, DIOModel*, Shim::Ckt*, int*);
    int DIOtemp(DIOModel*, Shim::Ckt*);
    int DIOload(DIOModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::dio;

namespace {

double rhs_value(const double* rhs, int size, int node) {
    if (!rhs || node <= 0 || node >= size) return 0.0;
    return rhs[node];
}

} // namespace

// ---------------------------------------------------------------------------
// DIOModelCard destructor
// ---------------------------------------------------------------------------
DIOModelCard::~DIOModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<DIODevice>
DIODevice::make(std::string name,
        int32_t n_pos, int32_t n_neg,
        const Geom& geom, DIOModelCard& shared_card) {
    std::unique_ptr<DIODevice> dev(new DIODevice(std::move(name)));
    dev->ext_nodes_ = {n_pos, n_neg};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.DIOname = dev->name().c_str();
    inst.DIOmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.DIOposNode = neo_to_ucb(n_pos);
    inst.DIOnegNode = neo_to_ucb(n_neg);

    // Geometry.
    inst.DIOarea = geom.area;
    inst.DIOareaGiven = geom.area_given ? 1 : 0;
    inst.DIOpj = geom.pj;
    inst.DIOpjGiven = geom.pj_given ? 1 : 0;
    inst.DIOw = geom.w;
    inst.DIOwGiven = geom.w_given ? 1 : 0;
    inst.DIOl = geom.l;
    inst.DIOlGiven = geom.l_given ? 1 : 0;
    inst.DIOm = geom.m;
    inst.DIOmGiven = geom.m_given ? 1 : 0;
    inst.DIOoff = geom.off ? 1 : 0;
    if (geom.temp) {
        inst.DIOtemp = *geom.temp + 273.15;
        inst.DIOtempGiven = 1;
    }
    if (geom.dtemp) {
        inst.DIOdtemp = *geom.dtemp;
        inst.DIOdtempGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.DIOnextInstance = shared_card.ucb.DIOinstances;
    shared_card.ucb.DIOinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_pos, n_neg}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void DIODevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(DIO);
            int states = 0;
            int rc = DIOsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(DIO);
            return rc;
        },
        "DIOsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void DIODevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void DIODevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(DIOposPosPrimePtr);
    RESOLVE(DIOnegPosPrimePtr);
    RESOLVE(DIOposPrimePosPtr);
    RESOLVE(DIOposPrimeNegPtr);
    RESOLVE(DIOposPosPtr);
    RESOLVE(DIOnegNegPtr);
    RESOLVE(DIOposPrimePosPrimePtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void DIODevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.DIOstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void DIODevice::evaluate(const std::vector<double>& voltages,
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

    Shim::Ckt ckt;

    // Integrator context.
    const IntegratorCtx* ic = tls_integrator_ctx;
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

    // SimOptions.
    const SimOptions* sim_opts = (ic ? ic->options : nullptr);
    SimOptions fallback;
    if (!sim_opts) sim_opts = &fallback;
    ckt.CKTtemp    = sim_opts->temp;
    ckt.CKTnomTemp = sim_opts->tnom;
    ckt.CKTgmin    = sim_opts->gmin;
    ckt.CKTreltol  = sim_opts->reltol;
    ckt.CKTabstol  = sim_opts->abstol;
    ckt.CKTvoltTol = sim_opts->vntol;
    ckt.CKTpspiceCompat = sim_opts->pspice_compat;
    ckt.CKTbypass  = 0;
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

    // First-call DIOtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = DIOtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("DIOtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    DIOInstance* saved_head      = model_->DIOinstances;
    DIOInstance* saved_next_inst = inst_.DIOnextInstance;
    DIOModel*    saved_next_mod  = model_->DIOnextModel;
    model_->DIOinstances  = &inst_;
    inst_.DIOnextInstance = nullptr;
    model_->DIOnextModel  = nullptr;
    int rc = DIOload(model_, &ckt);
    model_->DIOinstances  = saved_head;
    inst_.DIOnextInstance = saved_next_inst;
    model_->DIOnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("DIOload failed with rc=" + std::to_string(rc));
    }

    last_noncon_ = ckt.CKTnoncon;
    const int rhs_old_size = use_shared_arrays ? shared_arrays->size : n_ghost;
    last_conv_converged_ = conv_test(ckt.CKTrhsOld, rhs_old_size, *sim_opts);

    // Private ghost arrays need folding. Shared arrays are folded once
    // by the Newton driver after all UCB-style devices have stamped.
    if (!use_shared_arrays) {
        for (int32_t k = 1; k <= max_neo_node_ + 1 && k < n_ghost; ++k) {
            if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
        }
    }
}

// ---------------------------------------------------------------------------
// ac_stamp — G/C matrix split from ngspice dioacld.c
//
// Diode AC model:
//   pos ─── gspr ─── posPrime ─── geq ─── neg
//                                 capd
// G matrix: gspr (series conductance), geq (junction small-signal conductance)
// C matrix: capd (junction + diffusion capacitance, stored in DIOcapCurrent)
// ---------------------------------------------------------------------------
void DIODevice::ac_stamp(const std::vector<double>& /*voltages*/,
                           NumericMatrix& G, NumericMatrix& C) {
    const double gspr = inst_.DIOtConductance * inst_.DIOarea;
    const double geq  = state0_[state_base_ + 2];   // DIOconduct
    const double capd = state0_[state_base_ + 4];   // DIOcapCurrent (stores cap after SMSIG)

    auto add_G = [&](int off, double val) { if (off >= 0) G.add(off, val); };
    auto add_C = [&](int off, double val) { if (off >= 0) C.add(off, val); };

    add_G(inst_.DIOposPosPtr,               gspr);
    add_G(inst_.DIOnegNegPtr,               geq);
    add_G(inst_.DIOposPrimePosPrimePtr,     geq + gspr);
    add_G(inst_.DIOposPosPrimePtr,          -gspr);
    add_G(inst_.DIOnegPosPrimePtr,          -geq);
    add_G(inst_.DIOposPrimePosPtr,          -gspr);
    add_G(inst_.DIOposPrimeNegPtr,          -geq);

    add_C(inst_.DIOnegNegPtr,               capd);
    add_C(inst_.DIOposPrimePosPrimePtr,     capd);
    add_C(inst_.DIOnegPosPrimePtr,          -capd);
    add_C(inst_.DIOposPrimeNegPtr,          -capd);
}

// ---------------------------------------------------------------------------
// compute_trunc — LTE on DIOcapCharge (offset 3)
// ---------------------------------------------------------------------------
double DIODevice::compute_trunc(const IntegratorCtx& ctx,
                             const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 3, states, ctx, opts, dt_min);  // DIOcapCharge
    return dt_min;
}

// ---------------------------------------------------------------------------
// device_converged
// ---------------------------------------------------------------------------
bool DIODevice::conv_test(const double* rhs_old, int rhs_old_size,
                          const SimOptions& opts) const {
    if (!rhs_old || !state0_) return true;

    const double vd = rhs_value(rhs_old, rhs_old_size, inst_.DIOposPrimeNode) -
                      rhs_value(rhs_old, rhs_old_size, inst_.DIOnegNode);
    const double delvd = vd - state0_[inst_.DIOvoltage];
    const double cdhat = state0_[inst_.DIOcurrent] + state0_[inst_.DIOconduct] * delvd;
    const double cd = state0_[inst_.DIOcurrent];
    const double tol = opts.reltol * std::max(std::abs(cdhat), std::abs(cd)) + opts.abstol;
    return std::abs(cdhat - cd) <= tol;
}

bool DIODevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// query_param — operating-point parameter query
// ---------------------------------------------------------------------------
std::optional<double> DIODevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.DIOm;

    if (state0_ && state_base_ >= 0) {
        if (key == "vd" || key == "v")     return state0_[state_base_ + 0];
        if (key == "id" || key == "c")     return state0_[state_base_ + 1] * m;
        if (key == "gd" || key == "conduct") return state0_[state_base_ + 2] * m;
        if (key == "cd" || key == "charge")  return state0_[state_base_ + 3] * m;
        if (key == "cap" || key == "capcur") return state0_[state_base_ + 4] * m;
    }

    if (key == "area") return inst_.DIOarea;
    if (key == "pj")   return inst_.DIOpj;
    if (key == "m")    return inst_.DIOm;

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — diode noise (thermal + shot + flicker)
//
// From ngspice dionoise.c:
//   1. Series resistance thermal: 4kT * Gconductance * area * m
//      between pos and posPrime
//   2. Junction shot noise: 2*q*|Id|  between posPrime and neg
//   3. Flicker (1/f) noise: KF * |Id/m|^AF / f * m  between posPrime and neg
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> DIODevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    std::vector<NoiseSource> sources;

    const int32_t pos_node       = inst_.DIOposNode      - 1;
    const int32_t neg_node       = inst_.DIOnegNode       - 1;
    const int32_t pos_prime_node = inst_.DIOposPrimeNode  - 1;

    // ngspice dionoise.c: explicit TEMP overrides DTEMP; otherwise thermal
    // noise uses circuit temperature plus the instance offset.
    const double T = inst_.DIOtempGiven ? inst_.DIOtemp : sim_temp() + inst_.DIOdtemp;
    const double m = inst_.DIOm;

    // Series resistance thermal noise: S = 4kT * G_series * area * m
    const double Gs = inst_.DIOtConductance * inst_.DIOarea * m;
    if (Gs > 0.0) {
        sources.push_back({pos_prime_node, pos_node,
                           4.0 * BOLTZMANN * T * Gs});
    }

    // Junction current (from state: DIOcurrent = state_base_ + 1)
    const double Id = state0_[state_base_ + 1];

    // Shot noise: S = 2*q*|Id|
    sources.push_back({pos_prime_node, neg_node,
                       2.0 * CHARGE_Q * std::abs(Id)});

    // Flicker noise: S = KF * |Id/m|^AF / f^EF * m
    const double KF = model_->DIOfNcoef;
    const double AF = model_->DIOfNexp;
    const double EF = model_->DIOfNfreqExp;
    if (KF > 0.0 && freq > 0.0) {
        const double Iabs = std::abs(Id / m);
        double S_flicker = KF * std::pow(std::max(Iabs, 1e-38), AF)
                         / std::pow(freq, EF) * m;
        sources.push_back({pos_prime_node, neg_node, S_flicker});
    }

    return sources;
}

// ---------------------------------------------------------------------------
// set_ic — initial condition for diode voltage
// ---------------------------------------------------------------------------
void DIODevice::set_ic(double vd, bool vd_given) {
    if (vd_given) {
        inst_.DIOinitCond = vd;
        inst_.DIOinitCondGiven = 1;
    }
}

} // namespace neospice
