#include "devices/mos1/mos1_device.hpp"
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
namespace neospice::mos1 {
    int MOS1setup(Shim::Matrix*, MOS1Model*, Shim::Ckt*, int*);
    int MOS1temp(MOS1Model*, Shim::Ckt*);
    int MOS1load(MOS1Model*, Shim::Ckt*);
}

namespace neospice::mos1 {
    int MOS1getic(MOS1Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::mos1;

// ---------------------------------------------------------------------------
// MOS1ModelCard destructor
// ---------------------------------------------------------------------------
MOS1ModelCard::~MOS1ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<MOS1Device>
MOS1Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, MOS1ModelCard& shared_card) {
    std::unique_ptr<MOS1Device> dev(new MOS1Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.MOS1name = dev->name().c_str();
    inst.MOS1modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.MOS1dNode = neo_to_ucb(n_d);
    inst.MOS1gNode = neo_to_ucb(n_g);
    inst.MOS1sNode = neo_to_ucb(n_s);
    inst.MOS1bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.MOS1w = geom.W;
    inst.MOS1wGiven = geom.wGiven ? 1 : 0;
    inst.MOS1l = geom.L;
    inst.MOS1lGiven = geom.lGiven ? 1 : 0;
    inst.MOS1drainArea = geom.AD;
    inst.MOS1drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.MOS1sourceArea = geom.AS;
    inst.MOS1sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.MOS1drainPerimiter = geom.PD;
    inst.MOS1drainPerimiterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.MOS1sourcePerimiter = geom.PS;
    inst.MOS1sourcePerimiterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.MOS1drainSquares = geom.NRD;
    inst.MOS1drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.MOS1sourceSquares = geom.NRS;
    inst.MOS1sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.MOS1m = geom.M;
    inst.MOS1mGiven = (geom.M != 1.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.MOS1nextInstance = shared_card.ucb.MOS1instances;
    shared_card.ucb.MOS1instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void MOS1Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(MOS1);
            int states = 0;
            int rc = MOS1setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(MOS1);
            return rc;
        },
        "MOS1setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void MOS1Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void MOS1Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(MOS1DdPtr);
    RESOLVE(MOS1GgPtr);
    RESOLVE(MOS1SsPtr);
    RESOLVE(MOS1BbPtr);
    RESOLVE(MOS1DPdpPtr);
    RESOLVE(MOS1SPspPtr);
    RESOLVE(MOS1DdpPtr);
    RESOLVE(MOS1GbPtr);
    RESOLVE(MOS1GdpPtr);
    RESOLVE(MOS1GspPtr);
    RESOLVE(MOS1SspPtr);
    RESOLVE(MOS1BdpPtr);
    RESOLVE(MOS1BspPtr);
    RESOLVE(MOS1DPspPtr);
    RESOLVE(MOS1DPdPtr);
    RESOLVE(MOS1BgPtr);
    RESOLVE(MOS1DPgPtr);
    RESOLVE(MOS1SPgPtr);
    RESOLVE(MOS1SPsPtr);
    RESOLVE(MOS1DPbPtr);
    RESOLVE(MOS1SPbPtr);
    RESOLVE(MOS1SPdpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void MOS1Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.MOS1states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void MOS1Device::evaluate(const std::vector<double>& voltages,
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

    // First-call MOS1temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = MOS1temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("MOS1temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    MOS1Instance* saved_head      = model_->MOS1instances;
    MOS1Instance* saved_next_inst = inst_.MOS1nextInstance;
    MOS1Model*    saved_next_mod  = model_->MOS1nextModel;
    model_->MOS1instances  = &inst_;
    inst_.MOS1nextInstance = nullptr;
    model_->MOS1nextModel  = nullptr;
    int rc = MOS1load(model_, &ckt);
    model_->MOS1instances  = saved_head;
    inst_.MOS1nextInstance = saved_next_inst;
    model_->MOS1nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("MOS1load failed with rc=" + std::to_string(rc));
    }

    last_noncon_ = ckt.CKTnoncon;
    last_reltol_ = sim_opts->reltol;
    last_abstol_ = sim_opts->abstol;

    // Private ghost arrays need folding. Shared arrays are folded once
    // by the Newton driver after all UCB-style devices have stamped.
    if (!use_shared_arrays) {
        for (int32_t k = 1; k <= max_neo_node_ + 1 && k < n_ghost; ++k) {
            if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
        }
    }
}

// ---------------------------------------------------------------------------
// ac_stamp — linearized small-signal AC stamp (G/C matrix split)
//
// Ported from ngspice mos1acld.c.  The AC solver combines the matrices
// as (G + jwC) at each frequency point.
// ---------------------------------------------------------------------------
void MOS1Device::ac_stamp(const std::vector<double>& /*voltages*/,
                            NumericMatrix& G,
                            NumericMatrix& C) {
    auto& inst = inst_;

    int xnrm, xrev;
    if (inst.MOS1mode < 0) {
        xnrm = 0;
        xrev = 1;
    } else {
        xnrm = 1;
        xrev = 0;
    }

    // Meyer's capacitor model
    double EffectiveLength = inst.MOS1l - 2 * model_->MOS1latDiff;
    double GateSourceOverlapCap = model_->MOS1gateSourceOverlapCapFactor *
                                  inst.MOS1m * inst.MOS1w;
    double GateDrainOverlapCap  = model_->MOS1gateDrainOverlapCapFactor *
                                  inst.MOS1m * inst.MOS1w;
    double GateBulkOverlapCap   = model_->MOS1gateBulkOverlapCapFactor *
                                  inst.MOS1m * EffectiveLength;

    // capgs/capgd/capgb from state — note the doubling (2x) per Meyer model
    double capgs = (state0_[inst.MOS1states + 4] +
                    state0_[inst.MOS1states + 4] +
                    GateSourceOverlapCap);
    double capgd = (state0_[inst.MOS1states + 7] +
                    state0_[inst.MOS1states + 7] +
                    GateDrainOverlapCap);
    double capgb = (state0_[inst.MOS1states + 10] +
                    state0_[inst.MOS1states + 10] +
                    GateBulkOverlapCap);
    double capbd = inst.MOS1capbd;
    double capbs = inst.MOS1capbs;

    // --- C matrix stamps (capacitances) ---
    C.add(inst.MOS1GgPtr,    capgd + capgs + capgb);
    C.add(inst.MOS1BbPtr,    capgb + capbd + capbs);
    C.add(inst.MOS1DPdpPtr,  capgd + capbd);
    C.add(inst.MOS1SPspPtr,  capgs + capbs);
    C.add(inst.MOS1GbPtr,   -capgb);
    C.add(inst.MOS1GdpPtr,  -capgd);
    C.add(inst.MOS1GspPtr,  -capgs);
    C.add(inst.MOS1BgPtr,   -capgb);
    C.add(inst.MOS1BdpPtr,  -capbd);
    C.add(inst.MOS1BspPtr,  -capbs);
    C.add(inst.MOS1DPgPtr,  -capgd);
    C.add(inst.MOS1DPbPtr,  -capbd);
    C.add(inst.MOS1SPgPtr,  -capgs);
    C.add(inst.MOS1SPbPtr,  -capbs);

    // --- G matrix stamps (conductances) ---
    G.add(inst.MOS1DdPtr,    inst.MOS1drainConductance);
    G.add(inst.MOS1SsPtr,    inst.MOS1sourceConductance);
    G.add(inst.MOS1BbPtr,    inst.MOS1gbd + inst.MOS1gbs);
    G.add(inst.MOS1DPdpPtr,  inst.MOS1drainConductance +
                              inst.MOS1gds + inst.MOS1gbd +
                              xrev * (inst.MOS1gm + inst.MOS1gmbs));
    G.add(inst.MOS1SPspPtr,  inst.MOS1sourceConductance +
                              inst.MOS1gds + inst.MOS1gbs +
                              xnrm * (inst.MOS1gm + inst.MOS1gmbs));
    G.add(inst.MOS1DdpPtr,  -inst.MOS1drainConductance);
    G.add(inst.MOS1SspPtr,  -inst.MOS1sourceConductance);
    G.add(inst.MOS1BdpPtr,  -inst.MOS1gbd);
    G.add(inst.MOS1BspPtr,  -inst.MOS1gbs);
    G.add(inst.MOS1DPdPtr,  -inst.MOS1drainConductance);
    G.add(inst.MOS1DPgPtr,   (xnrm - xrev) * inst.MOS1gm);
    G.add(inst.MOS1DPbPtr,  -inst.MOS1gbd + (xnrm - xrev) * inst.MOS1gmbs);
    G.add(inst.MOS1DPspPtr, -inst.MOS1gds -
                              xnrm * (inst.MOS1gm + inst.MOS1gmbs));
    G.add(inst.MOS1SPgPtr,  -(xnrm - xrev) * inst.MOS1gm);
    G.add(inst.MOS1SPsPtr,  -inst.MOS1sourceConductance);
    G.add(inst.MOS1SPbPtr,  -inst.MOS1gbs - (xnrm - xrev) * inst.MOS1gmbs);
    G.add(inst.MOS1SPdpPtr, -inst.MOS1gds -
                              xrev * (inst.MOS1gm + inst.MOS1gmbs));
}

// ---------------------------------------------------------------------------
// compute_trunc — device-specific local truncation error for time stepping
//
// MOS1trunc tests only the three Meyer gate-charge states. Junction
// depletion charges qbd/qbs are integrated by MOS1load but deliberately do
// not participate in this device's LTE timestep proposal in ngspice.
// ---------------------------------------------------------------------------
double MOS1Device::compute_trunc(const IntegratorCtx& ctx,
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
double MOS1Device::solution_value(const std::vector<double>& solution, int node) const {
    if (node <= 0) return 0.0;
    const int idx = node - 1;
    if (idx < 0 || idx >= static_cast<int>(solution.size())) return 0.0;
    return solution[idx];
}

bool MOS1Device::conv_test(const std::vector<double>& solution) const {
    if (!state0_ || !model_) return true;

    const double type = static_cast<double>(model_->MOS1type);
    const double vbs = type * (solution_value(solution, inst_.MOS1bNode) -
                               solution_value(solution, inst_.MOS1sNodePrime));
    const double vgs = type * (solution_value(solution, inst_.MOS1gNode) -
                               solution_value(solution, inst_.MOS1sNodePrime));
    const double vds = type * (solution_value(solution, inst_.MOS1dNodePrime) -
                               solution_value(solution, inst_.MOS1sNodePrime));
    const double vbd = vbs - vds;
    const double vgd = vgs - vds;
    const double vgdo = state0_[inst_.MOS1vgs] - state0_[inst_.MOS1vds];

    const double delvbs = vbs - state0_[inst_.MOS1vbs];
    const double delvbd = vbd - state0_[inst_.MOS1vbd];
    const double delvgs = vgs - state0_[inst_.MOS1vgs];
    const double delvds = vds - state0_[inst_.MOS1vds];
    const double delvgd = vgd - vgdo;

    double cdhat;
    if (inst_.MOS1mode >= 0) {
        cdhat = inst_.MOS1cd - inst_.MOS1gbd * delvbd +
                inst_.MOS1gmbs * delvbs + inst_.MOS1gm * delvgs +
                inst_.MOS1gds * delvds;
    } else {
        cdhat = inst_.MOS1cd - (inst_.MOS1gbd - inst_.MOS1gmbs) * delvbd -
                inst_.MOS1gm * delvgd + inst_.MOS1gds * delvds;
    }

    const double cbhat = inst_.MOS1cbs + inst_.MOS1cbd +
                         inst_.MOS1gbd * delvbd + inst_.MOS1gbs * delvbs;

    double tol = last_reltol_ * std::max(std::abs(cdhat), std::abs(inst_.MOS1cd)) + last_abstol_;
    if (std::abs(cdhat - inst_.MOS1cd) >= tol)
        return false;

    const double cb = inst_.MOS1cbs + inst_.MOS1cbd;
    tol = last_reltol_ * std::max(std::abs(cbhat), std::abs(cb)) + last_abstol_;
    if (std::abs(cbhat - cb) > tol)
        return false;
    return true;
}

bool MOS1Device::device_converged() const {
    return last_noncon_ == 0;
}

// ngspice 47 mos1conv.c (MOS1convTest). NIconvTest calls it (NEWCONV is
// defined in macros.h) in every analysis mode, TRANOP included, once the node
// voltages have converged, with the newly solved CKTrhs (neospice's
// `solution`).
bool MOS1Device::device_converged(const std::vector<double>& solution) const {
    return last_noncon_ == 0 && conv_test(solution);
}

// ---------------------------------------------------------------------------
// set_ic — Initial conditions for VDS, VGS, VBS
// ---------------------------------------------------------------------------
void MOS1Device::set_ic(double vds, bool vds_given,
                        double vgs, bool vgs_given,
                        double vbs, bool vbs_given) {
    if (vds_given) { inst_.MOS1icVDS = vds; inst_.MOS1icVDSGiven = 1; }
    if (vgs_given) { inst_.MOS1icVGS = vgs; inst_.MOS1icVGSGiven = 1; }
    if (vbs_given) { inst_.MOS1icVBS = vbs; inst_.MOS1icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 mos1ask.c
//
// MOS1load already folds the multiplier M into Beta, the overlap and oxide
// capacitances and the junction saturation currents, and MOS1temp folds it
// into the series conductances, so the instance values are totals and
// mos1ask.c returns them unscaled. Keys resolve as ngspice's parmlookup does:
// the first IF_ASK entry of MOS1pTable with that keyword wins, so "cgs" and
// "cgd" are MOS1_CGS/MOS1_CGD (twice the Meyer state, no overlap) and not
// the later MOS1_CAPGS/MOS1_CAPGD entries. The terminal currents are the
// DC/TRANOP forms of mos1ask.c (no gate charge current).
// ---------------------------------------------------------------------------
std::optional<double>
MOS1Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);

    if (key == "temp")  return inst_.MOS1temp - 273.15;  // CONSTCtoK
    if (key == "dtemp") return inst_.MOS1dtemp;
    if (key == "m")     return inst_.MOS1m;
    if (key == "l")     return inst_.MOS1l;
    if (key == "w")     return inst_.MOS1w;
    if (key == "as")    return inst_.MOS1sourceArea;
    if (key == "ad")    return inst_.MOS1drainArea;
    if (key == "ps")    return inst_.MOS1sourcePerimiter;
    if (key == "pd")    return inst_.MOS1drainPerimiter;
    if (key == "nrs")   return inst_.MOS1sourceSquares;
    if (key == "nrd")   return inst_.MOS1drainSquares;
    if (key == "off")   return static_cast<double>(inst_.MOS1off);
    if (key == "icvbs") return inst_.MOS1icVBS;
    if (key == "icvds") return inst_.MOS1icVDS;
    if (key == "icvgs") return inst_.MOS1icVGS;
    if (key == "sourceconductance") return inst_.MOS1sourceConductance;
    if (key == "rs")
        return inst_.MOS1sNodePrime != inst_.MOS1sNode
                   ? 1.0 / inst_.MOS1sourceConductance : 0.0;
    if (key == "drainconductance") return inst_.MOS1drainConductance;
    if (key == "rd")
        return inst_.MOS1dNodePrime != inst_.MOS1dNode
                   ? 1.0 / inst_.MOS1drainConductance : 0.0;
    if (key == "von")   return inst_.MOS1von;
    if (key == "vdsat") return inst_.MOS1vdsat;
    if (key == "sourcevcrit") return inst_.MOS1sourceVcrit;
    if (key == "drainvcrit")  return inst_.MOS1drainVcrit;
    if (key == "id")    return inst_.MOS1cd;
    if (key == "ibs")   return inst_.MOS1cbs;
    if (key == "ibd")   return inst_.MOS1cbd;
    if (key == "gmb" || key == "gmbs") return inst_.MOS1gmbs;
    if (key == "gm")    return inst_.MOS1gm;
    if (key == "gds")   return inst_.MOS1gds;
    if (key == "gbd")   return inst_.MOS1gbd;
    if (key == "gbs")   return inst_.MOS1gbs;
    if (key == "cbd")   return inst_.MOS1capbd;
    if (key == "cbs")   return inst_.MOS1capbs;
    if (key == "cbd0")  return inst_.MOS1Cbd;
    if (key == "cbdsw0") return inst_.MOS1Cbdsw;
    if (key == "cbs0")  return inst_.MOS1Cbs;
    if (key == "cbssw0") return inst_.MOS1Cbssw;

    if (!state0_ || state_base_ < 0 || !model_) return std::nullopt;
    const double* s = state0_;
    if (key == "vbd")  return s[inst_.MOS1vbd];
    if (key == "vbs")  return s[inst_.MOS1vbs];
    if (key == "vgs")  return s[inst_.MOS1vgs];
    if (key == "vds")  return s[inst_.MOS1vds];
    if (key == "cgs")  return 2 * s[inst_.MOS1capgs];
    if (key == "cgd")  return 2 * s[inst_.MOS1capgd];
    if (key == "cgb")
        return 2 * s[inst_.MOS1capgb] +
               model_->MOS1gateBulkOverlapCapFactor * inst_.MOS1m *
                   (inst_.MOS1l - 2 * model_->MOS1latDiff);
    if (key == "qgs")  return s[inst_.MOS1qgs];
    if (key == "cqgs") return s[inst_.MOS1cqgs];
    if (key == "qgd")  return s[inst_.MOS1qgd];
    if (key == "cqgd") return s[inst_.MOS1cqgd];
    if (key == "qgb")  return s[inst_.MOS1qgb];
    if (key == "cqgb") return s[inst_.MOS1cqgb];
    if (key == "qbd")  return s[inst_.MOS1qbd];
    if (key == "cqbd") return s[inst_.MOS1cqbd];
    if (key == "qbs")  return s[inst_.MOS1qbs];
    if (key == "cqbs") return s[inst_.MOS1cqbs];
    if (key == "ib")   return inst_.MOS1cbd + inst_.MOS1cbs - s[inst_.MOS1cqgb];
    if (key == "ig")   return 0.0;  // DOING_DCOP / TRANOP value
    if (key == "is")
        return -inst_.MOS1cd - (inst_.MOS1cbd + inst_.MOS1cbs - s[inst_.MOS1cqgb]);

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 mos1noi.c
//
//   rd, rs: thermal noise of the series conductances (already M-scaled by
//           MOS1temp) at the instance temperature (NevalSrcInstanceTemp).
//   id:     channel thermal noise. NLEV < 3: Sid = 2/3 |gm|; NLEV = 3: the
//           GDSNOI-scaled charge-sheet expression, zero below threshold.
//   1/f:    flicker noise selected by NLEV (default 2). COX is the model oxide
//           capacitance, or that of TOX = 1e-7 when it is zero. The SPICE3
//           compatibility branch (ngbehavior=spice3) is not modelled; neospice
//           runs ngspice's default behaviour.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> MOS1Device::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double N_MINLOG = 1e-38;
    std::vector<NoiseSource> sources;

    // Neospice node indices (ucb-1): -1 is ground.
    const int32_t d_node  = inst_.MOS1dNode - 1;
    const int32_t s_node  = inst_.MOS1sNode - 1;
    const int32_t dp_node = inst_.MOS1dNodePrime - 1;
    const int32_t sp_node = inst_.MOS1sNodePrime - 1;

    const double dtemp = inst_.MOS1tempGiven ? inst_.MOS1temp - sim_temp()
                                             : inst_.MOS1dtemp;
    const double four_kt = 4.0 * BOLTZMANN * (sim_temp() + dtemp);
    const double m = inst_.MOS1m;
    const double leff = inst_.MOS1l - 2 * model_->MOS1latDiff;

    double coxSquared = model_->MOS1oxideCapFactor == 0.0
                            ? 3.9 * 8.854214871e-12 / 1e-7
                            : model_->MOS1oxideCapFactor;
    coxSquared *= coxSquared;

    sources.push_back({dp_node, d_node, four_kt * inst_.MOS1drainConductance});
    sources.push_back({sp_node, s_node, four_kt * inst_.MOS1sourceConductance});

    double Sid;
    if (model_->MOS1nlev < 3) {
        Sid = 2.0 / 3.0 * std::abs(inst_.MOS1gm);
    } else {
        const double vds = state0_[inst_.MOS1vds];
        const double vgs = state0_[inst_.MOS1vgs];
        const double vgd = vgs - vds;
        const double vgst = (inst_.MOS1mode == 1 ? vgs : vgd) -
                            model_->MOS1type * inst_.MOS1von;
        if (vgst > 0) {
            double alpha;
            if (vgst <= (vds * inst_.MOS1mode)) {
                alpha = 0.0;  // saturation region
            } else {
                alpha = 1.0 - (vds * inst_.MOS1mode / (model_->MOS1type * inst_.MOS1vdsat));
            }
            const double beta = inst_.MOS1tTransconductance * inst_.MOS1m * inst_.MOS1w / leff;
            Sid = 2.0 / 3.0 * beta * vgst * (1.0 + alpha + alpha * alpha) / (1.0 + alpha) *
                  model_->MOS1gdsnoi;
        } else {
            Sid = 0.0;  // subthreshold region
        }
    }
    sources.push_back({dp_node, sp_node, four_kt * Sid});

    const double kf = model_->MOS1fNcoef;
    const double af = model_->MOS1fNexp;
    double S_fl = 0.0;
    switch (model_->MOS1nlev) {
    case 0:
        S_fl = m * kf * std::exp(af * std::log(std::max(std::abs(inst_.MOS1cd / m), N_MINLOG))) /
               (freq * leff * leff * std::sqrt(coxSquared));
        break;
    case 1:
        S_fl = m * kf * std::exp(af * std::log(std::max(std::abs(inst_.MOS1cd / m), N_MINLOG))) /
               (freq * inst_.MOS1w * leff * std::sqrt(coxSquared));
        break;
    case 2:
    case 3:
        S_fl = kf * inst_.MOS1gm * inst_.MOS1gm / m /
               (std::pow(freq, af) * inst_.MOS1w * leff * std::sqrt(coxSquared));
        break;
    default:
        break;
    }
    sources.push_back({dp_node, sp_node, S_fl});

    return sources;
}

bool MOS1Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(mos1::MOS1pTable, mos1::MOS1pTSize, mos1::MOS1param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (MOS1getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void MOS1Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(MOS1);
    MOS1getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(MOS1);
}

} // namespace neospice
