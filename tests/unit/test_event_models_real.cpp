// d_to_real, real_gain, real_delay and real_to_v (src/event/models/xtraevt)
// and the CallContext real/int accessors.
//
// - The accessors read and write the EventValue of a port.
// - d_to_real and the transient branch of real_gain are called directly on a
//   hand-built instance: every row of their cfunc.mod tables.
// - The .op decks of tests/circuits/mixed_signal/models/real are solved with
//   solve_dc and compared with the ngspice 47 goldens: the event values with
//   the history record (real values are hex doubles) and the analog vectors
//   with the raw. The .tran decks are compared by
//   tools/compare_transient_reference.py --dir (plan task 6.9).
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "core/transient.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/models/digital/factory.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"
#include "parser/front_end_variables.hpp"
#include "parser/netlist_parser.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;

namespace {

const std::string kDir = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/models/real/";

// One instance with the ports given as (is_input, event value) pairs.
struct Net {
    NodeTypeRegistry types;
    EventKernel kernel{types};
    MifInstance inst;
    std::vector<std::unique_ptr<EventValue>> values;

    // Adds a connection with one port bound to a fresh EventValue.
    EventValue& add(bool input, bool null = false) {
        MifConnData c;
        c.is_null = null;
        c.is_input = input;
        c.is_output = !input;
        c.size = null ? 0 : 1;
        if (!null) {
            MifPortData p;
            p.type = MifPortType::UserDefined;
            values.push_back(std::make_unique<EventValue>());
            if (input)
                p.input_pvalue = values.back().get();
            else
                p.output_pvalue = values.back().get();
            c.port.push_back(std::move(p));
        }
        inst.conn.push_back(std::move(c));
        return null ? *values.emplace_back(std::make_unique<EventValue>()) : *values.back();
    }

    void params(const std::vector<double>& p) {
        for (double v : p) {
            MifParamData d;
            d.is_null = false;
            d.size = 1;
            MifValue e;
            e.rvalue = v;
            d.element.push_back(e);
            inst.param.push_back(d);
        }
    }

    MifCircuitData circuit(Analysis a, double time, bool init = false) {
        MifCircuitData c;
        c.anal_type = a;
        c.time = time;
        c.init = init;
        c.call_type = CallType::EventDriven;
        return c;
    }
};

TEST(CallContextReal, AccessorsReadAndWriteTheEventValue) {
    Net n;
    EventValue& in = n.add(true);
    EventValue& out = n.add(false);
    in.real = 1.25;
    in.integer = 42;
    CallContext ctx(n.kernel, n.inst, n.circuit(Analysis::Tran, 1.0));
    EXPECT_EQ(ctx.input_real(0), 1.25);
    EXPECT_EQ(ctx.input_int(0), 42);
    ctx.output_real(1) = -3.5;
    ctx.output_int(1) = 7;
    EXPECT_EQ(out.real, -3.5);
    EXPECT_EQ(out.integer, 7);
    // The accessors alias the stored value, as C's `double *` does.
    EXPECT_EQ(&ctx.output_real(1), &out.real);
    EXPECT_EQ(&ctx.input_real(0), &in.real);
}

// d_to_real (cfunc.mod:14-36): a row per input state and enable.
struct DtrRow {
    DigitalState in;
    int enable;  // -1 null, 0 ZERO, 1 ONE, 2 UNKNOWN
    double out;
};

TEST(DToReal, TableOfStatesAndEnable) {
    const DtrRow rows[] = {
        {DigitalState::Zero, -1, 0.5},   {DigitalState::One, -1, 2.5},
        {DigitalState::Unknown, -1, 1.5}, {DigitalState::Zero, 1, 0.5},
        {DigitalState::One, 1, 2.5},     {DigitalState::One, 0, 0.0},
        {DigitalState::Unknown, 0, 0.0}, {DigitalState::One, 2, 0.0},
        {DigitalState::Zero, 0, 0.0},
    };
    for (const DtrRow& r : rows) {
        Net n;
        EventValue& in = n.add(true);
        EventValue& en = n.add(true, r.enable < 0);
        n.add(false);
        n.params({0.5, 2.5, 1e-9});
        in.digital.state = r.in;
        if (r.enable >= 0)
            en.digital.state = r.enable == 0 ? DigitalState::Zero
                               : r.enable == 1 ? DigitalState::One
                                               : DigitalState::Unknown;
        auto model = models::digital::make_model("d_to_real");
        ASSERT_NE(model, nullptr);
        CallContext ctx(n.kernel, n.inst, n.circuit(Analysis::Tran, 1e-6));
        model->call(ctx);
        EXPECT_EQ(ctx.output_real(2), r.out) << int(r.in) << "/" << r.enable;
        EXPECT_EQ(ctx.output_delay(2), 1e-9);  // TIME > 0
    }
}

TEST(DToReal, NoDelayAtTimeZero) {
    Net n;
    n.add(true).digital.state = DigitalState::One;
    n.add(true, true);
    n.add(false);
    n.params({0.0, 1.0, 5e-9});
    auto model = models::digital::make_model("d_to_real");
    CallContext ctx(n.kernel, n.inst, n.circuit(Analysis::Dc, 0.0, true));
    ctx.output_delay(2) = -1.0;
    model->call(ctx);
    EXPECT_EQ(ctx.output_real(2), 1.0);
    EXPECT_EQ(ctx.output_delay(2), -1.0);  // untouched when TIME == 0
}

// real_gain (cfunc.mod:27-34).
TEST(RealGain, TransientBranchAppliesOffsetsGainAndDelay) {
    Net n;
    n.add(true).real = 2.0;
    n.add(false);
    n.params({0.1, 3.0, 0.2, 2e-6, 0.75});  // in_offset gain out_offset delay ic
    auto model = models::digital::make_model("real_gain");
    ASSERT_NE(model, nullptr);
    CallContext ctx(n.kernel, n.inst, n.circuit(Analysis::Tran, 1e-6));
    model->call(ctx);
    EXPECT_EQ(ctx.output_real(1), 3.0 * (2.0 + 0.1) + 0.2);
    EXPECT_EQ(ctx.output_delay(1), 2e-6);
}

TEST(RealGain, DcBranchOutputsIcWithoutDelay) {
    Net n;
    n.add(true).real = 2.0;
    n.add(false);
    n.params({0.1, 3.0, 0.2, 2e-6, 0.75});
    auto model = models::digital::make_model("real_gain");
    CallContext ctx(n.kernel, n.inst, n.circuit(Analysis::Dc, 0.0, false));
    ctx.output_delay(1) = -1.0;
    model->call(ctx);
    EXPECT_EQ(ctx.output_real(1), 0.75);
    EXPECT_EQ(ctx.output_delay(1), -1.0);
}

TEST(XtraevtModels, AllFourAreImplemented) {
    for (const char* m : {"d_to_real", "real_delay", "real_gain", "real_to_v"})
        EXPECT_NE(models::digital::make_model(m), nullptr) << m;
}

// ----------------------------------------------------------- .op decks

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void check_op_deck(const std::string& name) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    testing::internal::CaptureStdout();
    Circuit ckt = sim.load(kDir + name + ".cir");
    DCResult result = solve_dc(ckt);
    testing::internal::GetCapturedStdout();
    ASSERT_TRUE(ckt.has_event_instances());
    const EventKernel& k = *ckt.event_kernel();

    const std::vector<et::Record> hist = et::read_trace(kDir + "goldens/" + name + ".history.jsonl.gz");
    ASSERT_FALSE(hist.empty());
    const auto& nodes = hist.back()["nodes"].array();
    ASSERT_EQ(static_cast<int>(nodes.size()), k.counts().num_nodes);
    for (const et::Value& node : nodes) {
        const int idx = static_cast<int>(node["node"].integer());
        EXPECT_EQ(k.node_info(idx).name, node["name"].str());
        const auto ours = k.node_history(idx);
        const auto& entries = node["entries"].array();
        ASSERT_EQ(ours.size(), entries.size()) << node["name"].str();
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (node["type"].str() == "real")
                EXPECT_EQ(ours[i].value.real, std::strtod(entries[i]["val"].str().c_str(), nullptr))
                    << node["name"].str();
            else
                EXPECT_EQ(digital_to_string(ours[i].value.digital), entries[i]["val"].str())
                    << node["name"].str();
        }
    }

    const std::string text = read_file(kDir + "goldens/" + name + ".raw");
    std::size_t pos = text.find("No. Variables:");
    ASSERT_NE(pos, std::string::npos);
    const int nvars = std::atoi(text.c_str() + pos + 14);
    pos = text.find("Variables:\n", pos);
    std::istringstream vars(text.substr(pos + 11));
    std::vector<std::string> names;
    for (int i = 0; i < nvars; ++i) {
        std::string line, nm;
        int index;
        std::getline(vars, line);
        std::istringstream ls(line);
        ls >> index >> nm;
        names.push_back(nm);
    }
    pos = text.find("Binary:\n");
    ASSERT_NE(pos, std::string::npos);
    std::vector<double> values(static_cast<std::size_t>(nvars));
    std::memcpy(values.data(), text.data() + pos + 8, values.size() * sizeof(double));

    ASSERT_TRUE(result.ngspice_columns);
    ASSERT_EQ(result.columns.size(), names.size());
    for (std::size_t i = 0; i < names.size(); ++i) {
        const double g = values[i];
        const double o = result.columns[i].value;
        const bool current = names[i].rfind("i(", 0) == 0;
        EXPECT_LE(std::fabs(g - o), 1e-3 * std::max(std::fabs(g), std::fabs(o)) +
                                        (current ? 1e-12 : 1e-6))
            << name << " " << names[i] << " golden " << g << " ours " << o;
    }
}

TEST(XtraevtOp, DToReal) { check_op_deck("d_to_real_op"); }
TEST(XtraevtOp, DToRealUnknown) { check_op_deck("d_to_real_unknown_op"); }
TEST(XtraevtOp, RealGain) { check_op_deck("real_gain_op"); }
TEST(XtraevtOp, RealDelay) { check_op_deck("real_delay_op"); }
TEST(XtraevtOp, RealToV) { check_op_deck("real_to_v_op"); }

// ------------------------------------------------------- real_to_v gain

// real_to_v multiplies the whole ramp value by gain, as its end branches do;
// ngspice 47 multiplies only the interpolation term (real_to_v/cfunc.mod:47-48),
// a proven defect that is not copied
// (docs/evidence/mixed-signal/phase6-defects/README.md, item 6).
TransientResult run_tran(const std::string& path, double tstep, double tstop) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    testing::internal::CaptureStdout();
    Circuit ckt = sim.load(path);
    TransientResult r = solve_transient(ckt, tstep, tstop);
    testing::internal::GetCapturedStdout();
    return r;
}

// A constant real input of 1.0: every point is in * gain, whatever the
// transition time (ngspice 47 gives 1.0 for gain 2 and gain 0 from the second
// accepted step on when the steps are shorter than transition_time).
TEST(RealToV, ConstantInputGivesInTimesGainAtEveryPoint) {
    const TransientResult r = run_tran(
        std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/analyses/defects/rtv_gain_const.cir",
        0.1e-6, 2e-6);
    ASSERT_GT(r.time.size(), 10u);
    for (const auto& [node, want] : std::vector<std::pair<std::string, double>>{
             {"v(o2)", 2.0}, {"v(o2s)", 2.0}, {"v(o1)", 1.0}, {"v(o0)", 0.0}}) {
        const auto& v = r.voltages.at(node);
        ASSERT_EQ(v.size(), r.time.size()) << node;
        for (std::size_t i = 0; i < v.size(); ++i)
            ASSERT_EQ(v[i], want) << node << " at " << r.time[i];
    }
}

// Real input 1 -> 3 at about 20.1u, gain 2: the output stays between the
// scaled end values 2 and 6 and is exactly 2 before the step.
TEST(RealToV, RampStaysBetweenTheScaledEndValues) {
    const TransientResult r = run_tran(kDir + "real_to_v_ramp_gain_tran.cir", 0.1e-6, 40e-6);
    const auto& out = r.voltages.at("v(out)");
    ASSERT_EQ(out.size(), r.time.size());
    bool rose = false;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (r.time[i] < 20e-6)
            ASSERT_EQ(out[i], 2.0) << "at " << r.time[i];
        ASSERT_GE(out[i], 2.0) << "at " << r.time[i];
        ASSERT_LE(out[i], 6.0) << "at " << r.time[i];
        rose = rose || out[i] > 2.0;
    }
    EXPECT_TRUE(rose);
}

// ----------------------------------------------------- real-node bridging

Circuit parse_deck(const std::string& name, const std::vector<std::string>& sets) {
    NetlistParser p;
    FrontEndVariables vars;
    for (const auto& s : sets) apply_set_assignment(vars, s);
    p.set_variables(vars);
    return p.parse(read_file(kDir + name + ".cir"));
}

// real_bridge_fail / real_bridge_var goldens: without the variable the run
// fails with ngspice's text, with it the named real_to_v bridge is inserted.
TEST(RealBridge, MixedRealNodeWithoutVariableFails) {
    try {
        (void)parse_deck("real_bridge_fail", {});
        FAIL() << "expected an error";
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("Can not insert bridge for mixed-type node r"),
                  std::string::npos)
            << e.what();
    }
}

TEST(RealBridge, MixedRealNodeWithVariableRuns) {
    const Circuit c = parse_deck(
        "real_bridge_var",
        {"auto_bridge_real_out=( \".model my_r2v real_to_v(gain=1)\" \"amy_r2v%d %s %s my_r2v\" )"});
    EXPECT_TRUE(c.has_event_instances());
}

}  // namespace
