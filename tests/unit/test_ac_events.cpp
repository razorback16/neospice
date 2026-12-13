// The event paths of AC and noise (task 6.11, plan decisions D3, D5, D6, U3):
//
//   - EventKernel::call_hybrids calls every hybrid outside transient (D3);
//     inside transient a hybrid that leaves the breakpoint before CKTtime
//     still ends the loop (evtcall_hybrids.c:62-86).
//   - event_small_signal_op against the ngspice 47 event-trace goldens of
//     tests/circuits/mixed_signal/analyses/{ac,noise}: every record from the
//     `analysis` record through the INITSMSIG CKTload (acan.c:118-148,
//     noisean.c:171-217), and the hybrids' small-signal MIFload against the
//     golden's per-frequency analog_call block.
//   - U3: an event operating point that fails stops AC and noise.
//   - A `hertz` B source next to an event instance stays refused (D5).
//   - The noise outputs of an event circuit against the golden raw (D6).
//   - XspiceHybridDevice::ac_stamp refuses an imaginary ac_gain (D5).
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/ac.hpp"
#include "core/ac_events.hpp"
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "core/noise.hpp"
#include "core/sim_status.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/trace_writer.hpp"
#include "framework/evt_trace.hpp"

#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace et = neospice::test::evt_trace;
using namespace neospice;

namespace {

const std::string kMs = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/";

// Records the hybrids records of a kernel (EVTcall_hybrids, trace patch hunk).
struct HybridsLog : event::EventTraceSink {
    struct Call {
        double time;
        int called;
        int num;
    };
    std::vector<Call> calls;
    void hybrids(const event::EventKernel& k, int called, int num,
                 const event::MifInstance*) override {
        calls.push_back({k.host().time, called, num});
    }
};

std::string node_value(const event::EventResult& r, const std::string& name) {
    const event::EventNodeResult* n = r.find(name);
    return n && n->final_point() ? n->final_point()->text : "?";
}

}  // namespace

// ----------------------------------------------------------------------- D3

// An .op that runs after a .dc sees CKTtime = the last sweep value
// (dctrcurv.c:369-378, cktdojob.c:134-137). breakpoint.current is 0 outside
// transient (mif/mif.c:52-59), so ngspice 47 calls only the first of the
// three hybrids
// (evtcall_hybrids.c:79-83). neospice calls all three (D3).
TEST(EventHybridCalls, OperatingPointAtPositiveHostTimeCallsEveryHybrid) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    auto ckt = sim.load(kMs + "analyses/defects/hybrid_trunc_op_only.cir");
    HybridsLog log;
    ckt.event_kernel()->set_trace_sink(&log);
    ckt.integrator_ctx.current_time = 1.0;
    ckt.event_kernel()->mif().breakpoint.current = 0.0;
    const DCResult dc = solve_dc(ckt);
    ckt.event_kernel()->set_trace_sink(nullptr);
    ASSERT_TRUE(dc.status.converged);
    ASSERT_FALSE(log.calls.empty());
    for (const auto& c : log.calls) {
        EXPECT_EQ(c.time, 1.0);
        EXPECT_EQ(c.num, 3);  // a1, a2 and adac
        EXPECT_EQ(c.called, 3);
    }
    ASSERT_TRUE(dc.events.has_value());
    EXPECT_EQ(node_value(*dc.events, "d1"), "1s");
    EXPECT_EQ(node_value(*dc.events, "d2"), "1s");
}

// The same kernel state under each job name: only "tran" stops the loop.
TEST(EventHybridCalls, OnlyTransientStopsAtTheRejectingHybrid) {
    for (const char* job : {"op", "dc", "ac", "noise", "tran"}) {
        SCOPED_TRACE(job);
        Simulator sim;
        sim.define_variable("ngbehavior=psa");
        auto ckt = sim.load(kMs + "analyses/defects/hybrid_trunc_op_only.cir");
        ASSERT_TRUE(solve_dc(ckt).status.converged);
        event::EventKernel& k = *ckt.event_kernel();
        ASSERT_EQ(k.setup(job), 0);
        HybridsLog log;
        k.set_trace_sink(&log);
        k.host().time = 1.0;
        // A breakpoint before CKTtime: what a rejecting instance leaves
        // (cm.c:419-447).
        k.mif().breakpoint.current = 0.5;
        k.call_hybrids();
        k.set_trace_sink(nullptr);
        ASSERT_EQ(log.calls.size(), 1u);
        EXPECT_EQ(log.calls[0].num, 3);
        EXPECT_EQ(log.calls[0].called, std::string(job) == "tran" ? 1 : 3);
    }
}
