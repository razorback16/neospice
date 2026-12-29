#include "devices/dio/dio_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"
#include "devices/frontend_scale.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::dio {
    int DIOsetup(Shim::Matrix*, DIOModel*, Shim::Ckt*, int*);
    int DIOtemp(DIOModel*, Shim::Ckt*);
    int DIOload(DIOModel*, Shim::Ckt*);
}

namespace neospice::dio {
    int DIOgetic(DIOModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::dio;

namespace {

double rhs_value(const double* rhs, int size, int node) {
    if (!rhs || node <= 0 || node >= size) return 0.0;
    return rhs[node];
}

} // namespace

// ---------------------------------------------------------------------------
// DIOModelCard destructor
// ---------------------------------------------------------------------------
DIOModelCard::~DIOModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<DIODevice>
DIODevice::make(std::string name,
        int32_t n_pos, int32_t n_neg,
        const Geom& geom, DIOModelCard& shared_card, std::optional<int32_t> n_tj) {
    std::unique_ptr<DIODevice> dev(new DIODevice(std::move(name)));
    dev->ext_nodes_ = {n_pos, n_neg};
    if (n_tj) dev->ext_nodes_.push_back(*n_tj);
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.DIOname = dev->name().c_str();
    inst.DIOmodPtr = dev->model_;

    // Node wiring (UCB convention).
    inst.DIOposNode = neo_to_ucb(n_pos);
    inst.DIOnegNode = neo_to_ucb(n_neg);

    // Geometry.
    inst.DIOarea = geom.area;
    inst.DIOareaGiven = geom.area_given ? 1 : 0;
    inst.DIOpj = geom.pj;
    inst.DIOpjGiven = geom.pj_given ? 1 : 0;
    inst.DIOw = geom.w;
    inst.DIOwGiven = geom.w_given ? 1 : 0;
    inst.DIOl = geom.l;
    inst.DIOlGiven = geom.l_given ? 1 : 0;
    inst.DIOm = geom.m;
    inst.DIOmGiven = geom.m_given ? 1 : 0;
    inst.DIOlengthMetal = geom.lm;
    inst.DIOlengthMetalGiven = geom.lm_given ? 1 : 0;
    inst.DIOlengthPoly = geom.lp;
    inst.DIOlengthPolyGiven = geom.lp_given ? 1 : 0;
    inst.DIOwidthMetal = geom.wm;
    inst.DIOwidthMetalGiven = geom.wm_given ? 1 : 0;
    inst.DIOwidthPoly = geom.wp;
    inst.DIOwidthPolyGiven = geom.wp_given ? 1 : 0;
    inst.DIOoff = geom.off ? 1 : 0;
    // INP2D leaves -1 for a node the card does not name.
    inst.DIOtempNode = n_tj ? neo_to_ucb(*n_tj) : -1;
    inst.DIOthermal = geom.thermal ? 1 : 0;
    if (geom.temp) {
        inst.DIOtemp = *geom.temp + 273.15;
        inst.DIOtempGiven = 1;
        dev->instance_temp_given_ = true;
    }
    if (geom.dtemp) {
        inst.DIOdtemp = *geom.dtemp;
        inst.DIOdtempGiven = 1;
        dev->instance_dtemp_given_ = true;
    }
    dev->card_ = &shared_card;

    // Thread onto the shared model's instance list.
    inst.DIOnextInstance = shared_card.ucb.DIOinstances;
    shared_card.ucb.DIOinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : dev->ext_nodes_) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void DIODevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this, &ckt](Shim::Matrix& m, Shim::Ckt& c) {
            // diosetup.c defaults TNOM from CKTnomTemp and gates the
            // compatibility-only diode_rser/diode_cj0 defaults.
            c.CKTnomTemp = ckt.options.tnom;
            c.CKTepsmin = ckt.options.epsmin;
            c.CKTpspiceCompat = ckt.options.pspice_compat;
            // diosetup.c reads the "scale" front-end variable.
            frontend_vars::ScopedFrontendScale scale_guard(ckt.options.scale_set, ckt.options.scale);
            UCB_SPLICE_INSTANCE(DIO);
            int states = 0;
            int rc = DIOsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(DIO);
            return rc;
        },
        "DIOsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void DIODevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void DIODevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(DIOposPosPrimePtr);
    RESOLVE(DIOnegPosPrimePtr);
    RESOLVE(DIOposPrimePosPtr);
    RESOLVE(DIOposPrimeNegPtr);
    RESOLVE(DIOposPosPtr);
    RESOLVE(DIOnegNegPtr);
    RESOLVE(DIOposPrimePosPrimePtr);
    RESOLVE(DIOposPosSwPrimePtr);
    RESOLVE(DIOnegPosSwPrimePtr);
    RESOLVE(DIOposSwPrimePosPtr);
    RESOLVE(DIOposSwPrimeNegPtr);
    RESOLVE(DIOposSwPrimePosSwPrimePtr);
    RESOLVE(DIOtempPosPtr);
    RESOLVE(DIOtempPosPrimePtr);
    RESOLVE(DIOtempNegPtr);
    RESOLVE(DIOtempTempPtr);
    RESOLVE(DIOposTempPtr);
    RESOLVE(DIOposPrimeTempPtr);
    RESOLVE(DIOnegTempPtr);
    RESOLVE(DIOtempPosSwPrimePtr);
    RESOLVE(DIOposSwPrimeTempPtr);
    RESOLVE(DIOqpQpPtr);
    RESOLVE(DIOqpPosPrimePtr);
    RESOLVE(DIOqpNegPtr);
    RESOLVE(DIOposPrimeQpPtr);
    RESOLVE(DIOnegQpPtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void DIODevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.DIOstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void DIODevice::evaluate(const std::vector<double>& voltages,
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
        ckt.CKTpspiceCompat = sim_opts->pspice_compat;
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

    // First-call DIOtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = DIOtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("DIOtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    DIOInstance* saved_head      = model_->DIOinstances;
    DIOInstance* saved_next_inst = inst_.DIOnextInstance;
    DIOModel*    saved_next_mod  = model_->DIOnextModel;
    model_->DIOinstances  = &inst_;
    inst_.DIOnextInstance = nullptr;
    model_->DIOnextModel  = nullptr;
    int rc = DIOload(model_, &ckt);
    model_->DIOinstances  = saved_head;
    inst_.DIOnextInstance = saved_next_inst;
    model_->DIOnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("DIOload failed with rc=" + std::to_string(rc));
    }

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
// thermal_derivatives — temperature derivatives of the branch currents at the
// operating point, for ac_stamp().
//
// The derivatives that dioload.c forms for its Newton matrix leave out terms
// (docs/source-compatibility.md). A wrong matrix entry does not move the
// solution of the Newton iteration, but it is the result of an AC analysis.
// These are fourth-order central differences of the currents that DIOload
// computes in its MODEINITSMSIG pass.
// ---------------------------------------------------------------------------
DIODevice::ThermalDerivatives DIODevice::thermal_derivatives(NumericMatrix& unused) {
    ThermalDerivatives d;
    std::vector<double> state(state0_ + state_base_, state0_ + state_base_ + DIOnumStates);
    std::vector<double> nodes(static_cast<std::size_t>(max_neo_node_) + 2, 0.0);
    const double delTemp = state[inst_.DIOdeltemp - state_base_];

    Shim::Ckt ckt;
    ckt.CKTmode = 0x10 | 0x800;  // MODEDCOP | MODEINITSMSIG
    ckt.CKTorder = 1;
    // No other simulation option changes the temperature derivatives.
    const SimOptions defaults;
    ckt.CKTgmin = defaults.gmin;
    ckt.CKTabstol = defaults.abstol;
    ckt.CKTvoltTol = defaults.vntol;
    // DIOtempUpdate iterates the breakdown voltage to this tolerance.
    ckt.CKTreltol = 1e-12;
    ckt.CKTstate0 = ckt.CKTstate1 = ckt.CKTstate2 = state.data();
    ckt.CKTrhs = ckt.CKTrhsOld = nodes.data();
    ckt.mat = &unused;  // the MODEINITSMSIG pass loads no matrix

    const int32_t base = inst_.DIOstate;
    inst_.DIOstate = 0;
    const auto load_at = [&](double temp) {
        state[inst_.DIOdeltemp] = temp;
        UCB_SPLICE_INSTANCE(DIO);
        DIOload(model_, &ckt);
        UCB_UNSPLICE_INSTANCE(DIO);
    };
    double dg = 0.0, dgsw = 0.0;
    central_difference([&](double offset, double weight) {
        load_at(delTemp + offset);
        d.dIdio_dT += weight * inst_.DIOsmsigCurrent;
        d.dIdioSw_dT += weight * inst_.DIOsmsigCurrentSW;
        dg += weight * inst_.DIOtConductance;
        dgsw += weight * inst_.DIOtConductanceSW;
    });
    // Leave the instance at its own temperature.
    ckt.CKTreltol = defaults.reltol;
    load_at(delTemp);
    inst_.DIOstate = base;

    if (inst_.DIOtConductance != 0.0)
        d.vrs = inst_.DIOdIth_dVrs / (2.0 * inst_.DIOtConductance);
    d.dIrs_dT = d.vrs * dg;
    if (model_->DIOresistSWGiven && inst_.DIOtConductanceSW != 0.0) {
        d.vrssw = inst_.DIOdIth_dVrssw / (2.0 * inst_.DIOtConductanceSW);
        d.dIrssw_dT = d.vrssw * dgsw;
    }
    return d;
}

// ---------------------------------------------------------------------------
// ac_stamp — ngspice 47 dioacld.c, split into G and C. The C entries are the
// coefficients of j*omega in the reference's imaginary stamps.
// ---------------------------------------------------------------------------
void DIODevice::ac_stamp(const std::vector<double>& /*voltages*/,
                           NumericMatrix& G, NumericMatrix& C) {
    auto add_G = [&](int off, double val) { if (off >= 0) G.add(off, val); };
    auto add_C = [&](int off, double val) { if (off >= 0) C.add(off, val); };
    const double* s0 = state0_;

    const double gspr = inst_.DIOtConductance;
    double geq = s0[inst_.DIOconduct];
    double xceq = s0[inst_.DIOcapCurrent];   // capacitance after MODEINITSMSIG
    add_G(inst_.DIOposPosPtr,           gspr);
    add_G(inst_.DIOnegNegPtr,           geq);
    add_C(inst_.DIOnegNegPtr,           xceq);
    add_G(inst_.DIOposPrimePosPrimePtr, geq + gspr);
    add_C(inst_.DIOposPrimePosPrimePtr, xceq);
    add_G(inst_.DIOposPosPrimePtr,      -gspr);
    add_G(inst_.DIOnegPosPrimePtr,      -geq);
    add_C(inst_.DIOnegPosPrimePtr,      -xceq);
    add_G(inst_.DIOposPrimePosPtr,      -gspr);
    add_G(inst_.DIOposPrimeNegPtr,      -geq);
    add_C(inst_.DIOposPrimeNegPtr,      -xceq);
    if (model_->DIOresistSWGiven) {
        const double gsprsw = inst_.DIOtConductanceSW;
        geq = s0[inst_.DIOconductSW];
        xceq = s0[inst_.DIOcapCurrentSW];
        add_G(inst_.DIOposPosPtr,               gsprsw);
        add_G(inst_.DIOnegNegPtr,               geq);
        add_C(inst_.DIOnegNegPtr,               xceq);
        add_G(inst_.DIOposSwPrimePosSwPrimePtr, geq + gsprsw);
        add_C(inst_.DIOposSwPrimePosSwPrimePtr, xceq);
        add_G(inst_.DIOposPosSwPrimePtr,        -gsprsw);
        add_G(inst_.DIOnegPosSwPrimePtr,        -geq);
        add_C(inst_.DIOnegPosSwPrimePtr,        -xceq);
        add_G(inst_.DIOposSwPrimePosPtr,        -gsprsw);
        add_G(inst_.DIOposSwPrimeNegPtr,        -geq);
        add_C(inst_.DIOposSwPrimeNegPtr,        -xceq);
    }
    if (self_heating()) {
        // The heat capacitance is CTH0; dioacld.c uses the capacitor current
        // of the last load, zero after an operating point. It also writes the
        // bottom junction's terms into the sidewall branch
        // (docs/source-compatibility.md).
        const ThermalDerivatives d = thermal_derivatives(G);
        const double dIth_dVrs = inst_.DIOdIth_dVrs;
        const double dIth_dVdio = inst_.DIOdIth_dVdio;
        double dIth_dT = d.vrs * d.dIrs_dT + s0[inst_.DIOvoltage] * d.dIdio_dT;
        add_G(inst_.DIOtempPosPtr,      -dIth_dVrs);
        add_G(inst_.DIOtempPosPrimePtr, -dIth_dVdio + dIth_dVrs);
        add_G(inst_.DIOtempNegPtr,      dIth_dVdio);
        add_G(inst_.DIOposTempPtr,      d.dIrs_dT);
        add_G(inst_.DIOposPrimeTempPtr, d.dIdio_dT - d.dIrs_dT);
        add_G(inst_.DIOnegTempPtr,      -d.dIdio_dT);
        if (model_->DIOresistSWGiven) {
            const double dIth_dVrssw = inst_.DIOdIth_dVrssw;
            const double dIth_dVdioSw = inst_.DIOdIth_dVdioSw;
            dIth_dT += d.vrssw * d.dIrssw_dT + s0[inst_.DIOvoltageSW] * d.dIdioSw_dT;
            add_G(inst_.DIOtempPosPtr,        -dIth_dVrssw);
            add_G(inst_.DIOtempPosSwPrimePtr, -dIth_dVdioSw + dIth_dVrssw);
            add_G(inst_.DIOtempNegPtr,        dIth_dVdioSw);
            add_G(inst_.DIOposTempPtr,        d.dIrssw_dT);
            add_G(inst_.DIOposSwPrimeTempPtr, d.dIdioSw_dT - d.dIrssw_dT);
            add_G(inst_.DIOnegTempPtr,        -d.dIdioSw_dT);
        }
        add_G(inst_.DIOtempTempPtr, -dIth_dT + 1 / model_->DIOrth0);
        add_C(inst_.DIOtempTempPtr, model_->DIOcth0);
    }
    if (inst_.DIOqpNode > 0 && model_->DIOsoftRevRecParam != 0 &&
        inst_.DIOtTransitTime != 0) {
        const double gdres = s0[inst_.DIOresConduct];
        const double fac = inst_.DIOtTransitTime / model_->DIOsoftRevRecParam;
        const double dcrrdvd = fac * gdres;
        add_G(inst_.DIOqpQpPtr, 1 / model_->DIOsoftRevRecParam);
        add_C(inst_.DIOqpQpPtr, inst_.DIOtTransitTime);
        add_G(inst_.DIOqpPosPrimePtr, -dcrrdvd);
        add_G(inst_.DIOqpNegPtr, dcrrdvd);
        // VCVS gain (1-vp)/tau * j*omega*tau = (1-vp) * j*omega.
        const double xgain = 1 - model_->DIOsoftRevRecParam;
        add_C(inst_.DIOposPrimeQpPtr, xgain);
        add_C(inst_.DIOnegQpPtr, -xgain);
    }
}

// ---------------------------------------------------------------------------
// compute_trunc — ngspice 47 diotrunc.c
// ---------------------------------------------------------------------------
double DIODevice::compute_trunc(const IntegratorCtx& ctx,
                             const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(inst_.DIOcapCharge, states, ctx, opts, dt_min);
    if (model_->DIOresistSWGiven)
        ckt_terr(inst_.DIOcapChargeSW, states, ctx, opts, dt_min);
    if (model_->DIOsoftRevRecParam != 0 && inst_.DIOtTransitTime != 0)
        ckt_terr(inst_.DIOsrcapCharge, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// conv_test — ngspice 47 dioconv.c.
// ---------------------------------------------------------------------------
bool DIODevice::conv_test(const double* rhs_old, int rhs_old_size,
                          const SimOptions& opts) const {
    if (!rhs_old || !state0_) return true;

    const double* s0 = state0_;
    const double delTemp =
        self_heating() ? rhs_value(rhs_old, rhs_old_size, inst_.DIOtempNode) : 0.0;
    const double deldelTemp = delTemp - s0[inst_.DIOdeltemp];
    const double vd = rhs_value(rhs_old, rhs_old_size, inst_.DIOposPrimeNode) -
                      rhs_value(rhs_old, rhs_old_size, inst_.DIOnegNode);
    double delvd = vd - s0[inst_.DIOvoltage];
    const double cdhat = s0[inst_.DIOcurrent] + s0[inst_.DIOconduct] * delvd +
                         s0[inst_.DIOdIdio_dT] * deldelTemp;
    const double cd = s0[inst_.DIOcurrent];
    double tol = opts.reltol * std::max(std::abs(cdhat), std::abs(cd)) + opts.abstol;
    if (std::abs(cdhat - cd) > tol) return false;

    if (model_->DIOresistSWGiven) {
        const double vdsw = rhs_value(rhs_old, rhs_old_size, inst_.DIOposSwPrimeNode) -
                            rhs_value(rhs_old, rhs_old_size, inst_.DIOnegNode);
        delvd = vdsw - s0[inst_.DIOvoltageSW];
        const double cdhatsw = s0[inst_.DIOcurrentSW] + s0[inst_.DIOconductSW] * delvd +
                               s0[inst_.DIOdIdioSW_dT] * deldelTemp;
        const double cdsw = s0[inst_.DIOcurrentSW];
        tol = opts.reltol * std::max(std::abs(cdhatsw), std::abs(cdsw)) + opts.abstol;
        if (std::abs(cdhatsw - cdsw) > tol) return false;
    }
    return true;
}

bool DIODevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 dioask.c. Values are not rescaled by M.
// ---------------------------------------------------------------------------
std::optional<double> DIODevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);

    if (state0_ && state_base_ >= 0) {
        const double* s0 = state0_;
        const bool qp = inst_.DIOqpNode > 0 && inst_.DIOtTransitTime != 0;
        if (key == "vd") return s0[inst_.DIOvoltage];
        if (key == "id" || key == "c") {
            double v = s0[inst_.DIOcurrent];
            if (qp) v += inst_.DIOqpGain * s0[inst_.DIOcqcsr];
            return v;
        }
        if (key == "gd") return s0[inst_.DIOconduct];
        if (key == "cd") {
            double v = inst_.DIOcap;
            if (qp) v += inst_.DIOtTransitTime * s0[inst_.DIOconduct];
            return v;
        }
        if (key == "charge" || key == "qd") {
            double v = s0[inst_.DIOcapCharge];
            if (qp) v += inst_.DIOqpGain * s0[inst_.DIOsrcapCharge];
            return v;
        }
        if (key == "capcur") return s0[inst_.DIOcapCurrent];
        if (key == "p") {
            const double id = s0[inst_.DIOcurrent];
            return id * s0[inst_.DIOvoltage] + id * id / inst_.DIOtConductance;
        }
    }

    if (key == "area") return inst_.DIOarea;
    if (key == "pj" || key == "perim") return inst_.DIOpj;
    if (key == "w") return inst_.DIOw;
    if (key == "l") return inst_.DIOl;
    if (key == "m") return inst_.DIOm;
    if (key == "lm") return inst_.DIOlengthMetal;
    if (key == "lp") return inst_.DIOlengthPoly;
    if (key == "wm") return inst_.DIOwidthMetal;
    if (key == "wp") return inst_.DIOwidthPoly;
    if (key == "ic") return inst_.DIOinitCond;
    if (key == "off") return static_cast<double>(inst_.DIOoff);
    if (key == "thermal") return static_cast<double>(inst_.DIOthermal);
    if (key == "temp") return inst_.DIOtemp - 273.15;
    if (key == "dtemp") return inst_.DIOdtemp;

    return std::nullopt;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 dionoise.c
//
//   rs / rsw : thermal, 4kT * DIOtConductance(SW) (already scaled by area
//              and M), at the instance temperature (NevalSrcInstanceTemp)
//   id / idsw: shot, 2q|Id|
//   1/f      : KF * |Id/M|^AF / f * M (ngspice 47 has no EF exponent)
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> DIODevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    std::vector<NoiseSource> sources;
    const double* s0 = state0_;

    const int32_t pos_node       = inst_.DIOposNode      - 1;
    const int32_t neg_node       = inst_.DIOnegNode      - 1;
    const int32_t pos_prime_node = inst_.DIOposPrimeNode - 1;

    // dionoise.c: dtemp = DIOtemp - CKTtemp when TEMP is given, else
    // DIOdtemp; NevalSrcInstanceTemp uses CKTtemp + dtemp. The shot and
    // flicker sources are evaluated unconditionally, as in 47.
    const double dtemp = inst_.DIOtempGiven ? inst_.DIOtemp - sim_temp() : inst_.DIOdtemp;
    const double T = sim_temp() + dtemp;
    const double m = inst_.DIOm;
    constexpr double N_MINLOG = 1e-38;

    const auto add_branch = [&](int32_t prime, double g, double id) {
        sources.push_back({prime, pos_node, 4.0 * BOLTZMANN * T * g});
        sources.push_back({prime, neg_node, 2.0 * CHARGE_Q * std::fabs(id)});
        sources.push_back({prime, neg_node,
                           model_->DIOfNcoef *
                               std::exp(model_->DIOfNexp *
                                        std::log(std::max(std::fabs(id / m), N_MINLOG))) /
                               freq * m});
    };

    add_branch(pos_prime_node, inst_.DIOtConductance, s0[inst_.DIOcurrent]);
    if (model_->DIOresistSWGiven)
        add_branch(inst_.DIOposSwPrimeNode - 1, inst_.DIOtConductanceSW,
                   s0[inst_.DIOcurrentSW]);

    return sources;
}

// ---------------------------------------------------------------------------
// set_ic — initial condition for diode voltage
// ---------------------------------------------------------------------------
void DIODevice::set_ic(double vd, bool vd_given) {
    if (vd_given) {
        // dioparam.c:62-64 stores IC= without setting DIOinitCondGiven, so
        // DIOgetic (diogetic.c:28) replaces it under UIC.
        inst_.DIOinitCond = vd;
    }
}

// ---------------------------------------------------------------------------
// set_instance_param -- ngspice 47 DIOparam through DIOpTable
//
// INPdevParse looks the keyword up in DIOpTable and calls DIOparam
// without checking IF_SET.
// ---------------------------------------------------------------------------
bool DIODevice::set_instance_param(std::string_view key, double value) {
    for (int i = 0; i < dio::DIOpTSize; ++i) {
        if (key != dio::DIOpTable[i].keyword) continue;
        Shim::IfValue v{};
        const int dtype = dio::DIOpTable[i].dataType & 0x1F;
        if (dtype & Shim::IF_REAL) v.rValue = value;
        else if (dtype & (Shim::IF_INTEGER | Shim::IF_FLAG)) v.iValue = static_cast<int>(value);
        else return false;
        return dio::DIOparam(dio::DIOpTable[i].id, &v, &inst_, nullptr) == 0;
    }
    return false;
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (DIOgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void DIODevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(DIO);
    DIOgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(DIO);
}

} // namespace neospice
