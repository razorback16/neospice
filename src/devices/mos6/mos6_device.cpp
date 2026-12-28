#include "devices/mos6/mos6_device.hpp"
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
namespace neospice::mos6 {
    int MOS6setup(Shim::Matrix*, MOS6Model*, Shim::Ckt*, int*);
    int MOS6temp(MOS6Model*, Shim::Ckt*);
    int MOS6load(MOS6Model*, Shim::Ckt*);
}

namespace neospice::mos6 {
    int MOS6getic(MOS6Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::mos6;

// ---------------------------------------------------------------------------
// MOS6ModelCard destructor
// ---------------------------------------------------------------------------
MOS6ModelCard::~MOS6ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<MOS6Device>
MOS6Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, MOS6ModelCard& shared_card) {
    std::unique_ptr<MOS6Device> dev(new MOS6Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.MOS6name = dev->name().c_str();
    inst.MOS6modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.MOS6dNode = neo_to_ucb(n_d);
    inst.MOS6gNode = neo_to_ucb(n_g);
    inst.MOS6sNode = neo_to_ucb(n_s);
    inst.MOS6bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.MOS6w = geom.W;
    inst.MOS6wGiven = geom.wGiven ? 1 : 0;
    inst.MOS6l = geom.L;
    inst.MOS6lGiven = geom.lGiven ? 1 : 0;
    inst.MOS6drainArea = geom.AD;
    inst.MOS6drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.MOS6sourceArea = geom.AS;
    inst.MOS6sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.MOS6drainPerimiter = geom.PD;
    inst.MOS6drainPerimiterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.MOS6sourcePerimiter = geom.PS;
    inst.MOS6sourcePerimiterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.MOS6drainSquares = geom.NRD;
    inst.MOS6drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.MOS6sourceSquares = geom.NRS;
    inst.MOS6sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.MOS6m = geom.M;
    inst.MOS6mGiven = (geom.M != 1.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.MOS6nextInstance = shared_card.ucb.MOS6instances;
    shared_card.ucb.MOS6instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void MOS6Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(MOS6);
            int states = 0;
            int rc = MOS6setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(MOS6);
            return rc;
        },
        "MOS6setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void MOS6Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void MOS6Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(MOS6DdPtr);
    RESOLVE(MOS6GgPtr);
    RESOLVE(MOS6SsPtr);
    RESOLVE(MOS6BbPtr);
    RESOLVE(MOS6DPdpPtr);
    RESOLVE(MOS6SPspPtr);
    RESOLVE(MOS6DdpPtr);
    RESOLVE(MOS6GbPtr);
    RESOLVE(MOS6GdpPtr);
    RESOLVE(MOS6GspPtr);
    RESOLVE(MOS6SspPtr);
    RESOLVE(MOS6BdpPtr);
    RESOLVE(MOS6BspPtr);
    RESOLVE(MOS6DPspPtr);
    RESOLVE(MOS6DPdPtr);
    RESOLVE(MOS6BgPtr);
    RESOLVE(MOS6DPgPtr);
    RESOLVE(MOS6SPgPtr);
    RESOLVE(MOS6SPsPtr);
    RESOLVE(MOS6DPbPtr);
    RESOLVE(MOS6SPbPtr);
    RESOLVE(MOS6SPdpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void MOS6Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.MOS6states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void MOS6Device::evaluate(const std::vector<double>& voltages,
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

    // First-call MOS6temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = MOS6temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("MOS6temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    MOS6Instance* saved_head      = model_->MOS6instances;
    MOS6Instance* saved_next_inst = inst_.MOS6nextInstance;
    MOS6Model*    saved_next_mod  = model_->MOS6nextModel;
    model_->MOS6instances  = &inst_;
    inst_.MOS6nextInstance = nullptr;
    model_->MOS6nextModel  = nullptr;
    int rc = MOS6load(model_, &ckt);
    model_->MOS6instances  = saved_head;
    inst_.MOS6nextInstance = saved_next_inst;
    model_->MOS6nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("MOS6load failed with rc=" + std::to_string(rc));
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
// compute_trunc — device-specific local truncation error for time stepping
//
// MOS6trunc tests only the three Meyer gate-charge states. Junction
// depletion charges qbd/qbs are integrated by MOS6load but deliberately do
// not participate in this device's LTE timestep proposal in ngspice.
// ---------------------------------------------------------------------------
double MOS6Device::compute_trunc(const IntegratorCtx& ctx,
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
double MOS6Device::solution_value(const std::vector<double>& solution, int node) const {
    if (node <= 0) return 0.0;
    const int idx = node - 1;
    if (idx < 0 || idx >= static_cast<int>(solution.size())) return 0.0;
    return solution[idx];
}

bool MOS6Device::conv_test(const std::vector<double>& solution) const {
    if (!state0_ || !model_) return true;

    const double type = static_cast<double>(model_->MOS6type);
    const double vbs = type * (solution_value(solution, inst_.MOS6bNode) -
                               solution_value(solution, inst_.MOS6sNodePrime));
    const double vgs = type * (solution_value(solution, inst_.MOS6gNode) -
                               solution_value(solution, inst_.MOS6sNodePrime));
    const double vds = type * (solution_value(solution, inst_.MOS6dNodePrime) -
                               solution_value(solution, inst_.MOS6sNodePrime));
    const double vbd = vbs - vds;
    const double vgd = vgs - vds;
    const double vgdo = state0_[inst_.MOS6vgs] - state0_[inst_.MOS6vds];

    const double delvbs = vbs - state0_[inst_.MOS6vbs];
    const double delvbd = vbd - state0_[inst_.MOS6vbd];
    const double delvgs = vgs - state0_[inst_.MOS6vgs];
    const double delvds = vds - state0_[inst_.MOS6vds];
    const double delvgd = vgd - vgdo;

    double cdhat;
    if (inst_.MOS6mode >= 0) {
        cdhat = inst_.MOS6cd - inst_.MOS6gbd * delvbd +
                inst_.MOS6gmbs * delvbs + inst_.MOS6gm * delvgs +
                inst_.MOS6gds * delvds;
    } else {
        cdhat = inst_.MOS6cd - (inst_.MOS6gbd - inst_.MOS6gmbs) * delvbd -
                inst_.MOS6gm * delvgd + inst_.MOS6gds * delvds;
    }

    const double cbhat = inst_.MOS6cbs + inst_.MOS6cbd +
                         inst_.MOS6gbd * delvbd + inst_.MOS6gbs * delvbs;

    double tol = last_reltol_ * std::max(std::abs(cdhat), std::abs(inst_.MOS6cd)) + last_abstol_;
    if (std::abs(cdhat - inst_.MOS6cd) >= tol)
        return false;

    const double cb = inst_.MOS6cbs + inst_.MOS6cbd;
    tol = last_reltol_ * std::max(std::abs(cbhat), std::abs(cb)) + last_abstol_;
    if (std::abs(cbhat - cb) > tol)
        return false;
    return true;
}

bool MOS6Device::device_converged() const {
    return last_noncon_ == 0;
}

// ngspice 47 mos6conv.c (MOS6convTest). NIconvTest calls it (NEWCONV is
// defined in macros.h) in every analysis mode, TRANOP included, once the node
// voltages have converged, with the newly solved CKTrhs (neospice's
// `solution`).
bool MOS6Device::device_converged(const std::vector<double>& solution) const {
    return last_noncon_ == 0 && conv_test(solution);
}

// ---------------------------------------------------------------------------
// set_ic — Initial conditions for VDS, VGS, VBS
// ---------------------------------------------------------------------------
void MOS6Device::set_ic(double vds, bool vds_given,
                        double vgs, bool vgs_given,
                        double vbs, bool vbs_given) {
    if (vds_given) { inst_.MOS6icVDS = vds; inst_.MOS6icVDSGiven = 1; }
    if (vgs_given) { inst_.MOS6icVGS = vgs; inst_.MOS6icVGSGiven = 1; }
    if (vbs_given) { inst_.MOS6icVBS = vbs; inst_.MOS6icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 mos6ask.c
//
// Unlike MOS1, MOS6load stamps the multiplier M at the matrix and right-hand
// side, so mos6ask.c scales every per-instance current, conductance,
// capacitance and charge by M (and divides the series resistances by it).
// Keys resolve as ngspice's parmlookup does through MOS6pTable: "cgs", "cgd"
// and "cgb" are MOS6_CAPGS/CAPGD/CAPGB (twice the Meyer state plus the
// overlap capacitance). 47 adds the gate-SOURCE overlap factor to MOS6_CAPGD;
// MOS6load charges the gate-drain overlap with its own factor, so the value
// here uses CGDO, as the model does.
// ---------------------------------------------------------------------------
std::optional<double>
MOS6Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.MOS6m;

    if (key == "temp")  return inst_.MOS6temp - 273.15;  // CONSTCtoK
    if (key == "dtemp") return inst_.MOS6dtemp;
    if (key == "m")     return inst_.MOS6m;
    if (key == "l")     return inst_.MOS6l;
    if (key == "w")     return inst_.MOS6w * m;
    if (key == "as")    return inst_.MOS6sourceArea * m;
    if (key == "ad")    return inst_.MOS6drainArea * m;
    if (key == "ps")    return inst_.MOS6sourcePerimiter * m;
    if (key == "pd")    return inst_.MOS6drainPerimiter * m;
    if (key == "nrs")   return inst_.MOS6sourceSquares * m;
    if (key == "nrd")   return inst_.MOS6drainSquares * m;
    if (key == "off")   return static_cast<double>(inst_.MOS6off);
    if (key == "icvbs") return inst_.MOS6icVBS;
    if (key == "icvds") return inst_.MOS6icVDS;
    if (key == "icvgs") return inst_.MOS6icVGS;
    if (key == "sourceconductance") return inst_.MOS6sourceConductance * m;
    if (key == "rs")
        return (inst_.MOS6sNodePrime != inst_.MOS6sNode
                    ? 1.0 / inst_.MOS6sourceConductance : 0.0) / m;
    if (key == "drainconductance") return inst_.MOS6drainConductance * m;
    if (key == "rd")
        return (inst_.MOS6dNodePrime != inst_.MOS6dNode
                    ? 1.0 / inst_.MOS6drainConductance : 0.0) / m;
    if (key == "von")   return inst_.MOS6von;
    if (key == "vdsat") return inst_.MOS6vdsat;
    if (key == "sourcevcrit") return inst_.MOS6sourceVcrit;
    if (key == "drainvcrit")  return inst_.MOS6drainVcrit;
    if (key == "id" || key == "cd") return inst_.MOS6cd * m;
    if (key == "ibs")   return inst_.MOS6cbs * m;
    if (key == "ibd")   return inst_.MOS6cbd * m;
    if (key == "gmb" || key == "gmbs") return inst_.MOS6gmbs * m;
    if (key == "gm")    return inst_.MOS6gm * m;
    if (key == "gds")   return inst_.MOS6gds * m;
    if (key == "gbd")   return inst_.MOS6gbd * m;
    if (key == "gbs")   return inst_.MOS6gbs * m;
    if (key == "cbd")   return inst_.MOS6capbd * m;
    if (key == "cbs")   return inst_.MOS6capbs * m;
    if (key == "cbd0")  return inst_.MOS6Cbd * m;
    if (key == "cbdsw0") return inst_.MOS6Cbdsw * m;
    if (key == "cbs0")  return inst_.MOS6Cbs * m;
    if (key == "cbssw0") return inst_.MOS6Cbssw * m;

    if (!state0_ || state_base_ < 0 || !model_) return std::nullopt;
    const double* s = state0_;
    if (key == "vbd")  return s[inst_.MOS6vbd];
    if (key == "vbs")  return s[inst_.MOS6vbs];
    if (key == "vgs")  return s[inst_.MOS6vgs];
    if (key == "vds")  return s[inst_.MOS6vds];
    if (key == "cgs")
        return (2 * s[inst_.MOS6capgs] +
                model_->MOS6gateSourceOverlapCapFactor * inst_.MOS6w) * m;
    if (key == "cgd")
        return (2 * s[inst_.MOS6capgd] +
                model_->MOS6gateDrainOverlapCapFactor * inst_.MOS6w) * m;
    if (key == "cgb")
        return (2 * s[inst_.MOS6capgb] +
                model_->MOS6gateBulkOverlapCapFactor *
                    (inst_.MOS6l - 2 * model_->MOS6latDiff)) * m;
    if (key == "qgs")  return s[inst_.MOS6qgs] * m;
    if (key == "cqgs") return s[inst_.MOS6cqgs] * m;
    if (key == "qgd")  return s[inst_.MOS6qgd] * m;
    if (key == "cqgd") return s[inst_.MOS6cqgd] * m;
    if (key == "qgb")  return s[inst_.MOS6qgb] * m;
    if (key == "cqgb") return s[inst_.MOS6cqgb] * m;
    if (key == "qbd")  return s[inst_.MOS6qbd] * m;
    if (key == "cqbd") return s[inst_.MOS6cqbd] * m;
    if (key == "qbs")  return s[inst_.MOS6qbs] * m;
    if (key == "cqbs") return s[inst_.MOS6cqbs] * m;
    if (key == "ib")   return (inst_.MOS6cbd + inst_.MOS6cbs - s[inst_.MOS6cqgb]) * m;
    if (key == "ig")   return 0.0;  // DOING_DCOP / TRANOP value
    if (key == "is")
        return (-inst_.MOS6cd - (inst_.MOS6cbd + inst_.MOS6cbs - s[inst_.MOS6cqgb])) * m;

    return std::nullopt;
}

bool MOS6Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(mos6::MOS6pTable, mos6::MOS6pTSize, mos6::MOS6param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (MOS6getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void MOS6Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(MOS6);
    MOS6getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(MOS6);
}

} // namespace neospice
