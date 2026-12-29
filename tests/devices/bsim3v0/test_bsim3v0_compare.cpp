// ngspice 47 comparisons for the BSIM3v0 device (src/spicelib/devices/bsim3v0,
// BSIM3 version 3.0), which INPdomodel (inpdomod.c:271-289) selects for a
// LEVEL 8 or 49 card whose VERSION text starts with 3.0 (and has no "default").
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/bsim3/bsim3_device.hpp"
#include "devices/bsim3v0/bsim3v0_device.hpp"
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

// Every MOSFET of the deck is a BSIM3v0 device, in the 47 BSIM3v0 slot of
// DEVices (dev.c).
void expect_all_bsim3v0(Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices()) {
        if (dynamic_cast<const BSIM3Device*>(d.get()) ||
            dynamic_cast<const BSIM3v32Device*>(d.get()))
            ADD_FAILURE() << d->name() << " is not a BSIM3v0 device";
        if (const auto* m = dynamic_cast<const BSIM3v0Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::bsim3v0);
            ++count;
        }
    }
    EXPECT_GT(count, 0);
}

class Bsim3v0Compare : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    Circuit load(const std::string& path) {
        auto ckt = sim_.load(path);
        expect_all_bsim3v0(ckt);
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
TEST_F(Bsim3v0Compare, JunctionsResistancesAndMultiplierOperatingPoint) {
    expect_op("bsim3v0_nmos_op.cir");
}

// BINUNIT 1 and 2 length and width dependence (b3v0temp.c).
TEST_F(Bsim3v0Compare, BinnedModelsOperatingPoint) {
    expect_op("bsim3v0_binned_op.cir");
}

TEST_F(Bsim3v0Compare, PmosTemperatureDcSweep) {
    const auto path = circuit("bsim3v0_pmos_dcsweep.cir");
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

TEST_F(Bsim3v0Compare, Mobmod3Capmod3Ac) { expect_ac("bsim3v0_mob3_cap3_ac.cir"); }

// b3v0acld.c stamps the charge node of the NQS model.
TEST_F(Bsim3v0Compare, NqsModelAc) { expect_ac("bsim3v0_nqs_ac.cir"); }

TEST_F(Bsim3v0Compare, InverterTransient) { expect_tran("bsim3v0_inverter_tran.cir"); }

TEST_F(Bsim3v0Compare, DeviceInitialConditionsUnderUic) { expect_tran("bsim3v0_icv_tran.cir"); }

// b3v0noi.c: NOIMOD 1, 3 and 4 take the SPICE2 forms and NOIMOD 2 the BSIM3
// ones. NOIMOD 2 runs with NOIA, NOIB and NOIC zero, which hides 47's
// double kelvin offset of the BSIM3 flicker temperature (see the device
// source). m is 2 or 3 and enters through cd and qinv.
TEST_F(Bsim3v0Compare, Noise) {
    for (const std::string name :
         {"noise47_bsim3v0_noimod1.cir", "noise47_bsim3v0_noimod2.cir",
          "noise47_bsim3v0_noimod3.cir", "noise47_bsim3v0_noimod4.cir",
          "noise47_bsim3v0_weak_inversion.cir"}) {
        SCOPED_TRACE(name);
        expect_noise(name);
    }
}
