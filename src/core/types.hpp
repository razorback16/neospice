#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <complex>
#include <unordered_map>
#include <optional>
#include <stdexcept>
#include <cmath>

namespace neospice {
using NodeIndex = int32_t;
constexpr NodeIndex GROUND = 0;
using MatrixOffset = int32_t;

constexpr double BOLTZMANN = 1.38064852e-23;
constexpr double CHARGE_Q  = 1.6021766208e-19;
constexpr double T_NOMINAL = 300.15;

inline double thermal_voltage(double temp = T_NOMINAL) {
    return BOLTZMANN * temp / CHARGE_Q;
}

struct SimOptions {
    double abstol = 1e-12;
    double reltol = 1e-3;
    double vntol  = 1e-6;
    double trtol  = 7.0;
    double chgtol = 1e-14;   // charge tolerance for device LTE (ngspice default)
    double gmin   = 1e-12;
    double gshunt = 0.0;      // minimum shunt conductance on all nodes (ngspice CKTgshunt)
    // 1/rshunt of `.options rshunt` (enh->rshunt_data.gshunt): CKTload and
    // CKTacLoad add it to the diagonal of every voltage node. 0 is off.
    double node_shunt = 0.0;
    double epsmin = 1e-28;    // .options epsmin: smallest IS of D and VDMOS models
    double diag_gmin = 0.0;   // solver diagonal regularization (ngspice CKTdiagGmin), separate from device gmin
    bool equilibrate = false; // [3D] row/col matrix equilibration in NeoSolver (off => bit-identical baseline)
    double temp   = T_NOMINAL;
    double tnom   = T_NOMINAL; // nominal temperature for model parameters (default 27°C = 300.15K)
    // Default MOSFET instance geometry for MOS1/2/3/9 (ngspice 47 .options
    // DEFM, DEFL, DEFW, DEFAD, DEFAS; cktinit.c defaults).
    double defm  = 1.0;
    double defl  = 1e-4;
    double defw  = 1e-4;
    double defad = 0.0;
    double defas = 0.0;
    // .options scale=value, the front-end variable ngspice 47 device parameter
    // and setup code (resparam.c, capparam.c, mos*par.c, diosetup.c, ...) read
    // with cp_getvar("scale"). Unset reads as 1.
    bool scale_set = false;
    double scale = 1.0;
    // Threads of one simulation. The results have the same bits for any number.
    int threads = 1;
    int max_iter  = 100;
    int itl1      = 100;    // DC iteration limit (alias for max_iter)
    int itl2      = 50;     // DC transfer/gmin continuation iteration limit
    int itl4      = 50;     // transient iteration limit per timepoint
    // CKTop policy (ngspice 47 cktop.c, cktsopt.c; defaults from cktntask.c
    // and the default 'optran 1 1 1 100n 10u 0' that cp_init runs).
    bool noopiter = false;     // .options noopiter: skip CKTop's first NIiter
    // .options noopac (cktsopt.c OPT_NOOPAC, IF_FLAG) and the deck check
    // cktislinear (inp.c): only R, L, C, I, V, E, G, F, H and K elements.
    // cktdojob.c sets CKTnoopac = noopac && deck_is_linear; AC and noise
    // then skip CKTop.
    bool noopac = false;
    // .options keepopinfo (cktsopt.c OPT_KEEPOPINFO, IF_FLAG): AC, noise and
    // pole-zero analyses then write their operating point as one more plot.
    bool keepopinfo = false;
    bool deck_is_linear = true;
    int gminsteps = 1;         // .options gminsteps: 1 dynamic+true gmin, >1 spice3 gmin, <1 none
    int srcsteps  = 1;         // .options srcsteps: 1 Gillespie, >1 spice3 source stepping, <1 none
    double gminfactor = 10.0;  // .options gminfactor (CKTgminFactor)
    bool dyngmin = false;      // .options dyngmin front-end variable: only dynamic gmin
    // OPtran (optran.c): the state the 'optran' command sets.  ngspice 47
    // runs it by default with step 100n and final time 10u: cp_init's
    // 'optran 1 1 1 100n 10u 0' reads both with INPevaluate (optran.c:155,
    // 160), which forms mantissa * 10^exponent, so the values are
    // 100 * 1e-9 and 10 * 1e-6, one ulp from the literals 100e-9 and 10e-6.
    // Unset means that default. A set value is used by every OPtran.
    bool optran = true;
    std::optional<double> optran_step;
    std::optional<double> optran_final;
    double optran_step_time() const { return optran_step.value_or(100 * 1e-9); }
    double optran_final_time() const { return optran_final.value_or(10 * 1e-6); }
    std::string method = "trap"; // integration method: "trap" or "gear"
    bool verbose  = false;
    bool no_throw = false;           // if true, return partial result on non-convergence instead of throwing
    bool interp = false;  // .option interp: output on uniform tstep grid (default: raw adaptive steps)
    bool node_damping = false; // .option NODEDAMPING: damp large Newton voltage swings during DC
    double src_fact = 1.0;   // source scaling factor for CKTsrcFact-style source stepping
    double dep_src_fact = 1.0; // dependent-source gain scaling for gain stepping convergence aid
    double device_gain_fact = 1.0; // semiconductor device-nonlinearity scaling for variable-gain homotopy convergence aid
    double xmu = 0.5;  // .option xmu: integration damping (0=BE, 0.5=trap)
    int maxord = 2;    // .option maxord (cktsopt.c, 1..6): 1 keeps backward Euler
    bool newtrunc = false; // .option newtrunc: ignored as by the ngspice 47 build (cktsopt.c)
    double minbreak = 0.0; // .option minbreak (cktsopt.c OPT_MINBREAK); 0 = derive from delmin
    bool nostepsizelimit = false; // front-end variable read by traninit.c
    bool trytocompact = false;    // cktsopt.c OPT_TRYTOCOMPACT (LTRA history compaction)

    // PSpice/LTspice compatibility mode (ngspice newcompat.ps || newcompat.lt,
    // selected via -D ngbehavior=ps/lt/psa). When set, devices apply the same
    // compat-only tweaks ngspice does, e.g. the diode RS=0 virtual series
    // conductance of 1e4 S (diosetup.c:199). Auto-detected from the netlist
    // dialect (PSpice constructs) by the parser.
    bool pspice_compat = false;

    // XSPICE event options (cktsopt.c:210-242), with the CKTinit defaults
    // (cktinit.c:116-133). They are read only for circuits with event
    // instances (event/event_op.hpp). An unset maxopalter / maxevtiter
    // keeps the EVTinit_limits value (evtinit.c:350-370).
    std::optional<int> maxopalter;   // OPT_EVT_MAX_OP_ALTER
    std::optional<int> maxevtiter;   // OPT_EVT_MAX_EVT_PASSES
    bool noopalter = false;          // OPT_ENH_NOOPALTER: op_alternate = FALSE
    double ramptime = 0.0;           // OPT_ENH_RAMPTIME (enh->ramp.ramptime), read in every circuit
    bool convlimit = true;           // enh->conv_limit.enabled
    double convstep = 0.25;          // enh->conv_limit.step
    double convabsstep = 0.1;        // enh->conv_limit.abs_step
    bool autopartial = false;        // OPT_MIF_AUTO_PARTIAL (g_mif_info.auto_partial.global)
    // Set by the elaboration (event/elaborate.hpp) when the circuit has
    // event instances: only then do convstep and convabsstep reach the
    // lowered XSPICE devices and xtrtol the trtol rule.
    bool event_options_active = false;
    // The front-end variable xtrtol (cp_getvar CP_NUM, cktdojob.c:81-90).
    std::optional<int> xtrtol;

    // Pseudo-transient continuation: backward Euler companion model.
    // When ptc_g > 0, newton_solve injects ptc_g * ptc_prev[i] into rhs[i]
    // for each node (in addition to diag_gmin adding ptc_g to the diagonal).
    double ptc_g = 0.0;
    const double* ptc_prev = nullptr;
    int32_t ptc_num_nodes = 0;
};

/// Populated by the transient/DC driver before each Newton load, read by
/// state-storing devices (BSIM4v7).
/// DC op uses mode=MODEDCOP(0x10)|MODEINITJCT/FIX.
/// DC sweep uses mode=MODEDCTRANCURVE(0x40)|MODEINITJCT/FIX.
/// Transient DC preamble uses mode=MODETRANOP(0x20)|MODEINITJCT/FIX.
struct IntegratorCtx {
    int    mode  = 0;       // Shim-style CKTmode bitfield
    double ag[8] = {};      // UCB integrator coeffs (BE/Trap/Gear2)
    double delta = 0.0;
    double delta_old[8] = {};
    int    order = 1;
    int    integrate_method = 0;  // 0=trapezoidal, 1=gear
    double xmu_ratio = 1.0;     // xmu/(1-xmu), precomputed by fill_integrator_context
    double current_time = 0.0;
    double ac_freq = 0.0;
    // CKTdelmin, the minimum time step. cktdojob.c sets it from TSKdelmin,
    // which no option sets (cktntask.c does not copy it), so it is 0 for
    // .op, .dc, .ac, .tf and .pz. TRANinit sets 1e-11 * CKTmaxStep before
    // DCtran calls CKTop, so OPtran inside the transient operating point
    // sees that value.
    double delmin = 0.0;
    // CKTmaxStep. The transient drivers set it at the start of the run and
    // limit every step by it. TXL and CPL lines lower it during a load when
    // the step is longer than their delay (txlload.c, cplload.c), which is
    // why a load may write it.
    mutable double max_step = HUGE_VAL;
    // CKTbreak as the event transient and its OPtran share it: DCtran sets 1
    // before CKTop (dctran.c:195); OPtran clears it at every accepted point
    // and sets it when a permanent breakpoint cuts its step (optran.c:466,
    // 582-586), and ISRCaccept reads it (isrcacct.c:113-150). Only the event
    // transient and the event OPtran read and write it.
    bool ckt_break = false;

    double lte_coefficient() const {
        if (order <= 1) return 0.5;
        return (integrate_method == 0) ? (1.0 / 12.0) : (2.0 / 9.0);
    }

    // Published by the analysis driver (dc.cpp / transient.cpp) before the
    // Newton stamp loop so state-storing devices can read user-configured
    // temperature / tolerances without threading them through the Device
    // interface. Lifetime: the Circuit::options field (never dangling).
    const SimOptions* options = nullptr;
};

// Source specification structs (used by Python bindings and programmatic API)
struct SourceSpec {
    double dc = 0.0;
    double ac_mag = 0.0;
    double ac_phase = 0.0;
};

struct PulseSpec {
    double v1 = 0, v2 = 0, td = 0, tr = 0, tf = 0, pw = 0, per = 0;
};

struct SinSpec {
    double vo = 0, va = 0, freq = 0, td = 0, theta = 0, phase = 0;
};

enum class SpiceDialect { AUTO, NGSPICE, PSPICE };

class ParseError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Valid input that neospice cannot simulate (a device type, code model or
/// feature it does not implement). Unlike other parse errors it is never
/// tolerated in unused library text, because ngspice 47 may build the card.
class UnsupportedInputError : public ParseError {
    using ParseError::ParseError;
};

/// An input error on which ngspice 47 calls controlled_exit(status)
/// (frontend/error.c:26-43): the run ends with that exit status after
/// "ERROR: fatal error in ngspice, exit(<status>)" on stderr, which the
/// front end has already printed when this is thrown.
class ControlledExitError : public ParseError {
public:
    ControlledExitError(const std::string& what, int status)
        : ParseError(what), status_(status) {}
    int status() const { return status_; }

private:
    int status_;
};
} // namespace neospice
