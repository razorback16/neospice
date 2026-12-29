// ngspice 47 comparisons for the HiSIM_HV 1.x device (src/spicelib/devices/
// hisimhv1), which INPdomodel (inpdomod.c, case 73) selects for a LEVEL 73
// card whose VERSION text starts with 1.1 or 1.2.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/hisimhv/hisimhv_device.hpp"
#include "devices/hisimhv1/hisimhv1_device.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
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

// Every MOSFET of the deck is a HiSIM_HV 1.x device, in the 47 HiSIMHV1 slot
// of DEVices (dev.c).
void expect_all_hisimhv1(Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices()) {
        if (dynamic_cast<const HSMHVDevice*>(d.get()))
            ADD_FAILURE() << d->name() << " is not a HiSIM_HV 1.x device";
        if (const auto* m = dynamic_cast<const HSMHV1Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::hsmhv);
            ++count;
        }
    }
    EXPECT_GT(count, 0);
}

class Hisimhv1Compare : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    Circuit load(const std::string& path) {
        auto ckt = sim_.load(path);
        expect_all_hisimhv1(ckt);
        return ckt;
    }
};

}  // namespace

// NMOS and PMOS cards at 75 C with every resistance mode, the symmetry, DFM,
// impact-ionisation, GIDL and gate-leakage switches, binning-free geometry,
// m > 1 and the internal drain and source resistance nodes.
TEST_F(Hisimhv1Compare, ModesOperatingPoint) {
    const auto path = circuit("hisimhv1_modes_op.cir");
    auto expected = ngspice_.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
    erase_internal_signals(expected.node_voltages);
    auto ckt = load(path);
    const auto cmp = compare_dc(expected, sim_.run_dc(ckt), {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

// PMOS at -40 C, a substrate node (5 terminals, COSUBNODE=0 turns it into the
// temperature node) and self-heating.
TEST_F(Hisimhv1Compare, PmosTemperatureSubstrateDcSweep) {
    const auto path = circuit("hisimhv1_pmos_dcsweep.cir");
    auto expected = ngspice_.run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice_.diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp =
        compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis), {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// COSUBNODE=1 with a 6 terminal card (temperature node tn) and a 5 terminal
// card (the substrate node, with the temperature node internal).
TEST_F(Hisimhv1Compare, TemperatureNodeOperatingPoint) {
    const auto path = circuit("hisimhv1_tnode_op.cir");
    auto expected = ngspice_.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
    erase_internal_signals(expected.node_voltages);
    auto ckt = load(path);
    const auto cmp = compare_dc(expected, sim_.run_dc(ckt), {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// A 6 terminal card with COSUBNODE=0 is fatal in hsmhvset.c.
TEST_F(Hisimhv1Compare, SixTerminalsWithoutCosubnodeAreRefused) {
    const std::string deck = R"(six terminals
Vdd vdd 0 5
Vg g 0 3
Rd vdd d 100
M1 d g 0 0 sub tn N W=10u L=2u
.model N NMOS LEVEL=73 VERSION=1.2 COSELFHEAT=1
.op
.end
)";
    const auto path = std::filesystem::temp_directory_path() / "hisimhv1_six_nodes.cir";
    std::ofstream(path) << deck;
    NgspiceRunner reference;
    bool ngspice_refused = false;
    try {
        const auto expected = reference.run_dc(path.string());
        ngspice_refused = !expected.status.converged || expected.node_voltages.empty();
    } catch (const std::exception&) {
        ngspice_refused = true;
    }
    EXPECT_TRUE(ngspice_refused);
    EXPECT_THROW(
        {
            auto ckt = sim_.load(path.string());
            sim_.run_dc(ckt);
        },
        std::exception);
    std::filesystem::remove(path);
}

// hsmhvacld.c with the NQS charge nodes (CONQS=1).
TEST_F(Hisimhv1Compare, NqsAc) {
    const auto path = circuit("hisimhv1_nqs_ac.cir");
    auto expected = ngspice_.run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
    erase_internal_signals(expected.voltages);
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-12, 1e-24});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// CONQS=1 allocates the 36 NQS states; transient from initial conditions.
TEST_F(Hisimhv1Compare, NqsTransientFromInitialConditions) {
    const auto path = circuit("hisimhv1_nqs_tran.cir");
    auto expected = ngspice_.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp =
        compare_transient(expected, std::get<TransientResult>(run.analysis), {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// The transient goes on with the matrix the operating point left: pivot order
// and fill-ins. With a fresh order the gate current of the first deck was off
// by 2e-8 and the branch currents of the second by 5e-12.
TEST_F(Hisimhv1Compare, TransientContinuesTheOperatingPointMatrix) {
    for (const char* name : {"hisimhv1_nqs_op_tran.cir", "hisimhv1_coiigs_tran.cir"}) {
        SCOPED_TRACE(name);
        const auto path = circuit(name);
        auto expected = ngspice_.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
        erase_internal_signals(expected.voltages);
        erase_internal_signals(expected.currents);
        auto ckt = load(path);
        const auto run = sim_.run(ckt);
        const auto cmp =
            compare_transient(expected, std::get<TransientResult>(run.analysis), {1e-14, 1e-24});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }
}

TEST_F(Hisimhv1Compare, UicTransientWithInstanceInitialConditions) {
    const auto path = circuit("hisimhv1_uic_tran.cir");
    auto expected = ngspice_.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
    erase_internal_signals(expected.voltages);
    erase_internal_signals(expected.currents);
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp =
        compare_transient(expected, std::get<TransientResult>(run.analysis), {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// hsmhvnoi.c: .rd, .rs (CORSRD 1 and 3 only), .id, .1ovf and .ign sources
// at the self-heated temperature.
TEST_F(Hisimhv1Compare, Noise) {
    const auto path = circuit("hisimhv1_noise.cir");
    const auto expected = ngspice_.run_noise(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp =
        compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-12, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

// inpdomod.c case 73: 1.1 and 1.2 select HiSIMHV1; "default" (also an absent
// VERSION) and 2.0 to 2.2 select HiSIMHV2. The two models give different
// operating points.
TEST_F(Hisimhv1Compare, VersionSelectsTheDevice) {
    auto deck = [](const std::string& model_extra) {
        return "HiSIM_HV VERSION\nVdd vdd 0 3.3\nVgs gate 0 1.5\nRd vdd drain 1k\n"
               "M1 drain gate 0 0 nmod W=10u L=5u\n"
               ".model nmod nmos level=73 " + model_extra + "\n.op\n.end\n";
    };
    double v2 = 0.0;
    for (const std::string extra : {"", "version=default", "version=2.0", "version=2.2"}) {
        SCOPED_TRACE(extra);
        auto ckt = sim_.parse(deck(extra));
        for (const auto& d : ckt.devices())
            EXPECT_EQ(dynamic_cast<const HSMHV1Device*>(d.get()), nullptr);
        v2 = sim_.run_dc(ckt).voltage("drain");
    }
    for (const std::string version : {"1.1", "1.10", "1.2", "1.20", "1.24"}) {
        SCOPED_TRACE(version);
        const std::string text = deck("version=" + version);
        const auto path = std::filesystem::temp_directory_path() / "hisimhv1_version.cir";
        std::ofstream(path) << text;
        NgspiceRunner reference;
        const auto expected = reference.run_dc(path.string());
        ASSERT_TRUE(expected.status.converged) << reference.diagnostics();
        EXPECT_GT(std::abs(expected.voltage("drain") - v2), 1e-3);
        auto ckt = load(path.string());
        const auto cmp = compare_dc(expected, sim_.run_dc(ckt), {1e-12, 1e-18});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        std::filesystem::remove(path);
    }
}

// hsmhvask.c: the operating point reads back through query_param; the
// instance parameters are the raw values (no multiplier scaling).
TEST_F(Hisimhv1Compare, QueryReadsTheInstanceOperatingPoint) {
    auto ckt = sim_.parse(R"(query
vd d 0 5
vg g 0 3
m1 d g 0 0 nmod w=10u l=2u
.model nmod nmos level=73 version=1.2
.op
.end
)");
    sim_.run_dc(ckt);
    const HSMHV1Device* m1 = nullptr;
    for (const auto& d : ckt.devices()) m1 = dynamic_cast<const HSMHV1Device*>(d.get());
    ASSERT_NE(m1, nullptr);
    const auto cd = m1->query_param("ids");
    ASSERT_TRUE(cd.has_value());
    EXPECT_NE(*cd, 0.0);
    EXPECT_NEAR(*m1->query_param("w"), 10e-6, 1e-18);
    EXPECT_FALSE(m1->query_param("nosuchparameter").has_value());
}
