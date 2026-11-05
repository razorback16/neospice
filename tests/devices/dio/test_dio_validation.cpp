// Diode (DIODevice) ngspice comparison suite.
// Tests: DC sweep (forward + reverse), AC response, transient switching.
// Each test runs the same .cir circuit through both ngspice and neospice
// and compares results within engineering tolerances.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include "devices/device_registry.hpp"
#include "parser/model_cards.hpp"

#include <cmath>
#include <complex>
#include <string>
#include <algorithm>
#include <numbers>

using namespace neospice;

// ============================================================================
// Test fixture — shared NgspiceRunner + Simulator for all diode validation
// ============================================================================

class DiodeValidation : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// ============================================================================
// Helpers for the ngspice 47 re-migration regressions. They only run
// neospice: each test makes its own ngspice 47 reference call and comparison,
// so tools/support_matrix.py attributes the evidence to that test.
// ============================================================================
namespace {

std::string circuit_path(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

DCResult neospice_dc(Simulator& sim, const std::string& name) {
    auto ckt = sim.load(circuit_path(name));
    return sim.run_dc(ckt);
}

ACResult neospice_ac(Simulator& sim, const std::string& name) {
    auto ckt = sim.load(circuit_path(name));
    auto result = std::get<ACResult>(sim.run(ckt).analysis);
    EXPECT_TRUE(result.status.converged) << name;
    return result;
}

TransientResult neospice_tran(Simulator& sim, const std::string& name) {
    auto ckt = sim.load(circuit_path(name));
    return std::get<TransientResult>(sim.run(ckt).analysis);
}

size_t signal_count(const DCResult& r) {
    return r.node_voltages.size() + r.branch_currents.size();
}

template <typename R>
size_t signal_count(const R& r) {
    return r.voltages.size() + r.currents.size();
}

} // namespace

// ============================================================================
// 1.  DC Sweep — V1 from -1V to +1V through R1 (1k) + D1 to ground
// ============================================================================

TEST_F(DiodeValidation, DCSweepNgspice) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/diode_dc_sweep.cir";

    // Run ngspice
    DCSweepResult ng_result;
    try {
        ng_result = ngspice_->run_dc_sweep(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.sweep_values.empty()) {
        FAIL() << "required ngspice returned empty DC sweep result";
    }

    // Run neospice on the same circuit
    auto ckt = sim_.load(cir_path);
    DCSweepResult cs_result = sim_.run_dc_sweep(ckt,
        {{DCSweepParam{"V1", -1.0, 1.0, 0.01}}});

    const auto sweep_error = validate_dc_sweep_data(ng_result, cs_result);
    ASSERT_TRUE(sweep_error.empty()) << sweep_error;

    ASSERT_FALSE(cs_result.sweep_values.empty());

    // Both should have the same number of sweep points (201 points: -1 to +1 step 0.01)
    ASSERT_EQ(ng_result.sweep_values.size(), cs_result.sweep_values.size())
        << "ngspice and neospice should have the same number of sweep points";

    // Compare v(out) at each sweep point
    ASSERT_TRUE(ng_result.voltages.count("v(out)") > 0)
        << "ngspice result should contain v(out)";
    ASSERT_TRUE(cs_result.voltages.count("v(out)") > 0)
        << "neospice result should contain v(out)";

    const auto& ng_vout = ng_result.voltage("out");
    const auto& cs_vout = cs_result.voltage("out");

    int mismatches = 0;
    double worst_rel_err = 0.0;
    int worst_idx = -1;

    for (size_t i = 0; i < ng_result.sweep_values.size(); ++i) {
        double ng_v = ng_vout[i];
        double cs_v = cs_vout[i];

        // Use adaptive tolerance: wider near zero-crossing (threshold region)
        // where both values are small, tighter in forward/reverse regions.
        double abstol = 1e-6;  // 1 uV absolute floor
        double reltol = 0.02;  // 2% relative tolerance

        // Near the threshold (|vout| < 0.1V), use wider tolerance
        if (std::abs(ng_v) < 0.1) {
            abstol = 1e-3;  // 1 mV for small signals near threshold
        }

        double denom = std::max(std::abs(ng_v), abstol);
        double rel_err = std::abs(ng_v - cs_v) / denom;

        if (rel_err > worst_rel_err) {
            worst_rel_err = rel_err;
            worst_idx = static_cast<int>(i);
        }

        if (rel_err > reltol && std::abs(ng_v - cs_v) > abstol) {
            ++mismatches;
        }
    }

    // Allow up to 5% of points to mismatch (near threshold transitions)
    int max_mismatches = static_cast<int>(ng_result.sweep_values.size()) / 20;
    EXPECT_LE(mismatches, max_mismatches)
        << mismatches << "/" << ng_result.sweep_values.size()
        << " sweep points exceed tolerance. Worst relative error: "
        << worst_rel_err << " at sweep index " << worst_idx
        << " (V1=" << ng_result.sweep_values[worst_idx]
        << ", ngspice v(out)=" << ng_vout[worst_idx]
        << ", neospice v(out)=" << cs_vout[worst_idx] << ")";

    // Verify basic diode physics: forward bias region (V1 >= 2V)
    // should produce v(out) between 0.4V and 0.9V (diode drop)
    for (size_t i = 0; i < cs_result.sweep_values.size(); ++i) {
        if (cs_result.sweep_values[i] >= 2.0) {
            double v_out = cs_vout[i];
            EXPECT_GT(v_out, 0.4)
                << "Forward-biased diode voltage should be > 0.4V at V1="
                << cs_result.sweep_values[i];
            EXPECT_LT(v_out, 0.9)
                << "Forward-biased diode voltage should be < 0.9V at V1="
                << cs_result.sweep_values[i];
        }
    }

    // Reverse bias region (V1 < -0.5V): v(out) should be near V1
    // (almost no current flows, so negligible drop across R1)
    for (size_t i = 0; i < cs_result.sweep_values.size(); ++i) {
        if (cs_result.sweep_values[i] <= -0.5) {
            double v_out = cs_vout[i];
            EXPECT_NEAR(v_out, cs_result.sweep_values[i], 0.01)
                << "Reverse-biased: v(out) should be near V1 at V1="
                << cs_result.sweep_values[i];
        }
    }
}

// ============================================================================
// 2.  AC Response — Diode biased at DC=5V through R1=1k, AC sweep 1Hz-1MHz
//
// Tests the small-signal model including junction capacitance (CJO=10p,
// TT=5n).  At low frequencies the response is a resistive divider
// rd/(R1+rd).  At high frequencies the diode capacitance shunts more
// signal, changing the impedance.  The MODEINITSMSIG evaluation pass
// populates the capacitance state before ac_stamp() reads it.
// ============================================================================

TEST_F(DiodeValidation, ACResponseNgspice) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/diode_ac_response.cir";

    // Run ngspice
    ACResult ng_result;
    try {
        ng_result = ngspice_->run_ac(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.frequency.empty()) {
        FAIL() << "required ngspice returned empty AC result";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    ACResult cs_result = sim_.run_ac(ckt, AnalysisCommand::DEC, 10, 1.0, 1e6);

    ASSERT_FALSE(cs_result.frequency.empty());

    ASSERT_EQ(ng_result.frequency.size(), cs_result.frequency.size())
        << "Frequency point count mismatch";

    auto cmp = compare_ac(ng_result, cs_result, {1e-4, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "AC comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify basic AC physics: diode shunts signal to ground through rd.
    // With V1=5V, R1=1k, diode Vd~0.7V: Id = (5-0.7)/1k = 4.3mA
    // rd = NVt/Id = 0.026/4.3e-3 ~ 6 ohm
    // v(out)/v(in) = rd/(R1+rd) = 6/1006 ~ 0.006
    ASSERT_TRUE(cs_result.voltages.count("v(out)") > 0);
    const auto& cs_vout = cs_result.voltage("out");

    double gain_low = std::abs(cs_vout[0]);
    EXPECT_LT(gain_low, 0.05)
        << "AC gain at low frequency should be small (diode shunts signal)";
    EXPECT_GT(gain_low, 1e-6)
        << "AC gain should not be zero";
}

// ============================================================================
// 3.  Transient — Diode switching with pulse source (1us rise/fall)
//
// Circuit: V1 PULSE(0,5,0,1u,1u,5u,12u) -> R1(1k) -> D1 -> GND
// Compare v(out) waveform between ngspice and neospice.
// ============================================================================

TEST_F(DiodeValidation, TransientSwitchingNgspice) {
    std::string cir_path = std::string(TEST_CIRCUITS_DIR) + "/diode_transient.cir";

    // Run ngspice
    TransientResult ng_result;
    try {
        ng_result = ngspice_->run_transient(cir_path);
    } catch (const std::exception& e) {
        FAIL() << "required ngspice not available or failed: " << e.what();
    }

    if (ng_result.time.empty()) {
        FAIL() << "required ngspice returned empty transient result";
    }

    // Run neospice
    auto ckt = sim_.load(cir_path);
    TransientResult cs_result = sim_.run_transient(ckt, 100e-9, 36e-6);

    ASSERT_FALSE(cs_result.time.empty());
    ASSERT_GT(cs_result.time.back(), 30e-6)
        << "Simulation should reach near final time";

    // Compare v(out) only (skip v(in) which is the pulse source and has
    // sharp edges that cause interpolation mismatch between simulators).
    // Strip all signals except v(out) from the ngspice result before
    // using the framework comparator.
    TransientResult ng_filtered;
    ng_filtered.time = ng_result.time;
    if (ng_result.voltages.count("v(out)") > 0) {
        ng_filtered.voltages["v(out)"] = ng_result.voltage("out");
    }
    // Do not include currents — i(v1) has the same sharp-edge issue.

    // Compare at ngspice's time grid with interpolation of neospice.
    // Tolerance: 10% relative, 50mV absolute — accounts for timestep
    // control differences near switching edges.
    auto cmp = compare_transient(ng_filtered, cs_result, {1e-1, 5e-2});
    EXPECT_TRUE(cmp.passed)
        << "Transient comparison failed. Worst: " << cmp.worst_signal
        << " error: " << cmp.worst_error;

    // Verify basic transient physics
    ASSERT_TRUE(cs_result.voltages.count("v(out)") > 0);
    const auto& v_out = cs_result.voltage("out");

    // During pulse high (V1=5V), diode should be forward biased:
    // v(out) ~ 0.6-0.8V (diode forward drop).
    // Find a time point during the first pulse high period (around t=3us,
    // well after the 1us rise time completes at t=1us).
    int idx_high = -1;
    for (size_t i = 0; i < cs_result.time.size(); ++i) {
        if (cs_result.time[i] >= 3e-6) {
            idx_high = static_cast<int>(i);
            break;
        }
    }
    ASSERT_GE(idx_high, 0) << "Could not find t=3us time point";
    EXPECT_GT(v_out[idx_high], 0.4)
        << "Diode should be forward biased during pulse high";
    EXPECT_LT(v_out[idx_high], 0.9)
        << "Diode forward voltage should be < 0.9V";

    // During pulse low (V1=0V), diode should be off:
    // v(out) ~ 0V (no current flowing).
    // The pulse goes low at t=6us (0 + 1u rise + 5u width = 6us),
    // then after 1u fall time at t=7us, it's fully low.
    // Check at t=9us (well into the low period).
    int idx_low = -1;
    for (size_t i = 0; i < cs_result.time.size(); ++i) {
        if (cs_result.time[i] >= 9e-6) {
            idx_low = static_cast<int>(i);
            break;
        }
    }
    ASSERT_GE(idx_low, 0) << "Could not find t=9us time point";
    EXPECT_NEAR(v_out[idx_low], 0.0, 0.1)
        << "Diode should be off during pulse low";
}

// ============================================================================
// 5.  PSpice-compat RS=0 virtual series conductance (DIOconductance=1e4)
//
// ngspice diosetup.c:199-205 sets DIOconductance=1e4 (100 microOhm) for diodes
// with RS unspecified/zero, but only under -D ngbehavior=ps/lt/psa. The KiCad
// model test harness runs ngspice with ngbehavior=psa. For undriven GenSemiTVS2
// TVS networks this 1e4 conductance introduces a tiny IEEE-754 Jacobian
// perturbation (gd=gmin swallowed inside gd+1e4) that tips the degenerate
// near-zero DC equilibrium to the side ngspice-psa converges to (v(net_2) ~
// -1.0073e-06). neospice auto-detects PSpice dialect from the netlist (the RES
// model card) and must reproduce that equilibrium. Outside compat mode the
// value stays 0 (matching default/libngspice behavior).
//
// This is a self-contained equilibrium check (the libngspice runner used by the
// other tests does not run in psa mode, so the reference number is the verified
// ngspice -D ngbehavior=psa output, not a live comparison).
// ============================================================================
TEST_F(DiodeValidation, PspiceCompatRsZeroEquilibrium) {
    // GenSemiTVS2 1_5ke100a TVS model, reduced to the undriven two-resistor
    // fixture the KiCad harness builds. The ".MODEL RLMOD RES" card forces
    // PSpice-dialect auto-detection -> pspice_compat=true.
    const std::string netlist =
        "* gensemi tvs rs=0 compat equilibrium\n"
        ".subckt onefiveke100a 9 2\n"
        "DF 9 90 DFMOD\n"
        ".MODEL DFMOD D N=1.82488 IS=5.01399E-008 RS=0.00763893 EG=1.11 XTI=3 CJO=4E-010 VJ=1.43005 M=0.35 FC=0.5 TT=1E-008 TNOM=25\n"
        "RL 9 90 RLMOD 1.026E+008\n"
        ".MODEL RLMOD RES TC1=0 TC2=0\n"
        "RBD 90 4 3.35237\n"
        "EBD 4 3 10 20 1\n"
        "DBD 3 9 DBDMOD\n"
        ".MODEL DBDMOD D IS=1E-015 N=0.5 T_ABS=25 TNOM=25\n"
        "IBVC 0 10 0.001\n"
        "RBVC 10 0 RBVCMOD 100000\n"
        ".MODEL RBVCMOD RES TC1=0.00106\n"
        "RBDX 20 23 3.35237\n"
        "DBVC 23 0 DBDMOD\n"
        "IBVD 0 20 0.001\n"
        "L1 90 2 1E-015\n"
        ".ends onefiveke100a\n"
        "X1 net_9 net_2 onefiveke100a\n"
        "R_9 net_9 0 100k\n"
        "R_2 net_2 0 100k\n"
        ".op\n"
        ".end\n";

    auto ckt = sim_.parse(netlist);
    // PSpice constructs (RES model card) must auto-select compat mode. In
    // ngspice 47 compat mode changes two things here: T_ABS=25 becomes the
    // DBDMOD instances' default temperature (inpcompat.c), and an RS=0 diode
    // gets a series resistance only if the diode_rser variable is set
    // (diosetup.c). It is not set, so DBDMOD has no series conductance. The
    // hardcoded 1e4 S of older ngspice versions is gone.
    EXPECT_TRUE(ckt.options.pspice_compat)
        << "PSpice-dialect netlist should enable pspice_compat";

    auto dc = sim_.run_dc(ckt);
    double v_net2 = dc.voltage("net_2");

    // ngspice 47 -D ngbehavior=psa reference: v(net_2) = 7.949695e-06
    // (without psa, 7.950208e-06). The earlier -1.00726e-06 reference came
    // from a pre-47 ngspice that forced a 1e4 S conductance.
    EXPECT_NEAR(v_net2, 7.949695e-06, 1e-11)
        << "v(net_2)=" << v_net2 << " should match the ngspice 47 psa "
        << "equilibrium (7.949695e-06)";
}

// ============================================================================
//  IKF/IKK below epsmin -> high-injection rolloff disabled
//
// ngspice diosetup.c:93-104 disables the high-injection knee-current effect
// when IKF (forward) or IKK (reverse) is given but smaller than CKTepsmin
// (default 1e-28, cktntask.c:141), printing "Warning: IKF too small - model
// effect disabled!". Some vendor diode models (e.g. ph_diode.lib BAS221) carry
// an absurd IKF (1.866e-186) that, if applied, collapses the forward current
// via the sqrt(IKF/(IKF+cd)) rolloff. Without the guard, neospice gave
// i(V1)=-7.96e-13 instead of ngspice's -2.42478e-04. The guard makes the knee
// effect disappear so only the diffusion + recombination terms remain.
//
// Self-contained: reference value is the verified ngspice -D ngbehavior=psa
// output for the same .op fixture.
// ============================================================================
TEST_F(DiodeValidation, ForwardKneeBelowEpsminDisabled) {
    // BAS221 recombination diode params with the absurd IKF that must be
    // disabled. With IKF active the current collapses to ~-8e-13.
    const std::string netlist =
        "* bas221 tiny ikf must be disabled\n"
        "V1 anode 0 0.7\n"
        "D1 anode 0 DREC\n"
        ".MODEL DREC D IS=10.010E-21 N=4.995 RS=1.0000E-3 IKF=1.8660E-186 "
        "ISR=1.3340E-9 NR=2.100 CJO=598e-15 M=.3333 VJ=.75 BV=330.09 "
        "IBV=2.7225E-3 TT=52.960E-9\n"
        ".op\n"
        ".end\n";

    auto ckt = sim_.parse(netlist);
    auto dc = sim_.run_dc(ckt);
    double i_v1 = dc.current("v1");

    // Verified ngspice -D ngbehavior=psa reference: i(V1) = -2.42478e-04.
    EXPECT_NEAR(i_v1, -2.42478e-04, 1e-8)
        << "i(V1)=" << i_v1 << " should match ngspice-psa (-2.42478e-04); a "
        << "near-zero value (~-8e-13) means the IKF<epsmin guard was missing "
        << "and the high-injection rolloff was wrongly applied";
}

// Sanity: a physically-sized IKF (above epsmin) must still take effect, i.e.
// the guard must not disable a legitimate knee current.
TEST_F(DiodeValidation, ForwardKneeAboveEpsminActive) {
    auto run = [&](const std::string& ikf) {
        const std::string netlist =
            "* knee current active check\n"
            "V1 anode 0 0.8\n"
            "D1 anode 0 DK\n"
            ".MODEL DK D IS=1e-14 N=1 RS=0 IKF=" + ikf + "\n"
            ".op\n.end\n";
        auto ckt = sim_.parse(netlist);
        auto dc = sim_.run_dc(ckt);
        return dc.current("v1");
    };
    // A real 1mA knee noticeably limits forward current vs a huge (effectively
    // disabled) knee; the two must differ -> the guard left the real one alone.
    double i_small_knee = run("1e-3");
    double i_no_knee    = run("1e30");
    EXPECT_NE(i_small_knee, i_no_knee)
        << "a real IKF=1mA must still roll off forward current";
    EXPECT_LT(std::abs(i_small_knee), std::abs(i_no_knee))
        << "the 1mA knee should limit current below the un-kneed case";
}

// ngspice 47 diotemp.c preserves M and M*(1+TM1*dT+TM2*dT*dT).
// Values above0.9 remain valid inputs to the ngspice47 capacitance model.
TEST_F(DiodeValidation, GradingCoefficientCapacitanceAnalytic) {
    auto ckt = sim_.load(std::string(TEST_CIRCUITS_DIR) + "/diode_grading_ac.cir");
    const auto result = sim_.run_ac(ckt, AnalysisCommand::DEC, 2, 1e3, 1e5);
    ASSERT_TRUE(result.status.converged);
    ASSERT_EQ(result.frequency.size(), 5u);
    EXPECT_DOUBLE_EQ(result.frequency.front(), 1e3);
    EXPECT_NEAR(result.frequency.back(), 1e5, 1e-9);
    // TLEVC=1, CTA=TPB=0 keep CJO and VJ fixed while TM1/TM2 vary M.
    // Reverse-bias capacitance: C = CJO * (1 - V/VJ)^(-M(T)).
    const std::pair<const char*, double> branches[] = {
        {"vhalf", .5}, {"vlimit", .9}, {"vabove", .91}, {"vhigh", 1.2},
        {"vcold", .8 * (1 - .2 + .04)}, {"vhot", .8 * (1 + .2 + .04)},
        {"vrawcold", 1.2 * .8}, {"vrawhot", 1.2 * 1.2},
        {"vdelta", .8 * (1 + .2 + .04)}, {"vzero", .8 * (1 - .27 + .0729)},
    };
    for (const auto& [source, grading] : branches) {
        SCOPED_TRACE(source);
        const auto& current = result.current(source);
        ASSERT_EQ(current.size(), result.frequency.size());
        const double expected = 100e-12 * std::pow(3.0, -grading);
        for (std::size_t i = 0; i < current.size(); ++i) {
            ASSERT_TRUE(std::isfinite(current[i].real()));
            ASSERT_TRUE(std::isfinite(current[i].imag()));
            const double capacitance = -current[i].imag() /
                (2 * std::numbers::pi * result.frequency[i]);
            EXPECT_NEAR(capacitance, expected, expected * 1e-10);
        }
    }
}

TEST_F(DiodeValidation, GradingCoefficientACNgspice) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_grading_ac.cir";
    const auto reference = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_ac(ckt, AnalysisCommand::DEC, 2, 1e3, 1e5);
    const auto cmp = compare_ac(reference, actual, {1e-4, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

TEST_F(DiodeValidation, GradingCoefficientTransientNgspice) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_grading_transient.cir";
    const auto reference = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_transient(ckt, 10e-9, 4e-6);
    const auto cmp = compare_transient(reference, actual, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

TEST_F(DiodeValidation, InstanceTemperatureNoiseNgspice) {
    for (const auto* variant : {"hot", "delta", "zero"}) {
        SCOPED_TRACE(variant);
        const auto path = std::string(TEST_CIRCUITS_DIR) +
            "/diode_temperature_noise_" + variant + ".cir";
        const auto reference = ngspice_->run_noise(path);
        auto ckt = sim_.load(path);
        const auto actual = sim_.run_noise(ckt, "out", "v1", ACMode::DEC, 2, 100, 1e4);
        const auto cmp = compare_noise(reference, actual, {3e-4, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }
}

// ----------------------------------------------------------------------------
// Grading coefficient exactly M=1.
//
// ngspice 47 divides by 1-M in the depletion charge (dioload.c:538) and in
// the forward-region constant F1 (diotemp.c:192), so for M=1 both are 0/0.
// The capacitances are finite, so AC is well defined at both reverse and
// forward bias, and the two engines must agree there. In transient the NaN
// charge makes ngspice 47 abort at the initial time point. neospice must also
// fail explicitly rather than report a waveform. The analytic M=1 limit
// (czero*VJ*-ln(1-vd/VJ)) is finite, so this is an ngspice 47 limitation.
// neospice does not substitute the limit, because no reference exists to
// validate it. If ngspice 47 behavior changes, this test fails and the case
// must be compared.
// ----------------------------------------------------------------------------
TEST_F(DiodeValidation, GradingCoefficientOneACNgspice) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_m1_ac.cir";
    const auto reference = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    const auto actual = std::get<ACResult>(sim_.run(ckt).analysis);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_ac(reference, actual, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(cmp.signals.size(), reference.voltages.size() + reference.currents.size());
    for (const auto& [name, values] : actual.voltages)
        for (const auto& value : values)
            ASSERT_TRUE(std::isfinite(value.real()) && std::isfinite(value.imag())) << name;
}

TEST_F(DiodeValidation, GradingCoefficientOneTransientFailsInBothEngines) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_m1_transient.cir";
    constexpr double tstop = 20e-9;
    bool reference_completed = false;
    try {
        const auto reference = ngspice_->run_transient(path);
        reference_completed = reference.status.converged && !reference.time.empty() &&
                              reference.time.back() >= tstop * (1 - 1e-9);
    } catch (const std::exception&) {
    }
    EXPECT_FALSE(reference_completed)
        << "ngspice 47 now simulates M=1 in transient; compare the waveforms";

    auto ckt = sim_.load(path);
    ckt.options.no_throw = true;
    const auto actual = std::get<TransientResult>(sim_.run(ckt).analysis);
    EXPECT_FALSE(actual.status.converged)
        << "neospice completed a transient whose depletion charge is 0/0";
    for (const auto& [name, values] : actual.voltages)
        for (double value : values) ASSERT_TRUE(std::isfinite(value)) << name;
}

// ----------------------------------------------------------------------------
// Instance geometry: scale suffixes, explicit defaults, PERIM, level 3 W/L.
//
// ngspice 47 reads every instance value with the SPICE number parser and
// records which parameters were given. diosetup.c lets an explicit AREA=1 or
// PJ=0 override the model's AREA/PJ. Level 3 derives area and perimeter from
// W and L. The deck exercises each case on its own branch.
// ----------------------------------------------------------------------------
TEST_F(DiodeValidation, InstanceGeometryOperatingPointNgspice47) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_instance_geometry.cir";
    const auto reference = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    const auto cmp = compare_dc(reference, actual, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(reference.node_voltages.size() + reference.branch_currents.size(),
              cmp.signals.size());
}

// The registry builder (used by programmatic construction) must honor the same
// given/default distinction as the netlist parser.
TEST_F(DiodeValidation, RegistryGeometryMatchesNetlistNgspice47) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_instance_geometry.cir";
    const auto reference = ngspice_->run_dc(path);

    struct Case {
        const char* source;
        const char* anode;
        const char* diode;
        std::unordered_map<std::string, double> params;
    };
    const Case cases[] = {
        {"v1", "a1", "d1", {{"pj", 100e-6}}},
        {"v2", "a2", "d2", {{"area", 1.0}, {"pj", 0.0}}},
        {"v4", "a4", "d4", {{"perim", 5.0}}},
        {"v6", "a6", "d6", {{"area", 1.5}}},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.diode);
        Circuit circuit;
        const auto a = circuit.node(c.anode);
        const auto d = circuit.node(c.diode);
        circuit.V(c.source, a, GND, 1.0);
        circuit.R("r", a, d, 1e3);
        ModelCard model;
        model.name = "da";
        model.type = "d";
        model.params = {{"is", 1e-14}, {"jsw", 1e-12}, {"cjo", 1e-12}, {"cjsw", 1e-12},
                        {"rs", 2.0}, {"area", 3.0}, {"pj", 2.0}};
        auto& registry = DeviceRegistry::get_default();
        auto holder = registry.create_model_card("d", 0, model);
        ASSERT_NE(holder, nullptr);
        const int32_t nodes[] = {static_cast<int32_t>(d), static_cast<int32_t>(GND)};
        auto device = registry.build_device('d', "d1", nodes, c.params, *holder);
        ASSERT_NE(device, nullptr);
        circuit.add_model_card_raw(std::move(holder), "da", "d");
        circuit.add_device(std::move(device));
        const auto actual = sim_.run_dc(circuit);

        const std::string current = std::string("i(") + c.source + ")";
        const double expected = reference.branch_currents.at(current);
        const double got = actual.branch_currents.at(current);
        EXPECT_LE(std::abs(got - expected), 1e-3 * std::max(std::abs(expected), 1e-9))
            << current << " expected " << expected << " got " << got;
    }
}

// ngspice 47 diosetup.c rejects diode model level 2.
TEST_F(DiodeValidation, Level2ModelRejectedLikeNgspice47) {
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_level2.cir";
    bool reference_solved = false;
    try {
        const auto reference = ngspice_->run_dc(path);
        reference_solved = !reference.node_voltages.empty();
    } catch (const std::exception&) {
    }
    EXPECT_FALSE(reference_solved) << "ngspice 47 now accepts diode level 2";
    EXPECT_THROW((void)sim_.load(path), ParseError);
}

// ============================================================================
// ngspice 47 diode re-migration regressions.
//
// The diode was translated from a pre-47 ngspice. ngspice 47 folds the
// instance multiplier M into every scaled term inside the device (IS, JSW,
// ISR, IKF/IKR/IKP, IBV at level 1, RS/RSW and the capacitances), computes
// the sidewall current separately from the bottom current (IKF applies only
// to the bottom, IKP to the sidewall), and adds the separate sidewall
// junction (RSW), the level 3 metal/poly capacitances, the TLEV=2 bandgap
// model and soft reverse recovery (VP). Each deck exercises one of these
// against ngspice 47 at the standard tolerance.
//
// Three ngspice 47 diode defects are proven with ngspice 47 itself and kept
// out of neospice (docs/diode-coolmos-investigation.md, "ngspice 47 diode
// defects"). For decks that hit them, neospice runs the original deck and the
// reference is ngspice 47 on an equivalent deck that avoids the defect. The
// original ngspice 47 run must still differ from that equivalent; if it stops
// differing, ngspice has fixed the defect and the test should go back to
// direct comparison.
// ============================================================================

TEST_F(DiodeValidation, MultiplierDCNgspice47) {
    const auto reference = ngspice_->run_dc(circuit_path("diode_multiplier_dc.cir"));
    const auto cmp = compare_dc(reference, neospice_dc(sim_, "diode_multiplier_dc.cir"),
                                {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());
}

TEST_F(DiodeValidation, MultiplierACNgspice47) {
    const auto reference = ngspice_->run_ac(circuit_path("diode_multiplier_ac.cir"));
    const auto cmp = compare_ac(reference, neospice_ac(sim_, "diode_multiplier_ac.cir"),
                                {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());
}

TEST_F(DiodeValidation, MultiplierTransientNgspice47) {
    const auto reference = ngspice_->run_transient(circuit_path("diode_multiplier_tran.cir"));
    const auto cmp = compare_transient(
        reference, neospice_tran(sim_, "diode_multiplier_tran.cir"), {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());
}

TEST_F(DiodeValidation, SidewallDominatedDCNgspice47) {
    const auto reference = ngspice_->run_dc(circuit_path("diode_sidewall_dominated.cir"));
    const auto cmp = compare_dc(reference, neospice_dc(sim_, "diode_sidewall_dominated.cir"),
                                {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());
}

TEST_F(DiodeValidation, SeparateSidewallACNgspice47) {
    const auto reference = ngspice_->run_ac(circuit_path("diode_sidewall_ac.cir"));
    const auto cmp = compare_ac(reference, neospice_ac(sim_, "diode_sidewall_ac.cir"),
                                {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());
}

TEST_F(DiodeValidation, SeparateSidewallTransientNgspice47) {
    // ngspice 47 stores the RSW sidewall capacitance as its charge
    // (dioload.c:596) and uses the bottom F1 in the sidewall forward charge
    // (dioload.c:559). The reference is the two-diode ngspice 47 equivalent.
    const auto reference =
        ngspice_->run_transient(circuit_path("diode_sidewall_tran_equiv.cir"));
    const auto cmp = compare_transient(
        reference, neospice_tran(sim_, "diode_sidewall_tran.cir"), {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());

    const auto defective = ngspice_->run_transient(circuit_path("diode_sidewall_tran.cir"));
    EXPECT_FALSE(compare_transient(reference, defective, {1e-3, 1e-9}).passed)
        << "ngspice 47 now matches the bug-free equivalent";
}

TEST_F(DiodeValidation, MergedSidewallTransientNgspice47) {
    // Without RSW the sidewall charge is part of the bottom junction's charge
    // and the waveform crosses FCS*VJSW just after a Newton-failure step cut.
    // ngspice 47 uses the bottom F1 there (dioload.c:559), so the reference is
    // the two-diode ngspice 47 equivalent behind an explicit series resistor.
    // Its node k has no counterpart in the single-diode deck.
    auto reference =
        ngspice_->run_transient(circuit_path("diode_sidewall_merged_tran_equiv.cir"));
    ASSERT_EQ(std::erase_if(reference.voltages,
                            [](const auto& item) { return item.first == "v(k)"; }),
              1u)
        << "equivalent deck node k not found";
    const auto cmp = compare_transient(
        reference, neospice_tran(sim_, "diode_sidewall_merged_tran.cir"), {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());

    const auto defective =
        ngspice_->run_transient(circuit_path("diode_sidewall_merged_tran.cir"));
    EXPECT_FALSE(compare_transient(reference, defective, {1e-3, 1e-9}).passed)
        << "ngspice 47 now matches the bug-free equivalent";
}

TEST_F(DiodeValidation, LevelAreaPerimeterScalingACNgspice47) {
    // ngspice 47 applies M twice to a level 3 W/L diode (diosetup.c:336-337
    // and diotemp.c), so DA4 (M=2) is compared with two parallel M=1 diodes.
    const auto reference = ngspice_->run_ac(circuit_path("diode_level_geometry_equiv.cir"));
    const auto cmp = compare_ac(reference, neospice_ac(sim_, "diode_level_geometry.cir"),
                                {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());

    const auto defective = ngspice_->run_ac(circuit_path("diode_level_geometry.cir"));
    EXPECT_FALSE(compare_ac(reference, defective, {1e-3, 1e-9}).passed)
        << "ngspice 47 now matches the bug-free equivalent";
}

TEST_F(DiodeValidation, BreakdownAndTemperatureModelsNgspice47) {
    const auto reference = ngspice_->run_dc(circuit_path("diode_breakdown_temperature.cir"));
    const auto cmp = compare_dc(
        reference, neospice_dc(sim_, "diode_breakdown_temperature.cir"), {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(signal_count(reference), cmp.signals.size());
}

TEST_F(DiodeValidation, SoftReverseRecoveryTransientNgspice47) {
    // ngspice 47 prints the generated recovery-charge node as v(d1#qp).
    // neospice models the same node (diosetup.c "qp") but keeps it private,
    // so that one observable is checked as allocation, not as a waveform;
    // every public signal, including the recovery current i(v1), is compared.
    const auto path = std::string(TEST_CIRCUITS_DIR) + "/diode_soft_recovery_tran.cir";
    auto reference = ngspice_->run_transient(path);
    const auto erased = std::erase_if(reference.voltages, [](const auto& item) {
        return item.first.find("d1#qp") != std::string::npos;
    });
    ASSERT_EQ(erased, 1u) << "reference qp node name changed";
    auto ckt = sim_.load(path);
    const auto actual = std::get<TransientResult>(sim_.run(ckt).analysis);
    const auto cmp = compare_transient(reference, actual, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(reference.voltages.size() + reference.currents.size(), cmp.signals.size());

    std::vector<std::string> internal;
    for (int32_t i = 0; i < ckt.num_nodes(); ++i) {
        if (ckt.is_internal_node(i)) internal.push_back(ckt.node_name(i));
    }
    // Only VP != 0 with TT != 0 creates the node (D2 has no VP).
    EXPECT_EQ(std::count(internal.begin(), internal.end(), "__D1_qp"), 1);
    EXPECT_EQ(std::count(internal.begin(), internal.end(), "__D2_qp"), 0);
}

// ============================================================================
// Analytic checks for the three ngspice 47 diode defects neospice does not
// copy. In each deck ngspice 47 gives a non-physical result (measured values
// in docs/diode-coolmos-investigation.md).
// ============================================================================

TEST_F(DiodeValidation, SeparateSidewallChargeCurrentIsCdVdt) {
    // ngspice 47 dioload.c:596 stores the RSW sidewall capacitance as its
    // charge. On a reverse ramp the sidewall current must be C(V)*dV/dt;
    // ngspice 47 gives 2.06 uA instead of 5.00 uA at t=0+ and 0.147 uA
    // instead of 2.60 uA at -5 V.
    const std::string netlist =
        "RSW sidewall charge\n"
        ".model DR D IS=1e-20 JSW=1e-20 CJO=0 CJSW=1e-12 VJSW=0.8 MJSW=0.33 RSW=1e-3 PJ=1\n"
        "V1 a 0 PWL(0 0 1u -5)\n"
        "D1 a 0 DR\n"
        ".tran 10n 1u\n"
        ".end\n";
    auto ckt = sim_.parse(netlist);
    const auto tran = std::get<TransientResult>(sim_.run(ckt).analysis);
    const auto& v = tran.voltage("a");
    const auto& i = tran.current("v1");
    ASSERT_GT(tran.time.size(), 20u);
    constexpr double slope = -5.0 / 1e-6;
    for (size_t k = 1; k < tran.time.size(); ++k) {
        const double c = 1e-12 * std::pow(1.0 - v[k] / 0.8, -0.33);
        const double expected = -c * slope;  // the source branch current is -I(diode)
        EXPECT_NEAR(i[k], expected, 2e-3 * std::abs(expected))
            << "t=" << tran.time[k] << " v=" << v[k];
    }
}

TEST_F(DiodeValidation, MergedSidewallChargeIgnoresBottomJunctionShape) {
    // ngspice 47 dioload.c:559 uses the bottom F1 in the sidewall forward
    // charge. With CJO=0 the bottom VJ cannot matter, but in ngspice 47 the
    // VJ=1 diode rings at +-70 uA after crossing FCS*VJSW = 0.2 V while the
    // VJ=VJSW diode carries the expected 0.40-0.85 uA.
    const std::string netlist =
        "sidewall f1\n"
        ".model DA D IS=1e-30 JSW=1e-30 CJO=0 VJ=1.0 M=0.5 FC=0.5 CJSW=1e-12 VJSW=0.4 MJSW=0.5 FCS=0.5 PJ=1\n"
        ".model DB D IS=1e-30 JSW=1e-30 CJO=0 VJ=0.4 M=0.5 FC=0.5 CJSW=1e-12 VJSW=0.4 MJSW=0.5 FCS=0.5 PJ=1\n"
        "V1 a 0 PWL(0 0 1u 0.4)\n"
        "V2 b 0 PWL(0 0 1u 0.4)\n"
        "D1 a 0 DA\n"
        "D2 b 0 DB\n"
        ".tran 10n 1u\n"
        ".end\n";
    auto ckt = sim_.parse(netlist);
    const auto tran = std::get<TransientResult>(sim_.run(ckt).analysis);
    const auto& v = tran.voltage("a");
    const auto& i1 = tran.current("v1");
    const auto& i2 = tran.current("v2");
    ASSERT_GT(tran.time.size(), 20u);
    ASSERT_GT(v.back(), 0.39);
    for (size_t k = 1; k < tran.time.size(); ++k) {
        EXPECT_NEAR(i1[k], i2[k], 1e-9 * std::abs(i2[k]) + 1e-18) << "t=" << tran.time[k];
        EXPECT_LT(std::abs(i1[k]), 1e-6) << "t=" << tran.time[k];
    }
}

TEST_F(DiodeValidation, Level3WidthLengthMultiplierAppliedOnce) {
    // ngspice 47 multiplies the level 3 W/L area and perimeter by M
    // (diosetup.c:336-337) and scales IS/JSW/CJ by M again in diotemp.c, so
    // for M=2 ngspice 47 gives 5.872e-08 A against 2 x 1.468e-08 A for two
    // M=1 instances.
    const std::string netlist =
        "level 3 multiplier\n"
        ".model D3M D LEVEL=3 IS=1e-4 JSW=1e-9 RS=1e-3 CJO=1e-4 CJSW=1e-10 XW=1u\n"
        "V1 a 0 0.6\n"
        "V2 b 0 0.6\n"
        "DM a 0 D3M W=10u L=4u M=2\n"
        "DP1 b 0 D3M W=10u L=4u\n"
        "DP2 b 0 D3M W=10u L=4u\n"
        ".op\n"
        ".end\n";
    auto ckt = sim_.parse(netlist);
    const auto dc = sim_.run_dc(ckt);
    const double i_m2 = dc.current("v1");
    const double i_parallel = dc.current("v2");
    // Newton stops within ABSTOL (1e-12 A) and each instance adds GMIN, so
    // 1e-11 A bounds the solution noise; the ngspice 47 error is 2.9e-08 A.
    EXPECT_NEAR(i_parallel, -2.0 * 1.468071e-08, 1e-11);
    EXPECT_NEAR(i_m2, i_parallel, 1e-11);
}
