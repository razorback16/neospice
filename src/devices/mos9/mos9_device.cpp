#include "devices/mos9/mos9_device.hpp"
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
namespace neospice::mos9 {
    int MOS9setup(Shim::Matrix*, MOS9Model*, Shim::Ckt*, int*);
    int MOS9temp(MOS9Model*, Shim::Ckt*);
    int MOS9load(MOS9Model*, Shim::Ckt*);
}

namespace neospice::mos9 {
    int MOS9getic(MOS9Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::mos9;

// ---------------------------------------------------------------------------
// MOS9ModelCard destructor
// ---------------------------------------------------------------------------
MOS9ModelCard::~MOS9ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<MOS9Device>
MOS9Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, MOS9ModelCard& shared_card) {
    std::unique_ptr<MOS9Device> dev(new MOS9Device(std::move(name)));
    dev->model_ = &shared_card.ucb;
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};

    auto& inst = dev->inst_;
    inst.MOS9name = dev->name().c_str();
    inst.MOS9modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.MOS9dNode = neo_to_ucb(n_d);
    inst.MOS9gNode = neo_to_ucb(n_g);
    inst.MOS9sNode = neo_to_ucb(n_s);
    inst.MOS9bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.MOS9w = geom.W;
    inst.MOS9wGiven = geom.wGiven ? 1 : 0;
    inst.MOS9l = geom.L;
    inst.MOS9lGiven = geom.lGiven ? 1 : 0;
    inst.MOS9drainArea = geom.AD;
    inst.MOS9drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.MOS9sourceArea = geom.AS;
    inst.MOS9sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.MOS9drainPerimiter = geom.PD;
    inst.MOS9drainPerimiterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.MOS9sourcePerimiter = geom.PS;
    inst.MOS9sourcePerimiterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.MOS9drainSquares = geom.NRD;
    inst.MOS9drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.MOS9sourceSquares = geom.NRS;
    inst.MOS9sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.MOS9m = geom.M;
    inst.MOS9mGiven = (geom.M != 1.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.MOS9nextInstance = shared_card.ucb.MOS9instances;
    shared_card.ucb.MOS9instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void MOS9Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            // mos9setup defaults AD from .options DEFAD.
            c.CKTdefaultMosAD = ckt.options.defad;
            UCB_SPLICE_INSTANCE(MOS9);
            int states = 0;
            int rc = MOS9setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(MOS9);
            return rc;
        },
        "MOS9setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void MOS9Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void MOS9Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(MOS9DdPtr);
    RESOLVE(MOS9GgPtr);
    RESOLVE(MOS9SsPtr);
    RESOLVE(MOS9BbPtr);
    RESOLVE(MOS9DPdpPtr);
    RESOLVE(MOS9SPspPtr);
    RESOLVE(MOS9DdpPtr);
    RESOLVE(MOS9GbPtr);
    RESOLVE(MOS9GdpPtr);
    RESOLVE(MOS9GspPtr);
    RESOLVE(MOS9SspPtr);
    RESOLVE(MOS9BdpPtr);
    RESOLVE(MOS9BspPtr);
    RESOLVE(MOS9DPspPtr);
    RESOLVE(MOS9DPdPtr);
    RESOLVE(MOS9BgPtr);
    RESOLVE(MOS9DPgPtr);
    RESOLVE(MOS9SPgPtr);
    RESOLVE(MOS9SPsPtr);
    RESOLVE(MOS9DPbPtr);
    RESOLVE(MOS9SPbPtr);
    RESOLVE(MOS9SPdpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void MOS9Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.MOS9states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void MOS9Device::evaluate(const std::vector<double>& voltages,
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

    // First-call MOS9temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = MOS9temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("MOS9temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    MOS9Instance* saved_head      = model_->MOS9instances;
    MOS9Instance* saved_next_inst = inst_.MOS9nextInstance;
    MOS9Model*    saved_next_mod  = model_->MOS9nextModel;
    model_->MOS9instances  = &inst_;
    inst_.MOS9nextInstance = nullptr;
    model_->MOS9nextModel  = nullptr;
    int rc = MOS9load(model_, &ckt);
    model_->MOS9instances  = saved_head;
    inst_.MOS9nextInstance = saved_next_inst;
    model_->MOS9nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("MOS9load failed with rc=" + std::to_string(rc));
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
// Ported from ngspice mos9acld.c.  The AC solver combines the matrices
// as (G + jwC) at each frequency point.
// ---------------------------------------------------------------------------
void MOS9Device::ac_stamp(const std::vector<double>& /*voltages*/,
                            NumericMatrix& G,
                            NumericMatrix& C) {
    auto& inst = inst_;

    int xnrm, xrev;
    if (inst.MOS9mode < 0) {
        xnrm = 0;
        xrev = 1;
    } else {
        xnrm = 1;
        xrev = 0;
    }

    // Meyer's capacitor model -- MOS9 uses width/length adjustments
    double EffectiveWidth = inst.MOS9w - 2 * model_->MOS9widthNarrow +
                            model_->MOS9widthAdjust;
    double EffectiveLength = inst.MOS9l - 2 * model_->MOS9latDiff +
                             model_->MOS9lengthAdjust;
    double GateSourceOverlapCap = model_->MOS9gateSourceOverlapCapFactor *
                                  inst.MOS9m * EffectiveWidth;
    double GateDrainOverlapCap  = model_->MOS9gateDrainOverlapCapFactor *
                                  inst.MOS9m * EffectiveWidth;
    double GateBulkOverlapCap   = model_->MOS9gateBulkOverlapCapFactor *
                                  inst.MOS9m * EffectiveLength;

    // capgs/capgd/capgb from state -- note the doubling (2x) per Meyer model
    double capgs = (state0_[inst.MOS9states + 4] +
                    state0_[inst.MOS9states + 4] +
                    GateSourceOverlapCap);
    double capgd = (state0_[inst.MOS9states + 7] +
                    state0_[inst.MOS9states + 7] +
                    GateDrainOverlapCap);
    double capgb = (state0_[inst.MOS9states + 10] +
                    state0_[inst.MOS9states + 10] +
                    GateBulkOverlapCap);
    double capbd = inst.MOS9capbd;
    double capbs = inst.MOS9capbs;

    // --- C matrix stamps (capacitances) ---
    C.add(inst.MOS9GgPtr,    capgd + capgs + capgb);
    C.add(inst.MOS9BbPtr,    capgb + capbd + capbs);
    C.add(inst.MOS9DPdpPtr,  capgd + capbd);
    C.add(inst.MOS9SPspPtr,  capgs + capbs);
    C.add(inst.MOS9GbPtr,   -capgb);
    C.add(inst.MOS9GdpPtr,  -capgd);
    C.add(inst.MOS9GspPtr,  -capgs);
    C.add(inst.MOS9BgPtr,   -capgb);
    C.add(inst.MOS9BdpPtr,  -capbd);
    C.add(inst.MOS9BspPtr,  -capbs);
    C.add(inst.MOS9DPgPtr,  -capgd);
    C.add(inst.MOS9DPbPtr,  -capbd);
    C.add(inst.MOS9SPgPtr,  -capgs);
    C.add(inst.MOS9SPbPtr,  -capbs);

    // --- G matrix stamps (conductances) ---
    G.add(inst.MOS9DdPtr,    inst.MOS9drainConductance);
    G.add(inst.MOS9SsPtr,    inst.MOS9sourceConductance);
    G.add(inst.MOS9BbPtr,    inst.MOS9gbd + inst.MOS9gbs);
    G.add(inst.MOS9DPdpPtr,  inst.MOS9drainConductance +
                              inst.MOS9gds + inst.MOS9gbd +
                              xrev * (inst.MOS9gm + inst.MOS9gmbs));
    G.add(inst.MOS9SPspPtr,  inst.MOS9sourceConductance +
                              inst.MOS9gds + inst.MOS9gbs +
                              xnrm * (inst.MOS9gm + inst.MOS9gmbs));
    G.add(inst.MOS9DdpPtr,  -inst.MOS9drainConductance);
    G.add(inst.MOS9SspPtr,  -inst.MOS9sourceConductance);
    G.add(inst.MOS9BdpPtr,  -inst.MOS9gbd);
    G.add(inst.MOS9BspPtr,  -inst.MOS9gbs);
    G.add(inst.MOS9DPdPtr,  -inst.MOS9drainConductance);
    G.add(inst.MOS9DPgPtr,   (xnrm - xrev) * inst.MOS9gm);
    G.add(inst.MOS9DPbPtr,  -inst.MOS9gbd + (xnrm - xrev) * inst.MOS9gmbs);
    G.add(inst.MOS9DPspPtr, -inst.MOS9gds -
                              xnrm * (inst.MOS9gm + inst.MOS9gmbs));
    G.add(inst.MOS9SPgPtr,  -(xnrm - xrev) * inst.MOS9gm);
    G.add(inst.MOS9SPsPtr,  -inst.MOS9sourceConductance);
    G.add(inst.MOS9SPbPtr,  -inst.MOS9gbs - (xnrm - xrev) * inst.MOS9gmbs);
    G.add(inst.MOS9SPdpPtr, -inst.MOS9gds -
                              xrev * (inst.MOS9gm + inst.MOS9gmbs));
}

// ---------------------------------------------------------------------------
// compute_trunc -- device-specific local truncation error for time stepping
//
// ngspice 47 mos9trun.c tests only the three Meyer gate charges (qgs, qgd,
// qgb). The junction charges qbd/qbs are integrated by MOS9load but do not
// take part in MOS9trunc's timestep proposal.
// ---------------------------------------------------------------------------
double MOS9Device::compute_trunc(const IntegratorCtx& ctx,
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
bool MOS9Device::device_converged() const {
    return last_noncon_ == 0;
}

// ngspice 47 mos9conv.c (MOS9convTest). NIconvTest calls it (NEWCONV is
// defined in macros.h) once the node voltages have converged, with the newly
// solved CKTrhs, i.e. neospice's `solution`. UCB node zero is ground;
// neospice's solution omits that entry.
bool MOS9Device::device_converged(const std::vector<double>& solution) const {
    if (last_noncon_ != 0) return false;
    if (!state0_ || !model_) return true;

    const auto voltage = [&solution](int node) {
        return node == 0 ? 0.0 : solution.at(node - 1);
    };
    const double type = model_->MOS9type;
    const double vbs = type * (voltage(inst_.MOS9bNode) - voltage(inst_.MOS9sNodePrime));
    const double vgs = type * (voltage(inst_.MOS9gNode) - voltage(inst_.MOS9sNodePrime));
    const double vds = type * (voltage(inst_.MOS9dNodePrime) - voltage(inst_.MOS9sNodePrime));
    const double vbd = vbs - vds;
    const double vgd = vgs - vds;
    const double vgdo = state0_[inst_.MOS9vgs] - state0_[inst_.MOS9vds];
    const double delvbs = vbs - state0_[inst_.MOS9vbs];
    const double delvbd = vbd - state0_[inst_.MOS9vbd];
    const double delvgs = vgs - state0_[inst_.MOS9vgs];
    const double delvds = vds - state0_[inst_.MOS9vds];
    const double delvgd = vgd - vgdo;

    double cdhat;
    if (inst_.MOS9mode >= 0) {
        cdhat = inst_.MOS9cd - inst_.MOS9gbd * delvbd + inst_.MOS9gmbs * delvbs +
                inst_.MOS9gm * delvgs + inst_.MOS9gds * delvds;
    } else {
        cdhat = inst_.MOS9cd - (inst_.MOS9gbd - inst_.MOS9gmbs) * delvbd -
                inst_.MOS9gm * delvgd + inst_.MOS9gds * delvds;
    }
    const double cbhat = inst_.MOS9cbs + inst_.MOS9cbd +
                         inst_.MOS9gbd * delvbd + inst_.MOS9gbs * delvbs;

    double tol = last_reltol_ * std::max(std::abs(cdhat), std::abs(inst_.MOS9cd)) + last_abstol_;
    if (std::abs(cdhat - inst_.MOS9cd) >= tol)
        return false;

    const double cb = inst_.MOS9cbs + inst_.MOS9cbd;
    tol = last_reltol_ * std::max(std::abs(cbhat), std::abs(cb)) + last_abstol_;
    if (std::abs(cbhat - cb) > tol)
        return false;
    return true;
}

// ---------------------------------------------------------------------------
// set_ic -- Initial conditions for VDS, VGS, VBS
// ---------------------------------------------------------------------------
void MOS9Device::set_ic(double vds, bool vds_given,
                        double vgs, bool vgs_given,
                        double vbs, bool vbs_given) {
    if (vds_given) { inst_.MOS9icVDS = vds; inst_.MOS9icVDSGiven = 1; }
    if (vgs_given) { inst_.MOS9icVGS = vgs; inst_.MOS9icVGSGiven = 1; }
    if (vbs_given) { inst_.MOS9icVBS = vbs; inst_.MOS9icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// query_param -- ngspice 47 mos9ask.c
//
// MOS9load already folds the multiplier M into Beta, the overlap and oxide
// capacitances and the junction saturation currents, and MOS9temp folds it
// into the series conductances, so the instance values are totals and
// mos9ask.c returns them unscaled. Keys resolve as ngspice's parmlookup does
// (the first IF_ASK entry of MOS9pTable with that keyword): "cgs", "cgd" and
// "cgb" are the MOS9_CAPGx entries, which add the overlap capacitance. The
// terminal currents are the DC/TRANOP forms of mos9ask.c.
// MOS9pTable lists "dtemp", but mos9ask.c has no MOS9_DTEMP case
// (E_BADPARM), so it is not answered here.
// ---------------------------------------------------------------------------
std::optional<double>
MOS9Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);

    if (key == "temp")  return inst_.MOS9temp - 273.15;  // CONSTCtoK
    if (key == "m")     return inst_.MOS9m;
    if (key == "l")     return inst_.MOS9l;
    if (key == "w")     return inst_.MOS9w;
    if (key == "as")    return inst_.MOS9sourceArea;
    if (key == "ad")    return inst_.MOS9drainArea;
    if (key == "ps")    return inst_.MOS9sourcePerimiter;
    if (key == "pd")    return inst_.MOS9drainPerimiter;
    if (key == "nrs")   return inst_.MOS9sourceSquares;
    if (key == "nrd")   return inst_.MOS9drainSquares;
    if (key == "off")   return static_cast<double>(inst_.MOS9off);
    if (key == "icvbs") return inst_.MOS9icVBS;
    if (key == "icvds") return inst_.MOS9icVDS;
    if (key == "icvgs") return inst_.MOS9icVGS;
    if (key == "sourceconductance") return inst_.MOS9sourceConductance;
    if (key == "drainconductance")  return inst_.MOS9drainConductance;
    if (key == "rs")
        return inst_.MOS9sNodePrime != inst_.MOS9sNode
                   ? 1.0 / inst_.MOS9sourceConductance : 0.0;
    if (key == "rd")
        return inst_.MOS9dNodePrime != inst_.MOS9dNode
                   ? 1.0 / inst_.MOS9drainConductance : 0.0;
    if (key == "von")   return inst_.MOS9von;
    if (key == "vdsat") return inst_.MOS9vdsat;
    if (key == "sourcevcrit") return inst_.MOS9sourceVcrit;
    if (key == "drainvcrit")  return inst_.MOS9drainVcrit;
    if (key == "id" || key == "cd") return inst_.MOS9cd;
    if (key == "ibs")   return inst_.MOS9cbs;
    if (key == "ibd")   return inst_.MOS9cbd;
    if (key == "gmb" || key == "gmbs") return inst_.MOS9gmbs;
    if (key == "gm")    return inst_.MOS9gm;
    if (key == "gds")   return inst_.MOS9gds;
    if (key == "gbd")   return inst_.MOS9gbd;
    if (key == "gbs")   return inst_.MOS9gbs;
    if (key == "cbd")   return inst_.MOS9capbd;
    if (key == "cbs")   return inst_.MOS9capbs;
    if (key == "cbd0")  return inst_.MOS9Cbd;
    if (key == "cbdsw0") return inst_.MOS9Cbdsw;
    if (key == "cbs0")  return inst_.MOS9Cbs;
    if (key == "cbssw0") return inst_.MOS9Cbssw;

    if (!state0_ || state_base_ < 0 || !model_) return std::nullopt;
    const double* s = state0_;
    const double weff = inst_.MOS9w + model_->MOS9widthAdjust - 2 * model_->MOS9widthNarrow;
    if (key == "vbd")  return s[inst_.MOS9vbd];
    if (key == "vbs")  return s[inst_.MOS9vbs];
    if (key == "vgs")  return s[inst_.MOS9vgs];
    if (key == "vds")  return s[inst_.MOS9vds];
    if (key == "cgs")
        return 2 * s[inst_.MOS9capgs] +
               model_->MOS9gateSourceOverlapCapFactor * inst_.MOS9m * weff;
    if (key == "cgd")
        return 2 * s[inst_.MOS9capgd] +
               model_->MOS9gateDrainOverlapCapFactor * inst_.MOS9m * weff;
    if (key == "cgb")
        return 2 * s[inst_.MOS9capgb] +
               model_->MOS9gateBulkOverlapCapFactor * inst_.MOS9m *
                   (inst_.MOS9l + model_->MOS9lengthAdjust - 2 * model_->MOS9latDiff);
    if (key == "qgs")  return s[inst_.MOS9qgs];
    if (key == "cqgs") return s[inst_.MOS9cqgs];
    if (key == "qgd")  return s[inst_.MOS9qgd];
    if (key == "cqgd") return s[inst_.MOS9cqgd];
    if (key == "qgb")  return s[inst_.MOS9qgb];
    if (key == "cqgb") return s[inst_.MOS9cqgb];
    if (key == "qbd")  return s[inst_.MOS9qbd];
    if (key == "cqbd") return s[inst_.MOS9cqbd];
    if (key == "qbs")  return s[inst_.MOS9qbs];
    if (key == "cqbs") return s[inst_.MOS9cqbs];
    if (key == "ib")   return inst_.MOS9cbd + inst_.MOS9cbs - s[inst_.MOS9cqgb];
    if (key == "ig")   return 0.0;  // DOING_DCOP / TRANOP value
    if (key == "is")
        return -inst_.MOS9cd - (inst_.MOS9cbd + inst_.MOS9cbs - s[inst_.MOS9cqgb]);

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources -- ngspice 47 mos9noi.c
//
// Unlike MOS1/2/3, MOS9noise evaluates its thermal sources with NevalSrc, i.e.
// at the circuit temperature CKTtemp, not the instance TEMP/DTEMP. The
// conductances and gm already include M. MOS9 has no NLEV: the flicker noise
// is M*KF*|Id/M|^AF / (f * Weff * Leff * COX^2) with Weff = W - 2*WD.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> MOS9Device::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double N_MINLOG = 1e-38;
    std::vector<NoiseSource> sources;

    // Neospice node indices (ucb-1): -1 is ground.
    const int32_t d_node  = inst_.MOS9dNode - 1;
    const int32_t s_node  = inst_.MOS9sNode - 1;
    const int32_t dp_node = inst_.MOS9dNodePrime - 1;
    const int32_t sp_node = inst_.MOS9sNodePrime - 1;

    const double four_kt = 4.0 * BOLTZMANN * sim_temp();
    const double m = inst_.MOS9m;

    sources.push_back({dp_node, d_node, four_kt * inst_.MOS9drainConductance});
    sources.push_back({sp_node, s_node, four_kt * inst_.MOS9sourceConductance});
    sources.push_back({dp_node, sp_node, four_kt * (2.0 / 3.0 * std::abs(inst_.MOS9gm))});

    const double S_fl = m * model_->MOS9fNcoef *
        std::exp(model_->MOS9fNexp *
                 std::log(std::max(std::abs(inst_.MOS9cd / m), N_MINLOG))) /
        (freq *
         (inst_.MOS9w - 2 * model_->MOS9widthNarrow) *
         (inst_.MOS9l - 2 * model_->MOS9latDiff) *
         model_->MOS9oxideCapFactor * model_->MOS9oxideCapFactor);
    sources.push_back({dp_node, sp_node, S_fl});

    return sources;
}

bool MOS9Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(mos9::MOS9pTable, mos9::MOS9pTSize, mos9::MOS9param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (MOS9getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void MOS9Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(MOS9);
    MOS9getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(MOS9);
}

} // namespace neospice
