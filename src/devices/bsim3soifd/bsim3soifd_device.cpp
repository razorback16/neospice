#include "devices/bsim3soifd/bsim3soifd_device.hpp"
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
namespace neospice::bsim3soifd {
    int B3SOIFDsetup(Shim::Matrix*, B3SOIFDModel*, Shim::Ckt*, int*);
    int B3SOIFDtemp(B3SOIFDModel*, Shim::Ckt*);
    int B3SOIFDload(B3SOIFDModel*, Shim::Ckt*);
    int B3SOIFDconvTest(B3SOIFDModel*, Shim::Ckt*);
}

namespace neospice::bsim3soifd {
    int B3SOIFDgetic(B3SOIFDModel*, Shim::Ckt*);
}

namespace neospice::bsim3soifd {
    int B3SOIFDacLoad(B3SOIFDModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim3soifd;

// ---------------------------------------------------------------------------
// B3SOIFDModelCard destructor
// ---------------------------------------------------------------------------
B3SOIFDModelCard::~B3SOIFDModelCard() {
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
std::unique_ptr<B3SOIFDDevice>
B3SOIFDDevice::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_e,
        int32_t n_5, int32_t n_6, int32_t n_7, const Geom& geom,
        B3SOIFDModelCard& shared_card) {
    std::unique_ptr<B3SOIFDDevice> dev(new B3SOIFDDevice(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_e};
    for (int32_t n : {n_5, n_6, n_7})
        if (n != ABSENT_NODE) dev->ext_nodes_.push_back(n);
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.B3SOIFDname = dev->name().c_str();
    inst.B3SOIFDmodPtr = dev->model_;

    // Node wiring (UCB convention). inp2m.c binds the terminals the line
    // gives and leaves the others at -1; b3soifdset.c copies bNodeExt,
    // tempNodeExt and pNodeExt into the working b, temperature and p nodes at
    // every setup. The terminals bind by position to the fields in the
    // order b3soifddef.h declares them: bNodeExt, tempNodeExt, pNodeExt.
    const auto ext = [](int32_t n) { return n == ABSENT_NODE ? -1 : neo_to_ucb(n); };
    inst.B3SOIFDdNode = neo_to_ucb(n_d);
    inst.B3SOIFDgNode = neo_to_ucb(n_g);
    inst.B3SOIFDsNode = neo_to_ucb(n_s);
    inst.B3SOIFDeNode = neo_to_ucb(n_e);
    inst.B3SOIFDbNodeExt = ext(n_5);
    inst.B3SOIFDtempNodeExt = ext(n_6);
    inst.B3SOIFDpNodeExt = ext(n_7);
    inst.B3SOIFDpNode = inst.B3SOIFDpNodeExt;
    inst.B3SOIFDbNode = inst.B3SOIFDbNodeExt;
    inst.B3SOIFDtempNode = inst.B3SOIFDtempNodeExt;

    // Geometry. A value the instance line gives later goes through the
    // instance table, which sets the given flag by presence.
    inst.B3SOIFDw = geom.W;
    inst.B3SOIFDwGiven = geom.wGiven ? 1 : 0;
    inst.B3SOIFDl = geom.L;
    inst.B3SOIFDlGiven = geom.lGiven ? 1 : 0;
    inst.B3SOIFDm = geom.M;
    inst.B3SOIFDmGiven = 1;
    inst.B3SOIFDdrainArea = geom.AD;
    inst.B3SOIFDdrainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.B3SOIFDsourceArea = geom.AS;
    inst.B3SOIFDsourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.B3SOIFDdrainPerimeter = geom.PD;
    inst.B3SOIFDdrainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.B3SOIFDsourcePerimeter = geom.PS;
    inst.B3SOIFDsourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.B3SOIFDdrainSquares = geom.NRD;
    inst.B3SOIFDdrainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.B3SOIFDsourceSquares = geom.NRS;
    inst.B3SOIFDsourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.B3SOIFDnextInstance = shared_card.ucb.B3SOIFDinstances;
    shared_card.ucb.B3SOIFDinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : dev->ext_nodes_) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void B3SOIFDDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(B3SOIFD);
            int states = 0;
            int rc = B3SOIFDsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(B3SOIFD);
            return rc;
        },
        "B3SOIFDsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void B3SOIFDDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void B3SOIFDDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(B3SOIFDEePtr);
    RESOLVE(B3SOIFDEbPtr);
    RESOLVE(B3SOIFDBePtr);
    RESOLVE(B3SOIFDEgPtr);
    RESOLVE(B3SOIFDEdpPtr);
    RESOLVE(B3SOIFDEspPtr);
    RESOLVE(B3SOIFDTemptempPtr);
    RESOLVE(B3SOIFDTempdpPtr);
    RESOLVE(B3SOIFDTempspPtr);
    RESOLVE(B3SOIFDTempgPtr);
    RESOLVE(B3SOIFDTempbPtr);
    RESOLVE(B3SOIFDTempePtr);
    RESOLVE(B3SOIFDGtempPtr);
    RESOLVE(B3SOIFDDPtempPtr);
    RESOLVE(B3SOIFDSPtempPtr);
    RESOLVE(B3SOIFDEtempPtr);
    RESOLVE(B3SOIFDBtempPtr);
    RESOLVE(B3SOIFDPtempPtr);
    RESOLVE(B3SOIFDBpPtr);
    RESOLVE(B3SOIFDPbPtr);
    RESOLVE(B3SOIFDPpPtr);
    RESOLVE(B3SOIFDPgPtr);
    RESOLVE(B3SOIFDPdpPtr);
    RESOLVE(B3SOIFDPspPtr);
    RESOLVE(B3SOIFDPePtr);
    RESOLVE(B3SOIFDDPePtr);
    RESOLVE(B3SOIFDSPePtr);
    RESOLVE(B3SOIFDGePtr);
    RESOLVE(B3SOIFDDdPtr);
    RESOLVE(B3SOIFDGgPtr);
    RESOLVE(B3SOIFDSsPtr);
    RESOLVE(B3SOIFDBbPtr);
    RESOLVE(B3SOIFDDPdpPtr);
    RESOLVE(B3SOIFDSPspPtr);
    RESOLVE(B3SOIFDDdpPtr);
    RESOLVE(B3SOIFDGbPtr);
    RESOLVE(B3SOIFDGdpPtr);
    RESOLVE(B3SOIFDGspPtr);
    RESOLVE(B3SOIFDSspPtr);
    RESOLVE(B3SOIFDBdpPtr);
    RESOLVE(B3SOIFDBspPtr);
    RESOLVE(B3SOIFDDPspPtr);
    RESOLVE(B3SOIFDDPdPtr);
    RESOLVE(B3SOIFDBgPtr);
    RESOLVE(B3SOIFDDPgPtr);
    RESOLVE(B3SOIFDSPgPtr);
    RESOLVE(B3SOIFDSPsPtr);
    RESOLVE(B3SOIFDDPbPtr);
    RESOLVE(B3SOIFDSPbPtr);
    RESOLVE(B3SOIFDSPdpPtr);
    RESOLVE(B3SOIFDVbsPtr);
    RESOLVE(B3SOIFDIdsPtr);
    RESOLVE(B3SOIFDIcPtr);
    RESOLVE(B3SOIFDIbsPtr);
    RESOLVE(B3SOIFDIbdPtr);
    RESOLVE(B3SOIFDIiiPtr);
    RESOLVE(B3SOIFDIgidlPtr);
    RESOLVE(B3SOIFDItunPtr);
    RESOLVE(B3SOIFDIbpPtr);
    RESOLVE(B3SOIFDAbeffPtr);
    RESOLVE(B3SOIFDVbs0effPtr);
    RESOLVE(B3SOIFDVbseffPtr);
    RESOLVE(B3SOIFDXcPtr);
    RESOLVE(B3SOIFDCbbPtr);
    RESOLVE(B3SOIFDCbdPtr);
    RESOLVE(B3SOIFDCbgPtr);
    RESOLVE(B3SOIFDqbPtr);
    RESOLVE(B3SOIFDQbfPtr);
    RESOLVE(B3SOIFDQjsPtr);
    RESOLVE(B3SOIFDQjdPtr);
    RESOLVE(B3SOIFDGmPtr);
    RESOLVE(B3SOIFDGmbsPtr);
    RESOLVE(B3SOIFDGdsPtr);
    RESOLVE(B3SOIFDGmePtr);
    RESOLVE(B3SOIFDVbs0teffPtr);
    RESOLVE(B3SOIFDVthPtr);
    RESOLVE(B3SOIFDVgsteffPtr);
    RESOLVE(B3SOIFDXcsatPtr);
    RESOLVE(B3SOIFDQaccPtr);
    RESOLVE(B3SOIFDQsub0Ptr);
    RESOLVE(B3SOIFDQsubs1Ptr);
    RESOLVE(B3SOIFDQsubs2Ptr);
    RESOLVE(B3SOIFDVdscvPtr);
    RESOLVE(B3SOIFDVcscvPtr);
    RESOLVE(B3SOIFDCbePtr);
    RESOLVE(B3SOIFDqgPtr);
    RESOLVE(B3SOIFDqdPtr);
    RESOLVE(B3SOIFDqePtr);
    RESOLVE(B3SOIFDDum1Ptr);
    RESOLVE(B3SOIFDDum2Ptr);
    RESOLVE(B3SOIFDDum3Ptr);
    RESOLVE(B3SOIFDDum4Ptr);
    RESOLVE(B3SOIFDDum5Ptr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void B3SOIFDDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.B3SOIFDstates = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void B3SOIFDDevice::evaluate(const std::vector<double>& voltages,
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
            ckt.CKTtime  = ic->current_time;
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

    // First-call B3SOIFDtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = B3SOIFDtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("B3SOIFDtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    B3SOIFDInstance* saved_head      = model_->B3SOIFDinstances;
    B3SOIFDInstance* saved_next_inst = inst_.B3SOIFDnextInstance;
    B3SOIFDModel*    saved_next_mod  = model_->B3SOIFDnextModel;
    model_->B3SOIFDinstances  = &inst_;
    inst_.B3SOIFDnextInstance = nullptr;
    model_->B3SOIFDnextModel  = nullptr;
    int rc = B3SOIFDload(model_, &ckt);
    // ngspice 47 b3soifdcvtest.c (B3SOIFDconvTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = B3SOIFDconvTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->B3SOIFDinstances  = saved_head;
    inst_.B3SOIFDnextInstance = saved_next_inst;
    model_->B3SOIFDnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("B3SOIFDload/B3SOIFDconvTest failed with rc=" + std::to_string(rc));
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
// AC — ngspice 47 B3SOIFDacLoad (b3soifdacld.c), translated by tools/ngspice_migrate into
// bsim3soifd_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// Every imaginary part in b3soifdacld.c is a capacitance times omega.
// ---------------------------------------------------------------------------
void B3SOIFDDevice::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(B3SOIFD);
    bsim3soifd::B3SOIFDacLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B3SOIFD);
}

void B3SOIFDDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc — b3soifdtrunc.c, which checks only qb, qg and qd. The other
// integrated charges (qe, qth, qbs, qbd) do not limit the timestep in
// ngspice 47.
// ---------------------------------------------------------------------------
double B3SOIFDDevice::compute_trunc(const IntegratorCtx& ctx,
                               const SimOptions& opts) const {
    // States checked by CKTterr in b3soifdtrunc.c.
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
bool B3SOIFDDevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// query_param: the instance parameters and operating-point values of
// b3soifdask.c, scaled by m where 47 does.
// ---------------------------------------------------------------------------
std::optional<double> B3SOIFDDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    if (key == "l") { double v = 0.0; v = inst_.B3SOIFDl; return v; }
    if (key == "w") { double v = 0.0; v = inst_.B3SOIFDw; return v; }
    if (key == "m") { double v = 0.0; v = inst_.B3SOIFDm; return v; }
    if (key == "as") { double v = 0.0; v = inst_.B3SOIFDsourceArea; return v; }
    if (key == "ad") { double v = 0.0; v = inst_.B3SOIFDdrainArea; return v; }
    if (key == "ps") { double v = 0.0; v = inst_.B3SOIFDsourcePerimeter; return v; }
    if (key == "pd") { double v = 0.0; v = inst_.B3SOIFDdrainPerimeter; return v; }
    if (key == "nrs") { double v = 0.0; v = inst_.B3SOIFDsourceSquares; return v; }
    if (key == "nrd") { double v = 0.0; v = inst_.B3SOIFDdrainSquares; return v; }
    if (key == "off") { double v = 0.0; v = inst_.B3SOIFDoff; return v; }
    if (key == "bjtoff") { double v = 0.0; v = inst_.B3SOIFDbjtoff; return v; }
    if (key == "rth0") { double v = 0.0; v = inst_.B3SOIFDrth0; v /= inst_.B3SOIFDm; return v; }
    if (key == "cth0") { double v = 0.0; v = inst_.B3SOIFDcth0; v *= inst_.B3SOIFDm; return v; }
    if (key == "nrb") { double v = 0.0; v = inst_.B3SOIFDbodySquares; return v; }
    if (key == "vbs" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIFDvbs]; return v; }
    if (key == "vgs" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIFDvgs]; return v; }
    if (key == "ves" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIFDves]; return v; }
    if (key == "vds" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIFDvds]; return v; }
    if (key == "ids") { double v = 0.0; v = inst_.B3SOIFDcd; v *= inst_.B3SOIFDm; return v; }
    if (key == "gm") { double v = 0.0; v = inst_.B3SOIFDgm; v *= inst_.B3SOIFDm; return v; }
    if (key == "gm/ids") { double v = 0.0; v = inst_.B3SOIFDgm/inst_.B3SOIFDcd; return v; }
    if (key == "gds") { double v = 0.0; v = inst_.B3SOIFDgds; v *= inst_.B3SOIFDm; return v; }
    if (key == "gmbs") { double v = 0.0; v = inst_.B3SOIFDgmbs; v *= inst_.B3SOIFDm; return v; }
    if (key == "vth") { double v = 0.0; v = inst_.B3SOIFDvon; return v; }
    if (key == "vdsat") { double v = 0.0; v = inst_.B3SOIFDvdsat; return v; }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 b3soifdnoi.c (B3SOIFDnoise, N_CALC / N_DENS),
// translated line for line: THERMNOISE at CKTtemp, SHOTNOISE 2q|I|, and the
// flicker source as the N_GAIN-scaled factor. The strong-inversion flicker
// expression uses the constants 8.62e-5, CHARGE and 2.0e14 as 47 writes them.
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

double B3SOIFDStrongInversionNoiseEval(double vgs, double vds, const B3SOIFDModel *model,
                                       const B3SOIFDInstance *here, double freq, double temp)
{
    const b3soifdSizeDependParam *pParam = here->pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl, Vgst;
    double T0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    cd = fabs(here->B3SOIFDcd) * here->B3SOIFDm;
    if (vds > here->B3SOIFDvdsat) {
        esat = 2.0 * pParam->B3SOIFDvsattemp / here->B3SOIFDueff;
        T0 = ((((vds - here->B3SOIFDvdsat) / pParam->B3SOIFDlitl) + model->B3SOIFDem)
              / esat);
        DelClm = pParam->B3SOIFDlitl * log(std::max(T0, N_MINLOG));
    } else
        DelClm = 0.0;
    EffFreq = pow(freq, model->B3SOIFDef);
    T1 = CHARGE_Q * CHARGE_Q * 8.62e-5 * cd * temp * here->B3SOIFDueff;
    T2 = 1.0e8 * EffFreq * model->B3SOIFDcox
       * pParam->B3SOIFDleff * pParam->B3SOIFDleff;
    Vgst = vgs - here->B3SOIFDvon;
    N0 = model->B3SOIFDcox * Vgst / CHARGE_Q;
    if (N0 < 0.0)
        N0 = 0.0;
    Nl = model->B3SOIFDcox * (Vgst - std::min(vds, here->B3SOIFDvdsat)) / CHARGE_Q;
    if (Nl < 0.0)
        Nl = 0.0;

    T3 = model->B3SOIFDoxideTrapDensityA
       * log(std::max(((N0 + 2.0e14) / (Nl + 2.0e14)), N_MINLOG));
    T4 = model->B3SOIFDoxideTrapDensityB * (N0 - Nl);
    T5 = model->B3SOIFDoxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = 8.62e-5 * temp * cd * cd;
    T7 = 1.0e8 * EffFreq * pParam->B3SOIFDleff
       * pParam->B3SOIFDleff * pParam->B3SOIFDweff * here->B3SOIFDm;
    T8 = model->B3SOIFDoxideTrapDensityA + model->B3SOIFDoxideTrapDensityB * Nl
       + model->B3SOIFDoxideTrapDensityC * Nl * Nl;
    T9 = (Nl + 2.0e14) * (Nl + 2.0e14);

    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;

    return Ssi;
}

} // namespace

std::vector<Device::NoiseSource> B3SOIFDDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    const B3SOIFDModel *model = model_;
    const B3SOIFDInstance *here = &inst_;
    const b3soifdSizeDependParam *pParam = here->pParam;

    if (!pParam || !state0_) return {};

    const double CKTtemp = sim_temp_;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double m = here->B3SOIFDm;

    const int32_t dNodePrime = ucb_to_neo(here->B3SOIFDdNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->B3SOIFDsNodePrime);
    const int32_t dNode      = ucb_to_neo(here->B3SOIFDdNode);
    const int32_t sNode      = ucb_to_neo(here->B3SOIFDsNode);

    std::vector<NoiseSource> sources;
    sources.reserve(8);
    auto therm = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, fourkT * param});
    };

    therm(dNodePrime, dNode, here->B3SOIFDdrainConductance * m);
    therm(sNodePrime, sNode, here->B3SOIFDsourceConductance * m);

    switch (model->B3SOIFDnoiMod) {
    case 1:
    case 3:
        therm(dNodePrime, sNodePrime,
              (2.0 / 3.0 * fabs(m * (here->B3SOIFDgm + here->B3SOIFDgds + here->B3SOIFDgmbs))));
        break;
    case 2:
    case 4:
        therm(dNodePrime, sNodePrime,
              (here->B3SOIFDueff
               * fabs((here->B3SOIFDqinv * m)
                      / (pParam->B3SOIFDleff * pParam->B3SOIFDleff))));
        break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch (model->B3SOIFDnoiMod) {
    case 1:
    case 4:
        flicker *= model->B3SOIFDkf
                   * exp(model->B3SOIFDaf
                         * log(std::max(fabs(here->B3SOIFDcd * m), N_MINLOG)))
                   / (pow(freq, model->B3SOIFDef)
                      * pParam->B3SOIFDleff * pParam->B3SOIFDleff * model->B3SOIFDcox);
        break;
    case 2:
    case 3: {
        double vgs = state0_[here->B3SOIFDvgs];
        double vds = state0_[here->B3SOIFDvds];
        if (vds < 0.0) {
            vds = -vds;
            vgs = vgs + vds;
        }
        if (vgs >= here->B3SOIFDvon + 0.1) {
            const double Ssi = B3SOIFDStrongInversionNoiseEval(vgs, vds, model, here, freq, CKTtemp);
            flicker *= Ssi;
        } else {
            const double T10 = model->B3SOIFDoxideTrapDensityA * 8.62e-5 * CKTtemp;
            const double T11 = pParam->B3SOIFDweff * m * pParam->B3SOIFDleff
                               * pow(freq, model->B3SOIFDef) * 4.0e36;
            const double Swi = T10 / T11 * here->B3SOIFDcd * m * here->B3SOIFDcd * m;
            const double Slimit = B3SOIFDStrongInversionNoiseEval(
                here->B3SOIFDvon + 0.1, vds, model, here, freq, CKTtemp);
            const double T1 = Swi + Slimit;
            if (T1 > 0.0)
                flicker *= (Slimit * Swi) / T1;
            else
                flicker *= 0.0;
        }
        break;
    }
    }
    sources.push_back({dNodePrime, sNodePrime, flicker});

    // The floating-body source of b3soifdnoi.c is set to 0: no noise source.

    return sources;
}

// ---------------------------------------------------------------------------
// set_ic — store instance initial conditions from M-card ic= parameter
// ---------------------------------------------------------------------------
void B3SOIFDDevice::set_ic(double vds, bool vds_given,
                          double vgs, bool vgs_given,
                          double vbs, bool vbs_given) {
    if (vds_given) { inst_.B3SOIFDicVDS = vds; inst_.B3SOIFDicVDSGiven = 1; }
    if (vgs_given) { inst_.B3SOIFDicVGS = vgs; inst_.B3SOIFDicVGSGiven = 1; }
    if (vbs_given) { inst_.B3SOIFDicVBS = vbs; inst_.B3SOIFDicVBSGiven = 1; }
}

void B3SOIFDDevice::set_ic_ves_vps(double ves, bool ves_given, double vps, bool vps_given) {
    if (ves_given) { inst_.B3SOIFDicVES = ves; inst_.B3SOIFDicVESGiven = 1; }
    if (vps_given) { inst_.B3SOIFDicVPS = vps; inst_.B3SOIFDicVPSGiven = 1; }
}

bool B3SOIFDDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim3soifd::B3SOIFDpTable, bsim3soifd::B3SOIFDpTSize, bsim3soifd::B3SOIFDparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (B3SOIFDgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void B3SOIFDDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(B3SOIFD);
    B3SOIFDgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B3SOIFD);
}

} // namespace neospice
