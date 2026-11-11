// ngspice 47 comparisons for the BSIM4 device (src/spicelib/devices/bsim4,
// BSIM4.8.3), which INPdomodel (inpdomod.c:297-314) selects for a LEVEL 14 or
// 54 card with no VERSION, VERSION "default" or a VERSION text that starts
// with 4.8. A card with VERSION 4.7 selects BSIM4v7 (tests/devices/bsim4v7).
//
// The first group runs the default-VERSION decks that the BSIM4v7 tests run
// with VERSION 4.7. The second group exercises what 4.8 changed against 4.7:
// mobMod 4 to 6, KETAC, the mult_i/mult_q/mult_fn instance multipliers, the
// GIDL clamp and the mapping of every 4.8 VERSION text to 4.8.3.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/bsim4/bsim4_device.hpp"
#include "devices/bsim4v7/bsim4v7_device.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <cmath>
#include <string>
#include <variant>

using namespace neospice;

namespace {

std::string circuit(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

template <typename Map>
void erase_internal_signals(Map& signals) {
    std::erase_if(signals, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
}

// Every MOSFET of the deck is the 4.8 BSIM4 device, in the 47 BSIM4 slot of
// DEVices (dev.c).
void expect_all_bsim4(Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices()) {
        if (dynamic_cast<const BSIM4v7Device*>(d.get()))
            ADD_FAILURE() << d->name() << " is a BSIM4v7 device";
        if (const auto* b4 = dynamic_cast<const BSIM4Device*>(d.get())) {
            EXPECT_EQ(b4->ngspice_device_type(), NgspiceDeviceType::bsim4);
            ++count;
        }
    }
    EXPECT_GT(count, 0);
}

class Bsim4Compare : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    void expect_op(const std::string& name, Tolerance tol = {1e-9, 1e-12}) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
        erase_internal_signals(expected.node_voltages);
        auto ckt = sim_.load(path);
        expect_all_bsim4(ckt);
        const auto actual = sim_.run_dc(ckt);
        const auto cmp = compare_dc(expected, actual, tol);
        EXPECT_TRUE(cmp.passed) << name << " worst: " << cmp.worst_signal
                                << " error: " << cmp.worst_error;
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                  cmp.signals.size());
    }

    void expect_dc_sweep(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_dc_sweep(path);
        ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        erase_internal_signals(expected.currents);
        auto ckt = sim_.load(path);
        expect_all_bsim4(ckt);
        auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
        const auto cmp = compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis),
                                          {1e-9, 1e-12});
        EXPECT_TRUE(cmp.passed) << name << " worst: " << cmp.worst_signal
                                << " error: " << cmp.worst_error;
    }

    void expect_transient(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        erase_internal_signals(expected.currents);
        auto ckt = sim_.load(path);
        expect_all_bsim4(ckt);
        auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto cmp = compare_transient(expected, std::get<TransientResult>(run.analysis),
                                           {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << name << " worst: " << cmp.worst_signal
                                << " error: " << cmp.worst_error;
    }

    void expect_ac(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_ac(path);
        ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        auto ckt = sim_.load(path);
        expect_all_bsim4(ckt);
        auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
        const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << name << " worst: " << cmp.worst_signal
                                << " error: " << cmp.worst_error;
    }
};

}  // namespace

// --- Default-VERSION decks --------------------------------------------------

TEST_F(Bsim4Compare, NmosOperatingPoint) { expect_op("nmos_iv.cir"); }
TEST_F(Bsim4Compare, RdsmodOperatingPoint) { expect_op("nmos_rdsmod.cir"); }
TEST_F(Bsim4Compare, RgatemodOperatingPoint) { expect_op("nmos_rgatemod.cir"); }
TEST_F(Bsim4Compare, RbodymodOperatingPoint) { expect_op("nmos_rbodymod.cir"); }
TEST_F(Bsim4Compare, CmosInverterTransient) { expect_transient("cmos_inverter.cir"); }
TEST_F(Bsim4Compare, CmosInverterWithResistanceTransient) {
    expect_transient("cmos_inverter_resistance.cir");
}
TEST_F(Bsim4Compare, CommonSourceAc) { expect_ac("nmos_cs_amp_ac.cir"); }
// b4acld.c with acnqsMod: the admittance is not linear in omega.
TEST_F(Bsim4Compare, AcnqsmodAc) { expect_ac("nmos_nqs_ac.cir"); }

TEST_F(Bsim4Compare, RingOscillator5Stage) {
    const auto path = circuit("ring_osc_5stage.cir");
    auto expected = ngspice_.run_transient(path);
    auto ckt = sim_.load(path);
    expect_all_bsim4(ckt);
    auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    OscillatorTolerance tol{1e-6, 1e-6, 1e-6, 1e-6, 3};
    const auto cmp = compare_transient_oscillator(std::get<TransientResult>(run.analysis),
                                                  expected, tol);
    EXPECT_TRUE(cmp.passed) << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// --- What 4.8 changed against 4.7 -------------------------------------------

// b4ld.c:1512-1565: mobMod 4, 5 and 6 (b4set.c accepts 0 to 6).
TEST_F(Bsim4Compare, Mobmod4OperatingPoint) { expect_op("bsim4_mobmod4_op.cir"); }
TEST_F(Bsim4Compare, Mobmod6DcSweep) { expect_dc_sweep("bsim4_mobmod6_dcsweep.cir"); }

// b4set.c:207 tests strncmp(version, "4.8", 3) in the first branch, so 4.8.0
// takes BSIM4v48intVersion 483 like the default, and the 4.8.0 mobMod 6 UA
// default of b4set.c:358 is not used.
TEST_F(Bsim4Compare, Version480RunsAs483) {
    expect_dc_sweep("bsim4_v480_mobmod6_dcsweep.cir");
}

// b4ld.c:1431-1449: KETAC sets the body-bias factor of the charge Abulk.
TEST_F(Bsim4Compare, KetacAc) { expect_ac("bsim4_ketac_ac.cir"); }

// b4ld.c:4989-5321: currents and conductances scale by mult_i*m, charges and
// capacitances by mult_q*m.
TEST_F(Bsim4Compare, MultiplierParametersTransient) { expect_transient("bsim4_mult_tran.cir"); }

// b4ld.c:2439-2441: the GIDL T4 term is clamped at GIDLCLAMP.
TEST_F(Bsim4Compare, GidlClampOperatingPoint) { expect_op("bsim4_gidlclamp_op.cir"); }

// b4noi.c:158-159: the thermal and shot sources scale by mult_i*m and the
// flicker source by mult_fn*m; b4ld.c clamps IdovVds at IDOVVDS; with the
// noise analysis, b4set.c:67-73 creates the S/D prime nodes for tnoiMod 1.
TEST_F(Bsim4Compare, MultiplierParametersNoise) {
    const auto path = circuit("noise47_bsim4_mult_idovvdsc.cir");
    const auto expected = ngspice_.run_noise(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
    auto ckt = sim_.load(path);
    expect_all_bsim4(ckt);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-8, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// b4ask.c: currents and conductances are reported times mult_i*m, charges and
// capacitances times mult_q*m.
TEST(Bsim4Query, MultiplierParametersScaleQueries) {
    Simulator sim;
    auto ckt = sim.parse(R"(mult query
vd d 0 1.0
vg g 0 0.9
m1 d g 0 0 nch w=1u l=100n m=2 mult_i=1.5 mult_q=0.5
m2 d g 0 0 nch w=1u l=100n
.model nch nmos level=14 vth0=0.4 u0=0.04 toxe=2e-9
.tran 1p 5p
.end
)");
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const BSIM4Device* m1 = nullptr;
    const BSIM4Device* m2 = nullptr;
    for (const auto& d : ckt.devices()) {
        if (d->name() == "m1") m1 = dynamic_cast<const BSIM4Device*>(d.get());
        if (d->name() == "m2") m2 = dynamic_cast<const BSIM4Device*>(d.get());
    }
    ASSERT_NE(m1, nullptr);
    ASSERT_NE(m2, nullptr);
    EXPECT_DOUBLE_EQ(*m1->query_param("mult_i"), 1.5);
    EXPECT_DOUBLE_EQ(*m1->query_param("mult_q"), 0.5);
    EXPECT_DOUBLE_EQ(*m2->query_param("mult_i"), 1.0);
    // Same bias: m1 reports 1.5 * 2 times the current and 0.5 * 2 times the
    // gate charge of m2.
    EXPECT_NEAR(*m1->query_param("id") / *m2->query_param("id"), 3.0, 1e-12);
    ASSERT_NE(*m2->query_param("qg"), 0.0);
    EXPECT_NEAR(*m1->query_param("qg") / *m2->query_param("qg"), 1.0, 1e-12);
}
