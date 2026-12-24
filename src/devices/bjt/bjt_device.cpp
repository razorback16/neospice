#include "devices/bjt/bjt_device.hpp"
#include <span>

#include "core/circuit.hpp"        // Circuit::node, tls_integrator_ctx
#include "core/types.hpp"          // SimOptions defaults
#include "devices/ucb_device_init.hpp"
#include "devices/ucb_utils.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include "devices/ckt_terr.hpp"

// Forward declarations for translated UCB functions.
namespace neospice::bjt {
    int BJTsetup(Shim::Matrix*, BJTModel*, Shim::Ckt*, int*);
    int BJTtemp(BJTModel*, Shim::Ckt*);
    int BJTload(BJTModel*, Shim::Ckt*);
}

namespace neospice::bjt {
    int BJTgetic(BJTModel*, Shim::Ckt*);
}

namespace neospice {

using namespace neospice::bjt;

namespace {

double rhs_value(const double* rhs, int size, int node) {
    if (!rhs || node <= 0 || node >= size) return 0.0;
    return rhs[node];
}

} // namespace

// ---------------------------------------------------------------------------
// BJTModelCard destructor
// ---------------------------------------------------------------------------
BJTModelCard::~BJTModelCard() = default;

// ---------------------------------------------------------------------------
// make
// ---------------------------------------------------------------------------
std::unique_ptr<BJTDevice>
BJTDevice::make(std::string name,
        int32_t n_col, int32_t n_base, int32_t n_emit, int32_t n_subst,
        const Geom& geom, BJTModelCard& shared_card) {
    std::unique_ptr<BJTDevice> dev(new BJTDevice(std::move(name)));
    dev->model_ = &shared_card.ucb;

    auto& inst = dev->inst_;
    inst.BJTname = dev->name().c_str();
    inst.BJTmodPtr = dev->model_;

    dev->ext_nodes_ = {n_col, n_base, n_emit, n_subst};

    // Node wiring (UCB convention).
    inst.BJTcolNode = neo_to_ucb(n_col);
    inst.BJTbaseNode = neo_to_ucb(n_base);
    inst.BJTemitNode = neo_to_ucb(n_emit);
    inst.BJTsubstNode = neo_to_ucb(n_subst);

    // Geometry.
    inst.BJToff = geom.off;
    inst.BJTarea = geom.area;
    inst.BJTareaGiven = geom.area_given ? 1 : 0;
    inst.BJTareab = geom.areab;
    inst.BJTareabGiven = geom.areab_given ? 1 : 0;
    inst.BJTareac = geom.areac;
    inst.BJTareacGiven = geom.areac_given ? 1 : 0;
    inst.BJTm = geom.m;
    inst.BJTmGiven = geom.m_given ? 1 : 0;

    // Thread onto the shared model's instance list.
    inst.BJTnextInstance = shared_card.ucb.BJTinstances;
    shared_card.ucb.BJTinstances = &inst;

    // Remember the widest real node index for ghost array sizing.
    int32_t widest = -1;
    for (int32_t n : {n_col, n_base, n_emit, n_subst}) if (n > widest) widest = n;
    dev->max_neo_node_ = widest;

    return dev;
}

// ---------------------------------------------------------------------------
// declare_internal_nodes
// ---------------------------------------------------------------------------
void BJTDevice::declare_internal_nodes(Circuit& ckt) {
    ucb_declare_internal_nodes<Shim::Matrix, Shim::Ckt>(
        ckt, name_,
        [this](Shim::Matrix& m, Shim::Ckt& c) {
            UCB_SPLICE_INSTANCE(BJT);
            int states = 0;
            int rc = BJTsetup(&m, model_, &c, &states);
            UCB_UNSPLICE_INSTANCE(BJT);
            return rc;
        },
        "BJTsetup", journal_, max_neo_node_);
}

// ---------------------------------------------------------------------------
// stamp_pattern
// ---------------------------------------------------------------------------
void BJTDevice::stamp_pattern(SparsityBuilder& builder) const {
    ucb_stamp_pattern(journal_, builder);
}

// ---------------------------------------------------------------------------
// assign_offsets
// ---------------------------------------------------------------------------
void BJTDevice::assign_offsets(const SparsityPattern& pattern) {
    const auto offsets = ucb_compute_offsets(journal_, pattern);

#define RESOLVE(f)                                                       \
    do {                                                                 \
        if (inst_.f >= 0)                                                \
            inst_.f = offsets[inst_.f];                                  \
    } while (0)

    RESOLVE(BJTcollCollCXPtr);
    RESOLVE(BJTbaseBasePrimePtr);
    RESOLVE(BJTemitEmitPrimePtr);
    RESOLVE(BJTcollCXCollPtr);
    RESOLVE(BJTcolPrimeBasePrimePtr);
    RESOLVE(BJTcolPrimeEmitPrimePtr);
    RESOLVE(BJTbasePrimeBasePtr);
    RESOLVE(BJTbasePrimeColPrimePtr);
    RESOLVE(BJTbasePrimeEmitPrimePtr);
    RESOLVE(BJTemitPrimeEmitPtr);
    RESOLVE(BJTemitPrimeColPrimePtr);
    RESOLVE(BJTemitPrimeBasePrimePtr);
    RESOLVE(BJTcolColPtr);
    RESOLVE(BJTbaseBasePtr);
    RESOLVE(BJTemitEmitPtr);
    RESOLVE(BJTcolPrimeColPrimePtr);
    RESOLVE(BJTbasePrimeBasePrimePtr);
    RESOLVE(BJTemitPrimeEmitPrimePtr);
    RESOLVE(BJTsubstSubstPtr);
    RESOLVE(BJTsubstConSubstPtr);
    RESOLVE(BJTsubstSubstConPtr);
    RESOLVE(BJTbaseColPrimePtr);
    RESOLVE(BJTcolPrimeBasePtr);
    RESOLVE(BJTsubstConSubstConPtr);
    RESOLVE(BJTcollCXcollCXPtr);
    RESOLVE(BJTcollCXBasePrimePtr);
    RESOLVE(BJTbasePrimeCollCXPtr);
    RESOLVE(BJTcolPrimeCollCXPtr);
    RESOLVE(BJTcollCXColPrimePtr);

#undef RESOLVE
}

// ---------------------------------------------------------------------------
// set_state_ptrs
// ---------------------------------------------------------------------------
void BJTDevice::set_state_ptrs(double* s0, double* s1, double* s2, double* s3, int32_t base) {
    state0_ = s0;
    state1_ = s1;
    state2_ = s2;
    state3_ = s3;
    state_base_ = base;
    inst_.BJTstate = base;
}

// ---------------------------------------------------------------------------
// evaluate
// ---------------------------------------------------------------------------
void BJTDevice::evaluate(const std::vector<double>& voltages,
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
        ckt.CKTdeviceGainFact = sim_opts->device_gain_fact; // [3B] variable-gain homotopy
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

    // First-call BJTtemp.
    if (!temp_done_) {
        if (model_->neoTempStale) {
            int rc = BJTtemp(model_, &ckt);
            if (rc != Shim::OK) {
                throw std::runtime_error("BJTtemp failed with rc=" + std::to_string(rc));
            }
            model_->neoTempStale = false;
        }
        temp_done_ = true;
    }

    // Splice this instance as sole member, call load, then restore.
    BJTInstance* saved_head      = model_->BJTinstances;
    BJTInstance* saved_next_inst = inst_.BJTnextInstance;
    BJTModel*    saved_next_mod  = model_->BJTnextModel;
    model_->BJTinstances  = &inst_;
    inst_.BJTnextInstance = nullptr;
    model_->BJTnextModel  = nullptr;
    int rc = BJTload(model_, &ckt);
    model_->BJTinstances  = saved_head;
    inst_.BJTnextInstance = saved_next_inst;
    model_->BJTnextModel  = saved_next_mod;
    if (rc != Shim::OK) {
        throw std::runtime_error("BJTload failed with rc=" + std::to_string(rc));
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
// conv_test — ngspice 47 bjtconv.c. Runs on CKTrhsOld, the iterate the load
// just used, exactly as BJTconvTest does inside NIconvTest.
// ---------------------------------------------------------------------------
bool BJTDevice::conv_test(const double* rhs_old, int rhs_old_size,
                          const SimOptions& opts) const {
    if (!rhs_old || !state0_ || !model_) return true;

    const double type = static_cast<double>(model_->BJTtype);
    const double vbe = type * (rhs_value(rhs_old, rhs_old_size, inst_.BJTbasePrimeNode) -
                               rhs_value(rhs_old, rhs_old_size, inst_.BJTemitPrimeNode));
    const double vbc = type * (rhs_value(rhs_old, rhs_old_size, inst_.BJTbasePrimeNode) -
                               rhs_value(rhs_old, rhs_old_size, inst_.BJTcolPrimeNode));

    const double delvbe = vbe - state0_[inst_.BJTvbe];
    const double delvbc = vbc - state0_[inst_.BJTvbc];
    const double cchat = state0_[inst_.BJTcc] +
        (state0_[inst_.BJTgm] + state0_[inst_.BJTgo]) * delvbe -
        (state0_[inst_.BJTgo] + state0_[inst_.BJTgmu]) * delvbc;
    const double cbhat = state0_[inst_.BJTcb] +
        state0_[inst_.BJTgpi] * delvbe + state0_[inst_.BJTgmu] * delvbc;
    const double cc = state0_[inst_.BJTcc];
    const double cb = state0_[inst_.BJTcb];

    double tol = opts.reltol * std::max(std::abs(cchat), std::abs(cc)) + opts.abstol;
    if (std::abs(cchat - cc) > tol)
        return false;

    tol = opts.reltol * std::max(std::abs(cbhat), std::abs(cb)) + opts.abstol;
    return !(std::abs(cbhat - cb) > tol);
}

bool BJTDevice::device_converged() const {
    return last_noncon_ == 0 && last_conv_converged_;
}

// ---------------------------------------------------------------------------
// set_ic — Initial conditions for VBE and VCE
// ---------------------------------------------------------------------------
void BJTDevice::set_ic(double vbe, bool vbe_given,
                       double vce, bool vce_given) {
    if (vbe_given) { inst_.BJTicVBE = vbe; inst_.BJTicVBEGiven = 1; }
    if (vce_given) { inst_.BJTicVCE = vce; inst_.BJTicVCEGiven = 1; }
}

// ---------------------------------------------------------------------------
// set_instance_param — ngspice INPdevParse through the BJT instance table
// ---------------------------------------------------------------------------
bool BJTDevice::set_instance_param(std::string_view key, double value) {
    return set_ucb_instance_param(bjt::BJTpTable, bjt::BJTpTSize, bjt::BJTparam,
                                  &inst_, key, value);
}

// ---------------------------------------------------------------------------
// ac_stamp — ngspice 47 bjtacld.c split into G (real part) and C (imaginary
// part divided by omega: the stored dQ/dV). The excess-phase correction is
// frequency dependent and is added by ac_stamp_freq().
// ---------------------------------------------------------------------------
void BJTDevice::ac_stamp(const std::vector<double>& /*voltages*/,
                         NumericMatrix& G, NumericMatrix& C) {
    auto& inst = inst_;
    auto* model = model_;
    const double m = inst.BJTm;

    const double gcpr = inst.BJTtcollectorConduct;
    const double gepr = inst.BJTtemitterConduct;
    const double gpi  = state0_[inst.BJTgpi];
    const double gmu  = state0_[inst.BJTgmu];
    const double gm   = state0_[inst.BJTgm];
    const double go   = state0_[inst.BJTgo];
    const double Irci_Vrci = state0_[inst.BJTirci_Vrci];
    const double Irci_Vbci = state0_[inst.BJTirci_Vbci];
    const double Irci_Vbcx = state0_[inst.BJTirci_Vbcx];
    const double gx   = state0_[inst.BJTgx];
    const double xcpi  = state0_[inst.BJTcqbe];
    const double xcmu  = state0_[inst.BJTcqbc];
    const double xcbx  = state0_[inst.BJTcqbx];
    const double xcsub = state0_[inst.BJTcqsub];
    const double xcmcb = state0_[inst.BJTcexbc];
    const double xcbcx = state0_[inst.BJTcqbcx];

    G.add(inst.BJTcolColPtr,               m * (gcpr));
    G.add(inst.BJTbaseBasePtr,             m * (gx));
    C.add(inst.BJTbaseBasePtr,             m * (xcbx));
    G.add(inst.BJTemitEmitPtr,             m * (gepr));
    G.add(inst.BJTcolPrimeColPrimePtr,     m * (gmu + go));
    G.add(inst.BJTcollCXcollCXPtr,         m * (gcpr));
    C.add(inst.BJTcolPrimeColPrimePtr,     m * (xcmu + xcbx));
    C.add(inst.BJTsubstConSubstConPtr,     m * (xcsub));
    G.add(inst.BJTbasePrimeBasePrimePtr,   m * (gx + gpi + gmu));
    C.add(inst.BJTbasePrimeBasePrimePtr,   m * (xcpi + xcmu + xcmcb));
    G.add(inst.BJTemitPrimeEmitPrimePtr,   m * (gpi + gepr + gm + go));
    C.add(inst.BJTemitPrimeEmitPrimePtr,   m * (xcpi));
    G.add(inst.BJTcollCollCXPtr,           m * (-gcpr));
    G.add(inst.BJTbaseBasePrimePtr,        m * (-gx));
    G.add(inst.BJTemitEmitPrimePtr,        m * (-gepr));
    G.add(inst.BJTcollCXCollPtr,           m * (-gcpr));
    G.add(inst.BJTcolPrimeBasePrimePtr,    m * (-gmu + gm));
    C.add(inst.BJTcolPrimeBasePrimePtr,    m * (-xcmu));
    G.add(inst.BJTcolPrimeEmitPrimePtr,    m * (-gm - go));
    G.add(inst.BJTbasePrimeBasePtr,        m * (-gx));
    G.add(inst.BJTbasePrimeColPrimePtr,    m * (-gmu));
    C.add(inst.BJTbasePrimeColPrimePtr,    m * (-xcmu - xcmcb));
    G.add(inst.BJTbasePrimeEmitPrimePtr,   m * (-gpi));
    C.add(inst.BJTbasePrimeEmitPrimePtr,   m * (-xcpi));
    G.add(inst.BJTemitPrimeEmitPtr,        m * (-gepr));
    G.add(inst.BJTemitPrimeColPrimePtr,    m * (-go));
    C.add(inst.BJTemitPrimeColPrimePtr,    m * (xcmcb));
    G.add(inst.BJTemitPrimeBasePrimePtr,   m * (-gpi - gm));
    C.add(inst.BJTemitPrimeBasePrimePtr,   m * (-xcpi - xcmcb));
    C.add(inst.BJTsubstSubstPtr,           m * (xcsub));
    C.add(inst.BJTsubstConSubstPtr,        m * (-xcsub));
    C.add(inst.BJTsubstSubstConPtr,        m * (-xcsub));
    C.add(inst.BJTbaseColPrimePtr,         m * (-xcbx));
    C.add(inst.BJTcolPrimeBasePtr,         m * (-xcbx));
    if (model->BJTintCollResistGiven) {
        G.add(inst.BJTcollCXcollCXPtr,      m *  Irci_Vrci);
        G.add(inst.BJTcollCXColPrimePtr,    m * -Irci_Vrci);
        G.add(inst.BJTcollCXBasePrimePtr,   m *  Irci_Vbci);
        G.add(inst.BJTcollCXColPrimePtr,    m * -Irci_Vbci);
        G.add(inst.BJTcollCXBasePrimePtr,   m *  Irci_Vbcx);
        G.add(inst.BJTcollCXcollCXPtr,      m * -Irci_Vbcx);
        G.add(inst.BJTcolPrimeCollCXPtr,    m * -Irci_Vrci);
        G.add(inst.BJTcolPrimeColPrimePtr,  m *  Irci_Vrci);
        G.add(inst.BJTcolPrimeBasePrimePtr, m * -Irci_Vbci);
        G.add(inst.BJTcolPrimeColPrimePtr,  m *  Irci_Vbci);
        G.add(inst.BJTcolPrimeBasePrimePtr, m * -Irci_Vbcx);
        G.add(inst.BJTcolPrimeCollCXPtr,    m *  Irci_Vbcx);
        C.add(inst.BJTbasePrimeBasePrimePtr, m *  xcbcx);
        C.add(inst.BJTcollCXcollCXPtr,       m *  xcbcx);
        C.add(inst.BJTbasePrimeCollCXPtr,    m * -xcbcx);
        C.add(inst.BJTcollCXBasePrimePtr,    m * -xcbcx);
    }
}

// ---------------------------------------------------------------------------
// ac_stamp_freq — excess phase (PTF) of bjtacld.c. With td != 0, ngspice
// replaces gm by (gm+go)*cos(td*omega) - go and adds the susceptance
// xgm = -(gm+go)*sin(td*omega) on the four gm entries. ac_stamp() stamped
// the td == 0 values, so only the difference is added here.
// ---------------------------------------------------------------------------
bool BJTDevice::ac_stamp_freq(double omega, std::vector<double>& ax, int32_t /*nnz*/,
                              std::vector<std::complex<double>>& /*ac_rhs*/) {
    const double td = model_ ? model_->BJTexcessPhaseFactor : 0.0;
    if (td == 0 || !state0_) return false;
    const double m = inst_.BJTm;
    const double gm0 = state0_[inst_.BJTgm];
    const double go = state0_[inst_.BJTgo];
    const double arg = td * omega;
    const double gsum = gm0 + go;
    const double xgm = -gsum * std::sin(arg);
    const double dgm = (gsum * std::cos(arg) - go) - gm0;
    auto add = [&](MatrixOffset off, double re, double im) {
        if (off < 0) return;
        ax[2 * off] += m * re;
        ax[2 * off + 1] += m * im;
    };
    add(inst_.BJTemitPrimeEmitPrimePtr, dgm, xgm);
    add(inst_.BJTcolPrimeBasePrimePtr, dgm, xgm);
    add(inst_.BJTcolPrimeEmitPrimePtr, -dgm, -xgm);
    add(inst_.BJTemitPrimeBasePrimePtr, -dgm, -xgm);
    return false;
}

// ---------------------------------------------------------------------------
// compute_trunc — ngspice 47 bjttrunc.c
// ---------------------------------------------------------------------------
double BJTDevice::compute_trunc(const IntegratorCtx& ctx,
                                const SimOptions& opts) const {
    if (ctx.order < 1 || ctx.delta <= 0.0)
        return 1e30;
    if (!state0_ || !state1_ || !state2_ || !state3_)
        return 1e30;

    const double* states[] = {state0_, state1_, state2_, state3_};
    double dt_min = 1e30;
    ckt_terr(inst_.BJTqbe, states, ctx, opts, dt_min);
    ckt_terr(inst_.BJTqbc, states, ctx, opts, dt_min);
    ckt_terr(inst_.BJTqsub, states, ctx, opts, dt_min);
    if (model_ && model_->BJTintCollResistGiven)
        ckt_terr(inst_.BJTqbcx, states, ctx, opts, dt_min);
    return dt_min;
}

// ---------------------------------------------------------------------------
// noise_sources — ngspice 47 bjtnoise.c. Thermal noise of RC, RB and RE at
// the instance temperature (NevalSrcInstanceTemp), shot noise of Ic and Ib,
// and flicker noise KF*|Ib|^AF/f, all multiplied by M.
// UCB nodes are 1-based (0 = ground); neospice node = ucb - 1.
// ---------------------------------------------------------------------------
std::vector<Device::NoiseSource> BJTDevice::noise_sources(
        double freq, const std::vector<double>& /*dc_solution*/) const {
    if (!state0_ || state_base_ < 0)
        return {};

    constexpr double N_MINLOG = 1e-38;
    std::vector<NoiseSource> sources;

    const int32_t col_node        = inst_.BJTcolNode       - 1;
    const int32_t collcx_node     = inst_.BJTcollCXNode    - 1;
    const int32_t base_node       = inst_.BJTbaseNode      - 1;
    const int32_t emit_node       = inst_.BJTemitNode      - 1;
    const int32_t col_prime_node  = inst_.BJTcolPrimeNode  - 1;
    const int32_t base_prime_node = inst_.BJTbasePrimeNode - 1;
    const int32_t emit_prime_node = inst_.BJTemitPrimeNode - 1;

    const double dtemp = inst_.BJTtempGiven ? inst_.BJTtemp - sim_temp()
                                            : inst_.BJTdtemp;
    const double four_kt = 4.0 * BOLTZMANN * (sim_temp() + dtemp);
    const double m = inst_.BJTm;

    sources.push_back({collcx_node, col_node,
                       four_kt * inst_.BJTtcollectorConduct * m});
    sources.push_back({base_prime_node, base_node,
                       four_kt * state0_[inst_.BJTgx] * m});
    sources.push_back({emit_prime_node, emit_node,
                       four_kt * inst_.BJTtemitterConduct * m});
    sources.push_back({col_prime_node, emit_prime_node,
                       2.0 * CHARGE_Q * std::abs(state0_[inst_.BJTcc] * m)});
    sources.push_back({base_prime_node, emit_prime_node,
                       2.0 * CHARGE_Q * std::abs(state0_[inst_.BJTcb] * m)});
    sources.push_back({base_prime_node, emit_prime_node,
                       m * model_->BJTfNcoef *
                           std::exp(model_->BJTfNexp *
                                    std::log(std::max(std::abs(state0_[inst_.BJTcb]), N_MINLOG))) /
                           freq});
    return sources;
}

// ---------------------------------------------------------------------------
// query_param — ngspice 47 bjtask.c. The currents are the DC/TRANOP forms
// (the substrate charge current is not included).
// ---------------------------------------------------------------------------
std::optional<double>
BJTDevice::query_param(const std::string& name) const {
    const std::string key = str_tolower(name);
    const double m = inst_.BJTm;

    if (key == "temp")  return inst_.BJTtemp - 273.15;  // CONSTCtoK
    if (key == "dtemp") return inst_.BJTdtemp;
    if (key == "area")  return inst_.BJTarea;
    if (key == "areab") return inst_.BJTareab;
    if (key == "areac") return inst_.BJTareac;
    if (key == "m")     return inst_.BJTm;
    if (key == "off")   return static_cast<double>(inst_.BJToff);
    if (key == "icvbe") return inst_.BJTicVBE;
    if (key == "icvce") return inst_.BJTicVCE;
    if (key == "cpi")   return inst_.BJTcapbe * m;
    if (key == "cmu")   return inst_.BJTcapbc * m;
    if (key == "cbx")   return inst_.BJTcapbx * m;
    if (key == "csub")  return inst_.BJTcapsub * m;

    if (!state0_ || state_base_ < 0 || !model_) return std::nullopt;
    const double* s = state0_;
    const double type = static_cast<double>(model_->BJTtype);
    if (key == "vbe")   return s[inst_.BJTvbe];
    if (key == "vbc")   return s[inst_.BJTvbc];
    if (key == "ic")    return s[inst_.BJTcc] * m * type;
    if (key == "ib") {
        double v = s[inst_.BJTcb];
        if (model_->BJTsubs == LATERAL) v -= s[inst_.BJTcdsub];
        return v * m * type;
    }
    if (key == "ie") {
        double v = -s[inst_.BJTcc] - s[inst_.BJTcb];
        if (model_->BJTsubs == VERTICAL) v += s[inst_.BJTcdsub];
        return v * m * type;
    }
    if (key == "is")    return 0.0;  // DOING_DCOP / TRANOP value
    if (key == "ft") {
        const double tmp = std::max(s[inst_.BJTcqbc], s[inst_.BJTcqbx]);
        return inst_.BJTgm / (2 * M_PI * std::max(s[inst_.BJTcqbe], tmp));
    }
    struct Scaled { const char* key; int off; };
    const Scaled scaled[] = {
        {"gpi", inst_.BJTgpi}, {"gmu", inst_.BJTgmu}, {"gm", inst_.BJTgm},
        {"go", inst_.BJTgo}, {"qbe", inst_.BJTqbe}, {"cqbe", inst_.BJTcqbe},
        {"qbc", inst_.BJTqbc}, {"cqbc", inst_.BJTcqbc}, {"qsub", inst_.BJTqsub},
        {"cqsub", inst_.BJTcqsub}, {"qbx", inst_.BJTqbx}, {"cqbx", inst_.BJTcqbx},
        {"gx", inst_.BJTgx}, {"cexbc", inst_.BJTcexbc}, {"geqcb", inst_.BJTgeqcb},
        {"gcsub", inst_.BJTgcsub}, {"gdsub", inst_.BJTgdsub}, {"geqbx", inst_.BJTgeqbx},
    };
    for (const auto& e : scaled)
        if (key == e.key) return s[e.off] * m;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// check_soa — ngspice 47 bjtsoachk.c (the first exceeded limit is reported)
// ---------------------------------------------------------------------------
Device::SoaResult
BJTDevice::check_soa(const std::vector<double>& solution) const {
    if (!model_ || !state0_ || state_base_ < 0)
        return {};

    auto v = [&](int ucb) -> double {
        const int k = ucb - 1;
        return (k >= 0 && k < static_cast<int>(solution.size())) ? solution[k] : 0.0;
    };
    const double* s = state0_;
    const double vbe = std::abs(v(inst_.BJTbasePrimeNode) - v(inst_.BJTemitPrimeNode));
    const double vbc = std::abs(v(inst_.BJTbasePrimeNode) - v(inst_.BJTcolPrimeNode));
    const double vce = std::abs(v(inst_.BJTcolPrimeNode) - v(inst_.BJTemitPrimeNode));
    if (vbe > model_->BJTvbeMax) return {false, "Vbe", vbe, model_->BJTvbeMax};
    if (vbc > model_->BJTvbcMax) return {false, "Vbc", vbc, model_->BJTvbcMax};
    if (vce > model_->BJTvceMax) return {false, "Vce", vce, model_->BJTvceMax};
    const double ic = std::abs(s[inst_.BJTcc]);
    if (ic > std::abs(model_->BJTicMax)) return {false, "Ic", ic, model_->BJTicMax};
    const double ib = std::abs(s[inst_.BJTcb]);
    if (ib > std::abs(model_->BJTibMax)) return {false, "Ib", ib, model_->BJTibMax};

    // check_soa runs on accepted transient points (DOING_TRAN, not TRANOP).
    double pd = std::abs(s[inst_.BJTcc] * (v(inst_.BJTcolNode) - v(inst_.BJTemitNode)));
    pd += std::abs(s[inst_.BJTcb] * (v(inst_.BJTbaseNode) - v(inst_.BJTemitNode)));
    pd += std::abs(s[inst_.BJTcdsub] * (v(inst_.BJTsubstConNode) - v(inst_.BJTsubstNode)));
    pd += s[inst_.BJTcqsub] * std::abs(v(inst_.BJTsubstConNode) - v(inst_.BJTsubstNode));
    pd *= inst_.BJTm;
    double pd_max = model_->BJTpdMax;
    if (model_->BJTrth0Given && model_->BJTpdMaxGiven && model_->BJTtnomGiven &&
        inst_.BJTtemp >= model_->BJTtnom) {
        pd_max = model_->BJTpdMax - (inst_.BJTtemp - model_->BJTtnom) / model_->BJTrth0;
        pd_max = (pd_max > 0) ? pd_max : 0.;
    }
    if (pd > pd_max) return {false, "Pd", pd, pd_max};
    return {};
}

// ---------------------------------------------------------------------------
// set_uic_initial_conditions — ngspice 47 DEVsetic (BJTgetic), which CKTic
// runs under MODEUIC. Initial conditions not given on the instance are taken
// from the initial node values.
// ---------------------------------------------------------------------------
void BJTDevice::set_uic_initial_conditions(double* rhs) {
    Shim::Ckt ckt;
    ckt.CKTrhs = rhs;
    UCB_SPLICE_INSTANCE(BJT);
    BJTgetic(model_, &ckt);
    UCB_UNSPLICE_INSTANCE(BJT);
}

} // namespace neospice
