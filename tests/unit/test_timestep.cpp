#include <gtest/gtest.h>
#include "core/timestep.hpp"
#include <cmath>
#include <limits>

using namespace neospice;

TEST(TimeStepController, InitialStep) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);
    EXPECT_DOUBLE_EQ(ctrl.current_dt(), 1e-6);
    EXPECT_DOUBLE_EQ(ctrl.current_time(), 0.0);
}

TEST(TimeStepController, AcceptStep) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    std::vector<double> sol = {5.0, 3.0};
    std::vector<double> sol_prev = {4.99, 2.99};
    std::vector<double> sol_prev2 = {4.98, 2.98};
    SimOptions opts;
    opts.trtol = 7.0;

    bool accepted = ctrl.evaluate_step(sol, sol_prev, sol_prev2, 2, opts);
    EXPECT_TRUE(accepted);
    EXPECT_GT(ctrl.proposed_dt(), 0.0);
}

TEST(TimeStepController, RejectLargeError) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    std::vector<double> sol = {10.0, 5.0};
    std::vector<double> sol_prev = {0.0, 0.0};
    std::vector<double> sol_prev2 = {10.0, 5.0};
    SimOptions opts;
    opts.trtol = 7.0;

    bool accepted = ctrl.evaluate_step(sol, sol_prev, sol_prev2, 2, opts);
    EXPECT_FALSE(accepted);
    EXPECT_LT(ctrl.proposed_dt(), ctrl.current_dt());
}

TEST(TimeStepController, BreakpointScheduling) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    ctrl.add_breakpoint(5e-6);
    ctrl.add_breakpoint(15e-6);

    ctrl.set_dt(3e-6);
    ctrl.advance(3e-6);  // t=3e-6
    double next = ctrl.clamp_to_breakpoint(3e-6);
    EXPECT_NEAR(next, 2e-6, 1e-15);  // clamped to hit t=5e-6
}

TEST(TimeStepController, DoesNotExceedTstop) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 10e-6);

    ctrl.advance(9.5e-6);  // t=9.5e-6
    double next = ctrl.clamp_to_end(1e-6);
    EXPECT_NEAR(next, 0.5e-6, 1e-15);
}

TEST(TimeStepController, BalancesLastTwoStepsBeforeBreakpoint) {
    for (double scale : {1.0, 1e-6, 1e-12}) {
        SCOPED_TRACE(scale);
        TimeStepController ctrl;
        ctrl.init(scale, 20 * scale);
        ctrl.add_source_breakpoint(10 * scale);
        // A six-unit proposal would leave only four units to the corner.
        const double first = ctrl.clamp_to_breakpoint(6 * scale);
        EXPECT_DOUBLE_EQ(first, 5 * scale);
        ctrl.advance(first);
        EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(6 * scale), 5 * scale);
        EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(2 * scale), 2 * scale);
    }
}

TEST(TimeStepController, NeverEnlargesStepToNearbyBreakpoint) {
    TimeStepController ctrl;
    ctrl.init(1.0, 20.0);
    ctrl.add_source_breakpoint(10.0);
    // The former ten-percent snap enlarged this proposal to ten.
    EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(9.5), 5.0);
    EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(11.0), 10.0);
}

// A pulse corner computed one ULP past the current time is the current time
// up to rounding. Like ngspice CKTsetBreak, it must not force a step of a few
// ULPs: the next proposal goes through unclamped.
TEST(TimeStepController, IgnoresBreakpointWithinUlpsOfCurrentTime) {
    TimeStepController ctrl;
    ctrl.init(1e-11, 20e-9, 1e-11, 1e-21);
    ctrl.add_source_breakpoint(1.3000000000000001e-08);
    ctrl.advance(1.3000000000000001e-08);
    const double t = ctrl.current_time();
    ctrl.add_source_breakpoint(std::nextafter(t, 1.0));
    ctrl.discard_reached_breakpoints();
    EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(1e-11), 1e-11);
    EXPECT_DOUBLE_EQ(ctrl.next_breakpoint_gap(), 20e-9 - t);
}

// As in ngspice dctran.c, breakpoints at or within CKTminBreak of the current
// time are thrown out before the next step; later ones and the stop time stay.
TEST(TimeStepController, DiscardsBreakpointsWithinMinBreak) {
    TimeStepController ctrl;
    ctrl.init(1e-3, 10.0, 1.0, 1e-3);
    ctrl.add_source_breakpoint(1.0);
    ctrl.advance(1.0 - 1e-6);
    ctrl.add_source_breakpoint(2.0);
    ctrl.discard_reached_breakpoints();
    EXPECT_DOUBLE_EQ(ctrl.next_breakpoint_gap(), 2.0 - ctrl.current_time());

    TimeStepController at_stop;
    at_stop.init(1e-3, 10.0, 1.0, 1e-3);
    at_stop.advance(10.0 - 1e-6);
    at_stop.discard_reached_breakpoints();
    EXPECT_DOUBLE_EQ(at_stop.clamp_to_breakpoint(1.0), 10.0 - at_stop.current_time());
}

TEST(TimeStepController, BalancesApproachToStopButPreservesFinalStep) {
    TimeStepController ctrl;
    ctrl.init(1.0, 10.0);
    EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(6.0), 5.0);
    EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(10.0), 10.0);
    double near_stop = 10.0;
    for (int i = 0; i < 100; ++i) near_stop = std::nextafter(near_stop, 0.0);
    EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(near_stop), near_stop);
    near_stop = std::nextafter(near_stop, 0.0);
    EXPECT_DOUBLE_EQ(ctrl.clamp_to_breakpoint(near_stop), 5.0);
}

// --- LTE reference mode tests ---

TEST(TimeStepController, Mode0DefaultBehavior) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    std::vector<double> sol      = {5.0, 3.0};
    std::vector<double> sol_prev = {4.99, 2.99};
    std::vector<double> sol_prev2= {4.98, 2.98};
    SimOptions opts;
    opts.trtol = 7.0;
    opts.lte_ref_mode = 0;

    bool accepted = ctrl.evaluate_step(sol, sol_prev, sol_prev2, 2, opts);
    EXPECT_TRUE(accepted);
}

TEST(TimeStepController, Mode1UsesMaxOfAllSignals) {
    std::vector<double> sol      = {100.0, 0.001};
    std::vector<double> sol_prev = {100.0, 0.5};
    std::vector<double> sol_prev2= {100.0, 0.001};

    SimOptions opts;
    opts.trtol = 7.0;
    opts.reltol = 1e-3;
    opts.vntol = 1e-6;

    opts.lte_ref_mode = 0;
    TimeStepController ctrl0;
    ctrl0.init(1e-6, 1e-3);
    bool accepted0 = ctrl0.evaluate_step(sol, sol_prev, sol_prev2, 2, opts);
    EXPECT_FALSE(accepted0);

    opts.lte_ref_mode = 1;
    TimeStepController ctrl1;
    ctrl1.init(1e-6, 1e-3);
    bool accepted1 = ctrl1.evaluate_step(sol, sol_prev, sol_prev2, 2, opts);
    EXPECT_TRUE(accepted1);
}

TEST(TimeStepController, Mode2TracksHistoricalMax) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    SimOptions opts;
    opts.trtol = 7.0;
    opts.reltol = 1e-3;
    opts.vntol = 1e-6;
    opts.lte_ref_mode = 2;

    std::vector<double> sol1      = {100.0, 50.0};
    std::vector<double> sol1_prev = {100.0, 50.0};
    std::vector<double> sol1_prev2= {100.0, 50.0};
    ctrl.evaluate_step(sol1, sol1_prev, sol1_prev2, 2, opts);

    std::vector<double> sol2      = {0.001, 0.001};
    std::vector<double> sol2_prev = {0.001, 0.5};
    std::vector<double> sol2_prev2= {0.001, 0.001};

    bool accepted = ctrl.evaluate_step(sol2, sol2_prev, sol2_prev2, 2, opts);
    EXPECT_TRUE(accepted);

    opts.lte_ref_mode = 0;
    TimeStepController ctrl0;
    ctrl0.init(1e-6, 1e-3);
    bool accepted0 = ctrl0.evaluate_step(sol2, sol2_prev, sol2_prev2, 2, opts);
    EXPECT_FALSE(accepted0);
}

// --- Breakpoint type classification tests ---

TEST(TimeStepController, BreakpointTypeDefaultHard) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    ctrl.add_source_breakpoint(5e-6);  // default type is HARD
    ctrl.advance(5e-6);
    EXPECT_TRUE(ctrl.crossed_source_breakpoint());
    EXPECT_EQ(ctrl.last_bp_type(), TimeStepController::BreakpointType::HARD);
}

TEST(TimeStepController, BreakpointTypeSoft) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    ctrl.add_source_breakpoint(5e-6, TimeStepController::BreakpointType::SOFT);
    ctrl.advance(5e-6);
    EXPECT_TRUE(ctrl.crossed_source_breakpoint());
    EXPECT_EQ(ctrl.last_bp_type(), TimeStepController::BreakpointType::SOFT);
}

TEST(TimeStepController, BreakpointTypeHardPromotesOverSoft) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    ctrl.add_source_breakpoint(5e-6, TimeStepController::BreakpointType::SOFT);
    ctrl.add_source_breakpoint(5e-6, TimeStepController::BreakpointType::HARD);
    ctrl.advance(5e-6);
    EXPECT_TRUE(ctrl.crossed_source_breakpoint());
    EXPECT_EQ(ctrl.last_bp_type(), TimeStepController::BreakpointType::HARD);
}

TEST(TimeStepController, BreakpointTypeMultipleSoftRemainsSoft) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3);

    // Two soft breakpoints at different times, both consumed
    ctrl.add_source_breakpoint(3e-6, TimeStepController::BreakpointType::SOFT);
    ctrl.add_source_breakpoint(4e-6, TimeStepController::BreakpointType::SOFT);
    ctrl.advance(5e-6);  // consumes both
    EXPECT_TRUE(ctrl.crossed_source_breakpoint());
    EXPECT_EQ(ctrl.last_bp_type(), TimeStepController::BreakpointType::SOFT);
}

TEST(TimeStepController, RestartStepScaleDefault) {
    SimOptions opts;
    EXPECT_DOUBLE_EQ(opts.restart_step_scale, 0.1);
}

TEST(TimeStepController, ExplicitMinimumSpacingPreservesCloselySpacedCorners) {
    TimeStepController ctrl;
    ctrl.init(1e-6, 1e-3, 1e-6, 1e-16);
    ctrl.add_source_breakpoint(1e-6);
    ctrl.add_source_breakpoint(1e-6 + 1e-12);
    ctrl.advance(1e-6);
    EXPECT_NEAR(ctrl.next_breakpoint_gap(), 1e-12, 1e-21);
}
