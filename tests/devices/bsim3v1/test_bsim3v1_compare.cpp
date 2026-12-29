// ngspice 47 comparisons for the BSIM3v1 device (src/spicelib/devices/bsim3v1,
// BSIM3 version 3.1), which INPdomodel (inpdomod.c:271-289) selects for a
// LEVEL 8 or 49 card whose VERSION text starts with 3.1 (and has no "default").
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/bsim3/bsim3_device.hpp"
#include "devices/bsim3v1/bsim3v1_device.hpp"
#include "devices/bsim3v32/bsim3v32_device.hpp"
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

// Every MOSFET of the deck is a BSIM3v1 device, in the 47 BSIM3v1 slot of
// DEVices (dev.c).
void expect_all_bsim3v1(Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices()) {
        if (dynamic_cast<const BSIM3Device*>(d.get()) ||
            dynamic_cast<const BSIM3v32Device*>(d.get()))
            ADD_FAILURE() << d->name() << " is not a BSIM3v1 device";
        if (const auto* m = dynamic_cast<const BSIM3v1Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::bsim3v1);
            ++count;
        }
    }
    EXPECT_GT(count, 0);
}

class Bsim3v1Compare : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    Circuit load(const std::string& path) {
        auto ckt = sim_.load(path);
        expect_all_bsim3v1(ckt);
        return ckt;
    }

    void expect_op(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
        erase_internal_signals(expected.node_voltages);
        auto ckt = load(path);
        const auto cmp = compare_dc(expected, sim_.run_dc(ckt), {1e-9, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                  cmp.signals.size());
    }

    void expect_ac(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_ac(path);
        ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        auto ckt = load(path);
        const auto run = sim_.run(ckt);
        const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }

    void expect_tran(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        erase_internal_signals(expected.currents);
        auto ckt = load(path);
        const auto run = sim_.run(ckt);
        const auto cmp =
            compare_transient(expected, std::get<TransientResult>(run.analysis), {1e-6, 1e-12});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }

    void expect_noise(const std::string& name) {
        const auto path = circuit(name);
        const auto expected = ngspice_.run_noise(path);
        ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
        auto ckt = load(path);
        const auto run = sim_.run(ckt);
        const auto cmp =
            compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-9, 1e-30});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }
};

}  // namespace

// Junctions, series resistance nodes (NRD, NRS, RSH), m = 3 and a body bias.
TEST_F(Bsim3v1Compare, JunctionsResistancesAndMultiplierOperatingPoint) {
    expect_op("bsim3v1_nmos_op.cir");
}

// BINUNIT 1 and 2 length and width dependence (b3v1temp.c).
TEST_F(Bsim3v1Compare, BinnedModelsOperatingPoint) {
    expect_op("bsim3v1_binned_op.cir");
}

// The 50 binned LEVEL=49 VERSION=3.1 cards of the KiCad library file 035.L
// (ACM, LDIF, HDIF and the HSPICE-only parameters are unrecognised in 3.1).
TEST_F(Bsim3v1Compare, LibraryCardsOperatingPoint) {
    expect_op("bsim3v1_library035_op.cir");
}

TEST_F(Bsim3v1Compare, PmosTemperatureDcSweep) {
    const auto path = circuit("bsim3v1_pmos_dcsweep.cir");
    auto expected = ngspice_.run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_.diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp =
        compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis), {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

TEST_F(Bsim3v1Compare, Mobmod3Capmod3Ac) { expect_ac("bsim3v1_mob3_cap3_ac.cir"); }

// b3v1acld.c stamps the charge node of the NQS model.
TEST_F(Bsim3v1Compare, NqsModelAc) { expect_ac("bsim3v1_nqs_ac.cir"); }

TEST_F(Bsim3v1Compare, InverterTransient) { expect_tran("bsim3v1_inverter_tran.cir"); }

TEST_F(Bsim3v1Compare, DeviceInitialConditionsUnderUic) { expect_tran("bsim3v1_icv_tran.cir"); }

// b3v1noi.c: the four NOIMOD choices, below von + 0.1 where the flicker
// density is limited by Swi, and m = 2 or 3 (m enters through cd and qinv).
TEST_F(Bsim3v1Compare, Noise) {
    for (const std::string name :
         {"noise47_bsim3v1_noimod1.cir", "noise47_bsim3v1_noimod2.cir",
          "noise47_bsim3v1_noimod3.cir", "noise47_bsim3v1_noimod4.cir",
          "noise47_bsim3v1_weak_inversion.cir"}) {
        SCOPED_TRACE(name);
        expect_noise(name);
    }
}
