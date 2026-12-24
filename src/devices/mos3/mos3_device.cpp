#include "devices/mos3/mos3_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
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
namespace neospice::mos3 {
    int MOS3setup(Shim::Matrix*, MOS3Model*, Shim::Ckt*, int*);
    int MOS3temp(MOS3Model*, Shim::Ckt*);
    int MOS3load(MOS3Model*, Shim::Ckt*);
}

namespace neospice::mos3 {
    int MOS3getic(MOS3Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::mos3;

// ---------------------------------------------------------------------------
// MOS3ModelCard destructor
// ---------------------------------------------------------------------------
MOS3ModelCard::~MOS3ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<MOS3Device>
MOS3Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, MOS3ModelCard& shared_card) {
    std::unique_ptr<MOS3Device> dev(new MOS3Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.MOS3name = dev->name().c_str();
    inst.MOS3modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.MOS3dNode = neo_to_ucb(n_d);
    inst.MOS3gNode = neo_to_ucb(n_g);
    inst.MOS3sNode = neo_to_ucb(n_s);
    inst.MOS3bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.MOS3w = geom.W;
    inst.MOS3wGiven = geom.wGiven ? 1 : 0;
    inst.MOS3l = geom.L;
    inst.MOS3lGiven = geom.lGiven ? 1 : 0;
    inst.MOS3drainArea = geom.AD;
    inst.MOS3drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.MOS3sourceArea = geom.AS;
    inst.MOS3sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.MOS3drainPerimiter = geom.PD;
    inst.MOS3drainPerimiterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.MOS3sourcePerimiter = geom.PS;
    inst.MOS3sourcePerimiterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.MOS3drainSquares = geom.NRD;
    inst.MOS3drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.MOS3sourceSquares = geom.NRS;
    inst.MOS3sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.MOS3m = geom.M;
    inst.MOS3mGiven = (geom.M != 1.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.MOS3nextInstance = shared_card.ucb.MOS3instances;
    shared_card.ucb.MOS3instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void MOS3Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            // mos3setup defaults AD from .options DEFAD.
            c.CKTdefaultMosAD = ckt.options.defad;
            UCB_SPLICE_INSTANCE(MOS3);
            int states = 0;
            int rc = MOS3setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(MOS3);
            return rc;
        },
        "MOS3setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void MOS3Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void MOS3Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(MOS3DdPtr);
    RESOLVE(MOS3GgPtr);
    RESOLVE(MOS3SsPtr);
    RESOLVE(MOS3BbPtr);
    RESOLVE(MOS3DPdpPtr);
    RESOLVE(MOS3SPspPtr);
    RESOLVE(MOS3DdpPtr);
    RESOLVE(MOS3GbPtr);
    RESOLVE(MOS3GdpPtr);
    RESOLVE(MOS3GspPtr);
    RESOLVE(MOS3SspPtr);
    RESOLVE(MOS3BdpPtr);
    RESOLVE(MOS3BspPtr);
    RESOLVE(MOS3DPspPtr);
    RESOLVE(MOS3DPdPtr);
    RESOLVE(MOS3BgPtr);
    RESOLVE(MOS3DPgPtr);
    RESOLVE(MOS3SPgPtr);
    RESOLVE(MOS3SPsPtr);
    RESOLVE(MOS3DPbPtr);
    RESOLVE(MOS3SPbPtr);
    RESOLVE(MOS3SPdpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void MOS3Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.MOS3states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void MOS3Device::evaluate(const std::vector<double>& voltages,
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
        ckt.CKTdefaultMosM = sim_opts->defm;
        ckt.CKTdefaultMosL = sim_opts->defl;
        ckt.CKTdefaultMosW = sim_opts->defw;
        ckt.CKTdefaultMosAD = sim_opts->defad;
        ckt.CKTdefaultMosAS = sim_opts->defas;
        ckt.CKTgmin    = sim_opts->gmin;
        ckt.CKTdeviceGainFact = sim_opts->device_gain_fact; // [3B] variable-gain homotopy
        ckt.CKTreltol  = sim_opts->reltol;
        ckt.CKTabstol  = sim_opts->abstol;
        ckt.CKTvoltTol = sim_opts->vntol;
        ckt.CKTbypass  = 0;
    }
    ckt.CKTnoncon  = 0;
    last_reltol_ = ckt.CKTreltol;
    last_abstol_ = ckt.CKTabstol;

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

    // First-call MOS3temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = MOS3temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("MOS3temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    MOS3Instance* saved_head      = model_->MOS3instances;
    MOS3Instance* saved_next_inst = inst_.MOS3nextInstance;
    MOS3Model*    saved_next_mod  = model_->MOS3nextModel;
    model_->MOS3instances  = &inst_;
    inst_.MOS3nextInstance = nullptr;
    model_->MOS3nextModel  = nullptr;
    int rc = MOS3load(model_, &ckt);
    model_->MOS3instances  = saved_head;
    inst_.MOS3nextInstance = saved_next_inst;
    model_->MOS3nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("MOS3load failed with rc=" + std::to_string(rc));
    }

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
// ac_stamp -- linearized small-signal AC stamp (G/C matrix split)
//
// Ported from ngspice mos3acld.c.  The AC solver combines the matrices
// as (G + jwC) at each frequency point.
// ---------------------------------------------------------------------------
void MOS3Device::ac_stamp(const std::vector<double>& /*voltages*/,
                            NumericMatrix& G,
                            NumericMatrix& C) {
    auto& inst = inst_;

    int xnrm, xrev;
    if (inst.MOS3mode < 0) {
        xnrm = 0;
        xrev = 1;
    } else {
        xnrm = 1;
        xrev = 0;
    }

    // Meyer's capacitor model (MOS3 uses EffectiveWidth and EffectiveLength)
    double EffectiveWidth = inst.MOS3w - 2 * model_->MOS3widthNarrow +
                            model_->MOS3widthAdjust;
    double EffectiveLength = inst.MOS3l - 2 * model_->MOS3latDiff +
                             model_->MOS3lengthAdjust;
    double GateSourceOverlapCap = model_->MOS3gateSourceOverlapCapFactor *
                                  inst.MOS3m * EffectiveWidth;
    double GateDrainOverlapCap  = model_->MOS3gateDrainOverlapCapFactor *
                                  inst.MOS3m * EffectiveWidth;
    double GateBulkOverlapCap   = model_->MOS3gateBulkOverlapCapFactor *
                                  inst.MOS3m * EffectiveLength;

    // capgs/capgd/capgb from state -- note the doubling (2x) per Meyer model
    double capgs = (state0_[inst.MOS3states + 4] +
                    state0_[inst.MOS3states + 4] +
                    GateSourceOverlapCap);
    double capgd = (state0_[inst.MOS3states + 7] +
                    state0_[inst.MOS3states + 7] +
                    GateDrainOverlapCap);
    double capgb = (state0_[inst.MOS3states + 10] +
                    state0_[inst.MOS3states + 10] +
                    GateBulkOverlapCap);
    double capbd = inst.MOS3capbd;
    double capbs = inst.MOS3capbs;

    // --- C matrix stamps (capacitances) ---
    C.add(inst.MOS3GgPtr,    capgd + capgs + capgb);
    C.add(inst.MOS3BbPtr,    capgb + capbd + capbs);
    C.add(inst.MOS3DPdpPtr,  capgd + capbd);
    C.add(inst.MOS3SPspPtr,  capgs + capbs);
    C.add(inst.MOS3GbPtr,   -capgb);
    C.add(inst.MOS3GdpPtr,  -capgd);
    C.add(inst.MOS3GspPtr,  -capgs);
    C.add(inst.MOS3BgPtr,   -capgb);
    C.add(inst.MOS3BdpPtr,  -capbd);
    C.add(inst.MOS3BspPtr,  -capbs);
    C.add(inst.MOS3DPgPtr,  -capgd);
    C.add(inst.MOS3DPbPtr,  -capbd);
    C.add(inst.MOS3SPgPtr,  -capgs);
    C.add(inst.MOS3SPbPtr,  -capbs);

    // --- G matrix stamps (conductances) ---
    G.add(inst.MOS3DdPtr,    inst.MOS3drainConductance);
    G.add(inst.MOS3SsPtr,    inst.MOS3sourceConductance);
    G.add(inst.MOS3BbPtr,    inst.MOS3gbd + inst.MOS3gbs);
    G.add(inst.MOS3DPdpPtr,  inst.MOS3drainConductance +
                              inst.MOS3gds + inst.MOS3gbd +
                              xrev * (inst.MOS3gm + inst.MOS3gmbs));
    G.add(inst.MOS3SPspPtr,  inst.MOS3sourceConductance +
                              inst.MOS3gds + inst.MOS3gbs +
                              xnrm * (inst.MOS3gm + inst.MOS3gmbs));
    G.add(inst.MOS3DdpPtr,  -inst.MOS3drainConductance);
    G.add(inst.MOS3SspPtr,  -inst.MOS3sourceConductance);
    G.add(inst.MOS3BdpPtr,  -inst.MOS3gbd);
    G.add(inst.MOS3BspPtr,  -inst.MOS3gbs);
    G.add(inst.MOS3DPdPtr,  -inst.MOS3drainConductance);
    G.add(inst.MOS3DPgPtr,   (xnrm - xrev) * inst.MOS3gm);
    G.add(inst.MOS3DPbPtr,  -inst.MOS3gbd + (xnrm - xrev) * inst.MOS3gmbs);
    G.add(inst.MOS3DPspPtr, -inst.MOS3gds -
                              xnrm * (inst.MOS3gm + inst.MOS3gmbs));
    G.add(inst.MOS3SPgPtr,  -(xnrm - xrev) * inst.MOS3gm);
    G.add(inst.MOS3SPsPtr,  -inst.MOS3sourceConductance);
    G.add(inst.MOS3SPbPtr,  -inst.MOS3gbs - (xnrm - xrev) * inst.MOS3gmbs);
    G.add(inst.MOS3SPdpPtr, -inst.MOS3gds -
                              xrev * (inst.MOS3gm + inst.MOS3gmbs));
}

// ---------------------------------------------------------------------------
// compute_trunc -- device-specific local truncation error for time stepping
//
// ngspice 47 mos3trun.c tests only the three Meyer gate charges (qgs, qgd,
// qgb). The junction charges qbd/qbs are integrated by MOS3load but do not
// take part in MOS3trunc's timestep proposal.
// ---------------------------------------------------------------------------
double MOS3Device::compute_trunc(const IntegratorCtx& ctx,
                              const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    static const int charge_offsets[] = {5, 8, 11};  // qgs, qgd, qgb
    for (int rel : charge_offsets)
        ckt_terr(state_base_ + rel, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// device_converged
// ---------------------------------------------------------------------------
bool MOS3Device::device_converged() const {
    return last_noncon_ == 0;
}

bool MOS3Device::device_converged(const std::vector<double>& solution) const {
    if (last_noncon_ != 0) return false;
    if (!state0_ || !model_) return true;

    // MOS3convTest, ngspice (Thomas L. Quarles, UC Berkeley): test the
    // newly solved CKTrhs against the currents and limited voltages from load.
    // UCB node zero is ground; neospice's solution omits that entry.
    const auto voltage = [&solution](int node) {
        return node == 0 ? 0.0 : solution.at(node - 1);
    };
    const double type = model_->MOS3type;
    const double vbs = type * (voltage(inst_.MOS3bNode) - voltage(inst_.MOS3sNodePrime));
    const double vgs = type * (voltage(inst_.MOS3gNode) - voltage(inst_.MOS3sNodePrime));
    const double vds = type * (voltage(inst_.MOS3dNodePrime) - voltage(inst_.MOS3sNodePrime));
    const double vbd = vbs - vds;
    const double vgd = vgs - vds;
    const double vgdo = state0_[inst_.MOS3vgs] - state0_[inst_.MOS3vds];
    const double delvbs = vbs - state0_[inst_.MOS3vbs];
    const double delvbd = vbd - state0_[inst_.MOS3vbd];
    const double delvgs = vgs - state0_[inst_.MOS3vgs];
    const double delvds = vds - state0_[inst_.MOS3vds];
    const double delvgd = vgd - vgdo;
    const double cdhat = inst_.MOS3mode >= 0
        ? inst_.MOS3cd - inst_.MOS3gbd * delvbd + inst_.MOS3gmbs * delvbs +
              inst_.MOS3gm * delvgs + inst_.MOS3gds * delvds
        : inst_.MOS3cd - (inst_.MOS3gbd - inst_.MOS3gmbs) * delvbd -
              inst_.MOS3gm * delvgd + inst_.MOS3gds * delvds;
    const double cbhat = inst_.MOS3cbs + inst_.MOS3cbd +
                         inst_.MOS3gbd * delvbd + inst_.MOS3gbs * delvbs;
    double tol = last_reltol_ * std::max(std::abs(cdhat), std::abs(inst_.MOS3cd)) + last_abstol_;
    if (std::abs(cdhat - inst_.MOS3cd) >= tol) return false;
    const double cb = inst_.MOS3cbs + inst_.MOS3cbd;
    tol = last_reltol_ * std::max(std::abs(cbhat), std::abs(cb)) + last_abstol_;
    if (std::abs(cbhat - cb) > tol) return false;
    return true;
}

// ---------------------------------------------------------------------------
// set_ic -- Initial conditions for VDS, VGS, VBS
// ---------------------------------------------------------------------------
void MOS3Device::set_ic(double vds, bool vds_given,
                        double vgs, bool vgs_given,
                        double vbs, bool vbs_given) {
    if (vds_given) { inst_.MOS3icVDS = vds; inst_.MOS3icVDSGiven = 1; }
    if (vgs_given) { inst_.MOS3icVGS = vgs; inst_.MOS3icVGSGiven = 1; }
    if (vbs_given) { inst_.MOS3icVBS = vbs; inst_.MOS3icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// query_param -- ngspice 47 mos3ask.c
//
// MOS3load already folds the multiplier M into Beta, the overlap and oxide
// capacitances and the junction saturation currents, and MOS3temp folds it
// into the series conductances, so the instance values are totals and
// mos3ask.c returns them unscaled. Keys resolve as ngspice's parmlookup does
// (the first IF_ASK entry of MOS3pTable with that keyword): "cgs", "cgd" and
// "cgb" are the MOS3_CAPGx entries, which add the overlap capacitance. The
// terminal currents are the DC/TRANOP forms of mos3ask.c.
// ---------------------------------------------------------------------------
std::optional<double>
MOS3Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);

    if (key == "temp")  return inst_.MOS3temp - 273.15;  // CONSTCtoK
    if (key == "dtemp") return inst_.MOS3dtemp;
    if (key == "m")     return inst_.MOS3m;
    if (key == "l")     return inst_.MOS3l;
    if (key == "w")     return inst_.MOS3w;
    if (key == "as")    return inst_.MOS3sourceArea;
    if (key == "ad")    return inst_.MOS3drainArea;
    if (key == "ps")    return inst_.MOS3sourcePerimiter;
    if (key == "pd")    return inst_.MOS3drainPerimiter;
    if (key == "nrs")   return inst_.MOS3sourceSquares;
    if (key == "nrd")   return inst_.MOS3drainSquares;
    if (key == "off")   return static_cast<double>(inst_.MOS3off);
    if (key == "icvbs") return inst_.MOS3icVBS;
    if (key == "icvds") return inst_.MOS3icVDS;
    if (key == "icvgs") return inst_.MOS3icVGS;
    if (key == "sourceconductance") return inst_.MOS3sourceConductance;
    if (key == "drainconductance")  return inst_.MOS3drainConductance;
    if (key == "rs")
        return inst_.MOS3sNodePrime != inst_.MOS3sNode
                   ? 1.0 / inst_.MOS3sourceConductance : 0.0;
    if (key == "rd")
        return inst_.MOS3dNodePrime != inst_.MOS3dNode
                   ? 1.0 / inst_.MOS3drainConductance : 0.0;
    if (key == "von")   return inst_.MOS3von;
    if (key == "vdsat") return inst_.MOS3vdsat;
    if (key == "sourcevcrit") return inst_.MOS3sourceVcrit;
    if (key == "drainvcrit")  return inst_.MOS3drainVcrit;
    if (key == "id" || key == "cd") return inst_.MOS3cd;
    if (key == "ibs")   return inst_.MOS3cbs;
    if (key == "ibd")   return inst_.MOS3cbd;
    if (key == "gmb" || key == "gmbs") return inst_.MOS3gmbs;
    if (key == "gm")    return inst_.MOS3gm;
    if (key == "gds")   return inst_.MOS3gds;
    if (key == "gbd")   return inst_.MOS3gbd;
    if (key == "gbs")   return inst_.MOS3gbs;
    if (key == "cbd")   return inst_.MOS3capbd;
    if (key == "cbs")   return inst_.MOS3capbs;
    if (key == "cbd0")  return inst_.MOS3Cbd;
    if (key == "cbdsw0") return inst_.MOS3Cbdsw;
    if (key == "cbs0")  return inst_.MOS3Cbs;
    if (key == "cbssw0") return inst_.MOS3Cbssw;

    if (!state0_ || state_base_ < 0 || !model_) return std::nullopt;
    const double* s = state0_;
    const double weff = inst_.MOS3w + model_->MOS3widthAdjust - 2 * model_->MOS3widthNarrow;
    if (key == "vbd")  return s[inst_.MOS3vbd];
    if (key == "vbs")  return s[inst_.MOS3vbs];
    if (key == "vgs")  return s[inst_.MOS3vgs];
    if (key == "vds")  return s[inst_.MOS3vds];
    if (key == "cgs")
        return 2 * s[inst_.MOS3capgs] +
               model_->MOS3gateSourceOverlapCapFactor * inst_.MOS3m * weff;
    if (key == "cgd")
        return 2 * s[inst_.MOS3capgd] +
               model_->MOS3gateDrainOverlapCapFactor * inst_.MOS3m * weff;
    if (key == "cgb")
        return 2 * s[inst_.MOS3capgb] +
               model_->MOS3gateBulkOverlapCapFactor * inst_.MOS3m *
                   (inst_.MOS3l + model_->MOS3lengthAdjust - 2 * model_->MOS3latDiff);
    if (key == "qgs")  return s[inst_.MOS3qgs];
    if (key == "cqgs") return s[inst_.MOS3cqgs];
    if (key == "qgd")  return s[inst_.MOS3qgd];
    if (key == "cqgd") return s[inst_.MOS3cqgd];
    if (key == "qgb")  return s[inst_.MOS3qgb];
    if (key == "cqgb") return s[inst_.MOS3cqgb];
    if (key == "qbd")  return s[inst_.MOS3qbd];
    if (key == "cqbd") return s[inst_.MOS3cqbd];
    if (key == "qbs")  return s[inst_.MOS3qbs];
    if (key == "cqbs") return s[inst_.MOS3cqbs];
    if (key == "ib")   return inst_.MOS3cbd + inst_.MOS3cbs - s[inst_.MOS3cqgb];
    if (key == "ig")   return 0.0;  // DOING_DCOP / TRANOP value
    if (key == "is")
        return -inst_.MOS3cd - (inst_.MOS3cbd + inst_.MOS3cbs - s[inst_.MOS3cqgb]);

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources -- ngspice 47 mos3noi.c
//
//   rd, rs: thermal noise of the series conductances (already M-scaled by
//           MOS3temp) at the instance temperature (NevalSrcInstanceTemp).
//   id:     channel thermal noise. NLEV < 3: Sid = 2/3 |gm|; NLEV = 3: the
//           GDSNOI-scaled charge-sheet expression, zero below threshold.
//   1/f:    flicker noise selected by NLEV (default 2), with the effective
//           width W - 2*WD. The SPICE3 compatibility branch
//           (ngbehavior=spice3) is not modelled; neospice runs ngspice's
//           default behaviour.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> MOS3Device::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double N_MINLOG = 1e-38;
    std::vector<NoiseSource> sources;

    // Neospice node indices (ucb-1): -1 is ground.
    const int32_t d_node  = inst_.MOS3dNode - 1;
    const int32_t s_node  = inst_.MOS3sNode - 1;
    const int32_t dp_node = inst_.MOS3dNodePrime - 1;
    const int32_t sp_node = inst_.MOS3sNodePrime - 1;

    const double dtemp = inst_.MOS3tempGiven ? inst_.MOS3temp - sim_temp()
                                             : inst_.MOS3dtemp;
    const double four_kt = 4.0 * BOLTZMANN * (sim_temp() + dtemp);
    const double m = inst_.MOS3m;
    const double leff = inst_.MOS3l - 2 * model_->MOS3latDiff;
    const double weff = inst_.MOS3w - 2 * model_->MOS3widthNarrow;
    const double cox = model_->MOS3oxideCapFactor;

    sources.push_back({dp_node, d_node, four_kt * inst_.MOS3drainConductance});
    sources.push_back({sp_node, s_node, four_kt * inst_.MOS3sourceConductance});

    double Sid;
    if (model_->MOS3nlev < 3) {
        Sid = 2.0 / 3.0 * std::abs(inst_.MOS3gm);
    } else {
        const double vds = state0_[inst_.MOS3vds];
        const double vgs = state0_[inst_.MOS3vgs];
        const double vgd = vgs - vds;
        const double vgst = (inst_.MOS3mode == 1 ? vgs : vgd) -
                            model_->MOS3type * inst_.MOS3von;
        if (vgst > 0) {
            double alpha;
            if (vgst <= (vds * inst_.MOS3mode)) {
                alpha = 0.0;  // saturation region
            } else {
                alpha = 1.0 - (vds * inst_.MOS3mode / (model_->MOS3type * inst_.MOS3vdsat));
            }
            const double beta = inst_.MOS3tTransconductance * inst_.MOS3m * inst_.MOS3w / leff;
            Sid = 2.0 / 3.0 * beta * vgst * (1.0 + alpha + alpha * alpha) / (1.0 + alpha) *
                  model_->MOS3gdsnoi;
        } else {
            Sid = 0.0;  // subthreshold region
        }
    }
    sources.push_back({dp_node, sp_node, four_kt * Sid});

    const double kf = model_->MOS3fNcoef;
    const double af = model_->MOS3fNexp;
    double S_fl = 0.0;
    switch (model_->MOS3nlev) {
    case 0:
        S_fl = m * kf * std::exp(af * std::log(std::max(std::abs(inst_.MOS3cd / m), N_MINLOG))) /
               (freq * leff * leff * cox);
        break;
    case 1:
        S_fl = m * kf * std::exp(af * std::log(std::max(std::abs(inst_.MOS3cd / m), N_MINLOG))) /
               (freq * weff * leff * cox);
        break;
    case 2:
    case 3:
        S_fl = kf * inst_.MOS3gm * inst_.MOS3gm / m /
               (std::pow(freq, af) * weff * leff * cox);
        break;
    default:
        break;
    }
    sources.push_back({dp_node, sp_node, S_fl});

    return sources;
}

bool MOS3Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(mos3::MOS3pTable, mos3::MOS3pTSize, mos3::MOS3param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (MOS3getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void MOS3Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(MOS3);
    MOS3getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(MOS3);
}

} // namespace neospice
