#include "devices/soi3/soi3_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_ac_matrix.hpp"
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::soi3 {
    int SOI3setup(Shim::Matrix*, SOI3Model*, Shim::Ckt*, int*);
    int SOI3temp(SOI3Model*, Shim::Ckt*);
    int SOI3load(SOI3Model*, Shim::Ckt*);
    int SOI3convTest(SOI3Model*, Shim::Ckt*);
    int SOI3getic(SOI3Model*, Shim::Ckt*);
    int SOI3acLoad(SOI3Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::soi3;

// ---------------------------------------------------------------------------
// SOI3ModelCard destructor
// ---------------------------------------------------------------------------
SOI3ModelCard::~SOI3ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<SOI3Device>
SOI3Device::make(std::string name,
        int32_t n_d, int32_t n_gf, int32_t n_s, int32_t n_gb, int32_t n_b, int32_t n_t,
        const Geom& geom, SOI3ModelCard& shared_card) {
    std::unique_ptr<SOI3Device> dev(new SOI3Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_gf, n_s, n_gb, n_b, n_t};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.SOI3name = dev->name().c_str();
    inst.SOI3modPtr = dev->model_;

    // Node wiring (UCB convention), in the order of SOI3names.
    inst.SOI3dNode  = neo_to_ucb(n_d);
    inst.SOI3gfNode = neo_to_ucb(n_gf);
    inst.SOI3sNode  = neo_to_ucb(n_s);
    inst.SOI3gbNode = neo_to_ucb(n_gb);
    inst.SOI3bNode  = neo_to_ucb(n_b);
    inst.SOI3toutNode = neo_to_ucb(n_t);

    // Geometry.
    inst.SOI3l = geom.L;
    inst.SOI3lGiven = geom.lGiven ? 1 : 0;
    inst.SOI3w = geom.W;
    inst.SOI3wGiven = geom.wGiven ? 1 : 0;
    inst.SOI3m = geom.M;
    inst.SOI3mGiven = geom.mGiven ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.SOI3nextInstance = shared_card.ucb.SOI3instances;
    shared_card.ucb.SOI3instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : dev->ext_nodes_) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void SOI3Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(SOI3);
            int states = 0;
            int rc = SOI3setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(SOI3);
            return rc;
        },
        "SOI3setup", journal_, max_neo_node_);
    // The zero-voltage-source branch of a device without thermal network
    // (rt = 0) is a current variable (CKTmkCur).
    if (inst_.SOI3branch > 0) ckt.mark_current_variable(inst_.SOI3branch - 1);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void SOI3Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void SOI3Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(SOI3D_dPtr);
    RESOLVE(SOI3D_dpPtr);
    RESOLVE(SOI3DP_dPtr);
    RESOLVE(SOI3S_sPtr);
    RESOLVE(SOI3S_spPtr);
    RESOLVE(SOI3SP_sPtr);
    RESOLVE(SOI3GF_gfPtr);
    RESOLVE(SOI3GF_gbPtr);
    RESOLVE(SOI3GF_dpPtr);
    RESOLVE(SOI3GF_spPtr);
    RESOLVE(SOI3GF_bPtr);
    RESOLVE(SOI3GB_gfPtr);
    RESOLVE(SOI3GB_gbPtr);
    RESOLVE(SOI3GB_dpPtr);
    RESOLVE(SOI3GB_spPtr);
    RESOLVE(SOI3GB_bPtr);
    RESOLVE(SOI3DP_gfPtr);
    RESOLVE(SOI3DP_gbPtr);
    RESOLVE(SOI3DP_dpPtr);
    RESOLVE(SOI3DP_spPtr);
    RESOLVE(SOI3DP_bPtr);
    RESOLVE(SOI3SP_gfPtr);
    RESOLVE(SOI3SP_gbPtr);
    RESOLVE(SOI3SP_dpPtr);
    RESOLVE(SOI3SP_spPtr);
    RESOLVE(SOI3SP_bPtr);
    RESOLVE(SOI3B_gfPtr);
    RESOLVE(SOI3B_gbPtr);
    RESOLVE(SOI3B_dpPtr);
    RESOLVE(SOI3B_spPtr);
    RESOLVE(SOI3B_bPtr);
    RESOLVE(SOI3TOUT_toutPtr);
    RESOLVE(SOI3TOUT_dpPtr);
    RESOLVE(SOI3TOUT_gfPtr);
    RESOLVE(SOI3TOUT_gbPtr);
    RESOLVE(SOI3TOUT_bPtr);
    RESOLVE(SOI3TOUT_spPtr);
    RESOLVE(SOI3GF_toutPtr);
    RESOLVE(SOI3GB_toutPtr);
    RESOLVE(SOI3DP_toutPtr);
    RESOLVE(SOI3SP_toutPtr);
    RESOLVE(SOI3TOUT_ibrPtr);
    RESOLVE(SOI3IBR_toutPtr);
    RESOLVE(SOI3B_toutPtr);
    RESOLVE(SOI3TOUT_tout1Ptr);
    RESOLVE(SOI3TOUT1_toutPtr);
    RESOLVE(SOI3TOUT1_tout1Ptr);
    RESOLVE(SOI3TOUT1_tout2Ptr);
    RESOLVE(SOI3TOUT2_tout1Ptr);
    RESOLVE(SOI3TOUT2_tout2Ptr);
    RESOLVE(SOI3TOUT2_tout3Ptr);
    RESOLVE(SOI3TOUT3_tout2Ptr);
    RESOLVE(SOI3TOUT3_tout3Ptr);
    RESOLVE(SOI3TOUT3_tout4Ptr);
    RESOLVE(SOI3TOUT4_tout3Ptr);
    RESOLVE(SOI3TOUT4_tout4Ptr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void SOI3Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.SOI3states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void SOI3Device::evaluate(const std::vector<double>& voltages,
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
        ckt.CKTdefaultMosL = sim_opts->defl;
        ckt.CKTdefaultMosW = sim_opts->defw;
        ckt.CKTdefaultMosAD = sim_opts->defad;
        ckt.CKTdefaultMosAS = sim_opts->defas;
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

    // First-call SOI3temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = SOI3temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("SOI3temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    SOI3Instance* saved_head      = model_->SOI3instances;
    SOI3Instance* saved_next_inst = inst_.SOI3nextInstance;
    SOI3Model*    saved_next_mod  = model_->SOI3nextModel;
    model_->SOI3instances  = &inst_;
    inst_.SOI3nextInstance = nullptr;
    model_->SOI3nextModel  = nullptr;
    int rc = SOI3load(model_, &ckt);
    model_->SOI3instances  = saved_head;
    inst_.SOI3nextInstance = saved_next_inst;
    model_->SOI3nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("SOI3load failed with rc=" + std::to_string(rc));
    }

    // Capture the UCB convergence flag for device_converged().
    last_noncon_ = ckt.CKTnoncon;
    conv_reltol_ = sim_opts->reltol;
    conv_abstol_ = sim_opts->abstol;

    // Private ghost arrays need folding. Shared arrays are folded once
    // by the Newton driver after all UCB-style devices have stamped.
    if (!use_shared_arrays) {
        for (int32_t k = 1; k <= max_neo_node_ + 1 && k < n_ghost; ++k) {
            if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
        }
    }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 SOI3acLoad (soi3acld.c), translated by tools/ngspice_migrate into
// soi3_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// ---------------------------------------------------------------------------
void SOI3Device::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(SOI3);
    soi3::SOI3acLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(SOI3);
}

void SOI3Device::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc — SOI3trunc (soi3trun.c) checks qgf, qd and qs only
// ---------------------------------------------------------------------------
double SOI3Device::compute_trunc(const IntegratorCtx& ctx,
                                 const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0) return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_) return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 6, states, ctx, opts, dt_min);   // qgf
    ckt_terr(state_base_ + 10, states, ctx, opts, dt_min);  // qd
    ckt_terr(state_base_ + 14, states, ctx, opts, dt_min);  // qs
    return dt_min;
}

// ---------------------------------------------------------------------------
// device_converged. SOI3convTest (soi3conv.c) reads the newly solved CKTrhs, so
// NIconvTest's call is made with `solution` once the node voltages converged.
// ---------------------------------------------------------------------------
bool SOI3Device::device_converged() const {
    return last_noncon_ == 0;
}

bool SOI3Device::device_converged(const std::vector<double>& solution) const {
    if (last_noncon_ != 0) return false;
    if (!state0_) return true;
    // 1-based copy of the solution: node 0 is ground.
    std::vector<double> rhs(solution.size() + 1, 0.0);
    for (std::size_t k = 0; k < solution.size(); ++k) rhs[k + 1] = solution[k];
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTrhs = rhs.data();
    ckt.CKTreltol = conv_reltol_;
    ckt.CKTabstol = conv_abstol_;
    ckt.CKTnoncon = 0;
    UCB_SPLICE_INSTANCE(SOI3);
    SOI3convTest(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(SOI3);
    return ckt.CKTnoncon == 0;
}

// ---------------------------------------------------------------------------
// query_param — SOI3ask (soi3ask.c). Currents, conductances, capacitances and
// charges scale by M, resistances by 1/M, as in 47; the voltages and the
// operating-point fields of the instance are not scaled.
// ---------------------------------------------------------------------------
std::optional<double> SOI3Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.SOI3m;
    const auto st = [&](int offset) { return state0_[inst_.SOI3states + offset]; };

    // Instance parameters.
    if (key == "l")   return inst_.SOI3l;
    if (key == "w")   return inst_.SOI3w;
    if (key == "m")   return m;
    if (key == "as")  return inst_.SOI3as;
    if (key == "ad")  return inst_.SOI3ad;
    if (key == "ab")  return inst_.SOI3ab;
    if (key == "nrs") return inst_.SOI3sourceSquares;
    if (key == "nrd") return inst_.SOI3drainSquares;
    if (key == "icvds")  return inst_.SOI3icVDS;
    if (key == "icvgfs") return inst_.SOI3icVGFS;
    if (key == "icvgbs") return inst_.SOI3icVGBS;
    if (key == "icvbs")  return inst_.SOI3icVBS;
    if (key == "temp")   return inst_.SOI3temp - 273.15;
    if (key == "rt")  return inst_.SOI3rt / m;
    if (key == "ct")  return inst_.SOI3ct * m;
    if (key == "rt1") return inst_.SOI3rt1 / m;
    if (key == "ct1") return inst_.SOI3ct1 * m;
    if (key == "rt2") return inst_.SOI3rt2 / m;
    if (key == "ct2") return inst_.SOI3ct2 * m;
    if (key == "rt3") return inst_.SOI3rt3 / m;
    if (key == "ct3") return inst_.SOI3ct3 * m;
    if (key == "rt4") return inst_.SOI3rt4 / m;
    if (key == "ct4") return inst_.SOI3ct4 * m;
    if (key == "sourceconductance") return inst_.SOI3sourceConductance * m;
    if (key == "drainconductance")  return inst_.SOI3drainConductance * m;

    // Operating-point fields of the instance structure.
    if (key == "von")   return inst_.SOI3tVto;
    if (key == "vfbf")  return inst_.SOI3tVfbF;
    if (key == "vfbb")  return inst_.SOI3tVfbB;
    if (key == "vdsat") return inst_.SOI3vdsat;
    if (key == "sourcevcrit") return inst_.SOI3sourceVcrit;
    if (key == "drainvcrit")  return inst_.SOI3drainVcrit;
    if (key == "id")    return inst_.SOI3id * m;
    if (key == "ibs")   return inst_.SOI3ibs * m;
    if (key == "ibd")   return inst_.SOI3ibd * m;
    if (key == "gmbs")  return inst_.SOI3gmbs * m;
    if (key == "gmf")   return inst_.SOI3gmf * m;
    if (key == "gmb")   return inst_.SOI3gmb * m;
    if (key == "gds")   return inst_.SOI3gds * m;
    if (key == "gbd")   return inst_.SOI3gbd * m;
    if (key == "gbs")   return inst_.SOI3gbs * m;
    if (key == "capbd") return inst_.SOI3capbd * m;
    if (key == "capbs") return inst_.SOI3capbs * m;
    if (key == "cbd0")  return inst_.SOI3Cbd * m;
    if (key == "cbs0")  return inst_.SOI3Cbs * m;

    // State vector (soi3defs.h).
    if (!state0_ || state_base_ < 0) return std::nullopt;
    if (key == "vbd")  return st(0);
    if (key == "vbs")  return st(1);
    if (key == "vgfs") return st(2);
    if (key == "vgbs") return st(3);
    if (key == "vds")  return st(4);
    if (key == "qgf")  return st(6) * m;
    if (key == "iqgf") return st(7) * m;
    if (key == "qd")   return st(10) * m;
    if (key == "iqd")  return st(11) * m;
    if (key == "qs")   return st(14) * m;
    if (key == "iqs")  return st(15) * m;
    if (key == "cgfgf")     return st(16) * m;
    if (key == "cgfd")      return st(17) * m;
    if (key == "cgfs")      return st(18) * m;
    if (key == "cgfdeltat") return st(19) * m;
    if (key == "cgfgb")     return st(20) * m;
    if (key == "cdgf")      return st(21) * m;
    if (key == "cdd")       return st(22) * m;
    if (key == "cds")       return st(23) * m;
    if (key == "cddeltat")  return st(24) * m;
    if (key == "cdgb")      return st(25) * m;
    if (key == "csgf")      return st(26) * m;
    if (key == "csd")       return st(27) * m;
    if (key == "css")       return st(28) * m;
    if (key == "csdeltat")  return st(29) * m;
    if (key == "qbd")  return st(36) * m;
    if (key == "iqbd") return st(37) * m;
    if (key == "qbs")  return st(38) * m;
    if (key == "iqbs") return st(39) * m;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 soi3nois.c (N_CALC, N_DENS). The thermal sources
// use the circuit temperature plus the self-heating rise (state0 deltaT).
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> SOI3Device::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0) return {};

    constexpr double N_MINLOG = 1e-38;  // noisedef.h
    const auto& inst = inst_;
    const auto* model = model_;
    const double m = inst.SOI3m;
    const double effective_length = inst.SOI3l - 2 * model->SOI3latDiff;
    const double fourkT = 4.0 * BOLTZMANN * (sim_temp() + state0_[inst.SOI3states + 5]);

    const int32_t d_node  = inst.SOI3dNode - 1;
    const int32_t s_node  = inst.SOI3sNode - 1;
    const int32_t dp_node = inst.SOI3dNodePrime - 1;
    const int32_t sp_node = inst.SOI3sNodePrime - 1;

    const double qd = state0_[inst.SOI3states + 10];
    const double qs = state0_[inst.SOI3states + 14];

    std::vector<NoiseSource> ns;
    ns.reserve(4);
    ns.push_back({dp_node, d_node, fourkT * inst.SOI3drainConductance * m});
    ns.push_back({sp_node, s_node, fourkT * inst.SOI3sourceConductance * m});
    ns.push_back({dp_node, sp_node,
                  (fourkT * inst.SOI3ueff * m * std::fabs(qd + qs)) /
                      (effective_length * effective_length)});

    double flicker;
    switch (model->SOI3nLev) {
    case 2:
        flicker = model->SOI3fNcoef * (inst.SOI3gmf * m) * (inst.SOI3gmf * m) /
                  (model->SOI3frontOxideCapFactor * inst.SOI3w * m * effective_length *
                   std::exp(model->SOI3fNexp *
                            std::log(std::max(std::fabs(freq), N_MINLOG))));
        break;
    case 1:
        flicker = model->SOI3fNcoef *
                  std::exp(model->SOI3fNexp *
                           std::log(std::max(std::fabs(inst.SOI3id * m), N_MINLOG))) /
                  (freq * effective_length * inst.SOI3w * m * model->SOI3frontOxideCapFactor);
        break;
    default:
        flicker = model->SOI3fNcoef *
                  std::exp(model->SOI3fNexp *
                           std::log(std::max(std::fabs(inst.SOI3id), N_MINLOG))) /
                  (freq * effective_length * effective_length *
                   model->SOI3frontOxideCapFactor);
        break;
    }
    ns.push_back({dp_node, sp_node, flicker});
    return ns;
}

// ---------------------------------------------------------------------------
// set_ic — IC=vds,vgfs,vgbs,vbs (SOI3param, case SOI3_IC)
// ---------------------------------------------------------------------------
void SOI3Device::set_ic(const std::vector<double>& values) {
    switch (values.size()) {
    case 4: inst_.SOI3icVBS = values[3]; inst_.SOI3icVBSGiven = 1; [[fallthrough]];
    case 3: inst_.SOI3icVGBS = values[2]; inst_.SOI3icVGBSGiven = 1; [[fallthrough]];
    case 2: inst_.SOI3icVGFS = values[1]; inst_.SOI3icVGFSGiven = 1; [[fallthrough]];
    case 1: inst_.SOI3icVDS = values[0]; inst_.SOI3icVDSGiven = 1; break;
    default: break;
    }
}

bool SOI3Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(soi3::SOI3pTable, soi3::SOI3pTSize, soi3::SOI3param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (SOI3getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void SOI3Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(SOI3);
    SOI3getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(SOI3);
}

} // namespace neospice
