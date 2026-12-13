// Task 6.1: the trace reader parses the `.dc`, AC and noise record kinds written by the
// trace patch (scripts/ngspice47-evt-trace.patch, evttrace.c evt_trace_dc_point and
// following), and EventTraceSink carries a virtual for each of them. The lines are
// copied from the trace CLI's output on two-adc_bridge decks.

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

#include "event/kernel.hpp"
#include "framework/evt_trace.hpp"

using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace {

const char* kLines[] = {
    R"({"r":"dc_point","n":161,"first":false,"step":"0x1.8p-1","ckt_time":"0x1p-1","point":3})",
    R"({"r":"dc_niiter","n":116,"rc":0,"num_changed":1})",
    R"({"r":"dc_evtop","n":160,"first_call":false,"rc":0,"step":"0x1p-1"})",
    R"({"r":"ac_op","n":68,"rc":0})",
    R"({"r":"ac_point","n":74,"freq":"0x1.f4p+9"})",
    R"({"r":"noise_op","n":68,"rc":0})",
    R"({"r":"noise_point","n":79,"freq":"0x1.8b48e29793d2fp+11"})",
};

struct RecordingSink : EventTraceSink {
    std::vector<std::string> calls;
    void dc_point(bool first, double step, double ckt_time, long point) override {
        char b[128];
        std::snprintf(b, sizeof b, "dc_point %d %g %g %ld", first, step, ckt_time, point);
        calls.emplace_back(b);
    }
    void dc_niiter(int rc, long num_changed) override {
        calls.push_back("dc_niiter " + std::to_string(rc) + " " + std::to_string(num_changed));
    }
    void dc_evtop(bool first_call, int rc, double step) override {
        char b[128];
        std::snprintf(b, sizeof b, "dc_evtop %d %d %g", first_call, rc, step);
        calls.emplace_back(b);
    }
    void small_signal_op(const char* analysis, int rc) override {
        calls.push_back(std::string("op ") + analysis + " " + std::to_string(rc));
    }
    void small_signal_point(const char* analysis, double freq) override {
        char b[128];
        std::snprintf(b, sizeof b, "point %s %g", analysis, freq);
        calls.emplace_back(b);
    }
};

}  // namespace

TEST(EvtTraceAnalysisKinds, EveryNewKindParsesAndIsRecognized) {
    for (const char* line : kLines) {
        et::Record r{et::Value::parse(line)};
        EXPECT_TRUE(et::is_analysis_kind(r.type())) << line;
        EXPECT_FALSE(et::is_transient_only_kind(r.type())) << line;
    }
    EXPECT_FALSE(et::is_analysis_kind("analysis"));
    EXPECT_FALSE(et::is_analysis_kind("history"));
    EXPECT_FALSE(et::is_analysis_kind("hybrids"));
    EXPECT_FALSE(et::is_analysis_kind("trunc"));
}

TEST(EvtTraceAnalysisKinds, FieldsOfTheDcRecords) {
    et::Record point{et::Value::parse(kLines[0])};
    EXPECT_EQ(point.seq(), 161);
    EXPECT_FALSE(point["first"].boolean());
    EXPECT_DOUBLE_EQ(point["step"].real(), 0.75);
    EXPECT_DOUBLE_EQ(point["ckt_time"].real(), 0.5);
    EXPECT_EQ(point["point"].integer(), 3);
    et::Record niiter{et::Value::parse(kLines[1])};
    EXPECT_EQ(niiter["rc"].integer(), 0);
    EXPECT_EQ(niiter["num_changed"].integer(), 1);
    et::Record evtop{et::Value::parse(kLines[2])};
    EXPECT_FALSE(evtop["first_call"].boolean());
    EXPECT_EQ(evtop["rc"].integer(), 0);
    EXPECT_DOUBLE_EQ(evtop["step"].real(), 0.5);
}

TEST(EvtTraceAnalysisKinds, FieldsOfTheSmallSignalRecords) {
    et::Record ac_op{et::Value::parse(kLines[3])};
    EXPECT_EQ(ac_op["rc"].integer(), 0);
    et::Record ac_point{et::Value::parse(kLines[4])};
    EXPECT_DOUBLE_EQ(ac_point["freq"].real(), 1000.0);
    et::Record noise_op{et::Value::parse(kLines[5])};
    EXPECT_EQ(noise_op["rc"].integer(), 0);
    et::Record noise_point{et::Value::parse(kLines[6])};
    EXPECT_DOUBLE_EQ(noise_point["freq"].real(), 0x1.8b48e29793d2fp+11);
}

TEST(EvtTraceAnalysisKinds, ReadTraceKeepsTheNewRecordsInOrder) {
    std::string path = ::testing::TempDir() + "evt_trace_analysis_kinds.jsonl";
    FILE* f = std::fopen(path.c_str(), "w");
    ASSERT_NE(f, nullptr);
    for (const char* line : kLines) std::fprintf(f, "%s\n", line);
    std::fclose(f);
    auto records = et::read_trace(path);
    std::remove(path.c_str());
    ASSERT_EQ(records.size(), std::size(kLines));
    EXPECT_EQ(records[0].type(), "dc_point");
    EXPECT_EQ(records[6].type(), "noise_point");
}

TEST(EvtTraceAnalysisKinds, SinkHasAVirtualForEachKind) {
    RecordingSink sink;
    EventTraceSink& base = sink;
    base.dc_point(true, 0.25, 0.0, 1);
    base.dc_niiter(0, 2);
    base.dc_evtop(false, 0, 0.5);
    base.small_signal_op("ac", 0);
    base.small_signal_point("noise", 1000.0);
    ASSERT_EQ(sink.calls.size(), 5u);
    EXPECT_EQ(sink.calls[0], "dc_point 1 0.25 0 1");
    EXPECT_EQ(sink.calls[1], "dc_niiter 0 2");
    EXPECT_EQ(sink.calls[2], "dc_evtop 0 0 0.5");
    EXPECT_EQ(sink.calls[3], "op ac 0");
    EXPECT_EQ(sink.calls[4], "point noise 1000");
    // The base class virtuals are empty.
    EventTraceSink empty;
    empty.dc_point(true, 0, 0, 0);
    empty.dc_niiter(0, 0);
    empty.dc_evtop(true, 0, 0);
    empty.small_signal_op("ac", 0);
    empty.small_signal_point("ac", 0);
}
