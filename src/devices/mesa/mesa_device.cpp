#include "devices/mesa/mesa_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_ac_matrix.hpp"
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
namespace neospice::mesa {
    int MESAsetup(Shim::Matrix*, MESAModel*, Shim::Ckt*, int*);
    int MESAtemp(MESAModel*, Shim::Ckt*);
    int MESAload(MESAModel*, Shim::Ckt*);
}

namespace neospice::mesa {
    int MESAgetic(MESAModel*, Shim::Ckt*);
}

namespace neospice::mesa {
    int MESAacLoad(MESAModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::mesa;

// ---------------------------------------------------------------------------
// MESAModelCard destructor
// ---------------------------------------------------------------------------
MESAModelCard::~MESAModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<MESADevice>
MESADevice::make(std::string name,
        int32_t n_drain, int32_t n_gate, int32_t n_source,
        const Geom& geom, MESAModelCard& shared_card) {
    std::unique_ptr<MESADevice> dev(new MESADevice(std::move(name)));
    dev->model_ = &shared_card.ucb;
    dev->ext_nodes_ = {n_drain, n_gate, n_source};

    auto& inst = dev->inst_;
    inst.MESAname = dev->name().c_str();
    inst.MESAmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.MESAdrainNode  = neo_to_ucb(n_drain);
    inst.MESAgateNode   = neo_to_ucb(n_gate);
    inst.MESAsourceNode = neo_to_ucb(n_source);

    // Geometry.
    inst.MESAlength      = geom.length;
    inst.MESAlengthGiven = geom.length_given ? 1 : 0;
    inst.MESAwidth       = geom.width;
    inst.MESAwidthGiven  = geom.width_given ? 1 : 0;
    inst.MESAm           = geom.m;
    inst.MESAmGiven      = geom.m_given ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.MESAnextInstance = shared_card.ucb.MESAinstances;
    shared_card.ucb.MESAinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_drain, n_gate, n_source}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void MESADevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            // MESAsetup sets the instance temperatures and the model's TF
            // from CKTtemp, the circuit temperature of the setup.
            c.CKTtemp = setup_temp_;
            UCB_SPLICE_INSTANCE(MESA);
            int states = 0;
            int rc = MESAsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(MESA);
            return rc;
        },
        "MESAsetup", journal_, max_neo_node_);
    setup_done_ = true;
}

// ---------------------------------------------------------------------------
// process_temperature — records the temperature of the circuit setup
// ---------------------------------------------------------------------------
void MESADevice::process_temperature(double sim_temp, double /*sim_tnom*/) {
    if (!setup_done_) setup_temp_ = sim_temp;
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void MESADevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void MESADevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(MESAdrainDrainPrimePtr);
    RESOLVE(MESAgatePrimeDrainPrimePtr);
    RESOLVE(MESAgatePrimeSourcePrimePtr);
    RESOLVE(MESAsourceSourcePrimePtr);
    RESOLVE(MESAdrainPrimeDrainPtr);
    RESOLVE(MESAdrainPrimeGatePrimePtr);
    RESOLVE(MESAdrainPrimeSourcePrimePtr);
    RESOLVE(MESAsourcePrimeGatePrimePtr);
    RESOLVE(MESAsourcePrimeSourcePtr);
    RESOLVE(MESAsourcePrimeDrainPrimePtr);
    RESOLVE(MESAdrainDrainPtr);
    RESOLVE(MESAgatePrimeGatePrimePtr);
    RESOLVE(MESAsourceSourcePtr);
    RESOLVE(MESAdrainPrimeDrainPrimePtr);
    RESOLVE(MESAsourcePrimeSourcePrimePtr);
    RESOLVE(MESAdrainPrmPrmDrainPrmPrmPtr);
    RESOLVE(MESAdrainPrmPrmDrainPrimePtr);
    RESOLVE(MESAdrainPrimeDrainPrmPrmPtr);
    RESOLVE(MESAdrainPrmPrmGatePrimePtr);
    RESOLVE(MESAgatePrimeDrainPrmPrmPtr);
    RESOLVE(MESAsourcePrmPrmSourcePrmPrmPtr);
    RESOLVE(MESAsourcePrmPrmSourcePrimePtr);
    RESOLVE(MESAsourcePrimeSourcePrmPrmPtr);
    RESOLVE(MESAsourcePrmPrmGatePrimePtr);
    RESOLVE(MESAgatePrimeSourcePrmPrmPtr);
    RESOLVE(MESAgateGatePtr);
    RESOLVE(MESAgateGatePrimePtr);
    RESOLVE(MESAgatePrimeGatePtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void MESADevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.MESAstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void MESADevice::evaluate(const std::vector<double>& voltages,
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

    // First-call MESAtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = MESAtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("MESAtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    MESAInstance* saved_head      = model_->MESAinstances;
    MESAInstance* saved_next_inst = inst_.MESAnextInstance;
    MESAModel*    saved_next_mod  = model_->MESAnextModel;
    model_->MESAinstances  = &inst_;
    inst_.MESAnextInstance = nullptr;
    model_->MESAnextModel  = nullptr;
    int rc = MESAload(model_, &ckt);
    model_->MESAinstances  = saved_head;
    inst_.MESAnextInstance = saved_next_inst;
    model_->MESAnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("MESAload failed with rc=" + std::to_string(rc));
    }

    // Capture the UCB convergence flag for device_converged().
    last_noncon_ = ckt.CKTnoncon;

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
bool MESADevice::device_converged() const {
    return last_noncon_ == 0;
}

// ---------------------------------------------------------------------------
// set_ic — Initial conditions for VDS and VGS
// ---------------------------------------------------------------------------
void MESADevice::set_ic(double vds, bool vds_given,
                         double vgs, bool vgs_given) {
    if (vds_given) { inst_.MESAicVDS = vds; inst_.MESAicVDSGiven = 1; }
    if (vgs_given) { inst_.MESAicVGS = vgs; inst_.MESAicVGSGiven = 1; }
}

// ---------------------------------------------------------------------------
// AC — ngspice 47 MESAacLoad (mesaacl.c), translated by tools/ngspice_migrate into
// mesa_acld.cpp. ac_stamp() runs it at omega = 1: real parts into G and
// imaginary parts into C (see devices/ucb_ac_matrix.hpp).
// With DELF != 0, mesaacl.c moves LAMBDA towards LAMBDAHF by
// 0.5*(1 + tanh((f - FL)/DELF)), which depends on frequency.
// ---------------------------------------------------------------------------
void MESADevice::run_ac_load(UcbAcMatrix& target, double omega) {
    Shim::Ckt ckt;
    ckt.CKTstate0 = state0_;
    ckt.CKTomega  = omega;
    ckt.acmat     = &target;
    UCB_SPLICE_INSTANCE(MESA);
    mesa::MESAacLoad(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(MESA);
}

void MESADevice::ac_stamp(const std::vector<double>& /*voltages*/,
                     NumericMatrix& G, NumericMatrix& C) {
    if (!state0_) return;
    ucb_ac_stamp_split(G, C,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — with DELF != 0 the output conductance of mesaacl.c depends on
// frequency. The base G + jwC holds the omega = 1 split of ac_stamp(); it is
// replaced by MESAacLoad at this omega.
// ---------------------------------------------------------------------------
bool MESADevice::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                          std::vector<std::complex<double>>& /*ac_rhs*/) {
    if (!state0_ || inst_.MESAdelf == 0.0) return false;
    ucb_ac_stamp_exact(omega, ax,
                       [this](UcbAcMatrix& target, double w) { run_ac_load(target, w); });
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — mesatrunc.c checks qgs and qgd.
// ---------------------------------------------------------------------------
double MESADevice::compute_trunc(const IntegratorCtx& ctx,
                                  const SimOptions& opts) const {
    // States checked by CKTterr in mesatrunc.c.
    if (ctx.order < 1 || ctx.delta <= 0.0) return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_) return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(state_base_ + 10, states, ctx, opts, dt_min);
    ckt_terr(state_base_ + 12, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// query_param — MESAask (mesaask.c)
// ---------------------------------------------------------------------------
std::optional<double>
MESADevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.MESAm;

    if (state0_ && state_base_ >= 0) {
        const int sb = inst_.MESAstate;
        if (key == "vgs")  return state0_[sb + 0];
        if (key == "vgd")  return state0_[sb + 1];
        if (key == "cg")   return state0_[sb + 2] * m;
        if (key == "cd")   return state0_[sb + 3] * m;
        if (key == "cgd")  return state0_[sb + 4] * m;
        if (key == "gm")   return state0_[sb + 6] * m;
        if (key == "gds")  return state0_[sb + 7] * m;
        if (key == "ggs")  return state0_[sb + 8] * m;
        if (key == "ggd")  return state0_[sb + 9] * m;
        if (key == "qgs")  return state0_[sb + 10] * m;
        if (key == "cqgs") return state0_[sb + 11] * m;
        if (key == "qgd")  return state0_[sb + 12] * m;
        if (key == "cqgd") return state0_[sb + 13] * m;
        if (key == "cs") {
            double v = -state0_[sb + 3];
            v -= state0_[sb + 2];
            return v * m;
        }
    }

    if (key == "l")      return inst_.MESAlength;
    if (key == "w")      return inst_.MESAwidth * m;
    if (key == "m")      return m;
    if (key == "icvds")  return inst_.MESAicVDS;
    if (key == "icvgs")  return inst_.MESAicVGS;
    if (key == "td")     return inst_.MESAtd - 273.15;
    if (key == "ts")     return inst_.MESAts - 273.15;
    if (key == "dtemp")  return inst_.MESAdtemp;

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — MESA has DEVnoise = NULL in ngspice (no noise sources)
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> MESADevice::noise_sources(
        double /*freq*/, const std::vector<double>& /*dc_solution*/) const {
    return {};
}

// ---------------------------------------------------------------------------
// set_instance_param -- ngspice 47 MESAparam through MESApTable
//
// INPdevParse looks the keyword up in MESApTable and calls MESAparam
// without checking IF_SET.
// ---------------------------------------------------------------------------
bool MESADevice::set_instance_param(std::string_view key, double value) {
    for (int i = 0; i < mesa::MESApTSize; ++i) {
        if (key != mesa::MESApTable[i].keyword) continue;
        Shim::IfValue v{};
        const int dtype = mesa::MESApTable[i].dataType & 0x1F;
        if (dtype & Shim::IF_REAL) v.rValue = value;
        else if (dtype & (Shim::IF_INTEGER | Shim::IF_FLAG)) v.iValue = static_cast<int>(value);
        else return false;
        return mesa::MESAparam(mesa::MESApTable[i].id, &v, &inst_, nullptr) == 0;
    }
    return false;
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (MESAgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void MESADevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(MESA);
    MESAgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(MESA);
}

} // namespace neospice
