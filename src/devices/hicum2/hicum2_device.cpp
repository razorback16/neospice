#include "devices/hicum2/hicum2_device.hpp"

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

namespace neospice {

using namespace neospice::hicum2;

// ---------------------------------------------------------------------------
// HICUM2ModelCard destructor
// ---------------------------------------------------------------------------
HICUM2ModelCard::~HICUM2ModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<HICUM2Device>
HICUM2Device::make(std::string name,
        int32_t n_coll, int32_t n_base, int32_t n_emit, int32_t n_subs,
        int32_t n_temp, bool temp_terminal_given, HICUM2ModelCard& shared_card) {
    std::unique_ptr<HICUM2Device> dev(new HICUM2Device(std::move(name)));
    if (temp_terminal_given)
        dev->ext_nodes_ = {n_coll, n_base, n_emit, n_subs, n_temp};
    else
        dev->ext_nodes_ = {n_coll, n_base, n_emit, n_subs};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.HICUMname = dev->name().c_str();
    inst.HICUMmodPtr = dev->model_;

    // Node wiring (UCB convention). An omitted thermal terminal is ground
    // (ngspice 47 INP2Q).
    inst.HICUMcollNode = neo_to_ucb(n_coll);
    inst.HICUMbaseNode = neo_to_ucb(n_base);
    inst.HICUMemitNode = neo_to_ucb(n_emit);
    inst.HICUMsubsNode = neo_to_ucb(n_subs);
    inst.HICUMtempNode = temp_terminal_given ? neo_to_ucb(n_temp) : 0;

    // Thread onto the shared model's instance list.
    inst.HICUMnextInstance = shared_card.ucb.HICUMinstances;
    shared_card.ucb.HICUMinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_coll, n_base, n_emit, n_subs}) if (n > widest) widest = n;
    if (temp_terminal_given && n_temp > widest) widest = n_temp;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// set_instance_param — ngspice INPdevParse through the HICUM instance table
// (hicum2.c HICUMpTable / hicum2param.c).
// ---------------------------------------------------------------------------
bool HICUM2Device::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(hicum2::HICUMpTable, hicum2::HICUMpTSize, hicum2::HICUMparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void HICUM2Device::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(HICUM);
            int states = 0;
            int rc = HICUMsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(HICUM);
            return rc;
        },
        "HICUMsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void HICUM2Device::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets — every matrix pointer of hicum2defs.h; the ones hicum2setup.c
// did not allocate (self-heating or excess phase off) stay -1.
// ---------------------------------------------------------------------------
void HICUM2Device::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(HICUMcollCollPtr);
    RESOLVE(HICUMbaseBasePtr);
    RESOLVE(HICUMemitEmitPtr);
    RESOLVE(HICUMsubsSubsPtr);
    RESOLVE(HICUMcollCICollCIPtr);
    RESOLVE(HICUMbaseBIBaseBIPtr);
    RESOLVE(HICUMbaseBPBaseBPPtr);
    RESOLVE(HICUMemitEIEmitEIPtr);
    RESOLVE(HICUMemitEIXfPtr);
    RESOLVE(HICUMbaseBIXfPtr);
    RESOLVE(HICUMsubsSISubsSIPtr);
    RESOLVE(HICUMbaseEmitPtr);
    RESOLVE(HICUMemitBasePtr);
    RESOLVE(HICUMcollCollCIPtr);
    RESOLVE(HICUMbaseBaseBPPtr);
    RESOLVE(HICUMemitEmitEIPtr);
    RESOLVE(HICUMsubsSubsSIPtr);
    RESOLVE(HICUMcollCIBaseBIPtr);
    RESOLVE(HICUMcollCIEmitEIPtr);
    RESOLVE(HICUMbaseBPBaseBIPtr);
    RESOLVE(HICUMbaseBPEmitEIPtr);
    RESOLVE(HICUMbaseBPSubsSIPtr);
    RESOLVE(HICUMbaseBIEmitEIPtr);
    RESOLVE(HICUMcollCICollPtr);
    RESOLVE(HICUMbaseBPBasePtr);
    RESOLVE(HICUMemitEIEmitPtr);
    RESOLVE(HICUMsubsSISubsPtr);
    RESOLVE(HICUMbaseBPCollCIPtr);
    RESOLVE(HICUMcollCIBaseBPPtr);
    RESOLVE(HICUMbaseBICollCIPtr);
    RESOLVE(HICUMemitEICollCIPtr);
    RESOLVE(HICUMsubsSICollCIPtr);
    RESOLVE(HICUMcollCISubsSIPtr);
    RESOLVE(HICUMbaseBIBaseBPPtr);
    RESOLVE(HICUMemitEIBaseBPPtr);
    RESOLVE(HICUMsubsSIBaseBPPtr);
    RESOLVE(HICUMsubsSIBaseBIPtr);
    RESOLVE(HICUMemitEIBaseBIPtr);
    RESOLVE(HICUMsubsTempPtr);
    RESOLVE(HICUMcollCIBasePtr);
    RESOLVE(HICUMbaseCollCIPtr);
    RESOLVE(HICUMbaseBPEmitPtr);
    RESOLVE(HICUMemitBaseBPPtr);
    RESOLVE(HICUMsubsCollPtr);
    RESOLVE(HICUMcollSubsPtr);
    RESOLVE(HICUMxfXfPtr);
    RESOLVE(HICUMxfBaseBIPtr);
    RESOLVE(HICUMxfEmitEIPtr);
    RESOLVE(HICUMxfCollCIPtr);
    RESOLVE(HICUMxfTempPtr);
    RESOLVE(HICUMxf1Xf1Ptr);
    RESOLVE(HICUMxf1TempPtr);
    RESOLVE(HICUMxf1BaseBIPtr);
    RESOLVE(HICUMxf1EmitEIPtr);
    RESOLVE(HICUMxf1CollCIPtr);
    RESOLVE(HICUMxf1Xf2Ptr);
    RESOLVE(HICUMxf2Xf1Ptr);
    RESOLVE(HICUMxf2TempPtr);
    RESOLVE(HICUMxf2BaseBIPtr);
    RESOLVE(HICUMxf2EmitEIPtr);
    RESOLVE(HICUMxf2CollCIPtr);
    RESOLVE(HICUMxf2Xf2Ptr);
    RESOLVE(HICUMemitXf2Ptr);
    RESOLVE(HICUMemitEIXf2Ptr);
    RESOLVE(HICUMcollCIXf2Ptr);
    RESOLVE(HICUMcollTempPtr);
    RESOLVE(HICUMbaseTempPtr);
    RESOLVE(HICUMemitTempPtr);
    RESOLVE(HICUMcollCItempPtr);
    RESOLVE(HICUMbaseBItempPtr);
    RESOLVE(HICUMbaseBPtempPtr);
    RESOLVE(HICUMemitEItempPtr);
    RESOLVE(HICUMsubsSItempPtr);
    RESOLVE(HICUMtempCollPtr);
    RESOLVE(HICUMtempBasePtr);
    RESOLVE(HICUMtempEmitPtr);
    RESOLVE(HICUMtempCollCIPtr);
    RESOLVE(HICUMtempBaseBIPtr);
    RESOLVE(HICUMtempBaseBPPtr);
    RESOLVE(HICUMtempEmitEIPtr);
    RESOLVE(HICUMtempSubsSIPtr);
    RESOLVE(HICUMtempTempPtr);
#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void HICUM2Device::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.HICUMstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void HICUM2Device::evaluate(const std::vector<double>& voltages,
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

    gmin_          = ckt.CKTgmin;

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

    // First-call HICUMtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            // hicum2setup.c takes TNOM from .options tnom; declare_internal_nodes
            // runs before the options are known. Nothing else in setup reads it.
            if (!model_->HICUMtnomGiven) model_->HICUMtnom = ckt.CKTnomTemp;
            int rc = HICUMtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("HICUMtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    HICUMInstance* saved_head      = model_->HICUMinstances;
    HICUMInstance* saved_next_inst = inst_.HICUMnextInstance;
    HICUMModel*    saved_next_mod  = model_->HICUMnextModel;
    model_->HICUMinstances  = &inst_;
    inst_.HICUMnextInstance = nullptr;
    model_->HICUMnextModel  = nullptr;
    int rc = HICUMload(model_, &ckt);
    // ngspice 47 hicum2conv.c (HICUMconvTest), which NIconvTest runs once the
    // node voltages have converged. It reads CKTrhsOld (the iterate this load
    // used) and state0; NIiter changes neither between CKTload and NIconvTest,
    // so running it on this Ckt gives NIconvTest's result. The load's own
    // CKTnoncon is kept apart from the test's.
    const int load_noncon = ckt.CKTnoncon;
    if (rc == Shim::OK) {
        ckt.CKTnoncon = 0;
        rc = HICUMconvTest(model_, &ckt);
        last_conv_converged_ = ckt.CKTnoncon == 0;
    }
    model_->HICUMinstances  = saved_head;
    inst_.HICUMnextInstance = saved_next_inst;
    model_->HICUMnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("HICUMload/HICUMconvTest failed with rc=" + std::to_string(rc));
    }

    // Capture the load convergence flag for device_converged().
    last_noncon_ = load_noncon;

    // Private ghost arrays need folding. Shared arrays are folded once
    // by the Newton driver after all UCB-style devices have stamped.
    if (!use_shared_arrays) {
        for (int32_t k = 1; k <= max_neo_node_ + 1 && k < n_ghost; ++k) {
            if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
        }
    }
}

bool HICUM2Device::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic — the IC=VBE,VCE,VCS instance vector (hicum2param.c HICUM_IC)
// ---------------------------------------------------------------------------
void HICUM2Device::set_ic(double vbe, bool vbe_given,
                          double vce, bool vce_given,
                          double vcs, bool vcs_given) {
    if (vbe_given) { inst_.HICUMicVBE = vbe; inst_.HICUMicVBEGiven = 1; }
    if (vce_given) { inst_.HICUMicVCE = vce; inst_.HICUMicVCEGiven = 1; }
    if (vcs_given) { inst_.HICUMicVCS = vcs; inst_.HICUMicVCSGiven = 1; }
}

// ---------------------------------------------------------------------------
// ac_stamp — hicum2acld.c into G (real part) and C (imaginary part at
// omega = 1). Every imaginary stamp is a capacitance times omega.
// ---------------------------------------------------------------------------
void HICUM2Device::ac_stamp(const std::vector<double>& /*voltages*/,
                            NumericMatrix& G, NumericMatrix& C) {
    if (!state0_ || state_base_ < 0) return;
    ucb_ac_stamp_split(G, C, [this](UcbAcMatrix& target, double omega) {
        Shim::Ckt ckt;
        ckt.CKTstate0 = state0_;
        ckt.CKTomega  = omega;
        ckt.acmat     = &target;
        UCB_SPLICE_INSTANCE(HICUM);
        HICUMacLoad(model_, &ckt);
        UCB_UNSPLICE_INSTANCE(HICUM);
    });
}

std::vector<std::pair<int32_t, double>> HICUM2Device::small_unknowns() const {
    if (!model_ || !model_->HICUMnqs) return {};
    return {{ucb_to_neo(inst_.HICUMxfNode), 0x1p-43}};
}

// ---------------------------------------------------------------------------
// compute_trunc — ngspice 47 hicum2trunc.c. The excess phase, overlap,
// CSU and thermal charges are integrated but not checked there.
// ---------------------------------------------------------------------------
double HICUM2Device::compute_trunc(const IntegratorCtx& ctx,
                                   const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    const int charges[] = {
        inst_.HICUMqrbi, inst_.HICUMqjei, inst_.HICUMqf, inst_.HICUMqjci,
        inst_.HICUMqr, inst_.HICUMqjep, inst_.HICUMqjcx0_i, inst_.HICUMqjcx0_ii,
        inst_.HICUMqdsu, inst_.HICUMqjs, inst_.HICUMqscp,
    };
    for (int q : charges)
        ckt_terr(q, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 hicum2ask.c. The state values already include
// AREA and M. Keywords resolve as parmlookup does: the first IF_ASK entry of
// HICUMpTable wins. Three groups of hicum2ask.c expressions are wrong and are
// computed here from the model's own quantities (docs/hicum2-compatibility.md):
//  * vbe, vbbp, vbc and vce index the state vector with node numbers;
//  * ib (and betadc) leaves out ibpei, so ic+ib+ie+is is not zero;
//  * ft closes the parenthesis of the formula in its own comment too early.
// ---------------------------------------------------------------------------
std::optional<double>
HICUM2Device::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const auto& here = inst_;

    if (key == "area")  return here.HICUMarea;
    if (key == "off")   return static_cast<double>(here.HICUMoff);
    if (key == "temp")  return here.HICUMtemp - 273.15;  // CONSTCtoK
    if (key == "m")     return here.HICUMm;
    if (key == "tk")    return here.HICUMtemp;
    if (key == "dtsh")  return here.HICUMdtemp_sh;
    if (key == "iavl")  return here.HICUMiavl;
    if (key == "rcx_t") return here.HICUMrcx_t.rpart;
    if (key == "re_t")  return here.HICUMre_t.rpart;
    if (key == "rbi")   return here.HICUMrbi;
    if (key == "rb")    return here.HICUMrbi + here.HICUMrbx_t.rpart;
    const double cpii = here.HICUMcapjei + here.HICUMcapdeix;
    const double cpix = here.HICUMcapjep + here.HICUMcbepar_scaled;
    const double cmui = here.HICUMcapjci + here.HICUMcapdci;
    const double cmux = here.HICUMcapjcx_t_i + here.HICUMcapjcx_t_ii +
                        here.HICUMcbcpar_scaled + here.HICUMcapdsu;
    if (key == "cpii")  return cpii;
    if (key == "cpix")  return cpix;
    if (key == "cmui")  return cmui;
    if (key == "cmux")  return cmux;
    if (key == "ccs")   return here.HICUMcapjs + here.HICUMcapscp;
    if (key == "crbi")  return here.HICUMcaprbi;
    if (key == "tf")    return here.HICUMtf;
    if (key == "ick")   return here.HICUMick;
    if (key == "p")     return here.HICUMpterm;

    if (!state0_ || state_base_ < 0 || !model_) return std::nullopt;
    const double* s = state0_;
    const double type = static_cast<double>(model_->HICUMtype);

    // Internal branch voltages in the polarity of an NPN device.
    if (key == "vbiei") return s[here.HICUMvbiei];
    if (key == "vbpbi") return s[here.HICUMvbpbi];
    if (key == "vbici") return s[here.HICUMvbici];
    if (key == "vciei") return s[here.HICUMvbiei] - s[here.HICUMvbici];
    // Terminal voltages, from the branches between the terminals.
    const double vbe = s[here.HICUMvbbp] + s[here.HICUMvbpei] + s[here.HICUMveie];
    const double vbc = s[here.HICUMvbbp] + s[here.HICUMvbpci] + s[here.HICUMvcic];
    if (key == "vbe")  return type * vbe;
    if (key == "vbbp") return type * s[here.HICUMvbbp];
    if (key == "vbc")  return type * vbc;
    if (key == "vce")  return type * (vbe - vbc);

    const double ic = type * (s[here.HICUMiciei] - s[here.HICUMibici] -
                              s[here.HICUMibpci] - s[here.HICUMisici]);
    const double ib = type * (s[here.HICUMibiei] + s[here.HICUMibpei] + s[here.HICUMibici] +
                              s[here.HICUMibpci] + s[here.HICUMibpsi]);
    if (key == "it")   return s[here.HICUMiciei];
    if (key == "ic")   return ic;
    if (key == "ib")   return ib;
    if (key == "ibei") return s[here.HICUMibiei];
    if (key == "ibci") return s[here.HICUMibici];
    if (key == "ie")
        return type * (-s[here.HICUMibiei] - s[here.HICUMibpei] - s[here.HICUMiciei]);
    if (key == "is")   return type * (s[here.HICUMisici] - s[here.HICUMibpsi]);
    if (key == "betadc") return ib != 0.0 ? ic / ib : 0.0;

    const double gmi = s[here.HICUMiciei_Vbiei];
    if (key == "gmi")  return gmi;
    if (key == "gms")  return s[here.HICUMibpsi_Vbpci];
    const double rpii = 1 / s[here.HICUMibiei_Vbiei];
    const double rpix = 1 / s[here.HICUMibpei_Vbpei];
    if (key == "rpii") return rpii;
    if (key == "rpix") return rpix;
    if (key == "rmui") return 1 / (s[here.HICUMibici_Vbici] + gmin_);
    if (key == "rmux") return 1 / (s[here.HICUMibpci_Vbpci] + gmin_);
    if (key == "roi")  return 1 / (s[here.HICUMiciei_Vbiei] + gmin_);
    const double g_be = 1 / (rpii + rpix);
    const double betaac = g_be > 0.0 ? gmi / g_be : 0.0;
    if (key == "betaac") return betaac;
    if (key == "ft") {
        const double rcx = here.HICUMrcx_t.rpart, re = here.HICUMre_t.rpart;
        const double rb = here.HICUMrbi + here.HICUMrbx_t.rpart;
        return gmi / (2 * std::numbers::pi *
                      (cpii + cpix + cmui + cmux +
                       (rcx + re + (re + rb) / betaac) * gmi * (cmui + cmux)));
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 hicum2noise.c: thermal noise of the five series
// resistances at the instance temperature (NevalSrcInstanceTemp; the
// self-heating rise is not included), shot noise (NevalSrc) and 1/f noise of
// the base-emitter current and of RE. The state currents already include
// AREA and M. FLCONO is read and not used, as in ngspice 47.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> HICUM2Device::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0 || !model_)
        return {};

    constexpr double N_MINLOG = 1e-38;
    std::vector<NoiseSource> sources;
    const double* s = state0_;
    const auto& here = inst_;
    const auto& model = *model_;

    const int32_t coll   = ucb_to_neo(here.HICUMcollNode);
    const int32_t base   = ucb_to_neo(here.HICUMbaseNode);
    const int32_t emit   = ucb_to_neo(here.HICUMemitNode);
    const int32_t subs   = ucb_to_neo(here.HICUMsubsNode);
    const int32_t collCI = ucb_to_neo(here.HICUMcollCINode);
    const int32_t baseBP = ucb_to_neo(here.HICUMbaseBPNode);
    const int32_t baseBI = ucb_to_neo(here.HICUMbaseBINode);
    const int32_t emitEI = ucb_to_neo(here.HICUMemitEINode);
    const int32_t subsSI = ucb_to_neo(here.HICUMsubsSINode);

    const double dtemp = here.HICUMtempGiven ? here.HICUMtemp - sim_temp()
                                             : here.HICUMdtemp;
    const double four_kt = 4.0 * BOLTZMANN * (sim_temp() + dtemp);
    auto conductance = [](bool given, double nominal, double resistance) {
        return given && nominal != 0 ? 1 / resistance : 0.0;
    };

    // Thermal noise of the series resistances.
    sources.push_back({collCI, coll, four_kt *
        conductance(model.HICUMrcxGiven, model.HICUMrcx, here.HICUMrcx_t.rpart)});
    sources.push_back({base, baseBP, four_kt *
        conductance(model.HICUMrbxGiven, model.HICUMrbx, here.HICUMrbx_t.rpart)});
    sources.push_back({baseBP, baseBI, four_kt * (here.HICUMrbi > 0 ? 1 / here.HICUMrbi : 0.0)});
    sources.push_back({emitEI, emit, four_kt *
        conductance(model.HICUMreGiven, model.HICUMre, here.HICUMre_t.rpart)});
    sources.push_back({subsSI, subs, four_kt *
        (model.HICUMrsuGiven && model.HICUMrsu != 0 ? 1 / model.HICUMrsu * here.HICUMm : 0.0)});

    // Shot noise.
    auto shot = [](double current) { return 2.0 * CHARGE_Q * std::abs(current); };
    sources.push_back({collCI, baseBI, shot(here.HICUMiavl)});
    sources.push_back({baseBI, collCI, shot(s[here.HICUMibici] + here.HICUMiavl)});
    sources.push_back({baseBP, emitEI, shot(s[here.HICUMibpei])});
    sources.push_back({baseBP, collCI, shot(s[here.HICUMibpci])});
    sources.push_back({subsSI, collCI, shot(s[here.HICUMisici])});
    sources.push_back({collCI, emitEI, shot(s[here.HICUMit])});
    sources.push_back({baseBI, emitEI, shot(s[here.HICUMibiei])});

    // Flicker noise. CFBE=-1 places the base source at the internal base.
    auto flicker = [&](double kf, double af, double current) {
        return kf * std::exp(af * std::log(std::max(std::abs(current), N_MINLOG))) / freq;
    };
    sources.push_back({model.HICUMcfbe == -1 ? baseBI : baseBP, emitEI,
        flicker(here.HICUMkf_scaled, model.HICUMaf, s[here.HICUMibiei] + s[here.HICUMibpei])});
    sources.push_back({emitEI, emit,
        flicker(here.HICUMkfre_scaled, model.HICUMafre, s[here.HICUMieie])});

    return sources;
}

// ---------------------------------------------------------------------------
// check_soa — ngspice 47 hicum2soachk.c (the first exceeded limit is reported)
// ---------------------------------------------------------------------------
Device::SoaResult
HICUM2Device::check_soa(const std::vector<double>& solution) const {
    if (!model_) return {};
    auto v = [&](int ucb) -> double {
        const int k = ucb - 1;
        return (k >= 0 && k < static_cast<int>(solution.size())) ? solution[k] : 0.0;
    };
    const double vbe = std::abs(v(inst_.HICUMbaseNode) - v(inst_.HICUMemitNode));
    const double vbc = std::abs(v(inst_.HICUMbaseNode) - v(inst_.HICUMcollNode));
    const double vce = std::abs(v(inst_.HICUMcollNode) - v(inst_.HICUMemitNode));
    if (vbe > model_->HICUMvbeMax) return {false, "Vbe", vbe, model_->HICUMvbeMax};
    if (vbc > model_->HICUMvbcMax) return {false, "Vbc", vbc, model_->HICUMvbcMax};
    if (vce > model_->HICUMvceMax) return {false, "Vce", vce, model_->HICUMvceMax};
    return {};
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (HICUMgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void HICUM2Device::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(HICUM);
    HICUMgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(HICUM);
}

} // namespace neospice
