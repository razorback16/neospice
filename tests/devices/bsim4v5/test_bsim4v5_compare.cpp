// ngspice 47 comparisons for the BSIM4v5 device (src/spicelib/devices/bsim4v5,
// BSIM4.5.0), which INPdomodel (inpdomod.c:297-314) selects for a LEVEL 14 or
// 54 card whose VERSION text starts with 4.0 to 4.5. PSpice mode reads a
// LEVEL=8 card as VERSION 4.5.0 (tests/unit/test_parser_psa_compare.cpp).
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/bsim4/bsim4_device.hpp"
#include "devices/bsim4v5/bsim4v5_device.hpp"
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

// Every MOSFET of the deck is a BSIM4v5 device, in the 47 BSIM4v5 slot of
// DEVices (dev.c).
void expect_all_bsim4v5(Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices()) {
        if (dynamic_cast<const BSIM4Device*>(d.get()) ||
            dynamic_cast<const BSIM4v7Device*>(d.get()))
            ADD_FAILURE() << d->name() << " is not a BSIM4v5 device";
        if (const auto* m = dynamic_cast<const BSIM4v5Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::bsim4v5);
            ++count;
        }
    }
    EXPECT_GT(count, 0);
}

class Bsim4v5Compare : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    Circuit load(const std::string& path) {
        auto ckt = sim_.load(path);
        expect_all_bsim4v5(ckt);
        return ckt;
    }
};

}  // namespace

TEST_F(Bsim4v5Compare, ResistanceAndTunnellingModesOperatingPoint) {
    const auto path = circuit("bsim4v5_mods_op.cir");
    auto expected = ngspice_.run_dc(path);
    ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
    erase_internal_signals(expected.node_voltages);
    auto ckt = load(path);
    const auto cmp = compare_dc(expected, sim_.run_dc(ckt), {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
              cmp.signals.size());
}

TEST_F(Bsim4v5Compare, PmosTemperatureDcSweep) {
    const auto path = circuit("bsim4v5_pmos_dcsweep.cir");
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

// b4v5acld.c with acnqsMod: the admittance is not linear in omega.
TEST_F(Bsim4v5Compare, AcnqsmodAc) {
    const auto path = circuit("bsim4v5_nqs_ac.cir");
    auto expected = ngspice_.run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
    erase_internal_signals(expected.voltages);
    auto ckt = load(path);
    const auto run = sim_.run(ckt);
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

TEST_F(Bsim4v5Compare, InverterTransient) {
    const auto path = circuit("bsim4v5_inverter_tran.cir");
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

// b4v5noi.c divides the source or drain conductance by the tnoiMod 1
// partition factor, by the sign of Vds, where 4.7 and 4.8 multiply.
// noise47_pivot_order: the noise solver starts from the operating point's
// pivot order, as ngspice does on its one matrix. On that ill-conditioned
// circuit another order changes the output noise by 2e-6.
TEST_F(Bsim4v5Compare, Noise) {
    for (const std::string name :
         {"noise47_bsim4v5_tnoimod1_fwd.cir", "noise47_bsim4v5_tnoimod1_rev.cir",
          "noise47_bsim4v5_tnoimod0.cir", "noise47_pivot_order.cir"}) {
        SCOPED_TRACE(name);
        const auto path = circuit(name);
        const auto expected = ngspice_.run_noise(path);
        ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
        auto ckt = load(path);
        const auto run = sim_.run(ckt);
        const auto cmp =
            compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-9, 1e-30});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    }
}

TEST_F(Bsim4v5Compare, EveryVersionFrom40To45SelectsBsim4v5) {
    for (const std::string version :
         {"4.0", "4.0.0", "4.1", "4.2.1", "4.3.0", "4.4", "4.5", "4.5.0", "4.50"}) {
        SCOPED_TRACE(version);
        auto ckt = sim_.parse("versions\nvd d 0 1\nvg g 0 1\nm1 d g 0 0 nch w=1u l=100n\n"
                              ".model nch nmos level=14 version=" + version + "\n.op\n.end\n");
        expect_all_bsim4v5(ckt);
    }
}

// b4v5soachk.c: Vgs = 0.9 exceeds vgs_max = 0.5.
TEST_F(Bsim4v5Compare, GateSourceSoaLimitIsReported) {
    auto ckt = sim_.load(circuit("bsim4v5_soa_tran.cir"));
    testing::internal::CaptureStderr();
    sim_.run(ckt);
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_NE(err.find("SOA violation in m1: Vgs"), std::string::npos) << err;
}

// b4v5ask.c: currents, conductances and charges are reported times m.
TEST_F(Bsim4v5Compare, QueriesScaleWithTheMultiplier) {
    auto ckt = sim_.parse(R"(query
vd d 0 1.0
vg g 0 0.9
m1 d g 0 0 nch w=1u l=100n m=3
m2 d g 0 0 nch w=1u l=100n
.model nch nmos level=14 version=4.5 vth0=0.4 u0=0.04 toxe=2e-9
.tran 1p 5p
.end
)");
    sim_.run(ckt);
    const BSIM4v5Device* m1 = nullptr;
    const BSIM4v5Device* m2 = nullptr;
    for (const auto& d : ckt.devices()) {
        if (d->name() == "m1") m1 = dynamic_cast<const BSIM4v5Device*>(d.get());
        if (d->name() == "m2") m2 = dynamic_cast<const BSIM4v5Device*>(d.get());
    }
    ASSERT_NE(m1, nullptr);
    ASSERT_NE(m2, nullptr);
    for (const char* key : {"id", "gm", "qg"}) {
        ASSERT_NE(*m2->query_param(key), 0.0) << key;
        EXPECT_NEAR(*m1->query_param(key) / *m2->query_param(key), 3.0, 1e-12) << key;
    }
    EXPECT_FALSE(m1->query_param("mult_i").has_value());
}
