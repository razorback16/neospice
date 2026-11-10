// ngspice 47 comparisons for the lossy transmission line (O, LTRA), root
// cause device_model-recon-14 of the November 2026 provenance audit.
//
// ltraload.c convolves the RLC and RC histories from the first timepoint,
// takes the h2 integral from h2lovalue2/h2hivalue2, overwrites V1/I1/V2/I2
// from the operating point at MODEINITTRAN without UIC, and ltratrunc.c
// limits the step to TD on a slope change even with NOSTEPLIMIT. ltrasetup.c
// uses the circuit reltol/abstol and, with .options trytocompact, linear
// interpolation and history compaction. HALFCONTROL, CHOPREL and CHOPABS
// are not in LTRAmPTable.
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

class Ltra47Test : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    void expect_tran(const std::string& name, Tolerance tol) {
        const auto path = circuit(name);
        auto expected = ngspice_.run_transient(path);
        ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
        // LTRA's CKTmkCur branch unknowns (o1#branch1, ...).
        for (auto it = expected.voltages.begin(); it != expected.voltages.end();)
            it = it->first.find('#') != std::string::npos ? expected.voltages.erase(it)
                                                          : std::next(it);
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

// RLC and RC convolutions from a nonzero operating point (no timeIndex guard,
// h2 integral bounds from h2lovalue2/h2hivalue2).
TEST_F(Ltra47Test, RlcAndRcLinesFromOperatingPoint) {
    expect_tran("ltra47_rlc_rc_bias.cir", {1e-6, 1e-9});
}

// Without UIC, MODEINITTRAN replaces IC= with the operating-point port values.
TEST_F(Ltra47Test, IcWithoutUicUsesOperatingPoint) {
    expect_tran("ltra47_ic_without_uic.cir", {1e-6, 1e-9});
}

// UIC with V1/I1/V2/I2 written with SPICE suffixes (1m is 1e-3).
TEST_F(Ltra47Test, UicPortValuesWithSuffixes) {
    expect_tran("ltra47_uic_port_values.cir", {1e-6, 1e-9});
}

// LTRAtrunc on an LC line with NOSTEPLIMIT.
TEST_F(Ltra47Test, NoStepLimitStillCutsStepAtSlopeChange) {
    expect_tran("ltra47_nosteplimit.cir", {1e-6, 1e-9});
}

// HALFCONTROL, CHOPREL and CHOPABS are ignored as unknown model keywords.
TEST_F(Ltra47Test, ChopAndControlKeywordsAreNotModelParameters) {
    expect_tran("ltra47_unknown_model_keywords.cir", {1e-6, 1e-9});
}

// LTRAsetup takes reltol and abstol from .options.
TEST_F(Ltra47Test, StepControlUsesCircuitTolerances) {
    expect_tran("ltra47_circuit_tolerances.cir", {1e-6, 1e-9});
}

// .options trytocompact: linear interpolation and history compaction.
TEST_F(Ltra47Test, TryToCompactRcLine) {
    expect_tran("ltra47_trytocompact_rc.cir", {1e-6, 1e-9});
}

// An LC line whose delay is shorter than the first timestep.
TEST_F(Ltra47Test, LcLineShorterThanFirstStep) {
    expect_tran("ltra47_short_delay.cir", {1e-6, 1e-9});
}
