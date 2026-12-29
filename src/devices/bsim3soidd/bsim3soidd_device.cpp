#include "devices/bsim3soidd/bsim3soidd_device.hpp"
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
namespace neospice::bsim3soidd {
    int B3SOIDDsetup(Shim::Matrix*, B3SOIDDModel*, Shim::Ckt*, int*);
    int B3SOIDDtemp(B3SOIDDModel*, Shim::Ckt*);
    int B3SOIDDload(B3SOIDDModel*, Shim::Ckt*);
    int B3SOIDDconvTest(B3SOIDDModel*, Shim::Ckt*);
}

namespace neospice::bsim3soidd {
    int B3SOIDDgetic(B3SOIDDModel*, Shim::Ckt*);
}

namespace neospice::bsim3soidd {
    int B3SOIDDacLoad(B3SOIDDModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim3soidd;

// ---------------------------------------------------------------------------
// B3SOIDDModelCard destructor
// ---------------------------------------------------------------------------
B3SOIDDModelCard::~B3SOIDDModelCard() {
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
std::unique_ptr<B3SOIDDDevice>
B3SOIDDDevice::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_e,
        int32_t n_5, int32_t n_6, int32_t n_7, const Geom& geom,
        B3SOIDDModelCard& shared_card) {
    std::unique_ptr<B3SOIDDDevice> dev(new B3SOIDDDevice(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_e};
    for (int32_t n : {n_5, n_6, n_7})
        if (n != ABSENT_NODE) dev->ext_nodes_.push_back(n);
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.B3SOIDDname = dev->name().c_str();
    inst.B3SOIDDmodPtr = dev->model_;

    // Node wiring (UCB convention). inp2m.c binds the terminals the line
    // gives and leaves the others at -1; b3soiddset.c copies bNodeExt,
    // tempNodeExt and pNodeExt into the working b, temperature and p nodes at
    // every setup. The terminals bind by position to the fields in the
    // order b3soidddef.h declares them: bNodeExt, tempNodeExt, pNodeExt.
    const auto ext = [](int32_t n) { return n == ABSENT_NODE ? -1 : neo_to_ucb(n); };
    inst.B3SOIDDdNode = neo_to_ucb(n_d);
    inst.B3SOIDDgNode = neo_to_ucb(n_g);
    inst.B3SOIDDsNode = neo_to_ucb(n_s);
    inst.B3SOIDDeNode = neo_to_ucb(n_e);
    inst.B3SOIDDbNodeExt = ext(n_5);
    inst.B3SOIDDtempNodeExt = ext(n_6);
    inst.B3SOIDDpNodeExt = ext(n_7);
    inst.B3SOIDDpNode = inst.B3SOIDDpNodeExt;
    inst.B3SOIDDbNode = inst.B3SOIDDbNodeExt;
    inst.B3SOIDDtempNode = inst.B3SOIDDtempNodeExt;

    // Geometry. A value the instance line gives later goes through the
    // instance table, which sets the given flag by presence.
    inst.B3SOIDDw = geom.W;
    inst.B3SOIDDwGiven = geom.wGiven ? 1 : 0;
    inst.B3SOIDDl = geom.L;
    inst.B3SOIDDlGiven = geom.lGiven ? 1 : 0;
    inst.B3SOIDDm = geom.M;
    inst.B3SOIDDmGiven = 1;
    inst.B3SOIDDdrainArea = geom.AD;
    inst.B3SOIDDdrainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.B3SOIDDsourceArea = geom.AS;
    inst.B3SOIDDsourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.B3SOIDDdrainPerimeter = geom.PD;
    inst.B3SOIDDdrainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.B3SOIDDsourcePerimeter = geom.PS;
    inst.B3SOIDDsourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.B3SOIDDdrainSquares = geom.NRD;
    inst.B3SOIDDdrainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.B3SOIDDsourceSquares = geom.NRS;
    inst.B3SOIDDsourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.B3SOIDDnextInstance = shared_card.ucb.B3SOIDDinstances;
    shared_card.ucb.B3SOIDDinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : dev->ext_nodes_) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void B3SOIDDDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(B3SOIDD);
            int states = 0;
            int rc = B3SOIDDsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(B3SOIDD);
            return rc;
        },
        "B3SOIDDsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void B3SOIDDDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void B3SOIDDDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(B3SOIDDEePtr);
    RESOLVE(B3SOIDDEbPtr);
    RESOLVE(B3SOIDDBePtr);
    RESOLVE(B3SOIDDEgPtr);
    RESOLVE(B3SOIDDEdpPtr);
    RESOLVE(B3SOIDDEspPtr);
    RESOLVE(B3SOIDDTemptempPtr);
    RESOLVE(B3SOIDDTempdpPtr);
    RESOLVE(B3SOIDDTempspPtr);
    RESOLVE(B3SOIDDTempgPtr);
    RESOLVE(B3SOIDDTempbPtr);
    RESOLVE(B3SOIDDTempePtr);
    RESOLVE(B3SOIDDGtempPtr);
    RESOLVE(B3SOIDDDPtempPtr);
    RESOLVE(B3SOIDDSPtempPtr);
    RESOLVE(B3SOIDDEtempPtr);
    RESOLVE(B3SOIDDBtempPtr);
    RESOLVE(B3SOIDDPtempPtr);
    RESOLVE(B3SOIDDBpPtr);
    RESOLVE(B3SOIDDPbPtr);
    RESOLVE(B3SOIDDPpPtr);
    RESOLVE(B3SOIDDPgPtr);
    RESOLVE(B3SOIDDPdpPtr);
    RESOLVE(B3SOIDDPspPtr);
    RESOLVE(B3SOIDDPePtr);
    RESOLVE(B3SOIDDDPePtr);
    RESOLVE(B3SOIDDSPePtr);
    RESOLVE(B3SOIDDGePtr);
    RESOLVE(B3SOIDDDdPtr);
    RESOLVE(B3SOIDDGgPtr);
    RESOLVE(B3SOIDDSsPtr);
    RESOLVE(B3SOIDDBbPtr);
    RESOLVE(B3SOIDDDPdpPtr);
    RESOLVE(B3SOIDDSPspPtr);
    RESOLVE(B3SOIDDDdpPtr);
    RESOLVE(B3SOIDDGbPtr);
    RESOLVE(B3SOIDDGdpPtr);
    RESOLVE(B3SOIDDGspPtr);
    RESOLVE(B3SOIDDSspPtr);
    RESOLVE(B3SOIDDBdpPtr);
    RESOLVE(B3SOIDDBspPtr);
    RESOLVE(B3SOIDDDPspPtr);
    RESOLVE(B3SOIDDDPdPtr);
    RESOLVE(B3SOIDDBgPtr);
    RESOLVE(B3SOIDDDPgPtr);
    RESOLVE(B3SOIDDSPgPtr);
    RESOLVE(B3SOIDDSPsPtr);
    RESOLVE(B3SOIDDDPbPtr);
    RESOLVE(B3SOIDDSPbPtr);
    RESOLVE(B3SOIDDSPdpPtr);
    RESOLVE(B3SOIDDVbsPtr);
    RESOLVE(B3SOIDDIdsPtr);
    RESOLVE(B3SOIDDIcPtr);
    RESOLVE(B3SOIDDIbsPtr);
    RESOLVE(B3SOIDDIbdPtr);
    RESOLVE(B3SOIDDIiiPtr);
    RESOLVE(B3SOIDDIgidlPtr);
    RESOLVE(B3SOIDDItunPtr);
    RESOLVE(B3SOIDDIbpPtr);
    RESOLVE(B3SOIDDAbeffPtr);
    RESOLVE(B3SOIDDVbs0effPtr);
    RESOLVE(B3SOIDDVbseffPtr);
    RESOLVE(B3SOIDDXcPtr);
    RESOLVE(B3SOIDDCbbPtr);
    RESOLVE(B3SOIDDCbdPtr);
    RESOLVE(B3SOIDDCbgPtr);
    RESOLVE(B3SOIDDqbPtr);
    RESOLVE(B3SOIDDQbfPtr);
    RESOLVE(B3SOIDDQjsPtr);
    RESOLVE(B3SOIDDQjdPtr);
    RESOLVE(B3SOIDDGmPtr);
    RESOLVE(B3SOIDDGmbsPtr);
    RESOLVE(B3SOIDDGdsPtr);
    RESOLVE(B3SOIDDGmePtr);
    RESOLVE(B3SOIDDVbs0teffPtr);
    RESOLVE(B3SOIDDVthPtr);
    RESOLVE(B3SOIDDVgsteffPtr);
    RESOLVE(B3SOIDDXcsatPtr);
    RESOLVE(B3SOIDDQaccPtr);
    RESOLVE(B3SOIDDQsub0Ptr);
    RESOLVE(B3SOIDDQsubs1Ptr);
    RESOLVE(B3SOIDDQsubs2Ptr);
    RESOLVE(B3SOIDDVdscvPtr);
    RESOLVE(B3SOIDDVcscvPtr);
    RESOLVE(B3SOIDDCbePtr);
    RESOLVE(B3SOIDDqgPtr);
    RESOLVE(B3SOIDDqdPtr);
    RESOLVE(B3SOIDDqePtr);
    RESOLVE(B3SOIDDDum1Ptr);
    RESOLVE(B3SOIDDDum2Ptr);
    RESOLVE(B3SOIDDDum3Ptr);
    RESOLVE(B3SOIDDDum4Ptr);
    RESOLVE(B3SOIDDDum5Ptr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void B3SOIDDDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.B3SOIDDstates = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void B3SOIDDDevice::evaluate(const std::vector<double>& voltages,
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

    // First-call B3SOIDDtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = B3SOIDDtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("B3SOIDDtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    B3SOIDDInstance* saved_head      = model_->B3SOIDDinstances;
    B3SOIDDInstance* saved_next_inst = inst_.B3SOIDDnextInstance;
    B3SOIDDModel*    saved_next_mod  = model_->B3SOIDDnextModel;
    model_->B3SOIDDinstances  = &inst_;
    inst_.B3SOIDDnextInstance = nullptr;
    model_->B3SOIDDnextModel  = nullptr;
    int rc = B3SOIDDload(model_, &ckt);
    // ngspice 47 b3soiddcvtest.c (B3SOIDDconvTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = B3SOIDDconvTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->B3SOIDDinstances  = saved_head;
    inst_.B3SOIDDnextInstance = saved_next_inst;
    model_->B3SOIDDnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("B3SOIDDload/B3SOIDDconvTest failed with rc=" + std::to_string(rc));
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
// AC — ngspice 47 B3SOIDDacLoad (b3soiddacld.c), translated by tools/ngspice_migrate into
// bsim3soidd_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// Every imaginary part in b3soiddacld.c is a capacitance times omega.
// ---------------------------------------------------------------------------
void B3SOIDDDevice::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(B3SOIDD);
    bsim3soidd::B3SOIDDacLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B3SOIDD);
}

void B3SOIDDDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc — b3soiddtrunc.c, which checks only qb, qg and qd. The other
// integrated charges (qe, qth, qbs, qbd) do not limit the timestep in
// ngspice 47.
// ---------------------------------------------------------------------------
double B3SOIDDDevice::compute_trunc(const IntegratorCtx& ctx,
                               const SimOptions& opts) const {
    // States checked by CKTterr in b3soiddtrunc.c.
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
bool B3SOIDDDevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// query_param: the instance parameters and operating-point values of
// b3soiddask.c, scaled by m where 47 does.
// ---------------------------------------------------------------------------
std::optional<double> B3SOIDDDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    if (key == "l") { double v = 0.0; v = inst_.B3SOIDDl; return v; }
    if (key == "w") { double v = 0.0; v = inst_.B3SOIDDw; return v; }
    if (key == "as") { double v = 0.0; v = inst_.B3SOIDDsourceArea; return v; }
    if (key == "ad") { double v = 0.0; v = inst_.B3SOIDDdrainArea; return v; }
    if (key == "ps") { double v = 0.0; v = inst_.B3SOIDDsourcePerimeter; return v; }
    if (key == "pd") { double v = 0.0; v = inst_.B3SOIDDdrainPerimeter; return v; }
    if (key == "nrs") { double v = 0.0; v = inst_.B3SOIDDsourceSquares; return v; }
    if (key == "nrd") { double v = 0.0; v = inst_.B3SOIDDdrainSquares; return v; }
    if (key == "off") { double v = 0.0; v = inst_.B3SOIDDoff; return v; }
    if (key == "bjtoff") { double v = 0.0; v = inst_.B3SOIDDbjtoff; return v; }
    if (key == "rth0") { double v = 0.0; v = inst_.B3SOIDDrth0; v /= inst_.B3SOIDDm; return v; }
    if (key == "cth0") { double v = 0.0; v = inst_.B3SOIDDcth0; v *= inst_.B3SOIDDm; return v; }
    if (key == "nrb") { double v = 0.0; v = inst_.B3SOIDDbodySquares; return v; }
    if (key == "vbs" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIDDvbs]; return v; }
    if (key == "vgs" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIDDvgs]; return v; }
    if (key == "ves" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIDDves]; return v; }
    if (key == "vds" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIDDvds]; return v; }
    if (key == "ids") { double v = 0.0; v = inst_.B3SOIDDcd; v *= inst_.B3SOIDDm; return v; }
    if (key == "gm") { double v = 0.0; v = inst_.B3SOIDDgm; v *= inst_.B3SOIDDm; return v; }
    if (key == "gm/ids") { double v = 0.0; v = inst_.B3SOIDDgm/inst_.B3SOIDDcd; return v; }
    if (key == "gds") { double v = 0.0; v = inst_.B3SOIDDgds; v *= inst_.B3SOIDDm; return v; }
    if (key == "gmbs") { double v = 0.0; v = inst_.B3SOIDDgmbs; v *= inst_.B3SOIDDm; return v; }
    if (key == "vth") { double v = 0.0; v = inst_.B3SOIDDvon; return v; }
    if (key == "vdsat") { double v = 0.0; v = inst_.B3SOIDDvdsat; return v; }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 b3soiddnoi.c (B3SOIDDnoise, N_CALC / N_DENS),
// translated line for line: THERMNOISE at CKTtemp, SHOTNOISE 2q|I|, and the
// flicker source as the N_GAIN-scaled factor. The strong-inversion flicker
// expression uses the constants 8.62e-5, CHARGE and 2.0e14 as 47 writes them.
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

double B3SOIDDStrongInversionNoiseEval(double vgs, double vds, const B3SOIDDModel *model,
                                       const B3SOIDDInstance *here, double freq, double temp)
{
    const b3soiddSizeDependParam *pParam = here->pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl, Vgst;
    double T0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    cd = fabs(here->B3SOIDDcd) * here->B3SOIDDm;
    if (vds > here->B3SOIDDvdsat) {
        esat = 2.0 * pParam->B3SOIDDvsattemp / here->B3SOIDDueff;
        T0 = ((((vds - here->B3SOIDDvdsat) / pParam->B3SOIDDlitl) + model->B3SOIDDem)
              / esat);
        DelClm = pParam->B3SOIDDlitl * log(std::max(T0, N_MINLOG));
    } else
        DelClm = 0.0;
    EffFreq = pow(freq, model->B3SOIDDef);
    T1 = CHARGE_Q * CHARGE_Q * 8.62e-5 * cd * temp * here->B3SOIDDueff;
    T2 = 1.0e8 * EffFreq * model->B3SOIDDcox
       * pParam->B3SOIDDleff * pParam->B3SOIDDleff;
    Vgst = vgs - here->B3SOIDDvon;
    N0 = model->B3SOIDDcox * Vgst / CHARGE_Q;
    if (N0 < 0.0)
        N0 = 0.0;
    Nl = model->B3SOIDDcox * (Vgst - std::min(vds, here->B3SOIDDvdsat)) / CHARGE_Q;
    if (Nl < 0.0)
        Nl = 0.0;

    T3 = model->B3SOIDDoxideTrapDensityA
       * log(std::max(((N0 + 2.0e14) / (Nl + 2.0e14)), N_MINLOG));
    T4 = model->B3SOIDDoxideTrapDensityB * (N0 - Nl);
    T5 = model->B3SOIDDoxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = 8.62e-5 * temp * cd * cd;
    T7 = 1.0e8 * EffFreq * pParam->B3SOIDDleff
       * pParam->B3SOIDDleff * pParam->B3SOIDDweff * here->B3SOIDDm;
    T8 = model->B3SOIDDoxideTrapDensityA + model->B3SOIDDoxideTrapDensityB * Nl
       + model->B3SOIDDoxideTrapDensityC * Nl * Nl;
    T9 = (Nl + 2.0e14) * (Nl + 2.0e14);

    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;

    return Ssi;
}

} // namespace

std::vector<Device::NoiseSource> B3SOIDDDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    const B3SOIDDModel *model = model_;
    const B3SOIDDInstance *here = &inst_;
    const b3soiddSizeDependParam *pParam = here->pParam;

    if (!pParam || !state0_) return {};

    const double CKTtemp = sim_temp_;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double twoq = 2.0 * CHARGE_Q;
    const double m = here->B3SOIDDm;

    const int32_t dNodePrime = ucb_to_neo(here->B3SOIDDdNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->B3SOIDDsNodePrime);
    const int32_t dNode      = ucb_to_neo(here->B3SOIDDdNode);
    const int32_t sNode      = ucb_to_neo(here->B3SOIDDsNode);
    const int32_t bNode      = ucb_to_neo(here->B3SOIDDbNode);

    std::vector<NoiseSource> sources;
    sources.reserve(8);
    auto therm = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, fourkT * param});
    };
    auto shot = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, twoq * fabs(param)});
    };

    therm(dNodePrime, dNode, here->B3SOIDDdrainConductance * m);
    therm(sNodePrime, sNode, here->B3SOIDDsourceConductance * m);

    switch (model->B3SOIDDnoiMod) {
    case 1:
    case 3:
        therm(dNodePrime, sNodePrime,
              (2.0 / 3.0 * fabs(m * (here->B3SOIDDgm + here->B3SOIDDgds + here->B3SOIDDgmbs))));
        break;
    case 2:
    case 4:
        therm(dNodePrime, sNodePrime,
              (here->B3SOIDDueff
               * fabs((here->B3SOIDDqinv * m)
                      / (pParam->B3SOIDDleff * pParam->B3SOIDDleff))));
        break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch (model->B3SOIDDnoiMod) {
    case 1:
    case 4:
        flicker *= model->B3SOIDDkf
                   * exp(model->B3SOIDDaf
                         * log(std::max(fabs(here->B3SOIDDcd * m), N_MINLOG)))
                   / (pow(freq, model->B3SOIDDef)
                      * pParam->B3SOIDDleff * pParam->B3SOIDDleff * model->B3SOIDDcox);
        break;
    case 2:
    case 3: {
        double vgs = state0_[here->B3SOIDDvgs];
        double vds = state0_[here->B3SOIDDvds];
        if (vds < 0.0) {
            vds = -vds;
            vgs = vgs + vds;
        }
        if (vgs >= here->B3SOIDDvon + 0.1) {
            const double Ssi = B3SOIDDStrongInversionNoiseEval(vgs, vds, model, here, freq, CKTtemp);
            flicker *= Ssi;
        } else {
            const double T10 = model->B3SOIDDoxideTrapDensityA * 8.62e-5 * CKTtemp;
            const double T11 = pParam->B3SOIDDweff * m * pParam->B3SOIDDleff
                               * pow(freq, model->B3SOIDDef) * 4.0e36;
            const double Swi = T10 / T11 * here->B3SOIDDcd * m * here->B3SOIDDcd * m;
            const double Slimit = B3SOIDDStrongInversionNoiseEval(
                here->B3SOIDDvon + 0.1, vds, model, here, freq, CKTtemp);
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

    /* Low frequency excess noise due to FBE */
    shot(sNodePrime, bNode, 2.0 * model->B3SOIDDnoif * here->B3SOIDDibs * m);

    return sources;
}

// ---------------------------------------------------------------------------
// set_ic — store instance initial conditions from M-card ic= parameter
// ---------------------------------------------------------------------------
void B3SOIDDDevice::set_ic(double vds, bool vds_given,
                          double vgs, bool vgs_given,
                          double vbs, bool vbs_given) {
    if (vds_given) { inst_.B3SOIDDicVDS = vds; inst_.B3SOIDDicVDSGiven = 1; }
    if (vgs_given) { inst_.B3SOIDDicVGS = vgs; inst_.B3SOIDDicVGSGiven = 1; }
    if (vbs_given) { inst_.B3SOIDDicVBS = vbs; inst_.B3SOIDDicVBSGiven = 1; }
}

void B3SOIDDDevice::set_ic_ves_vps(double ves, bool ves_given, double vps, bool vps_given) {
    if (ves_given) { inst_.B3SOIDDicVES = ves; inst_.B3SOIDDicVESGiven = 1; }
    if (vps_given) { inst_.B3SOIDDicVPS = vps; inst_.B3SOIDDicVPSGiven = 1; }
}

bool B3SOIDDDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim3soidd::B3SOIDDpTable, bsim3soidd::B3SOIDDpTSize, bsim3soidd::B3SOIDDparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (B3SOIDDgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void B3SOIDDDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(B3SOIDD);
    B3SOIDDgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B3SOIDD);
}

} // namespace neospice
