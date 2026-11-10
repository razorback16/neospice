#include <gtest/gtest.h>
#include "core/transient.hpp"
#include "parser/netlist_parser.hpp"
#include <cmath>
#include <algorithm>

using namespace neospice;

// ---------------------------------------------------------------
// Integration tests: full transient with known circuits
// ---------------------------------------------------------------

TEST(RingingIntegration, LCStepResponseCompletes) {
    // LC circuit driven by a fast PULSE — known to cause trap ringing.
    // The ringing detection should automatically switch to Gear-2 and
    // produce a reasonable result without oscillation artifacts.
    std::string netlist = R"(
* LC step response - known trap ringing circuit
V1 in 0 PULSE(0 1 0 1p 1p 100n 200n)
R1 in n1 50
L1 n1 out 1u
C1 out 0 1n
R2 out 0 1k
.tran 0.1n 50n
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    auto result = solve_transient(ckt, 0.1e-9, 50e-9);

    // Verify simulation completed and produced output
    EXPECT_GT(result.time.size(), 10u);
    EXPECT_NEAR(result.time.back(), 50e-9, 1e-9);

    // Check that output voltage stays bounded (no wild ringing artifacts).
    // The input is 0-1V, so the LC response should be bounded by roughly
    // 0 to 2V (overshoot from LC resonance is physical; ringing artifacts
    // would produce much larger values or rapid sign alternation).
    auto& vout = result.voltage("out");
    ASSERT_FALSE(vout.empty());
    for (size_t i = 0; i < vout.size(); ++i) {
        EXPECT_GT(vout[i], -0.5) << "Output too negative at t=" << result.time[i];
        EXPECT_LT(vout[i], 2.5) << "Output too positive at t=" << result.time[i];
    }
}

TEST(RingingIntegration, RCCircuitStaysOnTrap) {
    // Simple RC circuit (no ringing expected).  Verify it completes
    // correctly — this is a regression test to ensure the ringing
    // detection doesn't incorrectly fire on smooth waveforms.
    std::string netlist = R"(
RC Step Response
V1 in 0 5
R1 in out 1k
C1 out 0 1u
.ic v(out)=0
.tran 10u 5m
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);
    auto result = solve_transient(ckt, 10e-6, 5e-3);

    // Find index nearest to t=1ms (1 tau)
    int idx_1ms = 0;
    double best_1ms = 1e30;
    for (size_t i = 0; i < result.time.size(); ++i) {
        double d = std::abs(result.time[i] - 1e-3);
        if (d < best_1ms) { best_1ms = d; idx_1ms = static_cast<int>(i); }
    }
    double expected_1tau = 5.0 * (1.0 - std::exp(-1.0));
    EXPECT_NEAR(result.voltage("out")[idx_1ms], expected_1tau, 0.1);

    // At t=5ms (5tau): should be close to 5V
    EXPECT_NEAR(result.voltage("out").back(), 5.0, 0.05);
}
