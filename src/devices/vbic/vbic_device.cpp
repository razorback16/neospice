#include "devices/vbic/vbic_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::vbic {
    int VBICsetup(Shim::Matrix*, VBICModel*, Shim::Ckt*, int*);
    int VBICtemp(VBICModel*, Shim::Ckt*);
    int VBICload(VBICModel*, Shim::Ckt*);
}

namespace neospice::vbic {
    int VBICgetic(VBICModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::vbic;

namespace {

double rhs_value(const double* rhs, int size, int node) {
    if (!rhs || node <= 0 || node >= size) return 0.0;
    return rhs[node];
}

} // namespace

// ---------------------------------------------------------------------------
// VBICModelCard destructor
// ---------------------------------------------------------------------------
VBICModelCard::~VBICModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<VBICDevice>
VBICDevice::make(std::string name,
        int32_t n_coll, int32_t n_base, int32_t n_emit, int32_t n_subs,
        int32_t n_temp, bool temp_terminal_given, VBICModelCard& shared_card) {
    std::unique_ptr<VBICDevice> dev(new VBICDevice(std::move(name)));
    if (temp_terminal_given)
        dev->ext_nodes_ = {n_coll, n_base, n_emit, n_subs, n_temp};
    else
        dev->ext_nodes_ = {n_coll, n_base, n_emit, n_subs};
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.VBICname = dev->name().c_str();
    inst.VBICmodPtr = dev->model_;

    // Node wiring (UCB convention). An omitted thermal terminal is ground
    // (ngspice 47 INP2Q).
    inst.VBICcollNode = neo_to_ucb(n_coll);
    inst.VBICbaseNode = neo_to_ucb(n_base);
    inst.VBICemitNode = neo_to_ucb(n_emit);
    inst.VBICsubsNode = neo_to_ucb(n_subs);
    inst.VBICtempNode = temp_terminal_given ? neo_to_ucb(n_temp) : 0;

    // Thread onto the shared model's instance list.
    inst.VBICnextInstance = shared_card.ucb.VBICinstances;
    shared_card.ucb.VBICinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_coll, n_base, n_emit, n_subs}) if (n > widest) widest = n;
    if (temp_terminal_given && n_temp > widest) widest = n_temp;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// set_instance_param — ngspice INPdevParse through the VBIC instance table
// (vbic.c VBICpTable / vbicparam.c).
// ---------------------------------------------------------------------------
bool VBICDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(vbic::VBICpTable, vbic::VBICpTSize, vbic::VBICparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void VBICDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(VBIC);
            int states = 0;
            int rc = VBICsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(VBIC);
            return rc;
        },
        "VBICsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void VBICDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets — every matrix pointer of vbicdefs.h; the ones vbicsetup.c
// did not allocate (thermal or excess-phase off, unused declarations) stay -1.
// ---------------------------------------------------------------------------
void VBICDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(VBICcollCollPtr);
    RESOLVE(VBICbaseBasePtr);
    RESOLVE(VBICemitEmitPtr);
    RESOLVE(VBICsubsSubsPtr);
    RESOLVE(VBICcollCXCollCXPtr);
    RESOLVE(VBICcollCICollCIPtr);
    RESOLVE(VBICbaseBXBaseBXPtr);
    RESOLVE(VBICbaseBIBaseBIPtr);
    RESOLVE(VBICbaseBPBaseBPPtr);
    RESOLVE(VBICemitEIEmitEIPtr);
    RESOLVE(VBICsubsSISubsSIPtr);
    RESOLVE(VBICemitEIXfPtr);
    RESOLVE(VBICbaseBIXfPtr);
    RESOLVE(VBICbaseEmitPtr);
    RESOLVE(VBICemitBasePtr);
    RESOLVE(VBICbaseCollPtr);
    RESOLVE(VBICcollBasePtr);
    RESOLVE(VBICcollCollCXPtr);
    RESOLVE(VBICbaseBaseBXPtr);
    RESOLVE(VBICemitEmitEIPtr);
    RESOLVE(VBICsubsSubsSIPtr);
    RESOLVE(VBICcollCXCollCIPtr);
    RESOLVE(VBICcollCXBaseBXPtr);
    RESOLVE(VBICcollCXBaseBIPtr);
    RESOLVE(VBICcollCXBaseBPPtr);
    RESOLVE(VBICcollCIBaseBIPtr);
    RESOLVE(VBICcollCIEmitEIPtr);
    RESOLVE(VBICbaseBXBaseBIPtr);
    RESOLVE(VBICbaseBXEmitEIPtr);
    RESOLVE(VBICbaseBXBaseBPPtr);
    RESOLVE(VBICbaseBXSubsSIPtr);
    RESOLVE(VBICbaseBIEmitEIPtr);
    RESOLVE(VBICbaseBPSubsSIPtr);
    RESOLVE(VBICcollCXCollPtr);
    RESOLVE(VBICbaseBXBasePtr);
    RESOLVE(VBICemitEIEmitPtr);
    RESOLVE(VBICsubsSISubsPtr);
    RESOLVE(VBICcollCICollCXPtr);
    RESOLVE(VBICbaseBICollCXPtr);
    RESOLVE(VBICbaseBPCollCXPtr);
    RESOLVE(VBICbaseBXCollCIPtr);
    RESOLVE(VBICbaseBICollCIPtr);
    RESOLVE(VBICemitEICollCIPtr);
    RESOLVE(VBICbaseBPCollCIPtr);
    RESOLVE(VBICsubsSICollCIPtr);
    RESOLVE(VBICbaseBIBaseBXPtr);
    RESOLVE(VBICemitEIBaseBXPtr);
    RESOLVE(VBICbaseBPBaseBXPtr);
    RESOLVE(VBICsubsSIBaseBXPtr);
    RESOLVE(VBICemitEIBaseBIPtr);
    RESOLVE(VBICbaseBPBaseBIPtr);
    RESOLVE(VBICsubsSIBaseBIPtr);
    RESOLVE(VBICsubsSIBaseBPPtr);
    RESOLVE(VBICcollTempPtr);
    RESOLVE(VBICbaseTempPtr);
    RESOLVE(VBICemitTempPtr);
    RESOLVE(VBICsubsTempPtr);
    RESOLVE(VBICcollCItempPtr);
    RESOLVE(VBICcollCXtempPtr);
    RESOLVE(VBICbaseBItempPtr);
    RESOLVE(VBICbaseBXtempPtr);
    RESOLVE(VBICbaseBPtempPtr);
    RESOLVE(VBICemitEItempPtr);
    RESOLVE(VBICsubsSItempPtr);
    RESOLVE(VBICtempCollPtr);
    RESOLVE(VBICtempCollCIPtr);
    RESOLVE(VBICtempCollCXPtr);
    RESOLVE(VBICtempBasePtr);
    RESOLVE(VBICtempBaseBIPtr);
    RESOLVE(VBICtempBaseBXPtr);
    RESOLVE(VBICtempBaseBPPtr);
    RESOLVE(VBICtempEmitPtr);
    RESOLVE(VBICtempEmitEIPtr);
    RESOLVE(VBICtempSubsPtr);
    RESOLVE(VBICtempSubsSIPtr);
    RESOLVE(VBICtempTempPtr);
    RESOLVE(VBICxf1Xf1Ptr);
    RESOLVE(VBICxf1TempPtr);
    RESOLVE(VBICxf1BaseBIPtr);
    RESOLVE(VBICxf1EmitEIPtr);
    RESOLVE(VBICxf1CollCIPtr);
    RESOLVE(VBICxf1Xf2Ptr);
    RESOLVE(VBICxf2Xf1Ptr);
    RESOLVE(VBICxf2TempPtr);
    RESOLVE(VBICxf2BaseBIPtr);
    RESOLVE(VBICxf2EmitEIPtr);
    RESOLVE(VBICxf2CollCIPtr);
    RESOLVE(VBICxf2Xf2Ptr);
    RESOLVE(VBICemitXf2Ptr);
    RESOLVE(VBICemitEIXf2Ptr);
    RESOLVE(VBICcollCIXf2Ptr);
#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void VBICDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.VBICstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void VBICDevice::evaluate(const std::vector<double>& voltages,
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

    // First-call VBICtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = VBICtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("VBICtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    VBICInstance* saved_head      = model_->VBICinstances;
    VBICInstance* saved_next_inst = inst_.VBICnextInstance;
    VBICModel*    saved_next_mod  = model_->VBICnextModel;
    model_->VBICinstances  = &inst_;
    inst_.VBICnextInstance = nullptr;
    model_->VBICnextModel  = nullptr;
    int rc = VBICload(model_, &ckt);
    model_->VBICinstances  = saved_head;
    inst_.VBICnextInstance = saved_next_inst;
    model_->VBICnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("VBICload failed with rc=" + std::to_string(rc));
    }

    // Capture the UCB load and convTest convergence flags for device_converged().
    last_noncon_ = ckt.CKTnoncon;
    const int rhs_old_size = use_shared_arrays ? shared_arrays->size : n_ghost;
    last_conv_converged_ = conv_test(ckt.CKTrhsOld, rhs_old_size, *sim_opts);

    // Private ghost arrays need folding. Shared arrays are folded once
    // by the Newton driver after all UCB-style devices have stamped.
    if (!use_shared_arrays) {
        for (int32_t k = 1; k <= max_neo_node_ + 1 && k < n_ghost; ++k) {
            if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
        }
    }
}

// ---------------------------------------------------------------------------
// conv_test — ngspice 47 vbicconv.c. Runs on CKTrhsOld, the iterate the load
// just used, exactly as VBICconvTest does inside NIconvTest.
// ---------------------------------------------------------------------------
bool VBICDevice::conv_test(const double* rhs_old, int rhs_old_size,
                           const SimOptions& opts) const {
    if (!rhs_old || !state0_ || !model_) return true;

    const double type = static_cast<double>(model_->VBICtype);
    auto v = [&](int node) { return rhs_value(rhs_old, rhs_old_size, node); };
    const double* s = state0_;

    const double Vbei = type * (v(inst_.VBICbaseBINode) - v(inst_.VBICemitEINode));
    const double Vbex = type * (v(inst_.VBICbaseBXNode) - v(inst_.VBICemitEINode));
    const double Vbci = type * (v(inst_.VBICbaseBINode) - v(inst_.VBICcollCINode));
    const double Vbcx = type * (v(inst_.VBICbaseBINode) - v(inst_.VBICcollCXNode));
    const double Vbep = type * (v(inst_.VBICbaseBXNode) - v(inst_.VBICbaseBPNode));
    const double Vrci = type * (v(inst_.VBICcollCXNode) - v(inst_.VBICcollCINode));
    const double Vrbi = type * (v(inst_.VBICbaseBXNode) - v(inst_.VBICbaseBINode));
    const double Vrbp = type * (v(inst_.VBICbaseBPNode) - v(inst_.VBICcollCXNode));
    const double Vbcp = type * (v(inst_.VBICsubsSINode) - v(inst_.VBICbaseBPNode));

    const double delvbei = Vbei - s[inst_.VBICvbei];
    const double delvbex = Vbex - s[inst_.VBICvbex];
    const double delvbci = Vbci - s[inst_.VBICvbci];
    const double delvbcx = Vbcx - s[inst_.VBICvbcx];
    const double delvbep = Vbep - s[inst_.VBICvbep];
    const double delvrci = Vrci - s[inst_.VBICvrci];
    const double delvrbi = Vrbi - s[inst_.VBICvrbi];
    const double delvrbp = Vrbp - s[inst_.VBICvrbp];
    const double delvbcp = Vbcp - s[inst_.VBICvbcp];

    const double hats[] = {
        s[inst_.VBICibe] + s[inst_.VBICibe_Vbei] * delvbei,
        s[inst_.VBICibex] + s[inst_.VBICibex_Vbex] * delvbex,
        s[inst_.VBICiciei] + s[inst_.VBICiciei_Vbei] * delvbei +
            s[inst_.VBICiciei_Vbci] * delvbci,
        s[inst_.VBICibc] + s[inst_.VBICibc_Vbei] * delvbei +
            s[inst_.VBICibc_Vbci] * delvbci,
        s[inst_.VBICibep] + s[inst_.VBICibep_Vbep] * delvbep,
        s[inst_.VBICirci] + s[inst_.VBICirci_Vrci] * delvrci +
            s[inst_.VBICirci_Vbcx] * delvbcx + s[inst_.VBICirci_Vbci] * delvbci,
        s[inst_.VBICirbi] + s[inst_.VBICirbi_Vrbi] * delvrbi +
            s[inst_.VBICirbi_Vbei] * delvbei + s[inst_.VBICirbi_Vbci] * delvbci,
        s[inst_.VBICirbp] + s[inst_.VBICirbp_Vrbp] * delvrbp +
            s[inst_.VBICirbp_Vbep] * delvbep + s[inst_.VBICirbp_Vbci] * delvbci,
        s[inst_.VBICibcp] + s[inst_.VBICibcp_Vbcp] * delvbcp,
        s[inst_.VBICiccp] + s[inst_.VBICiccp_Vbep] * delvbep +
            s[inst_.VBICiccp_Vbci] * delvbci + s[inst_.VBICiccp_Vbcp] * delvbcp,
    };
    const double currents[] = {
        s[inst_.VBICibe], s[inst_.VBICibex], s[inst_.VBICiciei], s[inst_.VBICibc],
        s[inst_.VBICibep], s[inst_.VBICirci], s[inst_.VBICirbi], s[inst_.VBICirbp],
        s[inst_.VBICibcp], s[inst_.VBICiccp],
    };
    for (int i = 0; i < 10; ++i) {
        const double tol = opts.reltol *
            std::max(std::abs(hats[i]), std::abs(currents[i])) + opts.abstol;
        if (std::abs(hats[i] - currents[i]) > tol) return false;
    }
    return true;
}

bool VBICDevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic — Initial conditions for VBE and VCE
// ---------------------------------------------------------------------------
void VBICDevice::set_ic(double vbe, bool vbe_given,
                        double vce, bool vce_given) {
    if (vbe_given) { inst_.VBICicVBE = vbe; inst_.VBICicVBEGiven = 1; }
    if (vce_given) { inst_.VBICicVCE = vce; inst_.VBICicVCEGiven = 1; }
}

// ---------------------------------------------------------------------------
// ac_stamp — ngspice 47 vbicacld.c split into G (real part) and C (imaginary
// part divided by omega: the stored dQ/dV). The excess-phase and
// self-heating stamps are included when vbicsetup.c enabled them.
// ---------------------------------------------------------------------------
void VBICDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                            NumericMatrix& G, NumericMatrix& C) {
    auto& here = inst_;
    if (!state0_ || state_base_ < 0) return;
    const double* s = state0_;

    const double Ibe_Vbei   = s[here.VBICibe_Vbei];
    const double Ibex_Vbex  = s[here.VBICibex_Vbex];
    const double Iciei_Vbei = s[here.VBICiciei_Vbei];
    const double Iciei_Vbci = s[here.VBICiciei_Vbci];
    const double Iciei_Vrth = s[here.VBICiciei_Vrth];
    const double Iciei_Vxf2 = s[here.VBICiciei_Vxf2];
    const double Ibc_Vbci   = s[here.VBICibc_Vbci];
    const double Ibc_Vbei   = s[here.VBICibc_Vbei];
    const double Ibep_Vbep  = s[here.VBICibep_Vbep];
    const double Irci_Vrci  = s[here.VBICirci_Vrci];
    const double Irci_Vbci  = s[here.VBICirci_Vbci];
    const double Irci_Vbcx  = s[here.VBICirci_Vbcx];
    const double Irbi_Vrbi  = s[here.VBICirbi_Vrbi];
    const double Irbi_Vbei  = s[here.VBICirbi_Vbei];
    const double Irbi_Vbci  = s[here.VBICirbi_Vbci];
    const double Irbp_Vrbp  = s[here.VBICirbp_Vrbp];
    const double Irbp_Vbep  = s[here.VBICirbp_Vbep];
    const double Irbp_Vbci  = s[here.VBICirbp_Vbci];
    const double Ibcp_Vbcp  = s[here.VBICibcp_Vbcp];
    const double Iccp_Vbep  = s[here.VBICiccp_Vbep];
    const double Iccp_Vbci  = s[here.VBICiccp_Vbci];
    const double Iccp_Vbcp  = s[here.VBICiccp_Vbcp];
    const double Ircx_Vrcx  = s[here.VBICircx_Vrcx];
    const double Irbx_Vrbx  = s[here.VBICirbx_Vrbx];
    const double Irs_Vrs    = s[here.VBICirs_Vrs];
    const double Ire_Vre    = s[here.VBICire_Vre];

    const double Ixf1_Vbei  = s[here.VBICixf1_Vbei];
    const double Ixf1_Vbci  = s[here.VBICixf1_Vbci];
    const double Ixf1_Vxf1  = s[here.VBICixf1_Vxf1];
    const double Ixf1_Vxf2  = s[here.VBICixf1_Vxf2];
    const double Ixf1_Vrth  = s[here.VBICixf1_Vrth];
    const double Ixf2_Vxf1  = s[here.VBICixf2_Vxf1];
    const double Ixf2_Vxf2  = s[here.VBICixf2_Vxf2];

    // --- The real part ---
    // Ibe
    G.add(here.VBICbaseBIBaseBIPtr,  Ibe_Vbei);
    G.add(here.VBICbaseBIEmitEIPtr, -Ibe_Vbei);
    G.add(here.VBICemitEIBaseBIPtr, -Ibe_Vbei);
    G.add(here.VBICemitEIEmitEIPtr,  Ibe_Vbei);
    // Ibex
    G.add(here.VBICbaseBXBaseBXPtr,  Ibex_Vbex);
    G.add(here.VBICbaseBXEmitEIPtr, -Ibex_Vbex);
    G.add(here.VBICemitEIBaseBXPtr, -Ibex_Vbex);
    G.add(here.VBICemitEIEmitEIPtr,  Ibex_Vbex);
    // Iciei
    G.add(here.VBICcollCIBaseBIPtr,  Iciei_Vbei);
    G.add(here.VBICcollCIEmitEIPtr, -Iciei_Vbei);
    G.add(here.VBICcollCIBaseBIPtr,  Iciei_Vbci);
    G.add(here.VBICcollCICollCIPtr, -Iciei_Vbci);
    G.add(here.VBICemitEIBaseBIPtr, -Iciei_Vbei);
    G.add(here.VBICemitEIEmitEIPtr,  Iciei_Vbei);
    G.add(here.VBICemitEIBaseBIPtr, -Iciei_Vbci);
    G.add(here.VBICemitEICollCIPtr,  Iciei_Vbci);
    if (here.VBIC_excessPhase) {
        G.add(here.VBICcollCIXf2Ptr,  Iciei_Vxf2);
        G.add(here.VBICemitEIXf2Ptr, -Iciei_Vxf2);
    }
    // Ibc
    G.add(here.VBICbaseBIBaseBIPtr,  Ibc_Vbci);
    G.add(here.VBICbaseBICollCIPtr, -Ibc_Vbci);
    G.add(here.VBICbaseBIBaseBIPtr,  Ibc_Vbei);
    G.add(here.VBICbaseBIEmitEIPtr, -Ibc_Vbei);
    G.add(here.VBICcollCIBaseBIPtr, -Ibc_Vbci);
    G.add(here.VBICcollCICollCIPtr,  Ibc_Vbci);
    G.add(here.VBICcollCIBaseBIPtr, -Ibc_Vbei);
    G.add(here.VBICcollCIEmitEIPtr,  Ibc_Vbei);
    // Ibep
    G.add(here.VBICbaseBXBaseBXPtr,  Ibep_Vbep);
    G.add(here.VBICbaseBXBaseBPPtr, -Ibep_Vbep);
    G.add(here.VBICbaseBPBaseBXPtr, -Ibep_Vbep);
    G.add(here.VBICbaseBPBaseBPPtr,  Ibep_Vbep);
    // Rcx
    G.add(here.VBICcollCollPtr,      Ircx_Vrcx);
    G.add(here.VBICcollCXCollCXPtr,  Ircx_Vrcx);
    G.add(here.VBICcollCXCollPtr,   -Ircx_Vrcx);
    G.add(here.VBICcollCollCXPtr,   -Ircx_Vrcx);
    // Rci
    G.add(here.VBICcollCXCollCXPtr,  Irci_Vrci);
    G.add(here.VBICcollCXCollCIPtr, -Irci_Vrci);
    G.add(here.VBICcollCXBaseBIPtr,  Irci_Vbci);
    G.add(here.VBICcollCXCollCIPtr, -Irci_Vbci);
    G.add(here.VBICcollCXBaseBIPtr,  Irci_Vbcx);
    G.add(here.VBICcollCXCollCXPtr, -Irci_Vbcx);
    G.add(here.VBICcollCICollCXPtr, -Irci_Vrci);
    G.add(here.VBICcollCICollCIPtr,  Irci_Vrci);
    G.add(here.VBICcollCIBaseBIPtr, -Irci_Vbci);
    G.add(here.VBICcollCICollCIPtr,  Irci_Vbci);
    G.add(here.VBICcollCIBaseBIPtr, -Irci_Vbcx);
    G.add(here.VBICcollCICollCXPtr,  Irci_Vbcx);
    // Rbx
    G.add(here.VBICbaseBasePtr,      Irbx_Vrbx);
    G.add(here.VBICbaseBXBaseBXPtr,  Irbx_Vrbx);
    G.add(here.VBICbaseBXBasePtr,   -Irbx_Vrbx);
    G.add(here.VBICbaseBaseBXPtr,   -Irbx_Vrbx);
    // Rbi
    G.add(here.VBICbaseBXBaseBXPtr,  Irbi_Vrbi);
    G.add(here.VBICbaseBXBaseBIPtr, -Irbi_Vrbi);
    G.add(here.VBICbaseBXBaseBIPtr,  Irbi_Vbei);
    G.add(here.VBICbaseBXEmitEIPtr, -Irbi_Vbei);
    G.add(here.VBICbaseBXBaseBIPtr,  Irbi_Vbci);
    G.add(here.VBICbaseBXCollCIPtr, -Irbi_Vbci);
    G.add(here.VBICbaseBIBaseBXPtr, -Irbi_Vrbi);
    G.add(here.VBICbaseBIBaseBIPtr,  Irbi_Vrbi);
    G.add(here.VBICbaseBIBaseBIPtr, -Irbi_Vbei);
    G.add(here.VBICbaseBIEmitEIPtr,  Irbi_Vbei);
    G.add(here.VBICbaseBIBaseBIPtr, -Irbi_Vbci);
    G.add(here.VBICbaseBICollCIPtr,  Irbi_Vbci);
    // Re
    G.add(here.VBICemitEmitPtr,      Ire_Vre);
    G.add(here.VBICemitEIEmitEIPtr,  Ire_Vre);
    G.add(here.VBICemitEIEmitPtr,   -Ire_Vre);
    G.add(here.VBICemitEmitEIPtr,   -Ire_Vre);
    // Rbp
    G.add(here.VBICbaseBPBaseBPPtr,  Irbp_Vrbp);
    G.add(here.VBICbaseBPCollCXPtr, -Irbp_Vrbp);
    G.add(here.VBICbaseBPBaseBXPtr,  Irbp_Vbep);
    G.add(here.VBICbaseBPBaseBPPtr, -Irbp_Vbep);
    G.add(here.VBICbaseBPBaseBIPtr,  Irbp_Vbci);
    G.add(here.VBICbaseBPCollCIPtr, -Irbp_Vbci);
    G.add(here.VBICcollCXBaseBPPtr, -Irbp_Vrbp);
    G.add(here.VBICcollCXCollCXPtr,  Irbp_Vrbp);
    G.add(here.VBICcollCXBaseBXPtr, -Irbp_Vbep);
    G.add(here.VBICcollCXBaseBPPtr,  Irbp_Vbep);
    G.add(here.VBICcollCXBaseBIPtr, -Irbp_Vbci);
    G.add(here.VBICcollCXCollCIPtr,  Irbp_Vbci);
    // Ibcp
    G.add(here.VBICsubsSISubsSIPtr,  Ibcp_Vbcp);
    G.add(here.VBICsubsSIBaseBPPtr, -Ibcp_Vbcp);
    G.add(here.VBICbaseBPSubsSIPtr, -Ibcp_Vbcp);
    G.add(here.VBICbaseBPBaseBPPtr,  Ibcp_Vbcp);
    // Iccp
    G.add(here.VBICbaseBXBaseBXPtr,  Iccp_Vbep);
    G.add(here.VBICbaseBXBaseBPPtr, -Iccp_Vbep);
    G.add(here.VBICbaseBXBaseBIPtr,  Iccp_Vbci);
    G.add(here.VBICbaseBXCollCIPtr, -Iccp_Vbci);
    G.add(here.VBICbaseBXSubsSIPtr,  Iccp_Vbcp);
    G.add(here.VBICbaseBXBaseBPPtr, -Iccp_Vbcp);
    G.add(here.VBICsubsSIBaseBXPtr, -Iccp_Vbep);
    G.add(here.VBICsubsSIBaseBPPtr,  Iccp_Vbep);
    G.add(here.VBICsubsSIBaseBIPtr, -Iccp_Vbci);
    G.add(here.VBICsubsSICollCIPtr,  Iccp_Vbci);
    G.add(here.VBICsubsSISubsSIPtr, -Iccp_Vbcp);
    G.add(here.VBICsubsSIBaseBPPtr,  Iccp_Vbcp);
    // Rs
    G.add(here.VBICsubsSubsPtr,      Irs_Vrs);
    G.add(here.VBICsubsSISubsSIPtr,  Irs_Vrs);
    G.add(here.VBICsubsSISubsPtr,   -Irs_Vrs);
    G.add(here.VBICsubsSubsSIPtr,   -Irs_Vrs);

    if (here.VBIC_excessPhase) {
        // Ixf1
        G.add(here.VBICxf1BaseBIPtr, +Ixf1_Vbei);
        G.add(here.VBICxf1EmitEIPtr, -Ixf1_Vbei);
        G.add(here.VBICxf1BaseBIPtr, +Ixf1_Vbci);
        G.add(here.VBICxf1CollCIPtr, -Ixf1_Vbci);
        G.add(here.VBICxf1Xf2Ptr,    +Ixf1_Vxf2);
        G.add(here.VBICxf1Xf1Ptr,    +Ixf1_Vxf1);
        // Ixf2
        G.add(here.VBICxf2Xf2Ptr,    +Ixf2_Vxf2);
        G.add(here.VBICxf2Xf1Ptr,    +Ixf2_Vxf1);
    }

    if (here.VBIC_selfheat) {
        // Ibe, Ibex, Iciei, Ibc, Ibep
        G.add(here.VBICbaseBItempPtr,  here.VBICibe_Vrth);
        G.add(here.VBICemitEItempPtr, -here.VBICibe_Vrth);
        G.add(here.VBICbaseBXtempPtr,  here.VBICibex_Vrth);
        G.add(here.VBICemitEItempPtr, -here.VBICibex_Vrth);
        G.add(here.VBICcollCItempPtr,  Iciei_Vrth);
        G.add(here.VBICemitEItempPtr, -Iciei_Vrth);
        G.add(here.VBICbaseBItempPtr,  here.VBICibc_Vrth);
        G.add(here.VBICcollCItempPtr, -here.VBICibc_Vrth);
        G.add(here.VBICbaseBXtempPtr,  here.VBICibep_Vrth);
        G.add(here.VBICbaseBPtempPtr, -here.VBICibep_Vrth);
        // Rcx, Irci, Rbx, Irbi, Re, Irbp, Ibcp, Iccp, Rs
        G.add(here.VBICcollTempPtr,    here.VBICircx_Vrth);
        G.add(here.VBICcollCXtempPtr, -here.VBICircx_Vrth);
        G.add(here.VBICcollCXtempPtr,  here.VBICirci_Vrth);
        G.add(here.VBICcollCItempPtr, -here.VBICirci_Vrth);
        G.add(here.VBICbaseTempPtr,    here.VBICirbx_Vrth);
        G.add(here.VBICbaseBXtempPtr, -here.VBICirbx_Vrth);
        G.add(here.VBICbaseBXtempPtr,  here.VBICirbi_Vrth);
        G.add(here.VBICbaseBItempPtr, -here.VBICirbi_Vrth);
        G.add(here.VBICemitTempPtr,    here.VBICire_Vrth);
        G.add(here.VBICemitEItempPtr, -here.VBICire_Vrth);
        G.add(here.VBICbaseBPtempPtr,  here.VBICirbp_Vrth);
        G.add(here.VBICcollCXtempPtr, -here.VBICirbp_Vrth);
        G.add(here.VBICsubsSItempPtr,  here.VBICibcp_Vrth);
        G.add(here.VBICbaseBPtempPtr, -here.VBICibcp_Vrth);
        G.add(here.VBICbaseBXtempPtr,  here.VBICiccp_Vrth);
        G.add(here.VBICsubsSItempPtr, -here.VBICiccp_Vrth);
        G.add(here.VBICsubsTempPtr,    here.VBICirs_Vrth);
        G.add(here.VBICsubsSItempPtr, -here.VBICirs_Vrth);
        if (here.VBIC_excessPhase)
            G.add(here.VBICxf1TempPtr, Ixf1_Vrth);
        // Rth
        G.add(here.VBICtempTempPtr,  here.VBICirth_Vrth);
        // Ith
        G.add(here.VBICtempTempPtr,   -here.VBICith_Vrth);
        G.add(here.VBICtempBaseBIPtr, -here.VBICith_Vbei);
        G.add(here.VBICtempEmitEIPtr, +here.VBICith_Vbei);
        G.add(here.VBICtempBaseBIPtr, -here.VBICith_Vbci);
        G.add(here.VBICtempCollCIPtr, +here.VBICith_Vbci);
        G.add(here.VBICtempCollCIPtr, -here.VBICith_Vcei);
        G.add(here.VBICtempEmitEIPtr, +here.VBICith_Vcei);
        G.add(here.VBICtempBaseBXPtr, -here.VBICith_Vbex);
        G.add(here.VBICtempEmitEIPtr, +here.VBICith_Vbex);
        G.add(here.VBICtempBaseBXPtr, -here.VBICith_Vbep);
        G.add(here.VBICtempBaseBPPtr, +here.VBICith_Vbep);
        G.add(here.VBICtempSubsPtr,   -here.VBICith_Vbcp);
        G.add(here.VBICtempBaseBPPtr, +here.VBICith_Vbcp);
        G.add(here.VBICtempBaseBXPtr, -here.VBICith_Vcep);
        G.add(here.VBICtempSubsPtr,   +here.VBICith_Vcep);
        G.add(here.VBICtempCollCXPtr, -here.VBICith_Vrci);
        G.add(here.VBICtempCollCIPtr, +here.VBICith_Vrci);
        G.add(here.VBICtempBaseBIPtr, -here.VBICith_Vbcx);
        G.add(here.VBICtempCollCXPtr, +here.VBICith_Vbcx);
        G.add(here.VBICtempBaseBXPtr, -here.VBICith_Vrbi);
        G.add(here.VBICtempBaseBIPtr, +here.VBICith_Vrbi);
        G.add(here.VBICtempBaseBPPtr, -here.VBICith_Vrbp);
        G.add(here.VBICtempCollCXPtr, +here.VBICith_Vrbp);
        G.add(here.VBICtempCollPtr,   -here.VBICith_Vrcx);
        G.add(here.VBICtempCollCXPtr, +here.VBICith_Vrcx);
        G.add(here.VBICtempBasePtr,   -here.VBICith_Vrbx);
        G.add(here.VBICtempBaseBXPtr, +here.VBICith_Vrbx);
        G.add(here.VBICtempEmitPtr,   -here.VBICith_Vre);
        G.add(here.VBICtempEmitEIPtr, +here.VBICith_Vre);
        G.add(here.VBICtempSubsPtr,   -here.VBICith_Vrs);
        G.add(here.VBICtempSubsSIPtr, +here.VBICith_Vrs);
    }

    // --- The complex part (dQ/dV; the AC solver multiplies by omega) ---
    const double XQbe_Vbei  = s[here.VBICcqbe];
    const double XQbe_Vbci  = s[here.VBICcqbeci];
    const double XQbex_Vbex = s[here.VBICcqbex];
    const double XQbc_Vbci  = s[here.VBICcqbc];
    const double XQbcx_Vbcx = s[here.VBICcqbcx];
    const double XQbep_Vbep = s[here.VBICcqbep];
    const double XQbep_Vbci = s[here.VBICcqbepci];
    const double XQbcp_Vbcp = s[here.VBICcqbcp];
    const double XQbeo_Vbe  = s[here.VBICcqbeo];
    const double XQbco_Vbc  = s[here.VBICcqbco];
    const double XQxf1_Vxf1 = s[here.VBICcqxf1];
    const double XQxf2_Vxf2 = s[here.VBICcqxf2];
    // Qbe
    C.add(here.VBICbaseBIBaseBIPtr,  XQbe_Vbei);
    C.add(here.VBICbaseBIEmitEIPtr, -XQbe_Vbei);
    C.add(here.VBICbaseBIBaseBIPtr,  XQbe_Vbci);
    C.add(here.VBICbaseBICollCIPtr, -XQbe_Vbci);
    C.add(here.VBICemitEIBaseBIPtr, -XQbe_Vbei);
    C.add(here.VBICemitEIEmitEIPtr,  XQbe_Vbei);
    C.add(here.VBICemitEIBaseBIPtr, -XQbe_Vbci);
    C.add(here.VBICemitEICollCIPtr,  XQbe_Vbci);
    // Qbex
    C.add(here.VBICbaseBXBaseBXPtr,  XQbex_Vbex);
    C.add(here.VBICbaseBXEmitEIPtr, -XQbex_Vbex);
    C.add(here.VBICemitEIBaseBXPtr, -XQbex_Vbex);
    C.add(here.VBICemitEIEmitEIPtr,  XQbex_Vbex);
    // Qbc
    C.add(here.VBICbaseBIBaseBIPtr,  XQbc_Vbci);
    C.add(here.VBICbaseBICollCIPtr, -XQbc_Vbci);
    C.add(here.VBICcollCIBaseBIPtr, -XQbc_Vbci);
    C.add(here.VBICcollCICollCIPtr,  XQbc_Vbci);
    // Qbcx
    C.add(here.VBICbaseBIBaseBIPtr,  XQbcx_Vbcx);
    C.add(here.VBICbaseBICollCXPtr, -XQbcx_Vbcx);
    C.add(here.VBICcollCXBaseBIPtr, -XQbcx_Vbcx);
    C.add(here.VBICcollCXCollCXPtr,  XQbcx_Vbcx);
    // Qbep
    C.add(here.VBICbaseBXBaseBXPtr,  XQbep_Vbep);
    C.add(here.VBICbaseBXBaseBPPtr, -XQbep_Vbep);
    C.add(here.VBICbaseBXBaseBIPtr,  XQbep_Vbci);
    C.add(here.VBICbaseBXCollCIPtr, -XQbep_Vbci);
    C.add(here.VBICbaseBPBaseBXPtr, -XQbep_Vbep);
    C.add(here.VBICbaseBPBaseBPPtr,  XQbep_Vbep);
    C.add(here.VBICbaseBPBaseBIPtr, -XQbep_Vbci);
    C.add(here.VBICbaseBPCollCIPtr,  XQbep_Vbci);
    // Qbcp
    C.add(here.VBICsubsSISubsSIPtr,  XQbcp_Vbcp);
    C.add(here.VBICsubsSIBaseBPPtr, -XQbcp_Vbcp);
    C.add(here.VBICbaseBPSubsSIPtr, -XQbcp_Vbcp);
    C.add(here.VBICbaseBPBaseBPPtr,  XQbcp_Vbcp);
    // Qbeo (B-E overlap)
    C.add(here.VBICbaseBasePtr,  XQbeo_Vbe);
    C.add(here.VBICemitEmitPtr,  XQbeo_Vbe);
    C.add(here.VBICbaseEmitPtr, -XQbeo_Vbe);
    C.add(here.VBICemitBasePtr, -XQbeo_Vbe);
    // Qbco (B-C overlap)
    C.add(here.VBICbaseBasePtr,  XQbco_Vbc);
    C.add(here.VBICcollCollPtr,  XQbco_Vbc);
    C.add(here.VBICbaseCollPtr, -XQbco_Vbc);
    C.add(here.VBICcollBasePtr, -XQbco_Vbc);

    if (here.VBIC_excessPhase) {
        C.add(here.VBICxf1Xf1Ptr, +XQxf1_Vxf1);
        C.add(here.VBICxf2Xf2Ptr, +XQxf2_Vxf2);
    }

    if (here.VBIC_selfheat) {
        C.add(here.VBICtempTempPtr,    here.VBICcapcth);
        C.add(here.VBICbaseBItempPtr,  here.VBICcapqbeth);
        C.add(here.VBICemitEItempPtr, -here.VBICcapqbeth);
        C.add(here.VBICbaseBXtempPtr,  here.VBICcapqbexth);
        C.add(here.VBICemitEItempPtr, -here.VBICcapqbexth);
        C.add(here.VBICbaseBItempPtr,  here.VBICcapqbcth);
        C.add(here.VBICcollCItempPtr, -here.VBICcapqbcth);
        C.add(here.VBICbaseBItempPtr,  here.VBICcapqbcxth);
        C.add(here.VBICcollCXtempPtr, -here.VBICcapqbcxth);
        C.add(here.VBICbaseBXtempPtr,  here.VBICcapqbepth);
        C.add(here.VBICbaseBPtempPtr, -here.VBICcapqbepth);
        C.add(here.VBICsubsSItempPtr,  here.VBICcapqbcpth);
        C.add(here.VBICbaseBPtempPtr, -here.VBICcapqbcpth);
    }
}

// ---------------------------------------------------------------------------
// compute_trunc — ngspice 47 vbictrunc.c
// ---------------------------------------------------------------------------
double VBICDevice::compute_trunc(const IntegratorCtx& ctx,
                              const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    const int charges[] = {
        inst_.VBICqbe, inst_.VBICqbex, inst_.VBICqbc, inst_.VBICqbcx,
        inst_.VBICqbep, inst_.VBICqbeo, inst_.VBICqbco, inst_.VBICqbcp,
    };
    for (int q : charges)
        ckt_terr(q, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 vbicask.c. The state values are already scaled
// by AREA*M in the load, so no multiplier is applied here. Keywords resolve
// as parmlookup does: the first IF_ASK entry of VBICpTable wins.
// ---------------------------------------------------------------------------
std::optional<double>
VBICDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);

    if (key == "area")  return inst_.VBICarea;
    if (key == "off")   return static_cast<double>(inst_.VBICoff);
    if (key == "icvbe") return inst_.VBICicVBE;
    if (key == "icvce") return inst_.VBICicVCE;
    if (key == "temp")  return inst_.VBICtemp - 273.15;  // CONSTCtoK
    if (key == "m")     return inst_.VBICm;
    if (key == "p" || key == "power") return std::abs(inst_.VBICpower);
    if (key == "cbe")   return inst_.VBICcapbe;
    if (key == "cbex")  return inst_.VBICcapbex;
    if (key == "cbc")   return inst_.VBICcapbc;
    if (key == "cbcx")  return inst_.VBICcapbcx;
    if (key == "cbep")  return inst_.VBICcapbep;
    if (key == "cbcp")  return inst_.VBICcapbcp;

    if (!state0_ || state_base_ < 0 || !model_) return std::nullopt;
    const double* s = state0_;
    const double type = static_cast<double>(model_->VBICtype);
    const double ic = type * (s[inst_.VBICiciei] - s[inst_.VBICiccp] - s[inst_.VBICibc]);
    const double ib = type * (s[inst_.VBICibe] + s[inst_.VBICibc] + s[inst_.VBICibex] +
                              s[inst_.VBICibep] + s[inst_.VBICiccp]);
    if (key == "vbe") return s[inst_.VBICvbei];
    if (key == "vbc") return s[inst_.VBICvbci];
    if (key == "ic")  return ic;
    if (key == "ib")  return ib;
    if (key == "ie")
        return type * (-s[inst_.VBICibe] - s[inst_.VBICibex] - s[inst_.VBICiciei]);
    if (key == "is")  return type * (s[inst_.VBICiccp] - s[inst_.VBICibcp]);
    if (key == "beta" || key == "betad") return ib != 0.0 ? ic / ib : 0.0;
    if (key == "gm")  return s[inst_.VBICiciei_Vbei];
    if (key == "go")  return s[inst_.VBICiciei_Vbci];
    if (key == "gpi") return s[inst_.VBICibe_Vbei];
    if (key == "gmu") return s[inst_.VBICibc_Vbci];
    if (key == "gx")  return s[inst_.VBICirbi_Vrbi];
    if (key == "qbe") return s[inst_.VBICqbe];
    if (key == "qbc") return s[inst_.VBICqbc];
    return std::nullopt;
}

std::optional<double> VBICDevice::junction_state(std::string_view key) const {
    if (!state0_ || state_base_ < 0) return std::nullopt;
    if (key == "vbei") return state0_[inst_.VBICvbei];
    if (key == "vbci") return state0_[inst_.VBICvbci];
    if (key == "vbcx") return state0_[inst_.VBICvbcx];
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 vbicnoise.c: thermal noise of the seven series
// resistances at the instance temperature (NevalSrcInstanceTemp), shot noise
// of Iciei, Ibe, Ibep and Iccp (NevalSrc) and flicker noise
// M*KF*|I/M|^AF/f^BF of Ibe and Ibep. The state currents and conductances
// already include AREA*M.
//
// Two ngspice 47 defects are not copied (docs/vbic-compatibility.md):
//  * vbicnoise.c places the RBP thermal source between emitEI and emit, the
//    nodes of RE. Rbp is stamped between baseBP and collCX (vbicload.c,
//    vbicacld.c), so the source is placed there.
//  * The VBICTOTNOIZ density omits the RS and ICCP sources while the
//    integrated noise includes them; neospice sums every source in both.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> VBICDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double N_MINLOG = 1e-38;
    std::vector<NoiseSource> sources;
    const double* s = state0_;

    const int32_t coll_node   = ucb_to_neo(inst_.VBICcollNode);
    const int32_t base_node   = ucb_to_neo(inst_.VBICbaseNode);
    const int32_t emit_node   = ucb_to_neo(inst_.VBICemitNode);
    const int32_t subs_node   = ucb_to_neo(inst_.VBICsubsNode);
    const int32_t collCX_node = ucb_to_neo(inst_.VBICcollCXNode);
    const int32_t collCI_node = ucb_to_neo(inst_.VBICcollCINode);
    const int32_t baseBX_node = ucb_to_neo(inst_.VBICbaseBXNode);
    const int32_t baseBI_node = ucb_to_neo(inst_.VBICbaseBINode);
    const int32_t baseBP_node = ucb_to_neo(inst_.VBICbaseBPNode);
    const int32_t emitEI_node = ucb_to_neo(inst_.VBICemitEINode);
    const int32_t subsSI_node = ucb_to_neo(inst_.VBICsubsSINode);

    const double dtemp = inst_.VBICtempGiven ? inst_.VBICtemp - sim_temp()
                                             : inst_.VBICdtemp;
    const double four_kt = 4.0 * BOLTZMANN * (sim_temp() + dtemp);
    const double m = inst_.VBICm;

    // Thermal noise of the series resistances.
    sources.push_back({collCX_node, coll_node,   four_kt * s[inst_.VBICircx_Vrcx]});
    sources.push_back({collCX_node, collCI_node, four_kt * s[inst_.VBICirci_Vrci]});
    sources.push_back({baseBX_node, base_node,   four_kt * s[inst_.VBICirbx_Vrbx]});
    sources.push_back({baseBX_node, baseBI_node, four_kt * s[inst_.VBICirbi_Vrbi]});
    sources.push_back({emitEI_node, emit_node,   four_kt * s[inst_.VBICire_Vre]});
    sources.push_back({baseBP_node, collCX_node, four_kt * s[inst_.VBICirbp_Vrbp]});
    sources.push_back({subsSI_node, subs_node,   four_kt * s[inst_.VBICirs_Vrs]});

    // Shot noise.
    sources.push_back({collCI_node, emitEI_node, 2.0 * CHARGE_Q * std::abs(s[inst_.VBICiciei])});
    sources.push_back({baseBI_node, emitEI_node, 2.0 * CHARGE_Q * std::abs(s[inst_.VBICibe])});
    sources.push_back({baseBX_node, baseBP_node, 2.0 * CHARGE_Q * std::abs(s[inst_.VBICibep])});
    sources.push_back({baseBX_node, subsSI_node, 2.0 * CHARGE_Q * std::abs(s[inst_.VBICiccp])});

    // Flicker noise.
    const double KF = model_->VBICfNcoef;
    const double AF = model_->VBICfNexpA;
    const double BF = model_->VBICfNexpB;
    auto flicker = [&](double current) {
        return m * KF * std::exp(AF * std::log(std::max(std::abs(current / m), N_MINLOG))) /
               std::pow(freq, BF);
    };
    sources.push_back({baseBI_node, emitEI_node, flicker(s[inst_.VBICibe])});
    sources.push_back({baseBX_node, baseBP_node, flicker(s[inst_.VBICibep])});

    return sources;
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (VBICgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void VBICDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(VBIC);
    VBICgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(VBIC);
}

} // namespace neospice
