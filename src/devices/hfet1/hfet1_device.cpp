#include "devices/hfet1/hfet1_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_ac_matrix.hpp"
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::hfet1 {
    int HFETAsetup(Shim::Matrix*, HFETAModel*, Shim::Ckt*, int*);
    int HFETAtemp(HFETAModel*, Shim::Ckt*);
    int HFETAload(HFETAModel*, Shim::Ckt*);
}

namespace neospice::hfet1 {
    int HFETAgetic(HFETAModel*, Shim::Ckt*);
}

namespace neospice::hfet1 {
    int HFETAacLoad(HFETAModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::hfet1;

// ---------------------------------------------------------------------------
// HFETAModelCard destructor
// ---------------------------------------------------------------------------
HFETAModelCard::~HFETAModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<HFETADevice>
HFETADevice::make(std::string name,
        int32_t n_drain, int32_t n_gate, int32_t n_source,
        const Geom& geom, HFETAModelCard& shared_card) {
    std::unique_ptr<HFETADevice> dev(new HFETADevice(std::move(name)));
    dev->model_ = &shared_card.ucb;
    dev->ext_nodes_ = {n_drain, n_gate, n_source};

    auto& inst = dev->inst_;
    inst.HFETAname = dev->name().c_str();
    inst.HFETAmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.HFETAdrainNode  = neo_to_ucb(n_drain);
    inst.HFETAgateNode   = neo_to_ucb(n_gate);
    inst.HFETAsourceNode = neo_to_ucb(n_source);

    // Geometry.
    inst.HFETAlength      = geom.length;
    inst.HFETAlengthGiven = geom.length_given ? 1 : 0;
    inst.HFETAwidth       = geom.width;
    inst.HFETAwidthGiven  = geom.width_given ? 1 : 0;
    inst.HFETAm           = geom.m;
    inst.HFETAmGiven      = geom.m_given ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.HFETAnextInstance = shared_card.ucb.HFETAinstances;
    shared_card.ucb.HFETAinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_drain, n_gate, n_source}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void HFETADevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(HFETA);
            int states = 0;
            int rc = HFETAsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(HFETA);
            return rc;
        },
        "HFETAsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void HFETADevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void HFETADevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(HFETAdrainDrainPrimePtr);
    RESOLVE(HFETAgatePrimeDrainPrimePtr);
    RESOLVE(HFETAgatePrimeSourcePrimePtr);
    RESOLVE(HFETAsourceSourcePrimePtr);
    RESOLVE(HFETAdrainPrimeDrainPtr);
    RESOLVE(HFETAdrainPrimeGatePrimePtr);
    RESOLVE(HFETAdrainPrimeSourcePrimePtr);
    RESOLVE(HFETAsourcePrimeGatePrimePtr);
    RESOLVE(HFETAsourcePrimeSourcePtr);
    RESOLVE(HFETAsourcePrimeDrainPrimePtr);
    RESOLVE(HFETAdrainDrainPtr);
    RESOLVE(HFETAgatePrimeGatePrimePtr);
    RESOLVE(HFETAsourceSourcePtr);
    RESOLVE(HFETAdrainPrimeDrainPrimePtr);
    RESOLVE(HFETAsourcePrimeSourcePrimePtr);
    RESOLVE(HFETAdrainPrmPrmDrainPrmPrmPtr);
    RESOLVE(HFETAdrainPrmPrmDrainPrimePtr);
    RESOLVE(HFETAdrainPrimeDrainPrmPrmPtr);
    RESOLVE(HFETAdrainPrmPrmGatePrimePtr);
    RESOLVE(HFETAgatePrimeDrainPrmPrmPtr);
    RESOLVE(HFETAsourcePrmPrmSourcePrmPrmPtr);
    RESOLVE(HFETAsourcePrmPrmSourcePrimePtr);
    RESOLVE(HFETAsourcePrimeSourcePrmPrmPtr);
    RESOLVE(HFETAsourcePrmPrmGatePrimePtr);
    RESOLVE(HFETAgatePrimeSourcePrmPrmPtr);
    RESOLVE(HFETAgateGatePtr);
    RESOLVE(HFETAgateGatePrimePtr);
    RESOLVE(HFETAgatePrimeGatePtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void HFETADevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.HFETAstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void HFETADevice::evaluate(const std::vector<double>& voltages,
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

    // First-call HFETAtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = HFETAtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("HFETAtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    HFETAInstance* saved_head      = model_->HFETAinstances;
    HFETAInstance* saved_next_inst = inst_.HFETAnextInstance;
    HFETAModel*    saved_next_mod  = model_->HFETAnextModel;
    model_->HFETAinstances  = &inst_;
    inst_.HFETAnextInstance = nullptr;
    model_->HFETAnextModel  = nullptr;
    int rc = HFETAload(model_, &ckt);
    model_->HFETAinstances  = saved_head;
    inst_.HFETAnextInstance = saved_next_inst;
    model_->HFETAnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("HFETAload failed with rc=" + std::to_string(rc));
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
bool HFETADevice::device_converged() const {
    return last_noncon_ == 0;
}

// ---------------------------------------------------------------------------
// set_ic — Initial conditions for VDS and VGS
// ---------------------------------------------------------------------------
void HFETADevice::set_ic(double vds, bool vds_given,
                         double vgs, bool vgs_given) {
    if (vds_given) { inst_.HFETAicVDS = vds; inst_.HFETAicVDSGiven = 1; }
    if (vgs_given) { inst_.HFETAicVGS = vgs; inst_.HFETAicVGSGiven = 1; }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 HFETAacLoad (hfetacl.c), translated by tools/ngspice_migrate into
// hfet1_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// With KAPPA given and DELF != 0, hfetacl.c scales gds by
// 1 + KAPPA/2*(1 + tanh((f - FGDS)/DELF)), which depends on frequency.
// ---------------------------------------------------------------------------
void HFETADevice::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(HFETA);
    hfet1::HFETAacLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(HFETA);
}

void HFETADevice::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — With KAPPA given and DELF != 0, hfetacl.c scales gds by
// 1 + KAPPA/2*(1 + tanh((f - FGDS)/DELF)), which depends on frequency.
// The base G + jwC holds the omega = 1 split of ac_stamp(); it is replaced by
// HFETAacLoad at this omega.
// ---------------------------------------------------------------------------
bool HFETADevice::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                          std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (!state0_ || !(model_->HFETAkappaGiven && inst_.HFETAdelf != 0.0)) return false;
    ucb_ac_stamp_exact(omega, ax,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — generated by tools/ngspice_migrate from hfettrunc.c, which
// checks only qgs and qgd. hfetload.c also integrates qds (CDS), but that
// charge does not limit the timestep in ngspice 47.
// ---------------------------------------------------------------------------
double HFETADevice::compute_trunc(const IntegratorCtx& ctx,
                                  const SimOptions& opts) const {
    // States checked by CKTterr in hfettrunc.c.
    if (ctx.order < 1 || ctx.delta <= 0.0) return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_) return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 10, states, ctx, opts, dt_min);
    ckt_terr(state_base_ + 12, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — post-simulation parameter query
// ---------------------------------------------------------------------------
std::optional<double>
HFETADevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.HFETAm;

    // --- Operating-point parameters from state vector ---
    // State layout (from hfetdefs.h):
    //   0=vgs, 1=vgd, 2=cg, 3=cd, 4=cgd, 5=cgs
    //   6=gm, 7=gds, 8=ggs, 9=ggd
    //   10=qgs, 11=cqgs, 12=qgd, 13=cqgd
    //   14=vgspp, 15=ggspp, 16=cgspp, 17=vgdpp, 18=ggdpp, 19=cgdpp
    //   20=qds, 21=cqds, 22=gmg, 23=gmd
    if (state0_ && state_base_ >= 0) {
        if (key == "vgs")  return state0_[inst_.HFETAstate + 0];
        if (key == "vgd")  return state0_[inst_.HFETAstate + 1];
        if (key == "cg" || key == "ig")
            return state0_[inst_.HFETAstate + 2] * m;
        if (key == "cd" || key == "id")
            return state0_[inst_.HFETAstate + 3] * m;
        if (key == "cgd")  return state0_[inst_.HFETAstate + 4] * m;
        if (key == "gm")   return state0_[inst_.HFETAstate + 6] * m;
        if (key == "gds")  return state0_[inst_.HFETAstate + 7] * m;
        if (key == "ggs")  return state0_[inst_.HFETAstate + 8] * m;
        if (key == "ggd")  return state0_[inst_.HFETAstate + 9] * m;
        // hfetask.c HFETA_QGS / HFETA_QGD
        if (key == "qgs")  return state0_[inst_.HFETAqgs] * m;
        if (key == "qgd")  return state0_[inst_.HFETAqgd] * m;
        if (key == "vds")  return state0_[inst_.HFETAstate + 0] -
                                  state0_[inst_.HFETAstate + 1];
    }

    // --- Geometry (no multiplier) ---
    if (key == "l" || key == "length") return inst_.HFETAlength;
    if (key == "w" || key == "width")  return inst_.HFETAwidth;
    if (key == "m")                    return inst_.HFETAm;

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — HFET1 has DEVnoise = NULL in ngspice (no noise sources)
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> HFETADevice::noise_sources(
        double /*freq*/, const std::vector<double>& /*dc_solution*/) const {
    return {};
}

// ---------------------------------------------------------------------------
// set_instance_param -- ngspice 47 HFETAparam through HFETApTable
//
// INPdevParse looks the keyword up in HFETApTable and calls HFETAparam
// without checking IF_SET.
// ---------------------------------------------------------------------------
bool HFETADevice::set_instance_param(std::string_view key, double value) {
    for (int i = 0; i < hfet1::HFETApTSize; ++i) {
        if (key != hfet1::HFETApTable[i].keyword) continue;
        Shim::IfValue v{};
        const int dtype = hfet1::HFETApTable[i].dataType & 0x1F;
        if (dtype & Shim::IF_REAL) v.rValue = value;
        else if (dtype & (Shim::IF_INTEGER | Shim::IF_FLAG)) v.iValue = static_cast<int>(value);
        else return false;
        return hfet1::HFETAparam(hfet1::HFETApTable[i].id, &v, &inst_, nullptr) == 0;
    }
    return false;
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (HFETAgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void HFETADevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(HFETA);
    HFETAgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(HFETA);
}

} // namespace neospice
