// ngspice 47 comparisons for the lossless transmission line (T, TRA), root
// cause device_model-recon-14 of the November 2026 provenance audit.
//
// TRAsetup creates the unknowns i1, i2, int1 and int2; TRAload stamps the
// MODEDC cross terms -(1-CKTgmin)*Z0 (traload.c:53-59), interpolates the
// delay table at MODEINITPRED and seeds it at MODEINITTRAN from the operating
// point or, under UIC, from V1/I1/V2/I2. The T card reads the TRApTable
// keywords: TD defaults to NL/F with NL 0.25 and F 1e9, Z0 has no sign check.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <string>
#include <variant>

using namespace neospice;

namespace {

std::string circuit(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

// ngspice prints TRA's CKTmkVolt unknowns (t1#i1, t1#int1, ...); neospice
// keeps them internal.
template <typename Map>
void drop_internal(Map& map) {
    for (auto it = map.begin(); it != map.end();)
        it = it->first.find('#') != std::string::npos ? map.erase(it) : std::next(it);
}

class Tra47Test : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    void expect_op(const std::string& name, Tolerance tol) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
        drop_internal(expected.node_voltages);
        auto ckt = sim_.load(path);
        const auto actual = sim_.run_dc(ckt);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_dc(expected, actual, tol);
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                  cmp.signals.size());
    }

    void expect_tran(const std::string& name, Tolerance tol) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
        drop_internal(expected.voltages);
        auto ckt = sim_.load(path);
        const auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_transient(expected, actual, tol);
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    }
};

}  // namespace

// L10 and L11 short both T ports at DC, so with the exact cross term -Z0 the
// T equations are linearly dependent on the inductor equations. 47's
// -(1-CKTgmin)*Z0 makes the line a gmin*Z0 series resistance: every node of
// the KFB harness is at 0.5 V and the inductor currents split evenly.
TEST_F(Tra47Test, ParallelInductorShortsUseGminCrossTerm) {
    expect_op("tra47_parallel_inductors.cir", {1e-9, 1e-15});
}

// The same stamp with .options gmin=1e-6: V1-V2 = gmin*Z0*I1.
TEST_F(Tra47Test, InductorLoopFollowsCircuitGmin) {
    expect_op("tra47_inductor_loop_gmin.cir", {1e-9, 1e-15});
}

// MODEINITTRAN seeds the delay table from the nonzero operating point, the
// MODEINITPRED loads interpolate it; a line with Z0 < 0 and TD = NL/F.
TEST_F(Tra47Test, TransientFromOperatingPointAndNegativeZ0) {
    expect_tran("tra47_tran_dc_bias.cir", {1e-6, 1e-9});
}

// UIC takes the initial waves from V1/I1/V2/I2 and from a partial IC vector.
TEST_F(Tra47Test, UicPortInitialConditionsAndBreakpointTolerances) {
    expect_tran("tra47_uic_ports.cir", {1e-6, 1e-9});
}

// No TD and no F: TD = 0.25/1e9. NL without F: TD = NL/1e9.
TEST_F(Tra47Test, OmittedDelayUsesNlOverF) {
    expect_tran("tra47_default_delay.cir", {1e-6, 1e-9});
}

// traacld.c with floating port returns.
TEST_F(Tra47Test, AcLoadWithFloatingReturns) {
    const auto path = circuit("tra47_ac.cir");
    auto expected = ngspice_.run_ac(path);
    ASSERT_FALSE(expected.frequency.empty()) << ngspice_.diagnostics();
    drop_internal(expected.voltages);
    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}
