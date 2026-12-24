#include "devices/bsim4v7/bsim4v7_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <variant>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::bsim4v7 {
    int BSIM4v7setup(Shim::Matrix*, BSIM4v7Model*, Shim::Ckt*, int*);
    int BSIM4v7temp(BSIM4v7Model*, Shim::Ckt*);
    int BSIM4v7load(BSIM4v7Model*, Shim::Ckt*);
    int BSIM4v7convTest(BSIM4v7Model*, Shim::Ckt*);
}

namespace neospice::bsim4v7 {
    int BSIM4v7getic(BSIM4v7Model*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bsim4v7;

// ---------------------------------------------------------------------------
// BSIM4v7ModelCard destructor
// ---------------------------------------------------------------------------
BSIM4v7ModelCard::~BSIM4v7ModelCard() {
    auto* p = ucb.pSizeDependParamKnot;
    while (p) {
        auto* next = p->pNext;
        delete[] p;  // TMALLOC in ucb_compat.hpp allocates a typed array.
        p = next;
    }
    ucb.pSizeDependParamKnot = nullptr;
}

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<BSIM4v7Device>
BSIM4v7Device::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s, int32_t n_b,
        const Geom& geom, BSIM4v7ModelCard& shared_card) {
    std::unique_ptr<BSIM4v7Device> dev(new BSIM4v7Device(std::move(name)));
    dev->ext_nodes_ = {n_d, n_g, n_s, n_b};
    dev->model_ = &shared_card.ucb;

    if (!shared_card.ucb.BSIM4v7versionGiven) {
        shared_card.ucb.BSIM4v7version = "4.7.0";
        shared_card.ucb.BSIM4v7versionGiven = 1;
    }

    auto& inst = dev->inst_;
    inst.BSIM4v7name = dev->name().c_str();
    inst.BSIM4v7modPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.BSIM4v7dNode = neo_to_ucb(n_d);
    inst.BSIM4v7gNodeExt = neo_to_ucb(n_g);
    inst.BSIM4v7sNode = neo_to_ucb(n_s);
    inst.BSIM4v7bNode = neo_to_ucb(n_b);

    // Geometry.
    inst.BSIM4v7w = geom.W;
    inst.BSIM4v7wGiven = geom.wGiven ? 1 : 0;
    inst.BSIM4v7l = geom.L;
    inst.BSIM4v7lGiven = geom.lGiven ? 1 : 0;
    inst.BSIM4v7nf = geom.NF;
    inst.BSIM4v7nfGiven = 1;
    inst.BSIM4v7drainArea = geom.AD;
    inst.BSIM4v7drainAreaGiven = (geom.AD != 0.0) ? 1 : 0;
    inst.BSIM4v7sourceArea = geom.AS;
    inst.BSIM4v7sourceAreaGiven = (geom.AS != 0.0) ? 1 : 0;
    inst.BSIM4v7drainPerimeter = geom.PD;
    inst.BSIM4v7drainPerimeterGiven = (geom.PD != 0.0) ? 1 : 0;
    inst.BSIM4v7sourcePerimeter = geom.PS;
    inst.BSIM4v7sourcePerimeterGiven = (geom.PS != 0.0) ? 1 : 0;
    inst.BSIM4v7drainSquares = geom.NRD;
    inst.BSIM4v7drainSquaresGiven = (geom.NRD != 0.0) ? 1 : 0;
    inst.BSIM4v7sourceSquares = geom.NRS;
    inst.BSIM4v7sourceSquaresGiven = (geom.NRS != 0.0) ? 1 : 0;
    inst.BSIM4v7sa = geom.SA;
    inst.BSIM4v7saGiven = (geom.SA != 0.0) ? 1 : 0;
    inst.BSIM4v7sb = geom.SB;
    inst.BSIM4v7sbGiven = (geom.SB != 0.0) ? 1 : 0;
    inst.BSIM4v7sd = geom.SD;
    inst.BSIM4v7sdGiven = (geom.SD != 0.0) ? 1 : 0;
    if (geom.M != 1.0) {
        inst.BSIM4v7m = geom.M;
        inst.BSIM4v7mGiven = 1;
    }

    // Thread onto the shared model's instance list.
    inst.BSIM4v7nextInstance = shared_card.ucb.BSIM4v7instances;
    shared_card.ucb.BSIM4v7instances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_b}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BSIM4v7Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            c.CKTnoiseAnalGiven = std::any_of(
                ckt.analyses.begin(), ckt.analyses.end(),
                [](const AnalysisCommand& a) { return std::holds_alternative<NoiseCmd>(a); });
            UCB_SPLICE_INSTANCE(BSIM4v7);
            int states = 0;
            int rc = BSIM4v7setup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(BSIM4v7);
            return rc;
        },
        "BSIM4v7setup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BSIM4v7Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BSIM4v7Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(BSIM4v7DPbpPtr);
    RESOLVE(BSIM4v7GPbpPtr);
    RESOLVE(BSIM4v7SPbpPtr);
    RESOLVE(BSIM4v7BPdpPtr);
    RESOLVE(BSIM4v7BPgpPtr);
    RESOLVE(BSIM4v7BPspPtr);
    RESOLVE(BSIM4v7BPbpPtr);
    RESOLVE(BSIM4v7DdPtr);
    RESOLVE(BSIM4v7GPgpPtr);
    RESOLVE(BSIM4v7SsPtr);
    RESOLVE(BSIM4v7DPdpPtr);
    RESOLVE(BSIM4v7SPspPtr);
    RESOLVE(BSIM4v7DdpPtr);
    RESOLVE(BSIM4v7GPdpPtr);
    RESOLVE(BSIM4v7GPspPtr);
    RESOLVE(BSIM4v7SspPtr);
    RESOLVE(BSIM4v7DPspPtr);
    RESOLVE(BSIM4v7DPdPtr);
    RESOLVE(BSIM4v7DPgpPtr);
    RESOLVE(BSIM4v7SPgpPtr);
    RESOLVE(BSIM4v7SPsPtr);
    RESOLVE(BSIM4v7SPdpPtr);
    RESOLVE(BSIM4v7QqPtr);
    RESOLVE(BSIM4v7QbpPtr);
    RESOLVE(BSIM4v7QdpPtr);
    RESOLVE(BSIM4v7QspPtr);
    RESOLVE(BSIM4v7QgpPtr);
    RESOLVE(BSIM4v7DPqPtr);
    RESOLVE(BSIM4v7SPqPtr);
    RESOLVE(BSIM4v7GPqPtr);
    RESOLVE(BSIM4v7GEgePtr);
    RESOLVE(BSIM4v7GEgpPtr);
    RESOLVE(BSIM4v7GPgePtr);
    RESOLVE(BSIM4v7GEdpPtr);
    RESOLVE(BSIM4v7GEspPtr);
    RESOLVE(BSIM4v7GEbpPtr);
    RESOLVE(BSIM4v7GMdpPtr);
    RESOLVE(BSIM4v7GMgpPtr);
    RESOLVE(BSIM4v7GMgmPtr);
    RESOLVE(BSIM4v7GMgePtr);
    RESOLVE(BSIM4v7GMspPtr);
    RESOLVE(BSIM4v7GMbpPtr);
    RESOLVE(BSIM4v7DPgmPtr);
    RESOLVE(BSIM4v7GPgmPtr);
    RESOLVE(BSIM4v7GEgmPtr);
    RESOLVE(BSIM4v7SPgmPtr);
    RESOLVE(BSIM4v7BPgmPtr);
    RESOLVE(BSIM4v7DPdbPtr);
    RESOLVE(BSIM4v7SPsbPtr);
    RESOLVE(BSIM4v7DBdpPtr);
    RESOLVE(BSIM4v7DBdbPtr);
    RESOLVE(BSIM4v7DBbpPtr);
    RESOLVE(BSIM4v7DBbPtr);
    RESOLVE(BSIM4v7BPdbPtr);
    RESOLVE(BSIM4v7BPbPtr);
    RESOLVE(BSIM4v7BPsbPtr);
    RESOLVE(BSIM4v7SBspPtr);
    RESOLVE(BSIM4v7SBbpPtr);
    RESOLVE(BSIM4v7SBbPtr);
    RESOLVE(BSIM4v7SBsbPtr);
    RESOLVE(BSIM4v7BdbPtr);
    RESOLVE(BSIM4v7BbpPtr);
    RESOLVE(BSIM4v7BsbPtr);
    RESOLVE(BSIM4v7BbPtr);
    RESOLVE(BSIM4v7DgpPtr);
    RESOLVE(BSIM4v7DspPtr);
    RESOLVE(BSIM4v7DbpPtr);
    RESOLVE(BSIM4v7SdpPtr);
    RESOLVE(BSIM4v7SgpPtr);
    RESOLVE(BSIM4v7SbpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BSIM4v7Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.BSIM4v7states = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BSIM4v7Device::evaluate(const std::vector<double>& voltages,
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

    // Cache simulation temperature for noise_sources().
    sim_temp_ = sim_opts->temp;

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

    // First-call BSIM4v7temp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            // The temperature routine rebuilds the shared model's entire list.
            // Release the previous list before it resets the owning head pointer.
            auto* old = model_->pSizeDependParamKnot;
            while (old) {
                auto* next = old->pNext;
                delete[] old;
                old = next;
            }
            model_->pSizeDependParamKnot = nullptr;
            int rc = BSIM4v7temp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("BSIM4v7temp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    BSIM4v7Instance* saved_head      = model_->BSIM4v7instances;
    BSIM4v7Instance* saved_next_inst = inst_.BSIM4v7nextInstance;
    BSIM4v7Model*    saved_next_mod  = model_->BSIM4v7nextModel;
    model_->BSIM4v7instances  = &inst_;
    inst_.BSIM4v7nextInstance = nullptr;
    model_->BSIM4v7nextModel  = nullptr;
    int rc = BSIM4v7load(model_, &ckt);
    // ngspice 47 b4v7cvtest.c (BSIM4v7convTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used), the state0 voltages and the instance currents and conductances;
    // NIiter changes none of them between CKTload and NIconvTest, so running it
    // on this Ckt gives NIconvTest's result. The load's own CKTnoncon is kept
    // apart from the test's.
    int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = BSIM4v7convTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->BSIM4v7instances  = saved_head;
    inst_.BSIM4v7nextInstance = saved_next_inst;
    model_->BSIM4v7nextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("BSIM4v7load/BSIM4v7convTest failed with rc=" + std::to_string(rc));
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
// device_converged
// ---------------------------------------------------------------------------
bool BSIM4v7Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic
// ---------------------------------------------------------------------------
void BSIM4v7Device::set_ic(double vds, bool vds_given,
                            double vgs, bool vgs_given,
                            double vbs, bool vbs_given) {
    if (vds_given) { inst_.BSIM4v7icVDS = vds; inst_.BSIM4v7icVDSGiven = 1; }
    if (vgs_given) { inst_.BSIM4v7icVGS = vgs; inst_.BSIM4v7icVGSGiven = 1; }
    if (vbs_given) { inst_.BSIM4v7icVBS = vbs; inst_.BSIM4v7icVBSGiven = 1; }
}

// ---------------------------------------------------------------------------
// ac_stamp — linearized small-signal AC stamp (QS path only)
//
// Translates the ngspice BSIM4v7acLoad() complex-matrix stamping into
// separate G (conductance) and C (capacitance) matrices.  The AC solver
// combines them as (G + jωC) at each frequency point.
//
// In the ngspice code:
//   *(ptr)     += real_value  → stamp into G
//   *(ptr + 1) += xcXXX       where xcXXX = cap * omega → stamp cap into C
//
// For QS mode all imaginary conductance terms (gmi, gmbsi, gdsi, Cdgi, etc.)
// are zero, which greatly simplifies the translation: only real-part stamps
// go to G and the capacitance-derived stamps go to C.
// ---------------------------------------------------------------------------
void BSIM4v7Device::ac_stamp(const std::vector<double>& /*voltages*/,
                              NumericMatrix& G, NumericMatrix& C) {
    auto& inst = inst_;
    auto* model = model_;
    auto* pParam = inst.pParam;

    const bool nqs_active = (inst.BSIM4v7acnqsMod != 0);

    const double m = inst.BSIM4v7m;

    // --- Capacitance values from instance (QS path) ---
    const double capbd = inst.BSIM4v7capbd;
    const double capbs = inst.BSIM4v7capbs;
    const double cgso  = inst.BSIM4v7cgso;
    const double cgdo  = inst.BSIM4v7cgdo;
    const double cgbo  = pParam->BSIM4v7cgbo;

    // Derived source-side charge-conservation capacitances
    const double Csd = -(inst.BSIM4v7cddb + inst.BSIM4v7cgdb + inst.BSIM4v7cbdb);
    const double Csg = -(inst.BSIM4v7cdgb + inst.BSIM4v7cggb + inst.BSIM4v7cbgb);
    const double Css = -(inst.BSIM4v7cdsb + inst.BSIM4v7cgsb + inst.BSIM4v7cbsb);

    // QS intrinsic capacitances
    double Cddr = inst.BSIM4v7cddb;
    double Cdgr = inst.BSIM4v7cdgb;
    double Cdsr = inst.BSIM4v7cdsb;
    double Cdbr = -(Cddr + Cdgr + Cdsr);

    double Csdr = Csd;
    double Csgr = Csg;
    double Cssr = Css;
    double Csbr = -(Csdr + Csgr + Cssr);

    double Cgdr = inst.BSIM4v7cgdb;
    double Cggr = inst.BSIM4v7cggb;
    double Cgsr = inst.BSIM4v7cgsb;

    // --- Conductance values ---
    const double gmr   = inst.BSIM4v7gm;
    const double gmbsr = inst.BSIM4v7gmbs;
    const double gdsr  = inst.BSIM4v7gds;

    // --- Mode-dependent variables ---
    double Gmr, Gmbsr, FwdSumr, RevSumr;
    double gbbdp, gbbsp, gbdpg, gbdpdp, gbdpb, gbdpsp;
    double gbspdp, gbspg, gbspb, gbspsp;
    double gIstotg, gIstotd, gIstots, gIstotb;
    double gIdtotg, gIdtotd, gIdtots, gIdtotb;
    double gIbtotg, gIbtotd, gIbtots, gIbtotb;
    double gIgtotg, gIgtotd, gIgtots, gIgtotb;
    double gcrg, gcrgd, gcrgg, gcrgs, gcrgb;

    // Capacitance stamps (without omega) for the C matrix
    double C_GPgp, C_GPdp, C_GPsp, C_GPbp;
    double C_DPdp, C_DPgp, C_DPsp, C_DPbp;
    double C_SPdp, C_SPgp, C_SPsp, C_SPbp;
    double C_BPdp, C_BPgp, C_BPsp, C_BPbp;

    // rgateMod == 3 extra caps
    double C_GMgm = 0, C_GMdp = 0, C_GMsp = 0, C_GMbp = 0;
    double C_DPgm = 0, C_SPgm = 0, C_BPgm = 0;

    // rbodyMod caps
    double C_dbdb = 0.0;
    double C_sbsb = 0.0;

    if (inst.BSIM4v7mode >= 0) {
        // Forward mode
        Gmr = gmr;
        Gmbsr = gmbsr;
        FwdSumr = Gmr + Gmbsr;
        RevSumr = 0.0;

        gbbdp = -(inst.BSIM4v7gbds);
        gbbsp = inst.BSIM4v7gbds + inst.BSIM4v7gbgs + inst.BSIM4v7gbbs;
        gbdpg = inst.BSIM4v7gbgs;
        gbdpdp = inst.BSIM4v7gbds;
        gbdpb = inst.BSIM4v7gbbs;
        gbdpsp = -(gbdpg + gbdpdp + gbdpb);

        gbspdp = 0.0;
        gbspg = 0.0;
        gbspb = 0.0;
        gbspsp = 0.0;

        // igcMod
        if (model->BSIM4v7igcMod) {
            gIstotg = inst.BSIM4v7gIgsg + inst.BSIM4v7gIgcsg;
            gIstotd = inst.BSIM4v7gIgcsd;
            gIstots = inst.BSIM4v7gIgss + inst.BSIM4v7gIgcss;
            gIstotb = inst.BSIM4v7gIgcsb;
            gIdtotg = inst.BSIM4v7gIgdg + inst.BSIM4v7gIgcdg;
            gIdtotd = inst.BSIM4v7gIgdd + inst.BSIM4v7gIgcdd;
            gIdtots = inst.BSIM4v7gIgcds;
            gIdtotb = inst.BSIM4v7gIgcdb;
        } else {
            gIstotg = gIstotd = gIstots = gIstotb = 0.0;
            gIdtotg = gIdtotd = gIdtots = gIdtotb = 0.0;
        }

        // igbMod
        if (model->BSIM4v7igbMod) {
            gIbtotg = inst.BSIM4v7gIgbg;
            gIbtotd = inst.BSIM4v7gIgbd;
            gIbtots = inst.BSIM4v7gIgbs;
            gIbtotb = inst.BSIM4v7gIgbb;
        } else {
            gIbtotg = gIbtotd = gIbtots = gIbtotb = 0.0;
        }

        if (model->BSIM4v7igcMod || model->BSIM4v7igbMod) {
            gIgtotg = gIstotg + gIdtotg + gIbtotg;
            gIgtotd = gIstotd + gIdtotd + gIbtotd;
            gIgtots = gIstots + gIdtots + gIbtots;
            gIgtotb = gIstotb + gIdtotb + gIbtotb;
        } else {
            gIgtotg = gIgtotd = gIgtots = gIgtotb = 0.0;
        }

        // gcrg (charge redistribution gate current) for rgateMod > 1
        double T0 = 0.0;
        if (inst.BSIM4v7rgateMod == 2)
            T0 = state0_[inst.BSIM4v7vges]
               - state0_[inst.BSIM4v7vgs];
        else if (inst.BSIM4v7rgateMod == 3)
            T0 = state0_[inst.BSIM4v7vgms]
               - state0_[inst.BSIM4v7vgs];

        if (inst.BSIM4v7rgateMod > 1) {
            gcrgd = inst.BSIM4v7gcrgd * T0;
            gcrgg = inst.BSIM4v7gcrgg * T0;
            gcrgs = inst.BSIM4v7gcrgs * T0;
            gcrgb = inst.BSIM4v7gcrgb * T0;
            gcrgg -= inst.BSIM4v7gcrg;
            gcrg = inst.BSIM4v7gcrg;
        } else {
            gcrg = gcrgd = gcrgg = gcrgs = gcrgb = 0.0;
        }

        // --- Build C matrix capacitance values (forward mode) ---
        if (inst.BSIM4v7rgateMod == 3) {
            C_GMgm = cgdo + cgso + cgbo;
            C_GMdp = -cgdo;
            C_GMsp = -cgso;
            C_GMbp = -cgbo;
            C_DPgm = -cgdo;  // xcdgmb = xcgmdb
            C_SPgm = -cgso;  // xcsgmb = xcgmsb
            C_BPgm = -cgbo;  // xcbgmb = xcgmbb

            C_GPgp = Cggr;
            C_GPdp = Cgdr;
            C_GPsp = Cgsr;
            C_GPbp = -(C_GPgp + C_GPdp + C_GPsp);

            C_DPgp = Cdgr;
            C_SPgp = Csgr;
            C_BPgp = inst.BSIM4v7cbgb;
        } else {
            C_GPgp = Cggr + cgdo + cgso + cgbo;
            C_GPdp = Cgdr - cgdo;
            C_GPsp = Cgsr - cgso;
            C_GPbp = -(C_GPgp + C_GPdp + C_GPsp);

            C_DPgp = Cdgr - cgdo;
            C_SPgp = Csgr - cgso;
            C_BPgp = inst.BSIM4v7cbgb - cgbo;

            C_DPgm = C_SPgm = C_BPgm = 0.0;
        }

        C_DPdp = Cddr + capbd + cgdo;
        C_DPsp = Cdsr;
        C_SPdp = Csdr;
        C_SPsp = capbs + cgso + Cssr;

        if (!inst.BSIM4v7rbodyMod) {
            C_DPbp = -(C_DPgp + C_DPdp + C_DPsp + C_DPgm);
            C_SPbp = -(C_SPgp + C_SPdp + C_SPsp + C_SPgm);
            C_BPdp = inst.BSIM4v7cbdb - capbd;
            C_BPsp = inst.BSIM4v7cbsb - capbs;
            C_dbdb = 0.0;
        } else {
            C_DPbp = Cdbr;
            C_SPbp = -(C_SPgp + C_SPdp + C_SPsp + C_SPgm) + capbs;
            C_BPdp = inst.BSIM4v7cbdb;
            C_BPsp = inst.BSIM4v7cbsb;
            C_dbdb = -capbd;
            C_sbsb = -capbs;
        }
        C_BPbp = -(C_BPdp + C_BPgp + C_BPsp + C_BPgm);

    } else {
        // Reverse mode
        Gmr = -gmr;
        Gmbsr = -gmbsr;
        FwdSumr = 0.0;
        RevSumr = -(Gmr + Gmbsr);

        gbbsp = -(inst.BSIM4v7gbds);
        gbbdp = inst.BSIM4v7gbds + inst.BSIM4v7gbgs + inst.BSIM4v7gbbs;

        gbdpg = 0.0;
        gbdpsp = 0.0;
        gbdpb = 0.0;
        gbdpdp = 0.0;

        gbspg = inst.BSIM4v7gbgs;
        gbspsp = inst.BSIM4v7gbds;
        gbspb = inst.BSIM4v7gbbs;
        gbspdp = -(gbspg + gbspsp + gbspb);

        if (model->BSIM4v7igcMod) {
            gIstotg = inst.BSIM4v7gIgsg + inst.BSIM4v7gIgcdg;
            gIstotd = inst.BSIM4v7gIgcds;
            gIstots = inst.BSIM4v7gIgss + inst.BSIM4v7gIgcdd;
            gIstotb = inst.BSIM4v7gIgcdb;
            gIdtotg = inst.BSIM4v7gIgdg + inst.BSIM4v7gIgcsg;
            gIdtotd = inst.BSIM4v7gIgdd + inst.BSIM4v7gIgcss;
            gIdtots = inst.BSIM4v7gIgcsd;
            gIdtotb = inst.BSIM4v7gIgcsb;
        } else {
            gIstotg = gIstotd = gIstots = gIstotb = 0.0;
            gIdtotg = gIdtotd = gIdtots = gIdtotb = 0.0;
        }

        if (model->BSIM4v7igbMod) {
            gIbtotg = inst.BSIM4v7gIgbg;
            gIbtotd = inst.BSIM4v7gIgbs;
            gIbtots = inst.BSIM4v7gIgbd;
            gIbtotb = inst.BSIM4v7gIgbb;
        } else {
            gIbtotg = gIbtotd = gIbtots = gIbtotb = 0.0;
        }

        if (model->BSIM4v7igcMod || model->BSIM4v7igbMod) {
            gIgtotg = gIstotg + gIdtotg + gIbtotg;
            gIgtotd = gIstotd + gIdtotd + gIbtotd;
            gIgtots = gIstots + gIdtots + gIbtots;
            gIgtotb = gIstotb + gIdtotb + gIbtotb;
        } else {
            gIgtotg = gIgtotd = gIgtots = gIgtotb = 0.0;
        }

        double T0 = 0.0;
        if (inst.BSIM4v7rgateMod == 2)
            T0 = state0_[inst.BSIM4v7vges]
               - state0_[inst.BSIM4v7vgs];
        else if (inst.BSIM4v7rgateMod == 3)
            T0 = state0_[inst.BSIM4v7vgms]
               - state0_[inst.BSIM4v7vgs];

        if (inst.BSIM4v7rgateMod > 1) {
            gcrgd = inst.BSIM4v7gcrgs * T0;  // swapped d<->s in reverse
            gcrgg = inst.BSIM4v7gcrgg * T0;
            gcrgs = inst.BSIM4v7gcrgd * T0;  // swapped d<->s in reverse
            gcrgb = inst.BSIM4v7gcrgb * T0;
            gcrgg -= inst.BSIM4v7gcrg;
            gcrg = inst.BSIM4v7gcrg;
        } else {
            gcrg = gcrgd = gcrgg = gcrgs = gcrgb = 0.0;
        }

        // --- Build C matrix capacitance values (reverse mode) ---
        if (inst.BSIM4v7rgateMod == 3) {
            C_GMgm = cgdo + cgso + cgbo;
            C_GMdp = -cgdo;
            C_GMsp = -cgso;
            C_GMbp = -cgbo;
            C_DPgm = -cgdo;
            C_SPgm = -cgso;
            C_BPgm = -cgbo;

            C_GPgp = Cggr;         // note: Cggr still from QS, same both modes
            C_GPdp = Cgsr;         // swapped: d <-> s
            C_GPsp = Cgdr;
            C_GPbp = -(C_GPgp + C_GPdp + C_GPsp);

            C_DPgp = Csgr;        // swapped
            C_SPgp = Cdgr;
            C_BPgp = inst.BSIM4v7cbgb;
        } else {
            C_GPgp = Cggr + cgdo + cgso + cgbo;
            C_GPdp = Cgsr - cgdo;  // swapped
            C_GPsp = Cgdr - cgso;
            C_GPbp = -(C_GPgp + C_GPdp + C_GPsp);

            C_DPgp = Csgr - cgdo;  // swapped
            C_SPgp = Cdgr - cgso;
            C_BPgp = inst.BSIM4v7cbgb - cgbo;

            C_DPgm = C_SPgm = C_BPgm = 0.0;
        }

        C_DPdp = capbd + cgdo + Cssr;       // swapped: Cssr replaces Cddr
        C_DPsp = Csdr;                       // swapped
        C_SPdp = Cdsr;                       // swapped
        C_SPsp = Cddr + capbs + cgso;        // swapped

        if (!inst.BSIM4v7rbodyMod) {
            C_DPbp = -(C_DPgp + C_DPdp + C_DPsp + C_DPgm);
            C_SPbp = -(C_SPgp + C_SPdp + C_SPsp + C_SPgm);
            C_BPdp = inst.BSIM4v7cbsb - capbd;  // swapped
            C_BPsp = inst.BSIM4v7cbdb - capbs;   // swapped
            C_dbdb = 0.0;
        } else {
            C_DPbp = -(C_DPgp + C_DPdp + C_DPsp + C_DPgm) + capbd;
            C_SPbp = Cdbr;                       // swapped
            C_BPdp = inst.BSIM4v7cbsb;           // swapped
            C_BPsp = inst.BSIM4v7cbdb;           // swapped
            C_dbdb = -capbd;
            C_sbsb = -capbs;
        }
        C_BPbp = -(C_BPgp + C_BPdp + C_BPsp + C_BPgm);
    }

    // --- rdsMod ---
    double gstot, gstotd, gstotg, gstots, gstotb;
    double gdtot, gdtotd, gdtotg, gdtots, gdtotb;
    if (model->BSIM4v7rdsMod == 1) {
        gstot  = inst.BSIM4v7gstot;
        gstotd = inst.BSIM4v7gstotd;
        gstotg = inst.BSIM4v7gstotg;
        gstots = inst.BSIM4v7gstots - gstot;
        gstotb = inst.BSIM4v7gstotb;
        gdtot  = inst.BSIM4v7gdtot;
        gdtotd = inst.BSIM4v7gdtotd - gdtot;
        gdtotg = inst.BSIM4v7gdtotg;
        gdtots = inst.BSIM4v7gdtots;
        gdtotb = inst.BSIM4v7gdtotb;
    } else {
        gstot = gstotd = gstotg = gstots = gstotb = 0.0;
        gdtot = gdtotd = gdtotg = gdtots = gdtotb = 0.0;
    }

    // --- External resistance conductances ---
    double gdpr, gspr;
    if (!model->BSIM4v7rdsMod) {
        gdpr = inst.BSIM4v7drainConductance;
        gspr = inst.BSIM4v7sourceConductance;
    } else {
        gdpr = gspr = 0.0;
    }

    // --- Junction conductances ---
    double gjbd, gjbs;
    if (!inst.BSIM4v7rbodyMod) {
        gjbd = inst.BSIM4v7gbd;
        gjbs = inst.BSIM4v7gbs;
    } else {
        gjbd = gjbs = 0.0;
    }

    const double geltd = inst.BSIM4v7grgeltd;

    // =====================================================================
    // STAMP G and C matrices
    // =====================================================================

    // --- Gate network stamps (rgateMod variants) ---
    if (inst.BSIM4v7rgateMod == 1) {
        // GE-GP resistive path
        G.add(inst.BSIM4v7GEgePtr, m * geltd);
        G.add(inst.BSIM4v7GPgePtr, m * (-geltd));
        G.add(inst.BSIM4v7GEgpPtr, m * (-geltd));

        // GP row
        C.add(inst.BSIM4v7GPgpPtr, m * C_GPgp);
        G.add(inst.BSIM4v7GPgpPtr, m * (geltd + gIgtotg));
        C.add(inst.BSIM4v7GPdpPtr, m * C_GPdp);
        G.add(inst.BSIM4v7GPdpPtr, m * gIgtotd);
        C.add(inst.BSIM4v7GPspPtr, m * C_GPsp);
        G.add(inst.BSIM4v7GPspPtr, m * gIgtots);
        C.add(inst.BSIM4v7GPbpPtr, m * C_GPbp);
        G.add(inst.BSIM4v7GPbpPtr, m * gIgtotb);
    } else if (inst.BSIM4v7rgateMod == 2) {
        // GE row
        G.add(inst.BSIM4v7GEgePtr, m * gcrg);
        G.add(inst.BSIM4v7GEgpPtr, m * gcrgg);
        G.add(inst.BSIM4v7GEdpPtr, m * gcrgd);
        G.add(inst.BSIM4v7GEspPtr, m * gcrgs);
        G.add(inst.BSIM4v7GEbpPtr, m * gcrgb);

        // GP row
        G.add(inst.BSIM4v7GPgePtr, m * (-gcrg));
        C.add(inst.BSIM4v7GPgpPtr, m * C_GPgp);
        G.add(inst.BSIM4v7GPgpPtr, m * (-(gcrgg - gIgtotg)));
        C.add(inst.BSIM4v7GPdpPtr, m * C_GPdp);
        G.add(inst.BSIM4v7GPdpPtr, m * (-(gcrgd - gIgtotd)));
        C.add(inst.BSIM4v7GPspPtr, m * C_GPsp);
        G.add(inst.BSIM4v7GPspPtr, m * (-(gcrgs - gIgtots)));
        C.add(inst.BSIM4v7GPbpPtr, m * C_GPbp);
        G.add(inst.BSIM4v7GPbpPtr, m * (-(gcrgb - gIgtotb)));
    } else if (inst.BSIM4v7rgateMod == 3) {
        // GE-GM resistive path
        G.add(inst.BSIM4v7GEgePtr, m * geltd);
        G.add(inst.BSIM4v7GEgmPtr, m * (-geltd));
        G.add(inst.BSIM4v7GMgePtr, m * (-geltd));

        // GM row
        G.add(inst.BSIM4v7GMgmPtr, m * (geltd + gcrg));
        C.add(inst.BSIM4v7GMgmPtr, m * C_GMgm);
        G.add(inst.BSIM4v7GMdpPtr, m * gcrgd);
        C.add(inst.BSIM4v7GMdpPtr, m * C_GMdp);
        G.add(inst.BSIM4v7GMgpPtr, m * gcrgg);
        G.add(inst.BSIM4v7GMspPtr, m * gcrgs);
        C.add(inst.BSIM4v7GMspPtr, m * C_GMsp);
        G.add(inst.BSIM4v7GMbpPtr, m * gcrgb);
        C.add(inst.BSIM4v7GMbpPtr, m * C_GMbp);

        // Cross-stamps from DP/SP/BP to GM and GP to GM
        C.add(inst.BSIM4v7DPgmPtr, m * C_DPgm);
        G.add(inst.BSIM4v7GPgmPtr, m * (-gcrg));
        C.add(inst.BSIM4v7SPgmPtr, m * C_SPgm);
        C.add(inst.BSIM4v7BPgmPtr, m * C_BPgm);

        // GP row (rgateMod 3 path)
        G.add(inst.BSIM4v7GPgpPtr, m * (-(gcrgg - gIgtotg)));
        C.add(inst.BSIM4v7GPgpPtr, m * C_GPgp);
        G.add(inst.BSIM4v7GPdpPtr, m * (-(gcrgd - gIgtotd)));
        C.add(inst.BSIM4v7GPdpPtr, m * C_GPdp);
        G.add(inst.BSIM4v7GPspPtr, m * (-(gcrgs - gIgtots)));
        C.add(inst.BSIM4v7GPspPtr, m * C_GPsp);
        G.add(inst.BSIM4v7GPbpPtr, m * (-(gcrgb - gIgtotb)));
        C.add(inst.BSIM4v7GPbpPtr, m * C_GPbp);
    } else {
        // rgateMod == 0: no gate resistance
        C.add(inst.BSIM4v7GPgpPtr, m * C_GPgp);
        G.add(inst.BSIM4v7GPgpPtr, m * gIgtotg);
        C.add(inst.BSIM4v7GPdpPtr, m * C_GPdp);
        G.add(inst.BSIM4v7GPdpPtr, m * gIgtotd);
        C.add(inst.BSIM4v7GPspPtr, m * C_GPsp);
        G.add(inst.BSIM4v7GPspPtr, m * gIgtots);
        C.add(inst.BSIM4v7GPbpPtr, m * C_GPbp);
        G.add(inst.BSIM4v7GPbpPtr, m * gIgtotb);
    }

    // --- rdsMod stamps on D/S external nodes ---
    if (model->BSIM4v7rdsMod) {
        G.add(inst.BSIM4v7DgpPtr, m * gdtotg);
        G.add(inst.BSIM4v7DspPtr, m * gdtots);
        G.add(inst.BSIM4v7DbpPtr, m * gdtotb);
        G.add(inst.BSIM4v7SdpPtr, m * gstotd);
        G.add(inst.BSIM4v7SgpPtr, m * gstotg);
        G.add(inst.BSIM4v7SbpPtr, m * gstotb);
    }

    // --- DP (drain prime) row ---
    // In ngspice: *(ptr+1) += m * (xcddbr + gdsi + RevSumi)
    // QS: gdsi = 0, RevSumi = 0 in forward; gdsi = 0, RevSumi = 0 in reverse
    // So C stamp is just C_DPdp, and G stamp includes RevSumr (which is 0 fwd)
    C.add(inst.BSIM4v7DPdpPtr, m * C_DPdp);
    G.add(inst.BSIM4v7DPdpPtr, m * (gdpr + gdsr + inst.BSIM4v7gbd
                - gdtotd + RevSumr + gbdpdp - gIdtotd));
    G.add(inst.BSIM4v7DPdPtr, m * (-(gdpr + gdtot)));
    C.add(inst.BSIM4v7DPgpPtr, m * C_DPgp);
    G.add(inst.BSIM4v7DPgpPtr, m * (Gmr - gdtotg + gbdpg - gIdtotg));
    C.add(inst.BSIM4v7DPspPtr, m * C_DPsp);
    G.add(inst.BSIM4v7DPspPtr, m * (-(gdsr + FwdSumr + gdtots - gbdpsp + gIdtots)));
    C.add(inst.BSIM4v7DPbpPtr, m * C_DPbp);
    G.add(inst.BSIM4v7DPbpPtr, m * (-(gjbd + gdtotb - Gmbsr - gbdpb + gIdtotb)));

    // --- D (drain external) row ---
    G.add(inst.BSIM4v7DdpPtr, m * (-(gdpr - gdtotd)));
    G.add(inst.BSIM4v7DdPtr, m * (gdpr + gdtot));

    // --- SP (source prime) row ---
    C.add(inst.BSIM4v7SPdpPtr, m * C_SPdp);
    G.add(inst.BSIM4v7SPdpPtr, m * (-(gdsr + gstotd + RevSumr - gbspdp + gIstotd)));
    C.add(inst.BSIM4v7SPgpPtr, m * C_SPgp);
    G.add(inst.BSIM4v7SPgpPtr, m * (-(Gmr + gstotg - gbspg + gIstotg)));
    C.add(inst.BSIM4v7SPspPtr, m * C_SPsp);
    G.add(inst.BSIM4v7SPspPtr, m * (gspr + gdsr + inst.BSIM4v7gbs
                - gstots + FwdSumr + gbspsp - gIstots));
    G.add(inst.BSIM4v7SPsPtr, m * (-(gspr + gstot)));
    C.add(inst.BSIM4v7SPbpPtr, m * C_SPbp);
    G.add(inst.BSIM4v7SPbpPtr, m * (-(gjbs + gstotb + Gmbsr - gbspb + gIstotb)));

    // --- S (source external) row ---
    G.add(inst.BSIM4v7SspPtr, m * (-(gspr - gstots)));
    G.add(inst.BSIM4v7SsPtr, m * (gspr + gstot));

    // --- BP (bulk prime) row ---
    C.add(inst.BSIM4v7BPdpPtr, m * C_BPdp);
    G.add(inst.BSIM4v7BPdpPtr, m * (-(gjbd - gbbdp + gIbtotd)));
    C.add(inst.BSIM4v7BPgpPtr, m * C_BPgp);
    G.add(inst.BSIM4v7BPgpPtr, m * (-(inst.BSIM4v7gbgs + gIbtotg)));
    C.add(inst.BSIM4v7BPspPtr, m * C_BPsp);
    G.add(inst.BSIM4v7BPspPtr, m * (-(gjbs - gbbsp + gIbtots)));
    C.add(inst.BSIM4v7BPbpPtr, m * C_BPbp);
    G.add(inst.BSIM4v7BPbpPtr, m * (gjbd + gjbs - inst.BSIM4v7gbbs - gIbtotb));

    // --- GIDL stamps (conductance only, into G matrix) ---
    const double ggidld = inst.BSIM4v7ggidld;
    const double ggidlg = inst.BSIM4v7ggidlg;
    const double ggidlb = inst.BSIM4v7ggidlb;
    const double ggislg = inst.BSIM4v7ggislg;
    const double ggisls = inst.BSIM4v7ggisls;
    const double ggislb = inst.BSIM4v7ggislb;

    // stamp gidl
    G.add(inst.BSIM4v7DPdpPtr, m * ggidld);
    G.add(inst.BSIM4v7DPgpPtr, m * ggidlg);
    G.add(inst.BSIM4v7DPspPtr, m * (-((ggidlg + ggidld) + ggidlb)));
    G.add(inst.BSIM4v7DPbpPtr, m * ggidlb);
    G.add(inst.BSIM4v7BPdpPtr, m * (-ggidld));
    G.add(inst.BSIM4v7BPgpPtr, m * (-ggidlg));
    G.add(inst.BSIM4v7BPspPtr, m * ((ggidlg + ggidld) + ggidlb));
    G.add(inst.BSIM4v7BPbpPtr, m * (-ggidlb));

    // stamp gisl
    G.add(inst.BSIM4v7SPdpPtr, m * (-((ggisls + ggislg) + ggislb)));
    G.add(inst.BSIM4v7SPgpPtr, m * ggislg);
    G.add(inst.BSIM4v7SPspPtr, m * ggisls);
    G.add(inst.BSIM4v7SPbpPtr, m * ggislb);
    G.add(inst.BSIM4v7BPdpPtr, m * ((ggislg + ggisls) + ggislb));
    G.add(inst.BSIM4v7BPgpPtr, m * (-ggislg));
    G.add(inst.BSIM4v7BPspPtr, m * (-ggisls));
    G.add(inst.BSIM4v7BPbpPtr, m * (-ggislb));

    // --- rbodyMod stamps ---
    if (inst.BSIM4v7rbodyMod) {
        C.add(inst.BSIM4v7DPdbPtr, m * C_dbdb);
        G.add(inst.BSIM4v7DPdbPtr, m * (-inst.BSIM4v7gbd));
        C.add(inst.BSIM4v7SPsbPtr, m * C_sbsb);
        G.add(inst.BSIM4v7SPsbPtr, m * (-inst.BSIM4v7gbs));

        C.add(inst.BSIM4v7DBdpPtr, m * C_dbdb);
        G.add(inst.BSIM4v7DBdpPtr, m * (-inst.BSIM4v7gbd));
        C.add(inst.BSIM4v7DBdbPtr, m * (-C_dbdb));
        G.add(inst.BSIM4v7DBdbPtr, m * (inst.BSIM4v7gbd + inst.BSIM4v7grbpd
                                         + inst.BSIM4v7grbdb));
        G.add(inst.BSIM4v7DBbpPtr, m * (-inst.BSIM4v7grbpd));
        G.add(inst.BSIM4v7DBbPtr,  m * (-inst.BSIM4v7grbdb));

        G.add(inst.BSIM4v7BPdbPtr, m * (-inst.BSIM4v7grbpd));
        G.add(inst.BSIM4v7BPbPtr,  m * (-inst.BSIM4v7grbpb));
        G.add(inst.BSIM4v7BPsbPtr, m * (-inst.BSIM4v7grbps));
        G.add(inst.BSIM4v7BPbpPtr, m * (inst.BSIM4v7grbpd + inst.BSIM4v7grbps
                                         + inst.BSIM4v7grbpb));

        C.add(inst.BSIM4v7SBspPtr, m * C_sbsb);
        G.add(inst.BSIM4v7SBspPtr, m * (-inst.BSIM4v7gbs));
        G.add(inst.BSIM4v7SBbpPtr, m * (-inst.BSIM4v7grbps));
        G.add(inst.BSIM4v7SBbPtr,  m * (-inst.BSIM4v7grbsb));
        C.add(inst.BSIM4v7SBsbPtr, m * (-C_sbsb));
        G.add(inst.BSIM4v7SBsbPtr, m * (inst.BSIM4v7gbs
                                         + inst.BSIM4v7grbps + inst.BSIM4v7grbsb));

        G.add(inst.BSIM4v7BdbPtr, m * (-inst.BSIM4v7grbdb));
        G.add(inst.BSIM4v7BbpPtr, m * (-inst.BSIM4v7grbpb));
        G.add(inst.BSIM4v7BsbPtr, m * (-inst.BSIM4v7grbsb));
        G.add(inst.BSIM4v7BbPtr,  m * (inst.BSIM4v7grbsb + inst.BSIM4v7grbdb
                                        + inst.BSIM4v7grbpb));
    }

    // --- trnqsMod: keep Q node non-singular ---
    if (inst.BSIM4v7trnqsMod) {
        G.add(inst.BSIM4v7QqPtr, m * 1.0);
    }

    // --- Build NQS correction entries for ac_stamp_freq() ---
    nqs_entries_.clear();
    if (nqs_active) {
        double c_nqs_DPdp, c_nqs_DPgp, c_nqs_DPsp, c_nqs_DPbp;
        double c_nqs_SPdp, c_nqs_SPgp, c_nqs_SPsp, c_nqs_SPbp;

        if (inst.BSIM4v7mode >= 0) {
            c_nqs_DPdp = Cddr;  c_nqs_DPgp = Cdgr;
            c_nqs_DPsp = Cdsr;  c_nqs_DPbp = Cdbr;
            c_nqs_SPdp = Csdr;  c_nqs_SPgp = Csgr;
            c_nqs_SPsp = Cssr;  c_nqs_SPbp = Csbr;
        } else {
            c_nqs_DPdp = Cssr;  c_nqs_DPgp = Csgr;
            c_nqs_DPsp = Csdr;  c_nqs_DPbp = Csbr;
            c_nqs_SPdp = Cdsr;  c_nqs_SPgp = Cdgr;
            c_nqs_SPsp = Cddr;  c_nqs_SPbp = Cdbr;
        }

        double c_nqs_GPdp = -(c_nqs_DPdp + c_nqs_SPdp);
        double c_nqs_GPgp = -(c_nqs_DPgp + c_nqs_SPgp);
        double c_nqs_GPsp = -(c_nqs_DPsp + c_nqs_SPsp);
        double c_nqs_GPbp = -(c_nqs_GPdp + c_nqs_GPgp + c_nqs_GPsp);

        nqs_entries_.reserve(12);
        auto add_nqs = [&](MatrixOffset off, double g, double c) {
            if (off >= 0 && (g != 0.0 || c != 0.0))
                nqs_entries_.push_back({off, m * g, m * c});
        };

        add_nqs(inst.BSIM4v7DPdpPtr, gdsr + RevSumr, c_nqs_DPdp);
        add_nqs(inst.BSIM4v7DPgpPtr, Gmr, c_nqs_DPgp);
        add_nqs(inst.BSIM4v7DPspPtr, -(gdsr + FwdSumr), c_nqs_DPsp);
        add_nqs(inst.BSIM4v7DPbpPtr, Gmbsr, c_nqs_DPbp);

        add_nqs(inst.BSIM4v7SPdpPtr, -(gdsr + RevSumr), c_nqs_SPdp);
        add_nqs(inst.BSIM4v7SPgpPtr, -Gmr, c_nqs_SPgp);
        add_nqs(inst.BSIM4v7SPspPtr, gdsr + FwdSumr, c_nqs_SPsp);
        add_nqs(inst.BSIM4v7SPbpPtr, -Gmbsr, c_nqs_SPbp);

        add_nqs(inst.BSIM4v7GPdpPtr, 0.0, c_nqs_GPdp);
        add_nqs(inst.BSIM4v7GPgpPtr, 0.0, c_nqs_GPgp);
        add_nqs(inst.BSIM4v7GPspPtr, 0.0, c_nqs_GPsp);
        add_nqs(inst.BSIM4v7GPbpPtr, 0.0, c_nqs_GPbp);
    }
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — per-frequency NQS correction for acnqsMod
//
// Adds delta to the interleaved complex matrix (ax) converting QS stamps
// to NQS:  Y_NQS = Y_QS + delta, where for each intrinsic entry:
//   delta_real = g*(T2-1) + omega*c*T3
//   delta_imag = -g*T3   + omega*c*(T2-1)
// with T0 = omega*taunet, T2 = 1/(1+T0^2), T3 = T0*T2.
// ---------------------------------------------------------------------------
bool BSIM4v7Device::ac_stamp_freq(double omega, std::vector<double>& ax,
                                   int32_t /*nnz*/,
                                   std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (nqs_entries_.empty()) return false;
    const double T0 = omega * inst_.BSIM4v7taunet;
    const double T2 = 1.0 / (1.0 + T0 * T0);
    const double T3 = T0 * T2;
    for (const auto& e : nqs_entries_) {
        ax[2 * e.off]     += e.g_intr * (T2 - 1.0) + omega * e.c_intr * T3;
        ax[2 * e.off + 1] += -e.g_intr * T3 + omega * e.c_intr * (T2 - 1.0);
    }
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — device-specific local truncation error for time stepping
//
// Mirrors ngspice's CKTterr() called from BSIM4v7trunc().  For each charge
// state variable we:
//   1. Compute a tolerance from the derivative (ccap = qcap+1) and the charge.
//   2. Build divided differences from the state ring buffer.
//   3. Estimate a suggested timestep using the LTE bound.
//   4. Return the minimum across all charge variables.
// ---------------------------------------------------------------------------
double BSIM4v7Device::compute_trunc(const IntegratorCtx& ctx,
                                     const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 11, states, ctx, opts, dt_min);  // qb
    ckt_terr(state_base_ + 13, states, ctx, opts, dt_min);  // qg
    ckt_terr(state_base_ + 15, states, ctx, opts, dt_min);  // qd
    if (inst_.BSIM4v7rgateMod == 3)
        ckt_terr(state_base_ + 17, states, ctx, opts, dt_min);  // qgmid
    if (inst_.BSIM4v7rbodyMod) {
        ckt_terr(state_base_ + 19, states, ctx, opts, dt_min);  // qbs
        ckt_terr(state_base_ + 21, states, ctx, opts, dt_min);  // qbd
    }
    if (inst_.BSIM4v7trnqsMod)
        ckt_terr(state_base_ + 25, states, ctx, opts, dt_min);  // qcdump
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — post-simulation parameter query (ask/mask)
// ---------------------------------------------------------------------------
std::optional<double>
BSIM4v7Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.BSIM4v7m;

    // --- Operating-point parameters (scaled by multiplier m) ---
    if (key == "gm")                        return inst_.BSIM4v7gm * m;
    if (key == "gds")                       return inst_.BSIM4v7gds * m;
    if (key == "gmbs")                      return inst_.BSIM4v7gmbs * m;
    if (key == "vth" || key == "von")       return inst_.BSIM4v7von;
    if (key == "vdsat")                     return inst_.BSIM4v7vdsat;
    if (key == "id" || key == "cd")         return inst_.BSIM4v7cd * m;
    if (key == "ibs" || key == "cbs")       return inst_.BSIM4v7cbs * m;
    if (key == "ibd" || key == "cbd")       return inst_.BSIM4v7cbd * m;
    if (key == "gbd")                       return inst_.BSIM4v7gbd * m;
    if (key == "gbs")                       return inst_.BSIM4v7gbs * m;

    // --- Capacitances ---
    if (key == "cgg")                       return inst_.BSIM4v7cggb * m;
    if (key == "cgd")                       return inst_.BSIM4v7cgdb * m;
    if (key == "cgs")                       return inst_.BSIM4v7cgsb * m;
    if (key == "cdg")                       return inst_.BSIM4v7cdgb * m;
    if (key == "cdd")                       return inst_.BSIM4v7cddb * m;
    if (key == "cds")                       return inst_.BSIM4v7cdsb * m;

    // --- Charges ---
    if (key == "qg")                        return inst_.BSIM4v7qgate * m;
    if (key == "qd")                        return inst_.BSIM4v7qdrn * m;
    if (key == "qb")                        return inst_.BSIM4v7qbulk * m;
    if (key == "qs")                        return inst_.BSIM4v7qsrc * m;

    // --- Junction capacitances ---
    if (key == "capbd")                     return inst_.BSIM4v7capbd * m;
    if (key == "capbs")                     return inst_.BSIM4v7capbs * m;

    // --- Terminal voltages from state vector (offsets 0-3) ---
    if (state0_ && state_base_ >= 0) {
        if (key == "vbd")                   return state0_[state_base_ + 0];
        if (key == "vbs")                   return state0_[state_base_ + 1];
        if (key == "vgs")                   return state0_[state_base_ + 2];
        if (key == "vds")                   return state0_[state_base_ + 3];
    }

    // --- Geometry (no multiplier) ---
    if (key == "w")                         return inst_.BSIM4v7w;
    if (key == "l")                         return inst_.BSIM4v7l;
    if (key == "nf")                        return inst_.BSIM4v7nf;
    if (key == "m")                         return inst_.BSIM4v7m;

    return std::nullopt;  // unrecognized parameter
}

// ---------------------------------------------------------------------------
// noise_sources / correlated_noise_sources — ngspice 47 b4v7noi.c
// (BSIM4v7noise, N_CALC / N_DENS), translated line for line.
//
// bsim4v7_noise_eval evaluates every density the way BSIM4v7noise does,
// without guards that 47 does not have: THERMNOISE at CKTtemp, SHOTNOISE
// 2q|I|, the flicker source as the N_GAIN-scaled factor, and for tnoiMod 2
// the uncorrelated .id part plus the NevalSrc2 .corl pair (phase pi/2).
// ---------------------------------------------------------------------------
namespace {

constexpr double N_MINLOG = 1e-38;  // noisedef.h

// WDL: 1/f noise model has been smoothed out and enhanced with
// bulk charge effect as well as physical N* equ. and necessary
// conversion into the SI unit system.
double Eval1ovFNoise(double Vds, const BSIM4v7Model *model,
                     const BSIM4v7Instance *here, double freq, double temp)
{
    const bsim4SizeDependParam *pParam;
    double cd, esat, DelClm, EffFreq, N0, Nl, Leff, Leffsq;
    double T0=0.0, T1, T2, T3, T4, T5, T6, T7, T8, T9, Ssi;

    pParam = here->pParam;
    cd = fabs(here->BSIM4v7cd);
    Leff = pParam->BSIM4v7leff - 2.0 * model->BSIM4v7lintnoi;
    Leffsq = Leff * Leff;
    esat = 2.0 * here->BSIM4v7vsattemp / here->BSIM4v7ueff;
    if(model->BSIM4v7em<=0.0) DelClm = 0.0; /* flicker noise modified -JX  */
    else {
            T0 = ((((Vds - here->BSIM4v7Vdseff) / pParam->BSIM4v7litl)
                       + model->BSIM4v7em) / esat);
            DelClm = pParam->BSIM4v7litl * log (std::max(T0, N_MINLOG));
            if (DelClm < 0.0)        DelClm = 0.0;  /* bugfix */
    }
    EffFreq = pow(freq, model->BSIM4v7ef);
    T1 = CHARGE_Q * CHARGE_Q * BOLTZMANN * cd * temp * here->BSIM4v7ueff;
    T2 = 1.0e10 * EffFreq * here->BSIM4v7Abulk * model->BSIM4v7coxe * Leffsq;
    N0 = model->BSIM4v7coxe * here->BSIM4v7Vgsteff / CHARGE_Q;
    Nl = model->BSIM4v7coxe * here->BSIM4v7Vgsteff
       * (1.0 - here->BSIM4v7AbovVgst2Vtm * here->BSIM4v7Vdseff) / CHARGE_Q;

    T3 = model->BSIM4v7oxideTrapDensityA
       * log(std::max(((N0 + here->BSIM4v7nstar) / (Nl + here->BSIM4v7nstar)), N_MINLOG));
    T4 = model->BSIM4v7oxideTrapDensityB * (N0 - Nl);
    T5 = model->BSIM4v7oxideTrapDensityC * 0.5 * (N0 * N0 - Nl * Nl);

    T6 = BOLTZMANN * temp * cd * cd;
    T7 = 1.0e10 * EffFreq * Leffsq * pParam->BSIM4v7weff * here->BSIM4v7nf;
    T8 = model->BSIM4v7oxideTrapDensityA + model->BSIM4v7oxideTrapDensityB * Nl
       + model->BSIM4v7oxideTrapDensityC * Nl * Nl;
    T9 = (Nl + here->BSIM4v7nstar) * (Nl + here->BSIM4v7nstar);
    Ssi = T1 / T2 * (T3 + T4 + T5) + T6 / T7 * DelClm * T8 / T9;
    return Ssi;
}

// One instance of BSIM4v7noise N_DENS. `params` receive the NevalSrc
// arguments (conductance, current or flicker factor); the caller turns them
// into densities.
void bsim4v7_noise_eval(const BSIM4v7Model *model, const BSIM4v7Instance *here,
                        const double *state0, double freq, double CKTtemp,
                        std::vector<Device::NoiseSource> *sources,
                        std::vector<Device::CorrelatedNoiseSource> *corr)
{
    const bsim4SizeDependParam *pParam = here->pParam;
    double T0, T1, T2, T3, T4, T5, T6, T7, T8, T10, T11;
    double Vds, Ssi, Swi;
    double tmp=0.0, gdpr, gspr, npart_theta=0.0, npart_beta=0.0, igsquare, bodymode;
    /* tnoiMod=2 (v4.7) */
    double eta, Leff, Lvsat, gamma, delta, epsilon, GammaGd0=0.0;
    double npart_c, sigrat=0.0, C0, omega, ctnoi=0.0;
    const double m = here->BSIM4v7m;
    const double fourkT = 4.0 * BOLTZMANN * CKTtemp;
    const double twoq = 2.0 * CHARGE_Q;

    const int32_t dNodePrime = ucb_to_neo(here->BSIM4v7dNodePrime);
    const int32_t sNodePrime = ucb_to_neo(here->BSIM4v7sNodePrime);
    const int32_t dNode      = ucb_to_neo(here->BSIM4v7dNode);
    const int32_t sNode      = ucb_to_neo(here->BSIM4v7sNode);
    const int32_t gNodePrime = ucb_to_neo(here->BSIM4v7gNodePrime);
    const int32_t gNodeExt   = ucb_to_neo(here->BSIM4v7gNodeExt);
    const int32_t gNodeMid   = ucb_to_neo(here->BSIM4v7gNodeMid);
    const int32_t bNodePrime = ucb_to_neo(here->BSIM4v7bNodePrime);
    const int32_t bNode      = ucb_to_neo(here->BSIM4v7bNode);
    const int32_t sbNode     = ucb_to_neo(here->BSIM4v7sbNode);
    const int32_t dbNode     = ucb_to_neo(here->BSIM4v7dbNode);

    auto therm = [&](int32_t n1, int32_t n2, double param) {
        if (sources) sources->push_back({n1, n2, fourkT * param});
    };
    auto shot = [&](int32_t n1, int32_t n2, double param) {
        if (sources) sources->push_back({n1, n2, twoq * fabs(param)});
    };

    if (model->BSIM4v7tnoiMod == 0)
    {   if (model->BSIM4v7rdsMod == 0)
        {   gspr = here->BSIM4v7sourceConductance;
            gdpr = here->BSIM4v7drainConductance;
            if (here->BSIM4v7grdsw > 0.0)
                tmp = 1.0 / here->BSIM4v7grdsw; /* tmp used below */
            else
                tmp = 0.0;
        }
        else
        {   gspr = here->BSIM4v7gstot;
            gdpr = here->BSIM4v7gdtot;
            tmp = 0.0;
        }
    }
    else if(model->BSIM4v7tnoiMod == 1)
    {   T5 = here->BSIM4v7Vgsteff / here->BSIM4v7EsatL;
        T5 *= T5;
        npart_beta = model->BSIM4v7rnoia * (1.0 + T5
                   * model->BSIM4v7tnoia * pParam->BSIM4v7leff);
        npart_theta = model->BSIM4v7rnoib * (1.0 + T5
                    * model->BSIM4v7tnoib * pParam->BSIM4v7leff);
        if(npart_theta > 0.9)
           npart_theta = 0.9;
        if(npart_theta > 0.9 * npart_beta)
           npart_theta = 0.9 * npart_beta; //4.6.2

        if (model->BSIM4v7rdsMod == 0)
        {   gspr = here->BSIM4v7sourceConductance;
            gdpr = here->BSIM4v7drainConductance;
        }
        else
        {   gspr = here->BSIM4v7gstot;
            gdpr = here->BSIM4v7gdtot;
        }

        if (state0[here->BSIM4v7vds] >= 0.0)
            gspr = gspr * (1.0 + npart_theta * npart_theta * gspr
                 / here->BSIM4v7IdovVds);
        else
            gdpr = gdpr * (1.0 + npart_theta * npart_theta * gdpr
                 / here->BSIM4v7IdovVds);
    }
    else
    {   /* tnoiMod=2 (v4.7) */
        if (model->BSIM4v7rdsMod == 0)
        {   gspr = here->BSIM4v7sourceConductance;
            gdpr = here->BSIM4v7drainConductance;
        }
        else
        {   gspr = here->BSIM4v7gstot;
            gdpr = here->BSIM4v7gdtot;
        }
    }

    therm(dNodePrime, dNode, gdpr * m);
    therm(sNodePrime, sNode, gspr * m);

    if (here->BSIM4v7rgateMod == 1)
    {   therm(gNodePrime, gNodeExt, here->BSIM4v7grgeltd * m);
    }
    else if (here->BSIM4v7rgateMod == 2)
    {
      T0 = 1.0 + here->BSIM4v7grgeltd/here->BSIM4v7gcrg;
      T1 = T0 * T0;
        therm(gNodePrime, gNodeExt, here->BSIM4v7grgeltd * m / T1);
    }
    else if (here->BSIM4v7rgateMod == 3)
    {   therm(gNodeMid, gNodeExt, here->BSIM4v7grgeltd * m);
    }

    bodymode = 5;
    if (here->BSIM4v7rbodyMod == 2)
    {   if( ( !model->BSIM4v7rbps0Given) ||
          ( !model->BSIM4v7rbpd0Given) )
            bodymode = 1;
        else
        if( (!model->BSIM4v7rbsbx0Given && !model->BSIM4v7rbsby0Given) ||
            (!model->BSIM4v7rbdbx0Given && !model->BSIM4v7rbdby0Given) )
            bodymode = 3;
    }

    if (here->BSIM4v7rbodyMod)
    {
      if(bodymode == 5)
        {
          therm(bNodePrime, sbNode, here->BSIM4v7grbps * m);
          therm(bNodePrime, dbNode, here->BSIM4v7grbpd * m);
          therm(bNodePrime, bNode, here->BSIM4v7grbpb * m);
          therm(bNode, sbNode, here->BSIM4v7grbsb * m);
          therm(bNode, dbNode, here->BSIM4v7grbdb * m);
        }
      if(bodymode == 3)
        {
          therm(bNodePrime, sbNode, here->BSIM4v7grbps * m);
          therm(bNodePrime, dbNode, here->BSIM4v7grbpd * m);
          therm(bNodePrime, bNode, here->BSIM4v7grbpb * m);
        }
      if(bodymode == 1)
        {
          therm(bNodePrime, bNode, here->BSIM4v7grbpb * m);
        }
    }

    if(model->BSIM4v7tnoiMod == 2)
    {
        eta = 1.0 - here->BSIM4v7Vdseff * here->BSIM4v7AbovVgst2Vtm;
        T0 = 1.0 - eta;
        T1 = 1.0 + eta;
        T2 = T1 + 2.0 * here->BSIM4v7Abulk * model->BSIM4v7vtm / here->BSIM4v7Vgsteff;
        Leff = pParam->BSIM4v7leff;
        Lvsat = Leff * (1.0 + here->BSIM4v7Vdseff / here->BSIM4v7EsatL);
        T6 = Leff / Lvsat;

        T5 = here->BSIM4v7Vgsteff / here->BSIM4v7EsatL;
        T5 = T5 * T5;
        gamma = T6 * (0.5 * T1 + T0 * T0 / (6.0 * T2));
        T3 = T2 * T2;
        T4 = T0 * T0;
        T5 = T3 * T3;
        delta = (T1 / T3 - (5.0 * T1 + T2) * T4 / (15.0 * T5) + T4 * T4 / (9.0 * T5 * T2)) / (6.0 * T6 * T6 * T6);
        T7 = T0 / T2;
        epsilon = (T7 - T7 * T7 * T7 / 3.0) / (6.0 * T6);

        T8 = here->BSIM4v7Vgsteff / here->BSIM4v7EsatL;
        T8 *= T8;
        npart_c = model->BSIM4v7rnoic * (1.0 + T8
                * model->BSIM4v7tnoic * Leff);
        ctnoi = epsilon / sqrt(gamma * delta)
            * (2.5316 * npart_c);

        npart_beta = model->BSIM4v7rnoia * (1.0 + T8
            * model->BSIM4v7tnoia * Leff);
        npart_theta = model->BSIM4v7rnoib * (1.0 + T8
            * model->BSIM4v7tnoib * Leff);
        gamma = gamma * (3.0 * npart_beta * npart_beta);
        delta = delta * (3.75 * npart_theta * npart_theta);

        GammaGd0 = gamma * here->BSIM4v7noiGd0;
        C0 = here->BSIM4v7Coxeff * pParam->BSIM4v7weffCV * here->BSIM4v7nf * pParam->BSIM4v7leffCV;
        T0 = C0 / here->BSIM4v7noiGd0;
        sigrat = T0 * sqrt(delta / gamma);
    }
    switch(model->BSIM4v7tnoiMod)
    {  case 0:
            T0 = here->BSIM4v7ueff * fabs(here->BSIM4v7qinv);
            T1 = T0 * tmp + pParam->BSIM4v7leff
               * pParam->BSIM4v7leff;
            therm(dNodePrime, sNodePrime,
                  (T0 / T1) * model->BSIM4v7ntnoi * m);
            break;
       case 1:
            T0 = here->BSIM4v7gm + here->BSIM4v7gmbs + here->BSIM4v7gds;
            T0 *= T0;
            igsquare = npart_theta * npart_theta * T0 / here->BSIM4v7IdovVds;
            T1 = npart_beta * (here->BSIM4v7gm
               + here->BSIM4v7gmbs) + here->BSIM4v7gds;
            T2 = T1 * T1 / here->BSIM4v7IdovVds;
            therm(dNodePrime, sNodePrime, (T2 - igsquare) * m);
            break;
        case 2:
            T2 = GammaGd0;
            T3 = ctnoi * ctnoi;
            T4 = 1.0 - T3;
            therm(dNodePrime, sNodePrime, T2 * T4 * m);

           /* Evaluate output noise due to two correlated noise sources */
           omega = 2.0 * M_PI * freq;
           T5 = omega * sigrat;
           T6 = T5 * T5;
           T7 = T6 / (1.0 + T6);

           // NevalSrc2 THERMNOISE: 4kT |sqrt(p1) H1 + sqrt(p2) e^(j phi) H2|^2,
           // which the solver forms from sqrt(4kT p1) and sqrt(4kT p2).
           if (corr) {
               if (here->BSIM4v7mode >= 0)  {
                   corr->push_back({dNodePrime, sNodePrime, gNodePrime, sNodePrime,
                                    fourkT * (T2 * T3 * m), fourkT * (T2 * T7 * m),
                                    0.5 * M_PI});
               }
               else
               {
                   corr->push_back({sNodePrime, dNodePrime, gNodePrime, dNodePrime,
                                    fourkT * (T2 * T3 * m), fourkT * (T2 * T7 * m),
                                    0.5 * M_PI});
               }
           }
           break;
    }

    double flicker = 1.0;  // NevalSrc N_GAIN, then scaled
    switch(model->BSIM4v7fnoiMod)
    {  case 0:
            flicker *= m * model->BSIM4v7kf
                  * exp(model->BSIM4v7af
                  * log(std::max(fabs(here->BSIM4v7cd),
                  N_MINLOG)))
                  / (pow(freq, model->BSIM4v7ef)
                  * pParam->BSIM4v7leff
                  * pParam->BSIM4v7leff
                  * model->BSIM4v7coxe);
            break;
       case 1:
            Vds = state0[here->BSIM4v7vds];
            if (Vds < 0.0)
                Vds = -Vds;

            Ssi = Eval1ovFNoise(Vds, model, here,
                freq, CKTtemp);
            T10 = model->BSIM4v7oxideTrapDensityA
                * BOLTZMANN * CKTtemp;
            T11 = pParam->BSIM4v7weff * here->BSIM4v7nf * pParam->BSIM4v7leff
                * pow(freq, model->BSIM4v7ef) * 1.0e10
                * here->BSIM4v7nstar * here->BSIM4v7nstar;
            Swi = T10 / T11 * here->BSIM4v7cd
                * here->BSIM4v7cd;
            T1 = Swi + Ssi;
            if (T1 > 0.0)
                flicker *= m * (Ssi * Swi) / T1;
            else
                flicker *= 0.0;
            break;
    }
    if (sources) sources->push_back({dNodePrime, sNodePrime, flicker});

    if(here->BSIM4v7mode >= 0) {  /* bugfix  */
        shot(gNodePrime, sNodePrime, m * (here->BSIM4v7Igs + here->BSIM4v7Igcs));
        shot(gNodePrime, dNodePrime, m * (here->BSIM4v7Igd + here->BSIM4v7Igcd));
    } else {
        shot(gNodePrime, sNodePrime, m * (here->BSIM4v7Igs + here->BSIM4v7Igcd));
        shot(gNodePrime, dNodePrime, m * (here->BSIM4v7Igd + here->BSIM4v7Igcs));
    }
    shot(gNodePrime, bNodePrime, m * here->BSIM4v7Igb);
}

} // namespace

std::vector<Device::NoiseSource>
BSIM4v7Device::noise_sources(double freq,
                              const std::vector<double>& /*dc_solution*/) const {
    if (!inst_.pParam || !state0_ || state_base_ < 0) return {};
    std::vector<NoiseSource> sources;
    sources.reserve(16);
    bsim4v7_noise_eval(model_, &inst_, state0_, freq, sim_temp_, &sources, nullptr);
    return sources;
}

std::vector<Device::CorrelatedNoiseSource>
BSIM4v7Device::correlated_noise_sources(double freq,
                                         const std::vector<double>& /*dc_solution*/) const {
    if (!inst_.pParam || !state0_ || state_base_ < 0) return {};
    if (model_->BSIM4v7tnoiMod != 2) return {};
    std::vector<CorrelatedNoiseSource> corr;
    bsim4v7_noise_eval(model_, &inst_, state0_, freq, sim_temp_, nullptr, &corr);
    return corr;
}

// ---------------------------------------------------------------------------
// check_soa — ngspice 47 b4v7soachk.c (the first exceeded limit is reported)
// ---------------------------------------------------------------------------
Device::SoaResult
BSIM4v7Device::check_soa(const std::vector<double>& solution) const {
    if (!model_)
        return {};

    // b4v7soachk.c reads CKTrhsOld at the internal (prime) nodes.
    auto v = [&](int ucb) -> double {
        const int k = ucb - 1;
        return (k >= 0 && k < static_cast<int>(solution.size())) ? solution[k] : 0.0;
    };
    const BSIM4v7Model* model = model_;
    const double vgs = v(inst_.BSIM4v7gNodePrime) - v(inst_.BSIM4v7sNodePrime);
    const double vgd = v(inst_.BSIM4v7gNodePrime) - v(inst_.BSIM4v7dNodePrime);
    const double vgb = v(inst_.BSIM4v7gNodePrime) - v(inst_.BSIM4v7bNodePrime);
    const double vds = v(inst_.BSIM4v7dNodePrime) - v(inst_.BSIM4v7sNodePrime);
    const double vbs = v(inst_.BSIM4v7bNodePrime) - v(inst_.BSIM4v7sNodePrime);
    const double vbd = v(inst_.BSIM4v7bNodePrime) - v(inst_.BSIM4v7dNodePrime);
    const bool nmos = model->BSIM4v7type > 0;

    if (!model->BSIM4v7vgsrMaxGiven) {
        if (std::fabs(vgs) > model->BSIM4v7vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v7vgsMax};
        if (!model->BSIM4v7vgbMaxGiven) {
            if (std::fabs(vgb) > model->BSIM4v7vgsMax)
                return {false, "Vgb", vgb, model->BSIM4v7vgsMax};
        } else {
            if (std::fabs(vgb) > model->BSIM4v7vgbMax)
                return {false, "Vgb", vgb, model->BSIM4v7vgbMax};
        }
    } else if (nmos) {
        if (vgs > model->BSIM4v7vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v7vgsMax};
        if (-1 * vgs > model->BSIM4v7vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4v7vgsrMax};
    } else {
        if (vgs > model->BSIM4v7vgsrMax)
            return {false, "Vgs", vgs, model->BSIM4v7vgsrMax};
        if (-1 * vgs > model->BSIM4v7vgsMax)
            return {false, "Vgs", vgs, model->BSIM4v7vgsMax};
    }

    if (!model->BSIM4v7vgdrMaxGiven) {
        if (std::fabs(vgd) > model->BSIM4v7vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v7vgdMax};
    } else if (nmos) {
        if (vgd > model->BSIM4v7vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v7vgdMax};
        if (-1 * vgd > model->BSIM4v7vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4v7vgdrMax};
    } else {
        if (vgd > model->BSIM4v7vgdrMax)
            return {false, "Vgd", vgd, model->BSIM4v7vgdrMax};
        if (-1 * vgd > model->BSIM4v7vgdMax)
            return {false, "Vgd", vgd, model->BSIM4v7vgdMax};
    }

    if (std::fabs(vds) > model->BSIM4v7vdsMax)
        return {false, "Vds", vds, model->BSIM4v7vdsMax};

    if (!model->BSIM4v7vgbrMaxGiven) {
        if (std::fabs(vgb) > model->BSIM4v7vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v7vgbMax};
    } else if (nmos) {
        if (vgb > model->BSIM4v7vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v7vgbMax};
        if (-1 * vgb > model->BSIM4v7vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4v7vgbrMax};
    } else {
        if (vgb > model->BSIM4v7vgbrMax)
            return {false, "Vgb", vgb, model->BSIM4v7vgbrMax};
        if (-1 * vgb > model->BSIM4v7vgbMax)
            return {false, "Vgb", vgb, model->BSIM4v7vgbMax};
    }

    // Without vbs_max, 47 checks Vbs against vbd_max.
    const double vbs_max = model->BSIM4v7vbsMaxGiven ? model->BSIM4v7vbsMax
                                                     : model->BSIM4v7vbdMax;
    if (!model->BSIM4v7vbsrMaxGiven) {
        if (std::fabs(vbs) > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    } else if (nmos) {
        if (vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
        if (-1 * vbs > model->BSIM4v7vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4v7vbsrMax};
    } else {
        if (vbs > model->BSIM4v7vbsrMax)
            return {false, "Vbs", vbs, model->BSIM4v7vbsrMax};
        if (-1 * vbs > vbs_max)
            return {false, "Vbs", vbs, vbs_max};
    }

    if (!model->BSIM4v7vbdrMaxGiven) {
        if (std::fabs(vbd) > model->BSIM4v7vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v7vbdMax};
    } else if (nmos) {
        if (vbd > model->BSIM4v7vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v7vbdMax};
        if (-1 * vbd > model->BSIM4v7vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4v7vbdrMax};
    } else {
        if (vbd > model->BSIM4v7vbdrMax)
            return {false, "Vbd", vbd, model->BSIM4v7vbdrMax};
        if (-1 * vbd > model->BSIM4v7vbdMax)
            return {false, "Vbd", vbd, model->BSIM4v7vbdMax};
    }

    return {};
}

bool BSIM4v7Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bsim4v7::BSIM4v7pTable, bsim4v7::BSIM4v7pTSize, bsim4v7::BSIM4v7param,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (BSIM4v7getic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BSIM4v7Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(BSIM4v7);
    BSIM4v7getic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BSIM4v7);
}

} // namespace neospice
