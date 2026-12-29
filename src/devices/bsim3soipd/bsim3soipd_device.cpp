#include "devices/bsim3soipd/bsim3soipd_device.hpp"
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
namespace neospice::bsim3soipd {
    int B3SOIPDsetup(Shim::Matrix*, B3SOIPDModel*, Shim::Ckt*, int*);
    int B3SOIPDtemp(B3SOIPDModel*, Shim::Ckt*);
    int B3SOIPDload(B3SOIPDModel*, Shim::Ckt*);
    int B3SOIPDconvTest(B3SOIPDModel*, Shim::Ckt*);
}

namespace neospice::bsim3soipd {
    int B3SOIPDgetic(B3SOIPDModel*, Shim::Ckt*);
}

namespace neospice::bsim3soipd {
    int B3SOIPDacLoad(B3SOIPDModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim3soipd;

// ---------------------------------------------------------------------------
// B3SOIPDModelCard destructor
// ---------------------------------------------------------------------------
B3SOIPDModelCard::~B3SOIPDModelCard() {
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
std::unique_ptr<B3SOIPDDevice>
B3SOIPDDevice::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_e,
        int32_t n_5, int32_t n_6, int32_t n_7, const Geom& geom,
        B3SOIPDModelCard& shared_card) {
    std::unique_ptr<B3SOIPDDevice> dev(new B3SOIPDDevice(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_e};
    for (int32_t n : {n_5, n_6, n_7})
        if (n != ABSENT_NODE) dev->ext_nodes_.push_back(n);
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.B3SOIPDname = dev->name().c_str();
    inst.B3SOIPDmodPtr = dev->model_;

    // Node wiring (UCB convention). inp2m.c binds the terminals the line
    // gives and leaves the others at -1; b3soipdset.c copies bNodeExt,
    // tempNodeExt and pNodeExt into the working b, temperature and p nodes at
    // every setup. The terminals bind by position to the fields in the
    // order b3soipddef.h declares them: bNodeExt, tempNodeExt, pNodeExt.
    const auto ext = [](int32_t n) { return n == ABSENT_NODE ? -1 : neo_to_ucb(n); };
    inst.B3SOIPDdNode = neo_to_ucb(n_d);
    inst.B3SOIPDgNode = neo_to_ucb(n_g);
    inst.B3SOIPDsNode = neo_to_ucb(n_s);
    inst.B3SOIPDeNode = neo_to_ucb(n_e);
    inst.B3SOIPDbNodeExt = ext(n_5);
    inst.B3SOIPDtempNodeExt = ext(n_6);
    inst.B3SOIPDpNodeExt = ext(n_7);
    inst.B3SOIPDpNode = inst.B3SOIPDpNodeExt;
    inst.B3SOIPDbNode = inst.B3SOIPDbNodeExt;
    inst.B3SOIPDtempNode = inst.B3SOIPDtempNodeExt;

    // Geometry. A value the instance line gives later goes through the
    // instance table, which sets the given flag by presence.
    inst.B3SOIPDw = geom.W;
    inst.B3SOIPDwGiven = geom.wGiven ? 1 : 0;
    inst.B3SOIPDl = geom.L;
    inst.B3SOIPDlGiven = geom.lGiven ? 1 : 0;
    inst.B3SOIPDm = geom.M;
    inst.B3SOIPDmGiven = 1;
    inst.B3SOIPDdrainArea = geom.AD;
    inst.B3SOIPDdrainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.B3SOIPDsourceArea = geom.AS;
    inst.B3SOIPDsourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.B3SOIPDdrainPerimeter = geom.PD;
    inst.B3SOIPDdrainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.B3SOIPDsourcePerimeter = geom.PS;
    inst.B3SOIPDsourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.B3SOIPDdrainSquares = geom.NRD;
    inst.B3SOIPDdrainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.B3SOIPDsourceSquares = geom.NRS;
    inst.B3SOIPDsourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.B3SOIPDnextInstance = shared_card.ucb.B3SOIPDinstances;
    shared_card.ucb.B3SOIPDinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : dev->ext_nodes_) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void B3SOIPDDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(B3SOIPD);
            int states = 0;
            int rc = B3SOIPDsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(B3SOIPD);
            return rc;
        },
        "B3SOIPDsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void B3SOIPDDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void B3SOIPDDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(B3SOIPDGePtr);
    RESOLVE(B3SOIPDDPePtr);
    RESOLVE(B3SOIPDSPePtr);
    RESOLVE(B3SOIPDEePtr);
    RESOLVE(B3SOIPDEbPtr);
    RESOLVE(B3SOIPDBePtr);
    RESOLVE(B3SOIPDEgPtr);
    RESOLVE(B3SOIPDEdpPtr);
    RESOLVE(B3SOIPDEspPtr);
    RESOLVE(B3SOIPDTemptempPtr);
    RESOLVE(B3SOIPDTempdpPtr);
    RESOLVE(B3SOIPDTempspPtr);
    RESOLVE(B3SOIPDTempgPtr);
    RESOLVE(B3SOIPDTempbPtr);
    RESOLVE(B3SOIPDGtempPtr);
    RESOLVE(B3SOIPDDPtempPtr);
    RESOLVE(B3SOIPDSPtempPtr);
    RESOLVE(B3SOIPDEtempPtr);
    RESOLVE(B3SOIPDBtempPtr);
    RESOLVE(B3SOIPDPtempPtr);
    RESOLVE(B3SOIPDBpPtr);
    RESOLVE(B3SOIPDPbPtr);
    RESOLVE(B3SOIPDPpPtr);
    RESOLVE(B3SOIPDDdPtr);
    RESOLVE(B3SOIPDGgPtr);
    RESOLVE(B3SOIPDSsPtr);
    RESOLVE(B3SOIPDBbPtr);
    RESOLVE(B3SOIPDDPdpPtr);
    RESOLVE(B3SOIPDSPspPtr);
    RESOLVE(B3SOIPDDdpPtr);
    RESOLVE(B3SOIPDGbPtr);
    RESOLVE(B3SOIPDGdpPtr);
    RESOLVE(B3SOIPDGspPtr);
    RESOLVE(B3SOIPDSspPtr);
    RESOLVE(B3SOIPDBdpPtr);
    RESOLVE(B3SOIPDBspPtr);
    RESOLVE(B3SOIPDDPspPtr);
    RESOLVE(B3SOIPDDPdPtr);
    RESOLVE(B3SOIPDBgPtr);
    RESOLVE(B3SOIPDDPgPtr);
    RESOLVE(B3SOIPDSPgPtr);
    RESOLVE(B3SOIPDSPsPtr);
    RESOLVE(B3SOIPDDPbPtr);
    RESOLVE(B3SOIPDSPbPtr);
    RESOLVE(B3SOIPDSPdpPtr);
    RESOLVE(B3SOIPDVbsPtr);
    RESOLVE(B3SOIPDIdsPtr);
    RESOLVE(B3SOIPDIcPtr);
    RESOLVE(B3SOIPDIbsPtr);
    RESOLVE(B3SOIPDIbdPtr);
    RESOLVE(B3SOIPDIiiPtr);
    RESOLVE(B3SOIPDIgPtr);
    RESOLVE(B3SOIPDGiggPtr);
    RESOLVE(B3SOIPDGigdPtr);
    RESOLVE(B3SOIPDGigbPtr);
    RESOLVE(B3SOIPDIgidlPtr);
    RESOLVE(B3SOIPDItunPtr);
    RESOLVE(B3SOIPDIbpPtr);
    RESOLVE(B3SOIPDCbbPtr);
    RESOLVE(B3SOIPDCbdPtr);
    RESOLVE(B3SOIPDCbgPtr);
    RESOLVE(B3SOIPDqbPtr);
    RESOLVE(B3SOIPDQbfPtr);
    RESOLVE(B3SOIPDQjsPtr);
    RESOLVE(B3SOIPDQjdPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void B3SOIPDDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.B3SOIPDstates = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void B3SOIPDDevice::evaluate(const std::vector<double>& voltages,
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

    // First-call B3SOIPDtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = B3SOIPDtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("B3SOIPDtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    B3SOIPDInstance* saved_head      = model_->B3SOIPDinstances;
    B3SOIPDInstance* saved_next_inst = inst_.B3SOIPDnextInstance;
    B3SOIPDModel*    saved_next_mod  = model_->B3SOIPDnextModel;
    model_->B3SOIPDinstances  = &inst_;
    inst_.B3SOIPDnextInstance = nullptr;
    model_->B3SOIPDnextModel  = nullptr;
    int rc = B3SOIPDload(model_, &ckt);
    // ngspice 47 b3soipdcvtest.c (B3SOIPDconvTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = B3SOIPDconvTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->B3SOIPDinstances  = saved_head;
    inst_.B3SOIPDnextInstance = saved_next_inst;
    model_->B3SOIPDnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("B3SOIPDload/B3SOIPDconvTest failed with rc=" + std::to_string(rc));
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
// AC — ngspice 47 B3SOIPDacLoad (b3soipdacld.c), translated by tools/ngspice_migrate into
// bsim3soipd_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// Every imaginary part in b3soipdacld.c is a capacitance times omega.
// ---------------------------------------------------------------------------
void B3SOIPDDevice::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(B3SOIPD);
    bsim3soipd::B3SOIPDacLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B3SOIPD);
}

void B3SOIPDDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc — b3soipdtrunc.c, which checks only qb, qg and qd. The other
// integrated charges (qe, qth, qbs, qbd) do not limit the timestep in
// ngspice 47.
// ---------------------------------------------------------------------------
double B3SOIPDDevice::compute_trunc(const IntegratorCtx& ctx,
                               const SimOptions& opts) const {
    // States checked by CKTterr in b3soipdtrunc.c.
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
bool B3SOIPDDevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// query_param: the instance parameters and operating-point values of
// b3soipdask.c, scaled by m where 47 does.
// ---------------------------------------------------------------------------
std::optional<double> B3SOIPDDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    if (key == "l") { double v = 0.0; v = inst_.B3SOIPDl; return v; }
    if (key == "w") { double v = 0.0; v = inst_.B3SOIPDw; return v; }
    if (key == "m") { double v = 0.0; v = inst_.B3SOIPDm; return v; }
    if (key == "as") { double v = 0.0; v = inst_.B3SOIPDsourceArea; return v; }
    if (key == "ad") { double v = 0.0; v = inst_.B3SOIPDdrainArea; return v; }
    if (key == "ps") { double v = 0.0; v = inst_.B3SOIPDsourcePerimeter; return v; }
    if (key == "pd") { double v = 0.0; v = inst_.B3SOIPDdrainPerimeter; return v; }
    if (key == "nrs") { double v = 0.0; v = inst_.B3SOIPDsourceSquares; return v; }
    if (key == "nrd") { double v = 0.0; v = inst_.B3SOIPDdrainSquares; return v; }
    if (key == "off") { double v = 0.0; v = inst_.B3SOIPDoff; return v; }
    if (key == "bjtoff") { double v = 0.0; v = inst_.B3SOIPDbjtoff; return v; }
    if (key == "rth0") { double v = 0.0; v = inst_.B3SOIPDrth0; v /= inst_.B3SOIPDm; return v; }
    if (key == "cth0") { double v = 0.0; v = inst_.B3SOIPDcth0; v *= inst_.B3SOIPDm; return v; }
    if (key == "nrb") { double v = 0.0; v = inst_.B3SOIPDbodySquares; return v; }
    if (key == "frbody") { double v = 0.0; v = inst_.B3SOIPDfrbody; return v; }
    if (key == "nbc") { double v = 0.0; v = inst_.B3SOIPDnbc; return v; }
    if (key == "nseg") { double v = 0.0; v = inst_.B3SOIPDnseg; return v; }
    if (key == "pdbcp") { double v = 0.0; v = inst_.B3SOIPDpdbcp; return v; }
    if (key == "psbcp") { double v = 0.0; v = inst_.B3SOIPDpsbcp; return v; }
    if (key == "agbcp") { double v = 0.0; v = inst_.B3SOIPDagbcp; return v; }
    if (key == "aebcp") { double v = 0.0; v = inst_.B3SOIPDaebcp; return v; }
    if (key == "vbsusr") { double v = 0.0; v = inst_.B3SOIPDvbsusr; return v; }
    if (key == "tnodeout") { double v = 0.0; v = inst_.B3SOIPDtnodeout; return v; }
    if (key == "vbs" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIPDvbs]; return v; }
    if (key == "vgs" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIPDvgs]; return v; }
    if (key == "ves" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIPDves]; return v; }
    if (key == "vds" && state0_) { double v = 0.0; v = state0_[inst_.B3SOIPDvds]; return v; }
    if (key == "ids") { double v = 0.0; v = inst_.B3SOIPDcd; v *= inst_.B3SOIPDm; return v; }
    if (key == "gm") { double v = 0.0; v = inst_.B3SOIPDgm; v *= inst_.B3SOIPDm; return v; }
    if (key == "gm/ids") { double v = 0.0; v = inst_.B3SOIPDgm/inst_.B3SOIPDcd; return v; }
    if (key == "gds") { double v = 0.0; v = inst_.B3SOIPDgds; v *= inst_.B3SOIPDm; return v; }
    if (key == "gmbs") { double v = 0.0; v = inst_.B3SOIPDgmbs; v *= inst_.B3SOIPDm; return v; }
    if (key == "vth") { double v = 0.0; v = inst_.B3SOIPDvon; return v; }
    if (key == "vdsat") { double v = 0.0; v = inst_.B3SOIPDvdsat; return v; }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 b3soipdnoi.c (B3SOIPDnoise, N_CALC / N_DENS),
// translated line for line: THERMNOISE at CKTtemp, SHOTNOISE 2q|I|, and the
// flicker source as the N_GAIN-scaled factor. The strong-inversion flicker
// expression uses the constants 8.62e-5, CHARGE and 2.0e14 as 47 writes them.
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

double B3SOIPDStrongInversionNoiseEval(double /*vgs*/, double vds, const B3SOIPDModel *model,
                                       const B3SOIPDInstance *here, double freq, double temp)
{
    const b3soipdSizeDependParam *pParam = here->pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl;
    double T0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    cd = fabs(here->B3SOIPDcd) * here->B3SOIPDm;

/* v2.2.3 bug fix */
    if (model->B3SOIPDem <= 0.0) DelClm = 0.0;
    else {
        esat = 2.0 * pParam->B3SOIPDvsattemp / here->B3SOIPDueff;
        T0 = ((((vds - here->B3SOIPDVdseff) / pParam->B3SOIPDlitl)
            + model->B3SOIPDem) / esat);
        DelClm = pParam->B3SOIPDlitl * log(std::max(T0, N_MINLOG));
    }

    EffFreq = pow(freq, model->B3SOIPDef);
    T1 = CHARGE_Q * CHARGE_Q * 8.62e-5 * cd * temp * here->B3SOIPDueff;
    T2 = 1.0e8 * EffFreq * model->B3SOIPDcox
       * pParam->B3SOIPDleff * pParam->B3SOIPDleff;

/* v2.2.3 bug fix */
    N0 = model->B3SOIPDcox * here->B3SOIPDVgsteff / CHARGE_Q;
    Nl = model->B3SOIPDcox * here->B3SOIPDVgsteff
         * (1.0 - here->B3SOIPDAbovVgst2Vtm * here->B3SOIPDVdseff) / CHARGE_Q;

    T3 = model->B3SOIPDoxideTrapDensityA
       * log(std::max(((N0 + 2.0e14) / (Nl + 2.0e14)), N_MINLOG));
    T4 = model->B3SOIPDoxideTrapDensityB * (N0 - Nl);
    T5 = model->B3SOIPDoxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = 8.62e-5 * temp * cd * cd;
    T7 = 1.0e8 * EffFreq * pParam->B3SOIPDleff
       * pParam->B3SOIPDleff * pParam->B3SOIPDweff * here->B3SOIPDm;
    T8 = model->B3SOIPDoxideTrapDensityA + model->B3SOIPDoxideTrapDensityB * Nl
       + model->B3SOIPDoxideTrapDensityC * Nl * Nl;
    T9 = (Nl + 2.0e14) * (Nl + 2.0e14);

    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;

    return Ssi;
}

} // namespace

std::vector<Device::NoiseSource> B3SOIPDDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    const B3SOIPDModel *model = model_;
    const B3SOIPDInstance *here = &inst_;
    const b3soipdSizeDependParam *pParam = here->pParam;

    if (!pParam || !state0_) return {};

    const double CKTtemp = sim_temp_;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double twoq = 2.0 * CHARGE_Q;
    const double m = here->B3SOIPDm;

    const int32_t dNodePrime = ucb_to_neo(here->B3SOIPDdNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->B3SOIPDsNodePrime);
    const int32_t dNode      = ucb_to_neo(here->B3SOIPDdNode);
    const int32_t sNode      = ucb_to_neo(here->B3SOIPDsNode);
    const int32_t bNode      = ucb_to_neo(here->B3SOIPDbNode);

    std::vector<NoiseSource> sources;
    sources.reserve(8);
    auto therm = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, fourkT * param});
    };
    auto shot = [&](int32_t n1, int32_t n2, double param) {
        sources.push_back({n1, n2, twoq * fabs(param)});
    };

    therm(dNodePrime, dNode, here->B3SOIPDdrainConductance * m);
    therm(sNodePrime, sNode, here->B3SOIPDsourceConductance * m);

    switch (model->B3SOIPDnoiMod) {
    case 1:
    case 3:
        therm(dNodePrime, sNodePrime,
              (2.0 / 3.0 * fabs(m * (here->B3SOIPDgm + here->B3SOIPDgds + here->B3SOIPDgmbs))));
        break;
    case 2:
/* v2.2.3 bug fix */
    case 4:
        therm(dNodePrime, sNodePrime,
              (here->B3SOIPDueff
               * fabs((here->B3SOIPDqinv * m)
                      / (pParam->B3SOIPDleff * pParam->B3SOIPDleff
                         + here->B3SOIPDueff * fabs(here->B3SOIPDqinv * m)
                           * (here->B3SOIPDrds / m)))));
        break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch (model->B3SOIPDnoiMod) {
    case 1:
    case 4:
        flicker *= model->B3SOIPDkf
                   * exp(model->B3SOIPDaf
                         * log(std::max(fabs(here->B3SOIPDcd * m), N_MINLOG)))
                   / (pow(freq, model->B3SOIPDef)
                      * pParam->B3SOIPDleff * pParam->B3SOIPDleff * model->B3SOIPDcox);
        break;
    case 2:
    case 3: {
        double vgs = state0_[here->B3SOIPDvgs];
        double vds = state0_[here->B3SOIPDvds];
        if (vds < 0.0) {
            vds = -vds;
            vgs = vgs + vds;
        }
        if (vgs >= here->B3SOIPDvon + 0.1) {
            const double Ssi = B3SOIPDStrongInversionNoiseEval(vgs, vds, model, here, freq, CKTtemp);
            flicker *= Ssi;
        } else {
            const double T10 = model->B3SOIPDoxideTrapDensityA * 8.62e-5 * CKTtemp;
            const double T11 = pParam->B3SOIPDweff * m * pParam->B3SOIPDleff
                               * pow(freq, model->B3SOIPDef) * 4.0e36;
            const double Swi = T10 / T11 * here->B3SOIPDcd * m * here->B3SOIPDcd * m;
            const double Slimit = B3SOIPDStrongInversionNoiseEval(
                here->B3SOIPDvon + 0.1, vds, model, here, freq, CKTtemp);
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
    shot(sNodePrime, bNode, 2.0 * model->B3SOIPDnoif * here->B3SOIPDibs * m);

    return sources;
}

// ---------------------------------------------------------------------------
// set_ic — store instance initial conditions from M-card ic= parameter
// ---------------------------------------------------------------------------
void B3SOIPDDevice::set_ic(double vds, bool vds_given,
                          double vgs, bool vgs_given,
                          double vbs, bool vbs_given) {
    if (vds_given) { inst_.B3SOIPDicVDS = vds; inst_.B3SOIPDicVDSGiven = 1; }
    if (vgs_given) { inst_.B3SOIPDicVGS = vgs; inst_.B3SOIPDicVGSGiven = 1; }
    if (vbs_given) { inst_.B3SOIPDicVBS = vbs; inst_.B3SOIPDicVBSGiven = 1; }
}

void B3SOIPDDevice::set_ic_ves_vps(double ves, bool ves_given, double vps, bool vps_given) {
    if (ves_given) { inst_.B3SOIPDicVES = ves; inst_.B3SOIPDicVESGiven = 1; }
    if (vps_given) { inst_.B3SOIPDicVPS = vps; inst_.B3SOIPDicVPSGiven = 1; }
}

bool B3SOIPDDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim3soipd::B3SOIPDpTable, bsim3soipd::B3SOIPDpTSize, bsim3soipd::B3SOIPDparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (B3SOIPDgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void B3SOIPDDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(B3SOIPD);
    B3SOIPDgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(B3SOIPD);
}

} // namespace neospice
