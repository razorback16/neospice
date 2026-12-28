// ngspice 47 comparisons for the MOS6 device (src/spicelib/devices/mos6, the
// Sakurai-Newton n-th power law MOSFET, LEVEL=6). Every deck runs through the
// ngspice 47 library and through neospice.
//
// 47 gives MOS6 no AC load and no noise routine (mos6init.c: DEVacLoad and
// DEVnoise are NULL), so a MOS6 device contributes nothing to an AC or noise
// matrix. The AC and noise decks below therefore bias the device through
// nodes that the rest of the circuit holds, and a deck whose MOS6 device has
// series-resistance nodes stops in both programs with a singular matrix.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/mos6/mos6_device.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <cmath>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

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

// Every MOSFET of the deck is a MOS6 device, in the 47 Mos6 slot of DEVices.
void expect_all_mos6(Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices()) {
        if (const auto* m = dynamic_cast<const MOS6Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::mos6);
            ++count;
        }
    }
    EXPECT_GT(count, 0);
}

constexpr Tolerance kTight{1e-9, 1e-12};

class MOS6Validation : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    Circuit load(const std::string& path) {
        auto ckt = sim_.load(path);
        expect_all_mos6(ckt);
        return ckt;
    }

    void expect_dc(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
        erase_internal_signals(expected.node_voltages);
        auto ckt = load(path);
        const auto actual = sim_.run_dc(ckt);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_dc(expected, actual, kTight);
        EXPECT_TRUE(cmp.passed) << name << " " << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                  cmp.signals.size());
    }

    void expect_sweep(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_dc_sweep(path);
        ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        erase_internal_signals(expected.currents);
        auto ckt = load(path);
        const auto run = sim_.run(ckt);
        const auto& actual = std::get<DCSweepResult>(run.analysis);
        const auto data_error = validate_dc_sweep_data(expected, actual);
        ASSERT_TRUE(data_error.empty()) << data_error;
        const auto cmp = compare_dc_sweep(expected, actual, kTight);
        EXPECT_TRUE(cmp.passed) << name << " " << cmp.worst_signal << ": " << cmp.worst_error;
    }

    void expect_transient(const std::string& name) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        erase_internal_signals(expected.currents);
        auto ckt = load(path);
        const auto run = sim_.run(ckt);
        const auto& actual = std::get<TransientResult>(run.analysis);
        const auto data_error = validate_transient_data(expected, actual);
        ASSERT_TRUE(data_error.empty()) << data_error;
        const auto cmp = compare_transient(expected, actual, kTight);
        EXPECT_TRUE(cmp.passed) << name << " " << cmp.worst_signal << ": " << cmp.worst_error;
    }
};

// Operating-point instance queries (mos6ask.c) of the MOS6 device in `path`
// against ngspice 47's `.save @m1[...]` vectors of the same `.op`, relative
// limit 1e-9. Returns the mismatches; empty when every key agrees. The
// capacitance keys are left out by the caller: 47 dcop.c reloads the devices
// with MODEINITSMSIG before dumping the operating point, which neospice's .op
// does not do.
std::string mos6_query_mismatches(const DCResult& reference, Simulator& sim,
                                  const std::string& path,
                                  const std::vector<std::string>& keys) {
    auto ckt = sim.load(path);
    const auto actual = sim.run_dc(ckt);
    if (!actual.status.converged) return "neospice .op did not converge";
    const Device* dev = nullptr;
    for (auto& d : ckt.devices())
        if (dynamic_cast<const MOS6Device*>(d.get())) dev = d.get();
    if (!dev) return "no MOS6 device";
    std::string bad;
    for (const auto& key : keys) {
        const auto it = reference.node_voltages.find("v(@m1[" + key + "])");
        if (it == reference.node_voltages.end()) { bad += key + ": not saved; "; continue; }
        const auto value = dev->query_param(key);
        if (!value) { bad += key + ": no neospice query; "; continue; }
        if (std::abs(*value - it->second) > 1e-9 * std::abs(it->second) + 1e-30)
            bad += key + ": " + std::to_string(*value) + " vs " + std::to_string(it->second) + "; ";
    }
    return bad;
}

}  // namespace

// N and P devices, series-resistance nodes (RD, RS and RSH with NRD, NRS), a
// body bias, junction areas and perimeters.
TEST_F(MOS6Validation, NmosOperatingPoint) { expect_dc("mos6_nmos_dc_op.cir"); }
TEST_F(MOS6Validation, PmosOperatingPoint) { expect_dc("mos6_pmos_dc_op.cir"); }

// Forward and reverse operation (Vds below zero swaps drain and source).
TEST_F(MOS6Validation, NmosDrainSweepForwardAndReverse) {
    expect_sweep("mos6_nmos_iv_sweep.cir");
}

// A PMOS with M=3 on a nested gate and drain sweep.
TEST_F(MOS6Validation, PmosNestedSweepWithMultiplier) {
    expect_sweep("mos6_transfer_sweep.cir");
}

// .temp 85, TNOM 30, instance DTEMP and TEMP, M=2; then a TEMP sweep.
TEST_F(MOS6Validation, TemperatureOperatingPoint) { expect_dc("mos6_temperature.cir"); }
TEST_F(MOS6Validation, TemperatureSweep) { expect_sweep("mos6_temperature_sweep.cir"); }

// mos6init.c registers no DEVacLoad: the device adds nothing to the AC matrix.
TEST_F(MOS6Validation, AcContributesNothingLikeNgspice47) {
    const auto path = circuit("mos6_nmos_ac.cir");
    auto expected = ngspice_.run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
    erase_internal_signals(expected.voltages);
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    // With no stamp the drain follows the load resistor and capacitor alone.
    const auto& drain = std::get<ACResult>(run.analysis).voltage("drain");
    for (const auto& value : drain) EXPECT_NEAR(std::abs(value), 0.0, 1e-12);
}

// With RD or RS the internal drain and source nodes have no AC stamp, so
// ngspice 47 reports a singular matrix and neospice refuses the same deck.
TEST_F(MOS6Validation, AcWithSeriesResistanceIsSingularLikeNgspice47) {
    const auto path = circuit("mos6_ac_series_resistance.cir");
    ACResult expected;
    bool reference_threw = false;
    try {
        expected = ngspice_.run_ac(path);
    } catch (const std::exception&) {
        reference_threw = true;
    }
    EXPECT_TRUE(reference_threw || expected.frequency.empty())
        << "ngspice 47 now stamps MOS6 in AC";
    auto ckt = load(path);
    bool neospice_solved = false;
    try {
        const auto run = sim_.run(ckt);
        neospice_solved = !std::get<ACResult>(run.analysis).frequency.empty();
    } catch (const std::exception&) {
    }
    EXPECT_FALSE(neospice_solved);
}

// mos6init.c registers no DEVnoise: only the load resistor is noisy.
TEST_F(MOS6Validation, NoiseContributesNothingLikeNgspice47) {
    const auto path = circuit("mos6_noise.cir");
    const auto expected = ngspice_.run_noise(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-9, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// Meyer capacitances, junction capacitances and M=2 on a pulse response.
TEST_F(MOS6Validation, NmosTransientPulse) { expect_transient("mos6_nmos_transient.cir"); }

// The inverter of ngspice 47's tests/mos6/simpleinv.cir shape.
TEST_F(MOS6Validation, CmosInverterTransient) { expect_transient("mos6_inverter_tran.cir"); }

// ngspice 47 tests/mos6 decks (simpleinv.cir, mos6inv.cir) without their .PRINT lines and with named top-level nodes.
TEST_F(MOS6Validation, NgspiceExampleDecks) {
    expect_transient("mos6_simpleinv.cir");
    expect_transient("mos6_mos6inv.cir");
}

// UIC with IC=VDS,VGS,VBS on one instance (mos6ic.c reads the others from the
// nodes) and OFF on another.
TEST_F(MOS6Validation, UicInitialConditionsAndOff) { expect_transient("mos6_ic_uic.cir"); }

// mos6ask.c scales every current, conductance, area and charge by M.
TEST_F(MOS6Validation, InstanceQueriesMatchNgspice47) {
    const auto path = circuit("mos6_query_multiplier.cir");
    const auto expected = ngspice_.run_dc(path);
    EXPECT_EQ(mos6_query_mismatches(expected, sim_, path,
        {"id", "gm", "gds", "gmbs", "gbd", "gbs", "ibd", "ibs", "is", "ib", "ig",
         "vgs", "vds", "vbs", "vbd", "von", "vdsat", "rd", "rs",
         "sourceconductance", "drainconductance", "cbd0", "cbs0", "cbdsw0",
         "cbssw0", "temp", "dtemp", "m", "w", "l", "ad", "as", "pd", "ps",
         "nrd", "nrs", "sourcevcrit", "drainvcrit"}), "");
}

// Model parameters of other levels (KP, THETA, XJ) are ignored with 47's
// warning, LAMBDA seeds LAMBDA0 only when LAMBDA0 is absent, and a bare
// level-6 card takes the setup defaults.
TEST_F(MOS6Validation, ForeignParametersAndLambdaDefaults) {
    expect_dc("mos6_defaults_op.cir");
}

// mos6temp.c takes an absent W and L from .options defw/defl; a W or L on the
// .model card is an instance default.
TEST_F(MOS6Validation, DefaultGeometry) { expect_dc("mos6_default_geometry.cir"); }
