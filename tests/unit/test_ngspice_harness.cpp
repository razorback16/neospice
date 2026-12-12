// Operating-point harness: ordered columns, zero-column plots, plot selection
// by name, extra analyses and the separate operation record. These run through
// the ngspice 47 shared library, which keeps process-global state; the PSpice
// compatibility option the digital corpus uses is set once for the process.
#include <gtest/gtest.h>

#include "framework/ngspice_runner.hpp"

#include <algorithm>
#include <cmath>
#include <string>

using namespace neospice;

namespace {

std::string deck(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/harness/" + name;
}

void psa_configuration() {
    static NgspiceLib configuration;
    static const bool configured = [] {
        configuration.command("set ngbehavior=psa");
        return true;
    }();
    (void)configured;
}

const OpColumn* find_column(const OpPlotResult& plot, const std::string& full_name) {
    for (const auto& c : plot.columns)
        if (c.full_name == full_name) return &c;
    return nullptr;
}

} // namespace

TEST(NgspiceHarness, TwoAutoBridgedDacsKeepSeparateColumns) {
    psa_configuration();
    NgspiceRunner runner;
    const OpPlotResult plot = runner.run_op_columns(deck("two_dac.cir"));
    ASSERT_TRUE(plot.plot_complete);
    EXPECT_EQ(plot.plot, "op1");

    // Both branch vectors normalize to the same display name; neither is lost.
    std::vector<const OpColumn*> dacs;
    for (const auto& c : plot.columns)
        if (c.display_name == "i(auto_dac3)") dacs.push_back(&c);
    ASSERT_EQ(dacs.size(), 2u);
    EXPECT_NE(dacs[0]->full_name, dacs[1]->full_name);
    const OpColumn* first = find_column(plot, "auto_dac3#branch_1_0");
    const OpColumn* second = find_column(plot, "auto_dac3#branch_1_1");
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    // The raw file lists the _1_0 vector first, so its raw ordinal is 0.
    EXPECT_EQ(first->occurrence, 0);
    EXPECT_EQ(second->occurrence, 1);
    EXPECT_NEAR(first->value, -3.3e-3, 1e-12);
    EXPECT_NEAR(second->value, -1.65e-3, 1e-12);
}

TEST(NgspiceHarness, ExistingMapsKeepTheirContentForAnalogAndOrderedColumnsAreAdded) {
    NgspiceRunner runner;
    runner.run_dc(deck("analog_divider.cir"));  // run_dc() resets, loads, runs, reads
    const DCResult result = runner.read_dc();
    EXPECT_NEAR(result.voltage("out"), 1.0, 1e-12);
    EXPECT_NEAR(result.current("v1"), -1e-3, 1e-12);
    EXPECT_EQ(result.node_voltages.size(), 2u);
    EXPECT_EQ(result.branch_currents.size(), 1u);
    // One ordered column per vector; no name repeats, so every occurrence is 0.
    const auto& columns = runner.last_dc_columns();
    ASSERT_EQ(columns.size(), 3u);
    for (const auto& c : columns) EXPECT_EQ(c.occurrence, 0);
}

TEST(NgspiceHarness, DuplicateNamesStayInTheOrderedColumnsWhileTheMapsKeepOneValue) {
    psa_configuration();
    NgspiceRunner runner;
    runner.run_dc(deck("two_dac.cir"));
    const DCResult result = runner.read_dc();
    const auto& columns = runner.last_dc_columns();
    EXPECT_EQ(columns.size(), 8u);
    const auto duplicates = std::count_if(columns.begin(), columns.end(), [](const OpColumn& c) {
        return c.display_name == "i(auto_dac3)";
    });
    EXPECT_EQ(duplicates, 2);
    // The map overwrites by display name: one entry, as before this change.
    EXPECT_EQ(result.branch_currents.count("i(auto_dac3)"), 1u);
    EXPECT_EQ(result.branch_currents.size(), 3u);  // i(va), i(vb), i(auto_dac3)
}

TEST(NgspiceHarness, PureDigitalOperatingPointHasZeroColumns) {
    psa_configuration();
    NgspiceRunner runner;
    const OpPlotResult plot = runner.run_op_columns(deck("digital_op.cir"));
    EXPECT_TRUE(plot.plot_found);
    EXPECT_TRUE(plot.plot_complete);
    EXPECT_TRUE(plot.columns.empty());
    EXPECT_TRUE(plot.extra_analyses.empty());
    EXPECT_EQ(plot.run.status, 0);
    EXPECT_FALSE(plot.run.rejected);
}

TEST(NgspiceHarness, OperatingPointIsSelectedByNameAndOtherPlotsAreExtraAnalyses) {
    NgspiceRunner runner;
    const OpPlotResult plot = runner.run_op_columns(deck("included_tran.cir"));
    ASSERT_TRUE(plot.plot_complete);
    EXPECT_EQ(plot.plot, "op1");
    ASSERT_EQ(plot.columns.size(), 3u);  // i(v1), v(out), v(in): no transient column
    for (const auto& c : plot.columns) EXPECT_NE(c.full_name, "time");
    const OpColumn* out = find_column(plot, "out");
    ASSERT_NE(out, nullptr);
    EXPECT_GT(out->value, 0.5);
    EXPECT_LT(out->value, 1.0);  // the diode clamps the divider
    // The transient asked for by the included library is recorded, not mixed in.
    ASSERT_EQ(plot.extra_analyses.size(), 1u);
    EXPECT_EQ(plot.extra_analyses[0].plot.substr(0, 4), "tran");
    EXPECT_GT(plot.extra_analyses[0].points, 1);
}

TEST(NgspiceHarness, UnusedDefinitionInALibraryDoesNotRejectTheRun) {
    NgspiceRunner runner;
    const OpPlotResult plot = runner.run_op_columns(deck("unrelated_error.cir"));
    ASSERT_TRUE(plot.plot_complete);
    EXPECT_EQ(plot.columns.size(), 3u);
    EXPECT_EQ(plot.load.status, 0);
    EXPECT_EQ(plot.run.status, 0);
    EXPECT_FALSE(plot.run.rejected);
    EXPECT_FALSE(plot.run.analysis_failed);
}

TEST(NgspiceHarness, RecordOnlyPolicyKeepsNonTerminalErrorsOutOfTheVerdict) {
    // `let` of an undefined vector answers status 0 with "Error: ... invalid".
    NgspiceLib ng;
    ng.load_circuit_lines({"t", "V1 a 0 1", "R1 a 0 1k", ".op", ".end"});
    ng.run();

    // Default policy: unchanged behavior, the message rejects the operation.
    EXPECT_THROW(ng.command("let x = nosuch[3]"), std::runtime_error);
    NgspiceLib::OperationRecord record = ng.last_operation();
    EXPECT_TRUE(record.frontend_error);
    EXPECT_TRUE(record.definition_error);
    EXPECT_TRUE(record.rejected);
    EXPECT_EQ(record.status, 0);
    EXPECT_FALSE(record.analysis_failed);

    // Record-only: same facts, no rejection. The caller judges the plot.
    ng.set_definition_errors(NgspiceLib::DefinitionErrors::RecordOnly);
    EXPECT_NO_THROW(ng.command("let x = nosuch[3]"));
    record = ng.last_operation();
    EXPECT_TRUE(record.frontend_error);
    EXPECT_TRUE(record.definition_error);
    EXPECT_FALSE(record.rejected);
    EXPECT_NE(record.diagnostics.find("invalid"), std::string::npos);

    // An analysis failure still rejects under either policy.
    EXPECT_THROW(ng.command("neospice_nonexistent_command"), std::runtime_error);
    record = ng.last_operation();
    EXPECT_TRUE(record.analysis_failed);
    EXPECT_TRUE(record.rejected);
    ng.set_definition_errors(NgspiceLib::DefinitionErrors::Reject);
}

TEST(NgspiceHarness, OperationRecordSeparatesStageStatusAndDiagnostics) {
    NgspiceLib ng;
    ng.load_circuit_lines({"t", "V1 a 0 1", "R1 a 0 1k", ".op", ".end"});
    NgspiceLib::OperationRecord record = ng.last_operation();
    EXPECT_EQ(record.stage, "read");
    EXPECT_EQ(record.status, 0);
    EXPECT_FALSE(record.rejected);
    ng.run();
    record = ng.last_operation();
    EXPECT_EQ(record.stage, "analysis");
    EXPECT_EQ(record.operation, "run");
    EXPECT_FALSE(record.exited);
    EXPECT_FALSE(record.rejected);
}
