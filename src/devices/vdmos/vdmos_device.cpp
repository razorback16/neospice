#include "devices/vdmos/vdmos_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ckt_terr.hpp"
#include "devices/ucb_ac_matrix.hpp"
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>

// Forward declarations for translated UCB functions.
namespace neospice::vdmos {
    int VDMOSsetup(Shim::Matrix*, VDMOSModel*, Shim::Ckt*, int*);
    int VDMOStemp(VDMOSModel*, Shim::Ckt*);
    int VDMOSload(VDMOSModel*, Shim::Ckt*);
}

namespace neospice::vdmos {
    int VDMOSgetic(VDMOSModel*, Shim::Ckt*);
}

namespace neospice::vdmos {
    int VDMOSacLoad(VDMOSModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::vdmos;

// ---------------------------------------------------------------------------
// VDMOSModelCard destructor
// ---------------------------------------------------------------------------
VDMOSModelCard::~VDMOSModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<VDMOSDevice>
VDMOSDevice::make(std::string name,
        int32_t n_d, int32_t n_g, int32_t n_s,
        std::optional<int32_t> n_tj, std::optional<int32_t> n_tc,
        const Geom& geom, VDMOSModelCard& shared_card) {
    std::unique_ptr<VDMOSDevice> dev(new VDMOSDevice(std::move(name)));
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.VDMOSname = dev->name().c_str();
    inst.VDMOSmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.VDMOSdNode = neo_to_ucb(n_d);
    inst.VDMOSgNode = neo_to_ucb(n_g);
    inst.VDMOSsNode = neo_to_ucb(n_s);
    // INP2M leaves -1 for a node the card does not name.
    inst.VDMOStempNode = n_tj ? neo_to_ucb(*n_tj) : -1;
    inst.VDMOStcaseNode = n_tc ? neo_to_ucb(*n_tc) : -1;

    // Geometry.
    inst.VDMOSm = geom.M;
    inst.VDMOSmGiven = (geom.M != 1.0) ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.VDMOSnextInstance = shared_card.ucb.VDMOSinstances;
    shared_card.ucb.VDMOSinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_d, n_g, n_s, n_tj.value_or(GROUND_INTERNAL),
                      n_tc.value_or(GROUND_INTERNAL)}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void VDMOSDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(VDMOS);
            // vdmosset.c defaults TNOM from CKTnomTemp at setup time.
            c.CKTnomTemp = ckt.options.tnom;
            c.CKTepsmin = ckt.options.epsmin;
            int states = 0;
            int rc = VDMOSsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(VDMOS);
            return rc;
        },
        "VDMOSsetup", journal_, max_neo_node_);
    // vdmosset.c makes the branch of the ambient source with CKTmkCur.
    if (inst_.VDMOSvdevTbranch > 0) ckt.mark_current_variable(inst_.VDMOSvdevTbranch - 1);
    ghost_rhs_.clear();  // evaluate() lists the nodes again
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void VDMOSDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void VDMOSDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(VDMOSDdPtr);
    RESOLVE(VDMOSGgPtr);
    RESOLVE(VDMOSSsPtr);
    RESOLVE(VDMOSDPdpPtr);
    RESOLVE(VDMOSSPspPtr);
    RESOLVE(VDMOSDdpPtr);
    RESOLVE(VDMOSSspPtr);
    RESOLVE(VDMOSDPspPtr);
    RESOLVE(VDMOSDPdPtr);
    RESOLVE(VDMOSDPgPtr);
    RESOLVE(VDMOSSPgPtr);
    RESOLVE(VDMOSSPsPtr);
    RESOLVE(VDMOSSPdpPtr);
    RESOLVE(VDMOSGPgpPtr);
    RESOLVE(VDMOSGPdpPtr);
    RESOLVE(VDMOSGPspPtr);
    RESOLVE(VDMOSDPgpPtr);
    RESOLVE(VDMOSSPgpPtr);
    RESOLVE(VDMOSGgpPtr);
    RESOLVE(VDMOSGPgPtr);
    RESOLVE(VDMOSDsPtr);
    RESOLVE(VDMOSSdPtr);
    RESOLVE(VDIORPdPtr);
    RESOLVE(VDIODrpPtr);
    RESOLVE(VDIORPrpPtr);
    RESOLVE(VDIOSrpPtr);
    RESOLVE(VDIORPsPtr);
    RESOLVE(VDIOqpQpPtr);
    RESOLVE(VDIOqpPosPrimePtr);
    RESOLVE(VDIOqpNegPtr);
    RESOLVE(VDIOposPrimeQpPtr);
    RESOLVE(VDIOnegQpPtr);
    RESOLVE(VDMOSTemptempPtr);
    RESOLVE(VDMOSTempdpPtr);
    RESOLVE(VDMOSTempspPtr);
    RESOLVE(VDMOSTempgpPtr);
    RESOLVE(VDMOSGPtempPtr);
    RESOLVE(VDMOSDPtempPtr);
    RESOLVE(VDMOSSPtempPtr);
    RESOLVE(VDIOTempposPrimePtr);
    RESOLVE(VDMOSTempdPtr);
    RESOLVE(VDIOPosPrimetempPtr);
    RESOLVE(VDMOSDtempPtr);
    RESOLVE(VDMOSTempsPtr);
    RESOLVE(VDMOSStempPtr);
    RESOLVE(VDMOSTcasetcasePtr);
    RESOLVE(VDMOSTcasetempPtr);
    RESOLVE(VDMOSTemptcasePtr);
    RESOLVE(VDMOSTptpPtr);
    RESOLVE(VDMOSTptcasePtr);
    RESOLVE(VDMOSTcasetpPtr);
    RESOLVE(VDMOSDevTdevTPtr);
    RESOLVE(VDMOSDevTtpPtr);
    RESOLVE(VDMOSTpdevTPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void VDMOSDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.VDMOSstates = base;
}

// Sizes the ghost arrays and lists the distinct non-ground nodes of the
// instance (1-based), ascending.
void VDMOSDevice::bind_ghost_nodes(int n_ghost) {
    ghost_voltages_.assign(n_ghost, 0.0);
    ghost_rhs_.assign(n_ghost, 0.0);
    ghost_nodes_.clear();
    for (int n : {inst_.VDMOSdNode, inst_.VDMOSgNode, inst_.VDMOSsNode,
                  inst_.VDMOStempNode, inst_.VDMOStcaseNode,
                  inst_.VDMOSdNodePrime, inst_.VDMOSsNodePrime,
                  inst_.VDMOSgNodePrime, inst_.VDMOStNodePrime, inst_.VDMOSvdevTbranch,
                  inst_.VDIOposPrimeNode, inst_.VDIOqpNode})
        if (n > 0 && n < n_ghost) ghost_nodes_.push_back(n);
    std::sort(ghost_nodes_.begin(), ghost_nodes_.end());
    ghost_nodes_.erase(std::unique(ghost_nodes_.begin(), ghost_nodes_.end()),
                       ghost_nodes_.end());
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void VDMOSDevice::evaluate(const std::vector<double>& voltages,
                             NumericMatrix& mat,
                             std::span<double> rhs) {
    const int n_real = static_cast<int>(rhs.size());
    const int n_ghost = (max_neo_node_ >= 0 ? max_neo_node_ + 1 : 0) + 1;

    // The load reads and writes only this instance's nodes. Its contributions
    // are summed here and added to the right-hand side once per node, so the
    // private arrays stay; only the entries in use are cleared and copied.
    if (static_cast<int>(ghost_rhs_.size()) != n_ghost) bind_ghost_nodes(n_ghost);
    for (int32_t k : ghost_nodes_) {
        ghost_voltages_[k] = k - 1 < n_real ? voltages[k - 1] : 0.0;
        ghost_rhs_[k] = 0.0;
    }

    const IntegratorCtx* ic = tls_integrator_ctx;
    const SimOptions* sim_opts = (ic ? ic->options : nullptr);
    static const SimOptions fallback;
    if (!sim_opts) sim_opts = &fallback;

    // The integrator context and options are the same for every device of a
    // Newton load, so the first device of the load fills them in for all.
    static thread_local UcbLoadCkt<Shim::Ckt> load_ckt;
    Shim::Ckt& ckt = load_ckt.ckt;
    const OneBasedEvalArrays* arrays = tls_one_based_eval_arrays;
    if (load_ckt.starts_load(arrays ? arrays->load_id : 0)) {
        if (ic) {
            ckt.CKTmode  = ic->mode;
            ckt.CKTorder = ic->order;
            ckt.CKTintegrateMethod = ic->integrate_method;
            ckt.CKTdelta = ic->delta;
            for (int i = 0; i < 8; ++i) ckt.CKTag[i]       = ic->ag[i];
            for (int i = 0; i < 8; ++i) ckt.CKTdeltaOld[i] = ic->delta_old[i];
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
        ckt.CKTsrcFact = sim_opts->src_fact;
    }
    ckt.CKTnoncon  = 0;

    // State ring.
    ckt.CKTstate0 = state0_;
    ckt.CKTstate1 = state1_;
    ckt.CKTstate2 = state2_;

    // Ghost rhs / old-iterate pointers.
    ckt.CKTrhs    = ghost_rhs_.data();
    ckt.CKTrhsOld = ghost_voltages_.data();
    ckt.mat       = &mat;

    // First-call VDMOStemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = VDMOStemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("VDMOStemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    VDMOSInstance* saved_head      = model_->VDMOSinstances;
    VDMOSInstance* saved_next_inst = inst_.VDMOSnextInstance;
    VDMOSModel*    saved_next_mod  = model_->VDMOSnextModel;
    model_->VDMOSinstances  = &inst_;
    inst_.VDMOSnextInstance = nullptr;
    model_->VDMOSnextModel  = nullptr;
    int rc = VDMOSload(model_, &ckt);
    model_->VDMOSinstances  = saved_head;
    inst_.VDMOSnextInstance = saved_next_inst;
    model_->VDMOSnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("VDMOSload failed with rc=" + std::to_string(rc));
    }

    last_noncon_ = ckt.CKTnoncon;
    last_reltol_ = sim_opts->reltol;
    last_abstol_ = sim_opts->abstol;
    last_diode_converged_ = diode_conv_test(0.0);

    // Fold ghost rhs contributions back into the real rhs.
    for (int32_t k : ghost_nodes_) {
        if (k - 1 < n_real) rhs[k - 1] += ghost_rhs_[k];
    }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 VDMOSacLoad (vdmosacld.c), translated by tools/ngspice_migrate into
// vdmos_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// Every imaginary part in vdmosacld.c is a capacitance times omega.
//
// compute_thermal_derivatives() fills the temperature derivatives that the
// self-heating terms of VDMOSacLoad use: fourth-order central differences of
// the currents and conductances that VDMOSload computes in its MODEINITSMSIG
// pass. The derivatives that vdmosload.c forms for its Newton matrix leave out
// terms (docs/source-compatibility.md).
// ---------------------------------------------------------------------------
void VDMOSDevice::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(VDMOS);
    vdmos::VDMOSacLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(VDMOS);
}

void VDMOSDevice::compute_thermal_derivatives(const std::vector<double>& voltages,
                                              const NumericMatrix& pattern) {
    std::vector<double> state(state0_ + state_base_, state0_ + state_base_ + VDMOSnumStates);
    std::vector<double> nodes(static_cast<std::size_t>(max_neo_node_) + 2, 0.0);
    std::vector<double> rhs(nodes.size(), 0.0);
    for (std::size_t k = 1; k < nodes.size() && k <= voltages.size(); ++k)
        nodes[k] = voltages[k - 1];
    NumericMatrix scratch = pattern;  // takes the stamps of the loads below
    const double delTemp = state[inst_.VDMOSdelTemp - state_base_];

    Shim::Ckt ckt;
    ckt.CKTmode = 0x10 | 0x800;  // MODEDCOP | MODEINITSMSIG
    ckt.CKTorder = 1;
    // No other simulation option changes the temperature derivatives.
    const SimOptions defaults;
    ckt.CKTgmin = defaults.gmin;
    ckt.CKTabstol = defaults.abstol;
    ckt.CKTvoltTol = defaults.vntol;
    // VDMOStempUpdate iterates the breakdown voltage to this tolerance.
    ckt.CKTreltol = 1e-12;
    ckt.CKTstate0 = ckt.CKTstate1 = ckt.CKTstate2 = state.data();
    ckt.CKTrhs = rhs.data();
    ckt.CKTrhsOld = nodes.data();
    ckt.mat = &scratch;

    const int32_t base = inst_.VDMOSstates;
    inst_.VDMOSstates = 0;
    const auto load_at = [&](double temp) {
        state[inst_.VDMOSdelTemp] = temp;
        UCB_SPLICE_INSTANCE(VDMOS);
        VDMOSload(model_, &ckt);
        UCB_UNSPLICE_INSTANCE(VDMOS);
    };
    double dcd = 0.0, dgd = 0.0, dgs = 0.0, dgb = 0.0, didio = 0.0;
    central_difference([&](double offset, double weight) {
        load_at(delTemp + offset);
        dcd += weight * inst_.VDMOScd;
        dgd += weight * inst_.VDMOSdrainConductance;
        dgs += weight * inst_.VDMOSsourceConductance;
        dgb += weight * inst_.VDIOtConductance;
        didio += weight * inst_.VDIOsmsigCurrent;
    });
    // Leave the instance at its own temperature.
    ckt.CKTreltol = defaults.reltol;
    load_at(delTemp);
    inst_.VDMOSstates = base;

    inst_.VDMOSacVrd = nodes[inst_.VDMOSdNode] - nodes[inst_.VDMOSdNodePrime];
    inst_.VDMOSacVrs = nodes[inst_.VDMOSsNode] - nodes[inst_.VDMOSsNodePrime];
    inst_.VDMOSacVrb = nodes[inst_.VDMOSsNode] - nodes[inst_.VDIOposPrimeNode];
    inst_.VDMOSacdId_dT = dcd;
    inst_.VDMOSacdIrd_dT = inst_.VDMOSacVrd * dgd;
    inst_.VDMOSacdIrs_dT = inst_.VDMOSacVrs * dgs;
    inst_.VDMOSacdIrb_dT = inst_.VDMOSacVrb * dgb;
    inst_.VDMOSacdIdio_dT = didio;
}

void VDMOSDevice::ac_stamp(const std::vector<double>& voltages,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    if (self_heating()) compute_thermal_derivatives(voltages, G);
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// compute_trunc — ngspice 47 vdmostrun.c: gate charges, body-diode charge and,
// with soft reverse recovery, the qp-node charge.
// ---------------------------------------------------------------------------
double VDMOSDevice::compute_trunc(const IntegratorCtx& ctx,
                               const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0) return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_) return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(inst_.VDMOSqgs, states, ctx, opts, dt_min);
    ckt_terr(inst_.VDMOSqgd, states, ctx, opts, dt_min);
    ckt_terr(inst_.VDIOcapCharge, states, ctx, opts, dt_min);
    if (model_->VDIOsoftRevRecParam != 0 && inst_.VDIOtTransitTime != 0)
        ckt_terr(inst_.VDIOsrcapCharge, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// Convergence — ngspice 47 vdmosconv.c (called by CKTconvTest under NEWCONV
// once the node voltages have converged). The channel part reads the new
// solution (CKTrhs); the body-diode part reads the voltages the load used
// (CKTrhsOld), so it is evaluated right after the load.
// ---------------------------------------------------------------------------
namespace {

double vdmos_solution_value(const std::vector<double>& solution, int node) {
    if (node <= 0) return 0.0;
    const int idx = node - 1;
    if (idx >= static_cast<int>(solution.size())) return 0.0;
    return solution[idx];
}

double vdmos_rhs_value(const double* rhs, int size, int node) {
    if (!rhs || node <= 0 || node >= size) return 0.0;
    return rhs[node];
}

} // namespace

bool VDMOSDevice::diode_conv_test(double deldelTemp) const {
    if (!state0_ || !model_) return true;
    // The arrays of the last load hold CKTrhsOld.
    const double* rhs_old = ghost_voltages_.data();
    const int rhs_old_size = static_cast<int>(ghost_voltages_.size());
    const double vd = model_->VDMOStype *
        (vdmos_rhs_value(rhs_old, rhs_old_size, inst_.VDIOposPrimeNode) -
         vdmos_rhs_value(rhs_old, rhs_old_size, inst_.VDMOSdNode));
    const double delvd = vd - state0_[inst_.VDIOvoltage];
    const double cdhat = state0_[inst_.VDIOcurrent] + state0_[inst_.VDIOconduct] * delvd +
                         state0_[inst_.VDIOdIdio_dT] * deldelTemp;
    const double cd = state0_[inst_.VDIOcurrent];
    const double tol = last_reltol_ * std::max(std::abs(cdhat), std::abs(cd)) + last_abstol_;
    return !(std::abs(cdhat - cd) > tol);
}

bool VDMOSDevice::device_converged() const {
    return last_noncon_ == 0;
}

bool VDMOSDevice::device_converged(const std::vector<double>& solution) const {
    if (last_noncon_ != 0) return false;
    if (!state0_ || !model_) return true;

    const double type = static_cast<double>(model_->VDMOStype);
    const double vgs = type * (vdmos_solution_value(solution, inst_.VDMOSgNodePrime) -
                               vdmos_solution_value(solution, inst_.VDMOSsNodePrime));
    const double vds = type * (vdmos_solution_value(solution, inst_.VDMOSdNodePrime) -
                               vdmos_solution_value(solution, inst_.VDMOSsNodePrime));
    const double vgd = vgs - vds;
    const double vgdo = state0_[inst_.VDMOSvgs] - state0_[inst_.VDMOSvds];
    const double delvgs = vgs - state0_[inst_.VDMOSvgs];
    const double delvds = vds - state0_[inst_.VDMOSvds];
    const double delvgd = vgd - vgdo;

    const double deldelTemp =
        self_heating() ? vdmos_solution_value(solution, inst_.VDMOStempNode) -
                             state0_[inst_.VDMOSdelTemp]
                       : 0.0;

    const double cdhat = (inst_.VDMOSmode >= 0)
        ? inst_.VDMOScd - inst_.VDMOSgm * delvgs + inst_.VDMOSgds * delvds +
              inst_.VDMOSgmT * deldelTemp
        : inst_.VDMOScd - inst_.VDMOSgm * delvgd + inst_.VDMOSgds * delvds +
              inst_.VDMOSgmT * deldelTemp;
    const double tol = last_reltol_ * std::max(std::abs(cdhat), std::abs(inst_.VDMOScd)) +
                       last_abstol_;
    if (std::abs(cdhat - inst_.VDMOScd) >= tol) return false;
    if (self_heating()) return diode_conv_test(deldelTemp);
    return last_diode_converged_;
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 vdmosask.c. The instance multiplier is already
// folded into the device quantities, so nothing is rescaled here.
// ---------------------------------------------------------------------------
std::optional<double> VDMOSDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);

    if (state0_ && state_base_ >= 0) {
        const bool revrec = inst_.VDIOqpNode > 0 && inst_.VDIOtTransitTime != 0;
        if (key == "id" || key == "cd") return inst_.VDMOScd;
        if (key == "is")   return -inst_.VDMOScd;
        if (key == "ig")   return 0.0;
        if (key == "vgs")  return state0_[inst_.VDMOSvgs];
        if (key == "vds")  return state0_[inst_.VDMOSvds];
        if (key == "cgs")  return 2.0 * state0_[inst_.VDMOScapgs];
        if (key == "cgd")  return 2.0 * state0_[inst_.VDMOScapgd];
        if (key == "cds")  return inst_.VDIOcap;
        if (key == "idio") {
            double v = state0_[inst_.VDIOcurrent];
            if (revrec) v += inst_.VDIOqpGain * state0_[inst_.VDIOcqcsr];
            return v;
        }
        if (key == "qdio") {
            double v = state0_[inst_.VDIOcapCharge];
            if (revrec) v += inst_.VDIOqpGain * state0_[inst_.VDIOsrcapCharge];
            return v;
        }
        if (key == "qgs")  return state0_[inst_.VDMOSqgs];
        if (key == "cqgs") return state0_[inst_.VDMOScqgs];
        if (key == "qgd")  return state0_[inst_.VDMOSqgd];
        if (key == "cqgd") return state0_[inst_.VDMOScqgd];
        if (key == "gm")   return inst_.VDMOSgm;
        if (key == "gds")  return inst_.VDMOSgds;
        if (key == "von")  return inst_.VDMOSvon;
    }

    // Instance parameters.
    if (key == "m")        return inst_.VDMOSm;
    if (key == "temp")     return inst_.VDMOStemp - 273.15;
    if (key == "dtemp")    return inst_.VDMOSdtemp;
    if (key == "icvds")    return inst_.VDMOSicVDS;
    if (key == "icvgs")    return inst_.VDMOSicVGS;
    if (key == "thermal")  return static_cast<double>(inst_.VDMOSthermal);

    // Resistances are reported only when the internal node exists.
    if (key == "rs") {
        return (inst_.VDMOSsNodePrime != inst_.VDMOSsNode)
                   ? 1.0 / inst_.VDMOSsourceConductance : 0.0;
    }
    if (key == "rd") {
        return (inst_.VDMOSdNodePrime != inst_.VDMOSdNode)
                   ? 1.0 / inst_.VDMOSdrainConductance : 0.0;
    }

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 vdmosnoi.c (VDMOSnoise, N_CALC / N_DENS), in its
// generator order:
//
//   rd, rs: thermal noise of the series conductances (scaled by m in
//           VDMOStemp).
//   id:     channel thermal noise, 2/3 |gm|.
//   1/f:    KF |Id|^AF / (f Cox^2). Id is scaled by m.
//
// The thermal sources use the circuit temperature, not the instance TEMP or
// DTEMP, except with self-heating, where they use the solved junction
// temperature. The body diode and the gate resistance RG have no noise source
// in vdmosnoi.c, so they have none here.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> VDMOSDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double N_MINLOG = 1e-38;

    // Neospice node indices (ucb-1): -1 is ground.
    const int32_t d_node  = inst_.VDMOSdNode - 1;
    const int32_t s_node  = inst_.VDMOSsNode - 1;
    const int32_t dp_node = inst_.VDMOSdNodePrime - 1;
    const int32_t sp_node = inst_.VDMOSsNodePrime - 1;

    double coxSquared = model_->VDMOSoxideCapFactor == 0.0
                            ? 3.9 * 8.854214871e-12 / 1e-7
                            : model_->VDMOSoxideCapFactor;
    coxSquared *= coxSquared;

    const double tempRatioSH = (inst_.VDMOSthermal && model_->VDMOSrthjcGiven)
                                   ? inst_.VDMOSTempSH / sim_temp()
                                   : 1.0;
    const double four_kt = 4.0 * BOLTZMANN * sim_temp();
    const double flicker =
        model_->VDMOSfNcoef *
        std::exp(model_->VDMOSfNexp * std::log(std::max(std::abs(inst_.VDMOScd), N_MINLOG))) /
        (freq * coxSquared);

    return {
        {dp_node, d_node, four_kt * (inst_.VDMOSdrainConductance * tempRatioSH)},
        {sp_node, s_node, four_kt * (inst_.VDMOSsourceConductance * tempRatioSH)},
        {dp_node, sp_node, four_kt * ((2.0 / 3.0 * std::abs(inst_.VDMOSgm)) * tempRatioSH)},
        {dp_node, sp_node, flicker},
    };
}

bool VDMOSDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(vdmos::VDMOSpTable, vdmos::VDMOSpTSize, vdmos::VDMOSparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (VDMOSgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void VDMOSDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(VDMOS);
    VDMOSgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(VDMOS);
}

} // namespace neospice
