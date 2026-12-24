#include "devices/bsimsoi/bsimsoi_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_ac_matrix.hpp"
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <cmath>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::bsimsoi {
    int B4SOIsetup(Shim::Matrix*, B4SOIModel*, Shim::Ckt*, int*);
    int B4SOItemp(B4SOIModel*, Shim::Ckt*);
    int B4SOIload(B4SOIModel*, Shim::Ckt*);
    int B4SOIconvTest(B4SOIModel*, Shim::Ckt*);
}

namespace neospice::bsimsoi {
    int B4SOIgetic(B4SOIModel*, Shim::Ckt*);
}

namespace neospice::bsimsoi {
    int B4SOIacLoad(B4SOIModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsimsoi;

// ---------------------------------------------------------------------------
// B4SOIModelCard destructor
// ---------------------------------------------------------------------------
B4SOIModelCard::~B4SOIModelCard() {
    auto* p = ucb.pSizeDependParamKnot;
    while (p) {
        auto* next = p->pNext;
        std::free(p);
        p = next;
    }
    ucb.pSizeDependParamKnot = nullptr;
}

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<B4SOIDevice>
B4SOIDevice::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_e, int32_t n_p, int32_t n_b,
        int32_t n_t, const Geom& geom, B4SOIModelCard& shared_card) {
    std::unique_ptr<B4SOIDevice> dev(new B4SOIDevice(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_e};
    for (int32_t n : {n_p, n_b, n_t})
        if (n != ABSENT_NODE) dev->ext_nodes_.push_back(n);
    dev->model_ = &shared_card.ucb;

    if (!shared_card.ucb.B4SOIversionGiven) {
        shared_card.ucb.B4SOIversion = 4.4;
        shared_card.ucb.B4SOIversionGiven = 1;
    }

    auto& inst = dev->inst_;
    inst.B4SOIname = dev->name().c_str();
    inst.B4SOImodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.B4SOIdNode = neo_to_ucb(n_d);
    inst.B4SOIgNodeExt = neo_to_ucb(n_g);
    inst.B4SOIsNode = neo_to_ucb(n_s);
    inst.B4SOIeNode = neo_to_ucb(n_e);
    // inp2m.c binds the terminals the line gives and leaves the others at -1;
    // b4soiset.c:2262-2264 copies these into the working p, b and temperature
    // nodes at every setup.
    const auto ext = [](int32_t n) { return n == ABSENT_NODE ? -1 : neo_to_ucb(n); };
    inst.B4SOIpNodeExt = ext(n_p);
    inst.B4SOIbNodeExt = ext(n_b);
    inst.B4SOItempNodeExt = ext(n_t);
    inst.B4SOIpNode = inst.B4SOIpNodeExt;
    inst.B4SOIbNode = inst.B4SOIbNodeExt;
    inst.B4SOItempNode = inst.B4SOItempNodeExt;

    // Geometry.
    inst.B4SOIw = geom.W;
    inst.B4SOIwGiven = geom.wGiven ? 1 : 0;
    inst.B4SOIl = geom.L;
    inst.B4SOIlGiven = geom.lGiven ? 1 : 0;
    inst.B4SOIm = geom.M;
    inst.B4SOImGiven = 1;
    inst.B4SOIdrainArea = geom.AD;
    inst.B4SOIdrainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.B4SOIsourceArea = geom.AS;
    inst.B4SOIsourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.B4SOIdrainPerimeter = geom.PD;
    inst.B4SOIdrainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.B4SOIsourcePerimeter = geom.PS;
    inst.B4SOIsourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.B4SOIdrainSquares = geom.NRD;
    inst.B4SOIdrainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.B4SOIsourceSquares = geom.NRS;
    inst.B4SOIsourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.B4SOIsa = geom.SA;
    inst.B4SOIsaGiven = (geom.SA != 0.0) ? 1 : 0;
    inst.B4SOIsb = geom.SB;
    inst.B4SOIsbGiven = (geom.SB != 0.0) ? 1 : 0;
    inst.B4SOIsd = geom.SD;
    inst.B4SOIsdGiven = (geom.SD != 0.0) ? 1 : 0;
    inst.B4SOInf = geom.NF;
    inst.B4SOInfGiven = 1;

    // Thread onto the shared model's instance list.
    inst.B4SOInextInstance = shared_card.ucb.B4SOIinstances;
    shared_card.ucb.B4SOIinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : dev->ext_nodes_) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void B4SOIDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(B4SOI);
            int states = 0;
            int rc = B4SOIsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(B4SOI);
            return rc;
        },
        "B4SOIsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void B4SOIDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void B4SOIDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(B4SOIDBdpPtr);
    RESOLVE(B4SOIDBdbPtr);
    RESOLVE(B4SOIDBbPtr);
    RESOLVE(B4SOIDPdbPtr);
    RESOLVE(B4SOISBspPtr);
    RESOLVE(B4SOISBbPtr);
    RESOLVE(B4SOISBsbPtr);
    RESOLVE(B4SOISPsbPtr);
    RESOLVE(B4SOIBsbPtr);
    RESOLVE(B4SOIBdbPtr);
    RESOLVE(B4SOIDgPtr);
    RESOLVE(B4SOIDspPtr);
    RESOLVE(B4SOIDbPtr);
    RESOLVE(B4SOISdpPtr);
    RESOLVE(B4SOISgPtr);
    RESOLVE(B4SOISbPtr);
    RESOLVE(B4SOIPgPtr);
    RESOLVE(B4SOIGpPtr);
    RESOLVE(B4SOIGgmPtr);
    RESOLVE(B4SOIGgePtr);
    RESOLVE(B4SOIGMdpPtr);
    RESOLVE(B4SOIGMgPtr);
    RESOLVE(B4SOIGMspPtr);
    RESOLVE(B4SOIGMgmPtr);
    RESOLVE(B4SOIGMgePtr);
    RESOLVE(B4SOIGMePtr);
    RESOLVE(B4SOIGMbPtr);
    RESOLVE(B4SOISPgmPtr);
    RESOLVE(B4SOIDPgmPtr);
    RESOLVE(B4SOIEgmPtr);
    RESOLVE(B4SOIGEdpPtr);
    RESOLVE(B4SOIGEgPtr);
    RESOLVE(B4SOIGEgmPtr);
    RESOLVE(B4SOIGEgePtr);
    RESOLVE(B4SOIGEspPtr);
    RESOLVE(B4SOIGEbPtr);
    RESOLVE(B4SOIGePtr);
    RESOLVE(B4SOIDPePtr);
    RESOLVE(B4SOISPePtr);
    RESOLVE(B4SOIEePtr);
    RESOLVE(B4SOIEbPtr);
    RESOLVE(B4SOIBePtr);
    RESOLVE(B4SOIEgPtr);
    RESOLVE(B4SOIEdpPtr);
    RESOLVE(B4SOIEspPtr);
    RESOLVE(B4SOITemptempPtr);
    RESOLVE(B4SOITempdpPtr);
    RESOLVE(B4SOITempspPtr);
    RESOLVE(B4SOITempgPtr);
    RESOLVE(B4SOITempbPtr);
    RESOLVE(B4SOITempePtr);
    RESOLVE(B4SOIGtempPtr);
    RESOLVE(B4SOIDPtempPtr);
    RESOLVE(B4SOISPtempPtr);
    RESOLVE(B4SOIEtempPtr);
    RESOLVE(B4SOIBtempPtr);
    RESOLVE(B4SOIPtempPtr);
    RESOLVE(B4SOIBpPtr);
    RESOLVE(B4SOIPbPtr);
    RESOLVE(B4SOIPpPtr);
    RESOLVE(B4SOIDdPtr);
    RESOLVE(B4SOIGgPtr);
    RESOLVE(B4SOISsPtr);
    RESOLVE(B4SOIBbPtr);
    RESOLVE(B4SOIDPdpPtr);
    RESOLVE(B4SOISPspPtr);
    RESOLVE(B4SOIDdpPtr);
    RESOLVE(B4SOIGbPtr);
    RESOLVE(B4SOIGdpPtr);
    RESOLVE(B4SOIGspPtr);
    RESOLVE(B4SOISspPtr);
    RESOLVE(B4SOIBdpPtr);
    RESOLVE(B4SOIBspPtr);
    RESOLVE(B4SOIDPspPtr);
    RESOLVE(B4SOIDPdPtr);
    RESOLVE(B4SOIBgPtr);
    RESOLVE(B4SOIDPgPtr);
    RESOLVE(B4SOISPgPtr);
    RESOLVE(B4SOISPsPtr);
    RESOLVE(B4SOIDPbPtr);
    RESOLVE(B4SOISPbPtr);
    RESOLVE(B4SOISPdpPtr);
    RESOLVE(B4SOIVbsPtr);
    RESOLVE(B4SOIIdsPtr);
    RESOLVE(B4SOIIcPtr);
    RESOLVE(B4SOIIbsPtr);
    RESOLVE(B4SOIIbdPtr);
    RESOLVE(B4SOIIiiPtr);
    RESOLVE(B4SOIIgPtr);
    RESOLVE(B4SOIGiggPtr);
    RESOLVE(B4SOIGigdPtr);
    RESOLVE(B4SOIGigbPtr);
    RESOLVE(B4SOIIgidlPtr);
    RESOLVE(B4SOIItunPtr);
    RESOLVE(B4SOIIbpPtr);
    RESOLVE(B4SOICbbPtr);
    RESOLVE(B4SOICbdPtr);
    RESOLVE(B4SOICbgPtr);
    RESOLVE(B4SOIqbPtr);
    RESOLVE(B4SOIQbfPtr);
    RESOLVE(B4SOIQjsPtr);
    RESOLVE(B4SOIQjdPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void B4SOIDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.B4SOIstates = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void B4SOIDevice::evaluate(const std::vector<double>& voltages,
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

    // First-call B4SOItemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = B4SOItemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("B4SOItemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    B4SOIInstance* saved_head      = model_->B4SOIinstances;
    B4SOIInstance* saved_next_inst = inst_.B4SOInextInstance;
    B4SOIModel*    saved_next_mod  = model_->B4SOInextModel;
    model_->B4SOIinstances  = &inst_;
    inst_.B4SOInextInstance = nullptr;
    model_->B4SOInextModel  = nullptr;
    int rc = B4SOIload(model_, &ckt);
    // ngspice 47 b4soicvtest.c (B4SOIconvTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = B4SOIconvTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->B4SOIinstances  = saved_head;
    inst_.B4SOInextInstance = saved_next_inst;
    model_->B4SOInextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("B4SOIload/B4SOIconvTest failed with rc=" + std::to_string(rc));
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
// AC — ngspice 47 B4SOIacLoad (b4soiacld.c), translated by tools/ngspice_migrate into
// bsimsoi_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// Every imaginary part in b4soiacld.c is a capacitance times omega.
// ---------------------------------------------------------------------------
void B4SOIDevice::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(B4SOI);
    bsimsoi::B4SOIacLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B4SOI);
}

void B4SOIDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc — generated by tools/ngspice_migrate from b4soitrunc.c, which
// checks only qb, qg and qd. The other integrated charges (qe, qth, qgmid,
// qbs, qbd) do not limit the timestep in ngspice 47.
// ---------------------------------------------------------------------------
double B4SOIDevice::compute_trunc(const IntegratorCtx& ctx,
                               const SimOptions& opts) const {
    // States checked by CKTterr in b4soitrunc.c.
    if (ctx.order < 1 || ctx.delta <= 0.0) return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_) return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 12, states, ctx, opts, dt_min);
    ckt_terr(state_base_ + 14, states, ctx, opts, dt_min);
    ckt_terr(state_base_ + 16, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// device_converged
// ---------------------------------------------------------------------------
bool B4SOIDevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// check_soa — ngspice 47 b4soisoachk.c (the first exceeded limit is reported)
// ---------------------------------------------------------------------------
Device::SoaResult
B4SOIDevice::check_soa(const std::vector<double>& solution) const {
    if (!model_)
        return {};

    // b4soisoachk.c reads CKTrhsOld at gNode, bNode and the prime nodes.
    auto v = [&](int ucb) -> double {
        const int k = ucb - 1;
        return (k >= 0 && k < static_cast<int>(solution.size())) ? solution[k] : 0.0;
    };
    const bsimsoi::B4SOIModel* model = model_;
    const double vgs = v(inst_.B4SOIgNode) - v(inst_.B4SOIsNodePrime);
    const double vgd = v(inst_.B4SOIgNode) - v(inst_.B4SOIdNodePrime);
    const double vgb = v(inst_.B4SOIgNode) - v(inst_.B4SOIbNode);
    const double vds = v(inst_.B4SOIdNodePrime) - v(inst_.B4SOIsNodePrime);
    const double vbs = v(inst_.B4SOIbNode) - v(inst_.B4SOIsNodePrime);
    const double vbd = v(inst_.B4SOIbNode) - v(inst_.B4SOIdNodePrime);
    const bool nmos = model->B4SOItype > 0;

    if (!model->B4SOIvgsrMaxGiven) {
        if (std::fabs(vgs) > model->B4SOIvgsMax)
            return {false, "Vgs", vgs, model->B4SOIvgsMax};
        if (!model->B4SOIvgbMaxGiven) {
            if (std::fabs(vgb) > model->B4SOIvgsMax)
                return {false, "Vgb", vgb, model->B4SOIvgsMax};
        } else {
            if (std::fabs(vgb) > model->B4SOIvgbMax)
                return {false, "Vgb", vgb, model->B4SOIvgbMax};
        }
    } else if (nmos) {
        if (vgs > model->B4SOIvgsMax)
            return {false, "Vgs", vgs, model->B4SOIvgsMax};
        if (-1 * vgs > model->B4SOIvgsrMax)
            return {false, "Vgs", vgs, model->B4SOIvgsrMax};
    } else {
        if (vgs > model->B4SOIvgsrMax)
            return {false, "Vgs", vgs, model->B4SOIvgsrMax};
        if (-1 * vgs > model->B4SOIvgsMax)
            return {false, "Vgs", vgs, model->B4SOIvgsMax};
    }

    if (!model->B4SOIvgdrMaxGiven) {
        if (std::fabs(vgd) > model->B4SOIvgdMax)
            return {false, "Vgd", vgd, model->B4SOIvgdMax};
    } else if (nmos) {
        if (vgd > model->B4SOIvgdMax)
            return {false, "Vgd", vgd, model->B4SOIvgdMax};
        if (-1 * vgd > model->B4SOIvgdrMax)
            return {false, "Vgd", vgd, model->B4SOIvgdrMax};
    } else {
        if (vgd > model->B4SOIvgdrMax)
            return {false, "Vgd", vgd, model->B4SOIvgdrMax};
        if (-1 * vgd > model->B4SOIvgdMax)
            return {false, "Vgd", vgd, model->B4SOIvgdMax};
    }

    if (std::fabs(vds) > model->B4SOIvdsMax)
        return {false, "Vds", vds, model->B4SOIvdsMax};

    if (!model->B4SOIvgbrMaxGiven) {
        if (std::fabs(vgb) > model->B4SOIvgbMax)
            return {false, "Vgb", vgb, model->B4SOIvgbMax};
    } else if (nmos) {
        if (vgb > model->B4SOIvgbMax)
            return {false, "Vgb", vgb, model->B4SOIvgbMax};
        if (-1 * vgb > model->B4SOIvgbrMax)
            return {false, "Vgb", vgb, model->B4SOIvgbrMax};
    } else {
        if (vgb > model->B4SOIvgbrMax)
            return {false, "Vgb", vgb, model->B4SOIvgbrMax};
        if (-1 * vgb > model->B4SOIvgbMax)
            return {false, "Vgb", vgb, model->B4SOIvgbMax};
    }

    // Without vbs_max, 47 checks Vbs against vbd_max.
    const double vbs_max = model->B4SOIvbsMaxGiven ? model->B4SOIvbsMax
                                                   : model->B4SOIvbdMax;
    if (!model->B4SOIvbsrMaxGiven) {
        if (std::fabs(vbs) > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    } else if (nmos) {
        if (vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
        if (-1 * vbs > model->B4SOIvbsrMax)
            return {false, "Vbs", vbs, model->B4SOIvbsrMax};
    } else {
        if (vbs > model->B4SOIvbsrMax)
            return {false, "Vbs", vbs, model->B4SOIvbsrMax};
        if (-1 * vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    }

    if (!model->B4SOIvbdrMaxGiven) {
        if (std::fabs(vbd) > model->B4SOIvbdMax)
            return {false, "Vbd", vbd, model->B4SOIvbdMax};
    } else if (nmos) {
        if (vbd > model->B4SOIvbdMax)
            return {false, "Vbd", vbd, model->B4SOIvbdMax};
        if (-1 * vbd > model->B4SOIvbdrMax)
            return {false, "Vbd", vbd, model->B4SOIvbdrMax};
    } else {
        if (vbd > model->B4SOIvbdrMax)
            return {false, "Vbd", vbd, model->B4SOIvbdrMax};
        if (-1 * vbd > model->B4SOIvbdMax)
            return {false, "Vbd", vbd, model->B4SOIvbdMax};
    }

    return {};
}

// ---------------------------------------------------------------------------
// query_param
// ---------------------------------------------------------------------------
std::optional<double> B4SOIDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.B4SOIm;

    // --- Operating-point parameters (scaled by multiplier m) ---
    if (key == "gm")                        return inst_.B4SOIgm * m;
    if (key == "gds")                       return inst_.B4SOIgds * m;
    if (key == "gmbs")                      return inst_.B4SOIgmbs * m;
    if (key == "vth" || key == "von")       return inst_.B4SOIvon;
    if (key == "vdsat")                     return inst_.B4SOIvdsat;
    if (key == "id" || key == "ids")        return inst_.B4SOIcd * m;
    if (key == "ibs")                       return inst_.B4SOIibs * m;
    if (key == "ibd")                       return inst_.B4SOIibd * m;
    if (key == "iii" || key == "isub")      return inst_.B4SOIiii * m;
    if (key == "ig")                        return inst_.B4SOIig * m;
    if (key == "igidl")                     return inst_.B4SOIigidl * m;
    if (key == "igisl")                     return inst_.B4SOIigisl * m;
    if (key == "igcs")                      return inst_.B4SOIIgcs * m;
    if (key == "igcd")                      return inst_.B4SOIIgcd * m;
    if (key == "igs")                       return inst_.B4SOIIgs * m;
    if (key == "igd")                       return inst_.B4SOIIgd * m;
    if (key == "igb")                       return inst_.B4SOIIgb * m;

    // --- Capacitances ---
    if (key == "cbg")                       return inst_.B4SOIcbg * m;
    if (key == "cbb")                       return inst_.B4SOIcbb * m;
    if (key == "cbd")                       return inst_.B4SOIcbd * m;

    // --- Charges ---
    if (key == "qg" && state0_)             return state0_[state_base_ + 14] * m;
    if (key == "qb" && state0_)             return state0_[state_base_ + 12] * m;
    if (key == "qd" && state0_)             return state0_[state_base_ + 16] * m;
    if (key == "qe" && state0_)             return state0_[state_base_ + 18] * m;

    // --- Terminal voltages from state vector ---
    if (state0_ && state_base_ >= 0) {
        if (key == "vbd")                   return state0_[state_base_ + 0];
        if (key == "vbs")                   return state0_[state_base_ + 1];
        if (key == "vgs")                   return state0_[state_base_ + 2];
        if (key == "vds")                   return state0_[state_base_ + 3];
        if (key == "ves")                   return state0_[state_base_ + 4];
        if (key == "vps")                   return state0_[state_base_ + 5];
    }

    // --- Geometry (no multiplier) ---
    if (key == "w")                         return inst_.B4SOIw;
    if (key == "l")                         return inst_.B4SOIl;
    if (key == "m")                         return inst_.B4SOIm;
    if (key == "nf")                        return inst_.B4SOInf;
    if (key == "sa")                        return inst_.B4SOIsa;
    if (key == "sb")                        return inst_.B4SOIsb;
    if (key == "sd")                        return inst_.B4SOIsd;
    if (key == "ad")                        return inst_.B4SOIdrainArea;
    if (key == "as")                        return inst_.B4SOIsourceArea;
    if (key == "pd")                        return inst_.B4SOIdrainPerimeter;
    if (key == "ps")                        return inst_.B4SOIsourcePerimeter;
    if (key == "nrd")                       return inst_.B4SOIdrainSquares;
    if (key == "nrs")                       return inst_.B4SOIsourceSquares;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 b4soinoi.c (B4SOInoise, N_CALC / N_DENS),
// translated line for line: THERMNOISE at CKTtemp (scaled by tempRatioSH
// where 47 does), SHOTNOISE 2q|I|, and the flicker source as the
// N_GAIN-scaled factor. 47 has no clamps on DelClm, the .id conductance or
// the Ssi terms, and recomputes npart_theta/npart_beta unclamped for the
// tnoiMod 1 channel noise.
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

double B4SOIEval1ovFNoise(double vds, const B4SOIModel *model,
                          const B4SOIInstance *here, double freq, double temp)
{
    const b4soiSizeDependParam *pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl;
    double T0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    pParam = here->pParam;
    cd = fabs(here->B4SOIcd);
    esat = 2.0 * here->B4SOIvsattemp / here->B4SOIueff;
/* v2.2.3 bug fix */
    if(model->B4SOIem<=0.0) DelClm = 0.0;
    else {
            T0 = ((((vds - here->B4SOIVdseff) / pParam->B4SOIlitl)
                + model->B4SOIem) / esat);
            DelClm = pParam->B4SOIlitl * log (std::max(T0, N_MINLOG));
    }

    EffFreq = pow(freq, model->B4SOIef);
    T1 = CHARGE_Q * CHARGE_Q * BOLTZMANN * cd * temp * here->B4SOIueff;
    T2 = 1.0e10 * EffFreq * here->B4SOIAbulk * model->B4SOIcox
       * pParam->B4SOIleff * pParam->B4SOIleff;

/* v2.2.3 bug fix */
    N0 = model->B4SOIcox * here->B4SOIVgsteff / CHARGE_Q;
    Nl = model->B4SOIcox * here->B4SOIVgsteff
         * (1.0 - here->B4SOIAbovVgst2Vtm * here->B4SOIVdseff) / CHARGE_Q;

    T3 = model->B4SOIoxideTrapDensityA
       * log(std::max(((N0 + here->B4SOInstar) / (Nl + here->B4SOInstar)), N_MINLOG));
    T4 = model->B4SOIoxideTrapDensityB * (N0 - Nl);
    T5 = model->B4SOIoxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = BOLTZMANN * temp * cd * cd;
    T7 = 1.0e10 * EffFreq * pParam->B4SOIleff
       * pParam->B4SOIleff * pParam->B4SOIweff * here->B4SOInf;
    T8 = model->B4SOIoxideTrapDensityA + model->B4SOIoxideTrapDensityB * Nl
       + model->B4SOIoxideTrapDensityC * Nl * Nl;
    T9 = (Nl + here->B4SOInstar) * (Nl + here->B4SOInstar);

    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;

    return Ssi;
}

} // namespace

std::vector<Device::NoiseSource> B4SOIDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    const B4SOIModel *model = model_;
    const B4SOIInstance *here = &inst_;
    const b4soiSizeDependParam *pParam = here->pParam;

    if (!pParam || !state0_) return {};

    const double CKTtemp = sim_temp_;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double twoq = 2.0 * CHARGE_Q;
    double vgs, vds;
    double T0, T1, T2, T5, T10, T11;
    double Ssi, Swi;
    double npart_theta, npart_beta, igsquare, esat;
    double gspr, gdpr;
    double tempRatioSH, Vdseffovcd;
    const double m = here->B4SOIm;

    const int32_t dNodePrime = ucb_to_neo(here->B4SOIdNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->B4SOIsNodePrime);
    const int32_t dNode      = ucb_to_neo(here->B4SOIdNode);
    const int32_t sNode      = ucb_to_neo(here->B4SOIsNode);
    const int32_t gNode      = ucb_to_neo(here->B4SOIgNode);
    const int32_t gNodeExt   = ucb_to_neo(here->B4SOIgNodeExt);
    const int32_t gNodeMid   = ucb_to_neo(here->B4SOIgNodeMid);
    const int32_t bNode      = ucb_to_neo(here->B4SOIbNode);
    const int32_t pNode      = ucb_to_neo(here->B4SOIpNode);
    const int32_t sbNode     = ucb_to_neo(here->B4SOIsbNode);
    const int32_t dbNode     = ucb_to_neo(here->B4SOIdbNode);

    std::vector<NoiseSource> sources;
    sources.reserve(16);
    auto therm = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, fourkT * param});
    };
    auto shot = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, twoq * fabs(param)});
    };

    /*v4.2 implementing SH temp */
    if ((model->B4SOIshMod == 1) && (here->B4SOIrth0 != 0.0))
        tempRatioSH = here->B4SOITempSH / CKTtemp;
    else
        tempRatioSH = 1.0;

    /*v4.2 implementing limit on Vdseffovcd*/
    if (here->B4SOIcd != 0)
    {
        Vdseffovcd = here->B4SOIVdseff / here->B4SOIcd;
        if (Vdseffovcd >= 1.0e9) Vdseffovcd = 1.0e9 ;
    }
    else
        Vdseffovcd = 1.0e9;

    if (model->B4SOItnoiMod != 1)
    {   if (model->B4SOIrdsMod == 0)
        {   gspr = here->B4SOIsourceConductance;
            gdpr = here->B4SOIdrainConductance;
        }
        else
        {   gspr = here->B4SOIgstot;
            gdpr = here->B4SOIgdtot;
        }
    }
    else
    {
        esat = 2.0 * here->B4SOIvsattemp / here->B4SOIueff;
        T5 = here->B4SOIVgsteff / esat
           / pParam->B4SOIleff;
        T5 *= T5;
        npart_beta = model->B4SOIrnoia * (1.0 +
                       T5 * model->B4SOItnoia *
                       pParam->B4SOIleff);
        npart_theta = model->B4SOIrnoib * (1.0 +
                        T5 * model->B4SOItnoib *
                        pParam->B4SOIleff);
        /* v4.2 bugfix: implement bugfix from bsim4.6.2 */
        if(npart_theta > 0.9)
           npart_theta = 0.9;
        if(npart_theta > 0.9 * npart_beta)
           npart_theta = 0.9 * npart_beta;

        if (model->B4SOIrdsMod == 0)
        {   gspr = here->B4SOIsourceConductance;
            gdpr = here->B4SOIdrainConductance;
        }
        else
        {   gspr = here->B4SOIgstot;
            gdpr = here->B4SOIgdtot;
        }

        if ( state0_[here->B4SOIvds] >= 0.0 )
            gspr = gspr * (1.0 + npart_theta
                 * npart_theta * gspr
                 / here->B4SOIidovVds);
        else
            gdpr = gdpr * (1.0 + npart_theta
                 * npart_theta * gdpr
                 / here->B4SOIidovVds);
    }

    therm(dNodePrime, dNode, gdpr * tempRatioSH * m); /* v4.2 self-heating temp */
    therm(sNodePrime, sNode, gspr * tempRatioSH * m); /* v4.2 self-heating temp */

    if (here->B4SOIrgateMod == 1)
    {   therm(gNode, gNodeExt, here->B4SOIgrgeltd * tempRatioSH * m);
    }
    else if (here->B4SOIrgateMod == 2)        /*v4.2*/
    {
      T0 = 1.0 + here->B4SOIgrgeltd/here->B4SOIgcrg;
      T1 = T0 * T0;
        therm(gNode, gNodeExt, here->B4SOIgrgeltd/T1 * tempRatioSH * m);
    }
    else if (here->B4SOIrgateMod == 3)
    {   therm(gNodeMid, gNodeExt, here->B4SOIgrgeltd * tempRatioSH * m);
    }

    if (here->B4SOIrbodyMod)
    {
        therm(bNode, sbNode, here->B4SOIgrbsb * m);
        therm(bNode, dbNode, here->B4SOIgrbdb * tempRatioSH * m); /* v4.2 self-heating temp */
    }

    if (here->B4SOIbodyMod == 1)
    {
        therm(bNode, pNode,
              tempRatioSH / (here->B4SOIrbodyext + /* v4.2 self-heating temp */
               pParam->B4SOIrbody) * m);
    }

    switch( model->B4SOItnoiMod )
    {
       case 0:
            therm(dNodePrime, sNodePrime,
                  (here->B4SOIueff
                  * fabs(here->B4SOIqinv
                  / (pParam->B4SOIleff
                  * pParam->B4SOIleff
                  + here->B4SOIueff*fabs
                    (here->B4SOIqinv)
                  *  here->B4SOIrds)))
                  * tempRatioSH /* v4.2 self-heating temp */
                  * model->B4SOIntnoi * m );
            break;
/* v2.2.3 bug fix */
       case 1:
            T0 = here->B4SOIgm + here->B4SOIgmbs +
                 here->B4SOIgds;
            T0 *= T0;
            esat = 2.0 * here->B4SOIvsattemp /
                   here->B4SOIueff;
            T5 = here->B4SOIVgsteff / esat /
                 pParam->B4SOIleff;
            T5 *= T5;
            npart_beta = model->B4SOIrnoia * (1.0 +
                       T5 * model->B4SOItnoia *
                       pParam->B4SOIleff);
            npart_theta = model->B4SOIrnoib * (1.0 +
                        T5 * model->B4SOItnoib *
                        pParam->B4SOIleff);
            igsquare = npart_theta * npart_theta * T0 * Vdseffovcd;
            T1 = npart_beta * (here->B4SOIgm
               + here->B4SOIgmbs) + here->B4SOIgds;
            T2 = T1 * T1 * Vdseffovcd;
            therm(dNodePrime, sNodePrime,
                  (T2 - igsquare) * tempRatioSH * m); /* v4.2 self-heating temp */
            break;
       case 2:
            therm(dNodePrime, sNodePrime,
                  model->B4SOIntnoi *
                  tempRatioSH * /* v4.2 self-heating temp */
                  (2.0 / 3.0 * fabs(here->B4SOIgm
                  + here->B4SOIgds
                  + here->B4SOIgmbs)) * m);
            break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch( model->B4SOIfnoiMod )
    {  case 0:
         if (model->B4SOIw0flk > 0) { /* v4.0 */
            flicker *= m * here->B4SOInf
            * pParam->B4SOIweff/model->B4SOIw0flk
            * model->B4SOIkf * exp(model->B4SOIaf
            * log(std::max(fabs(here->B4SOIcd
            / pParam->B4SOIweff / here->B4SOInf
            * model->B4SOIw0flk), N_MINLOG)))
            / (pow(freq, model->B4SOIef)
            * pow(pParam->B4SOIleff,
              model->B4SOIbf) * model->B4SOIcox);
            break;
         }
        else {
            flicker *=
            m * model->B4SOIkf * exp(model->B4SOIaf
            * log(std::max(fabs(here->B4SOIcd), N_MINLOG)))
            / (pow(freq, model->B4SOIef)
            * pow(pParam->B4SOIleff,
            model->B4SOIbf) * model->B4SOIcox);
            break;
        }
       case 1:
            vgs = state0_[here->B4SOIvgs];
            vds = state0_[here->B4SOIvds];
            if (vds < 0.0)
            {   vds = -vds;
                vgs = vgs + vds;
            }
            (void) vgs;
            /*v4.2 implementing SH temp */
            if ((model->B4SOIshMod == 1) && (here->B4SOIrth0 != 0.0))
                Ssi = B4SOIEval1ovFNoise(vds, model, here,
                  freq, here->B4SOITempSH);
            else
                Ssi = B4SOIEval1ovFNoise(vds, model, here,
                  freq, CKTtemp); /*v4.2 implementing SH temp */
            /*v4.2 implementing SH temp */
            if ((model->B4SOIshMod == 1) && (here->B4SOIrth0 != 0.0))
                T10 = model->B4SOIoxideTrapDensityA
                  * BOLTZMANN * here->B4SOITempSH;
            else
                T10 = model->B4SOIoxideTrapDensityA
                  * BOLTZMANN * CKTtemp; /*v4.2 implementing SH temp */
            T11 = pParam->B4SOIweff * here->B4SOInf
                  * pParam->B4SOIleff
                  * pow(freq, model->B4SOIef)
                  * 1.0e10 * here->B4SOInstar
                  * here->B4SOInstar ;
            Swi = T10 / T11 * here->B4SOIcd
                  * here->B4SOIcd;
            T1 = Swi + Ssi;
            if (T1 > 0.0)
                 flicker *= m * (Ssi
                                        * Swi) / T1;
            else
                 flicker *= 0.0;
            break;
    }
    sources.push_back({dNodePrime, sNodePrime, flicker});

    /* v3.2 for gate tunneling shot noise */
    shot(gNode, sNodePrime, (here->B4SOIIgs + here->B4SOIIgcs) * m);
    shot(gNode, dNodePrime, (here->B4SOIIgd + here->B4SOIIgcd) * m);
    shot(gNode, bNode, here->B4SOIig * m);

    /* v4.0: low frequency excess noise due to FBE */
    shot(sNodePrime, bNode, model->B4SOInoif * here->B4SOIibs * m);
    shot(dNodePrime, bNode, model->B4SOInoif * (here->B4SOIibd) * m); /*v4.2 extra fabs()removed */

    return sources;
}

// ---------------------------------------------------------------------------
// set_ic — store instance initial conditions from M-card ic= parameter
// ---------------------------------------------------------------------------
void B4SOIDevice::set_ic(double vds, bool vds_given,
                          double vgs, bool vgs_given,
                          double vbs, bool vbs_given) {
    if (vds_given) { inst_.B4SOIicVDS = vds; inst_.B4SOIicVDSGiven = 1; }
    if (vgs_given) { inst_.B4SOIicVGS = vgs; inst_.B4SOIicVGSGiven = 1; }
    if (vbs_given) { inst_.B4SOIicVBS = vbs; inst_.B4SOIicVBSGiven = 1; }
}

bool B4SOIDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsimsoi::B4SOIpTable, bsimsoi::B4SOIpTSize, bsimsoi::B4SOIparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (B4SOIgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void B4SOIDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(B4SOI);
    B4SOIgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B4SOI);
}

} // namespace neospice
