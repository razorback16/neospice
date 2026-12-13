// EventResult (event/event_result.hpp), the ngspice 47 raw-file vector
// labels (output/raw_writer.hpp), the operating-point plot of circuits with
// event instances, and the hybrid branch names (mifsetup.c CKTmkCur).
//
// The kernels here are programmatic: instances with scripted models,
// registered as EVTtermInsert registers them, so EventResult is checked as a
// pure function of the kernel state. The end-to-end checks against ngspice 47
// goldens (history records and raw files, the two-DAC deck among them) are in
// test_event_op.cpp (EventOp.*, compare_results).
#include <gtest/gtest.h>

#include "core/dc.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/types.hpp"
#include "output/raw_writer.hpp"

#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;

namespace {

class FnModel final : public EventModel {
public:
    std::function<void(CallContext&)> fn;
    void call(CallContext& ctx) const override {
        if (fn) fn(ctx);
    }
};

struct Conn {
    std::string name;
    bool in;
    bool out;
    std::vector<std::string> nodes;  // "@n": analog voltage port
};

struct Net {
    NodeTypeRegistry types;
    EventKernel k{types};
    std::deque<MifInstance> insts;
    std::deque<FnModel> models;

    MifInstance& add(const std::string& name, std::vector<Conn> conns,
                     std::function<void(CallContext&)> fn = {}) {
        models.emplace_back();
        models.back().fn = std::move(fn);
        insts.emplace_back();
        MifInstance& inst = insts.back();
        inst.name = name;
        inst.model = &models.back();
        for (const Conn& c : conns) {
            MifConnData conn;
            conn.name = c.name;
            conn.is_null = false;
            conn.is_input = c.in;
            conn.is_output = c.out;
            conn.size = static_cast<int>(c.nodes.size());
            for (std::string n : c.nodes) {
                MifPortData port;
                if (n[0] == '@') {
                    port.type = MifPortType::Voltage;
                    inst.analog = true;
                    n = n.substr(1);
                } else {
                    port.type = MifPortType::Digital;
                    inst.event_driven = true;
                }
                port.pos_node_str = n;
                conn.port.push_back(port);
            }
            inst.conn.push_back(std::move(conn));
        }
        for (int c = 0; c < inst.num_conn(); ++c)
            for (int p = 0; p < inst.conn[static_cast<std::size_t>(c)].size; ++p) {
                const MifPortData& port =
                    inst.conn[static_cast<std::size_t>(c)].port[static_cast<std::size_t>(p)];
                if (port.type == MifPortType::Digital)
                    EXPECT_EQ(k.register_terminal(inst, port.pos_node_str, "d", c, p), "");
            }
        return inst;
    }
};

Digital D(const char* s) {
    Digital d;
    EXPECT_TRUE(digital_from_string(s, d));
    return d;
}

// Writes `v` to every digital output port, with delay 1.
std::function<void(CallContext&)> drive(const char* v) {
    Digital d = D(v);
    return [d](CallContext& c) {
        for (int i = 0; i < c.instance().num_conn(); ++i) {
            if (!c.conn(i).is_output) continue;
            for (int p = 0; p < c.port_size(i); ++p) {
                if (c.port(i, p).type != MifPortType::Digital) continue;
                c.output_digital(i, p) = d;
                c.output_delay(i, p) = 1.0;
            }
        }
    };
}

// Runs an operating point of the kernel: EVTsetup, first-call marking,
// EVTiter, EVTop_save (the calls DCop makes, dcop.c and evtop.c).
void run_op(Net& n) {
    ASSERT_EQ(n.k.init(), 0);
    ASSERT_EQ(n.k.setup("op"), 0);
    n.k.host().mode = ckt_mode::kDcOp | ckt_mode::kInitJct;
    n.k.op_mark_first_call();
    ASSERT_EQ(n.k.iterate(), 0);
    n.k.op_save(true, 0.0);
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// The raw file without its Date line.
std::string raw_without_date(const std::string& path) {
    std::string text = read_file(path), out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        std::string line = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos + 1);
        if (line.rfind("Date:", 0) != 0) out += line;
        if (line == "Binary:\n") {
            out += text.substr(end + 1);
            break;
        }
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    return out;
}

std::string temp_raw(const char* name) { return ::testing::TempDir() + "event_result_" + name + ".raw"; }

std::string doubles(std::initializer_list<double> v) {
    std::string s(v.size() * sizeof(double), '\0');
    std::memcpy(s.data(), std::data(v), s.size());
    return s;
}

}  // namespace

// ---------------------------------------------------------------- EventResult

TEST(EventResult, NodesWithoutAJobHaveNoPoints) {
    Net n;
    n.add("a1", {{"in", true, false, {"@x"}}, {"out", false, true, {"p"}}}, drive("1s"));
    n.add("a2", {{"in", true, false, {"p"}}, {"out", false, true, {"q"}}}, drive("0s"));
    ASSERT_EQ(n.k.init(), 0);
    EventResult r = make_event_result(n.k, "dcop");
    EXPECT_EQ(r.analysis, "dcop");
    ASSERT_EQ(r.nodes.size(), 2u);
    EXPECT_EQ(r.nodes[0].name, "p");
    EXPECT_EQ(r.nodes[1].name, "q");
    EXPECT_EQ(r.nodes[1].index, 1);
    EXPECT_EQ(r.nodes[0].type, "d");
    EXPECT_TRUE(r.nodes[0].is_digital());
    EXPECT_TRUE(r.nodes[0].points.empty());
    EXPECT_EQ(r.nodes[0].final_point(), nullptr);
}

// EVTop_save appends one op entry per node at step 0 (evtop.c:236-275);
// an undriven node keeps the initial ZERO/UNDETERMINED value (idndig.c:69-76).
TEST(EventResult, OperatingPointValuesInNodeOrder) {
    Net n;
    n.add("a1", {{"in", true, false, {"@x"}}, {"out", false, true, {"p"}}}, drive("1s"));
    n.add("a2", {{"in", true, false, {"p", "floating"}}, {"out", false, true, {"q"}}}, drive("0r"));
    ASSERT_NO_FATAL_FAILURE(run_op(n));
    EventResult r = make_event_result(n.k, "dcop");
    ASSERT_EQ(r.nodes.size(), 3u);
    const EventNodeResult* p = r.find("p");
    const EventNodeResult* q = r.find("q");
    const EventNodeResult* f = r.find("floating");
    ASSERT_TRUE(p && q && f);
    EXPECT_EQ(r.find("nosuch"), nullptr);
    EXPECT_EQ(p->index, 0);
    EXPECT_EQ(f->index, 1);
    EXPECT_EQ(q->index, 2);
    ASSERT_EQ(p->points.size(), 1u);
    const EventPoint& pp = p->points[0];
    EXPECT_EQ(pp.time, 0.0);
    EXPECT_TRUE(pp.op);
    EXPECT_EQ(pp.text, "1s");
    EXPECT_EQ(pp.state, "1");
    EXPECT_EQ(pp.strength, "s");
    EXPECT_EQ(pp.value.digital, D("1s"));
    EXPECT_TRUE(pp.drivers.empty());
    EXPECT_EQ(q->final_point()->text, "0r");
    EXPECT_EQ(q->final_point()->strength, "r");
    EXPECT_EQ(f->final_point()->text, "0u");
    EXPECT_EQ(f->final_point()->state, "0");
    EXPECT_EQ(f->final_point()->strength, "u");
    EXPECT_STREQ(digital_state_name(pp.value.digital.state), "ONE");
    EXPECT_STREQ(digital_strength_name(f->final_point()->value.digital.strength), "UNDETERMINED");
}

// A second EVTop_save adds an entry only when the value changed
// (evtop.c:255-273); per-driver values are kept for a multi-driver node.
TEST(EventResult, HistoryAppendsChangesAndKeepsDrivers) {
    Net n;
    n.add("a1", {{"in", true, false, {"@x"}}, {"out", false, true, {"w"}}}, drive("1s"));
    n.add("a2", {{"in", true, false, {"@y"}}, {"out", false, true, {"w"}}}, drive("0r"));
    ASSERT_NO_FATAL_FAILURE(run_op(n));
    n.k.op_save(true, 0.0);  // no change: no new entry
    EventResult r = make_event_result(n.k, "dcop");
    ASSERT_EQ(r.nodes.size(), 1u);
    ASSERT_EQ(r.nodes[0].points.size(), 1u);
    const EventPoint& w = r.nodes[0].points[0];
    // The 12x12 table resolves 1s with 0r to 1s (idndig.c:126-149).
    EXPECT_EQ(w.text, "1s");
    EXPECT_EQ(w.drivers, (std::vector<std::string>{"1s", "0r"}));
}

TEST(EventResult, JsonHasTheTraceHistoryLayout) {
    Net n;
    n.add("a\"1", {{"in", true, false, {"@x"}}, {"out", false, true, {"x1.$d\\hi"}}}, drive("Uz"));
    ASSERT_NO_FATAL_FAILURE(run_op(n));
    EventResult r = make_event_result(n.k, "dcop");
    r.rc = 0;
    EXPECT_EQ(event_result_json(r),
              "{\"r\":\"history\",\"analysis\":\"dcop\",\"rc\":0,\"nodes\":[{\"node\":0,"
              "\"name\":\"x1.$d\\\\hi\",\"type\":\"d\",\"entries\":[{\"step\":\"0x0p+0\","
              "\"op\":true,\"val\":\"Uz\"}]}]}\n");
    r.nodes[0].points[0].time = 1e-9;
    r.nodes[0].points[0].drivers = {"0s", "1s"};
    r.rc = 103;
    EXPECT_NE(event_result_json(r).find("\"rc\":103"), std::string::npos);
    EXPECT_NE(event_result_json(r).find("{\"step\":\"0x1.12e0be826d695p-30\",\"op\":true,"
                                        "\"val\":\"Uz\",\"drv\":[\"0s\",\"1s\"]}"),
              std::string::npos);
    EventResult empty;
    empty.analysis = "dcop";
    EXPECT_EQ(event_result_json(empty), "{\"r\":\"history\",\"analysis\":\"dcop\",\"rc\":0,\"nodes\":[]}\n");
}

// ------------------------------------------------------- hybrid branch names

// MIFsetup: CKTmkCur(ckt, &tmp, MIFname, "branch_<i>_<j>") for each voltage
// output (and resistance) port, "ibranch_<i>_<j>" for a current input
// (mifsetup.c:301-358); IFnewUid joins them with '#'.
TEST(EventResult, HybridBranchVectorNamesFollowMifSetup) {
    Net n;
    MifInstance& dac = n.add("auto_dac3", {{"in", true, false, {"y1", "y2"}},
                                           {"out", false, true, {"@y1", "@y2"}}});
    MifInstance& meter = n.add("a5", {{"in", true, false, {"@m"}}, {"out", false, true, {"q"}}});
    meter.conn[0].port[0].type = MifPortType::Current;
    ASSERT_EQ(n.k.init(), 0);
    std::vector<std::vector<MifAnalogPort>> ports(2);
    ports[0].resize(2);
    ports[1].resize(2);
    ports[1][0].pos_node = 0;
    ports[1][1].pos_node = 1;
    XspiceHybridDevice d("auto_dac3", n.k, dac, ports, NgspiceDeviceType::xspice_dac_bridge);
    EXPECT_EQ(d.branch_vector_names(),
              (std::vector<std::string>{"auto_dac3#branch_1_0", "auto_dac3#branch_1_1"}));
    EXPECT_EQ(d.output_currents(), d.branch_vector_names());
    EXPECT_EQ(static_cast<std::size_t>(d.extra_vars()), d.branch_vector_names().size());
    std::vector<std::vector<MifAnalogPort>> mports(2);
    mports[0].resize(1);
    mports[0][0].pos_node = 2;
    mports[1].resize(1);
    XspiceHybridDevice m("A5", n.k, meter, mports, NgspiceDeviceType::xspice_adc_bridge);
    EXPECT_EQ(m.branch_vector_names(), (std::vector<std::string>{"a5#ibranch_0_0"}));
}

// -------------------------------------------------------------- raw labels

TEST(RawNames, NgspiceLabelsAndTypes) {
    auto label = [](const char* n) { return ngspice_raw_variable(n).label; };
    auto type = [](const char* n) { return std::string(ngspice_raw_variable(n).type); };
    EXPECT_EQ(label("a"), "v(a)");
    EXPECT_EQ(type("a"), "voltage");
    EXPECT_EQ(label("x1.n1"), "v(x1.n1)");
    EXPECT_EQ(label("va#branch"), "i(va)");
    EXPECT_EQ(type("va#branch"), "current");
    EXPECT_EQ(label("v.x1.v1#branch"), "i(v.x1.v1)");
    // outitf.c:1022-1041: both DAC outputs truncate to the same label.
    EXPECT_EQ(label("auto_dac3#branch_1_0"), "i(auto_dac3)");
    EXPECT_EQ(label("auto_dac3#branch_1_1"), "i(auto_dac3)");
    // guess_type finds no "#branch" in "#ibranch": a voltage, not truncated.
    EXPECT_EQ(label("a1#ibranch_0_0"), "v(a1#ibranch_0_0)");
    EXPECT_EQ(type("a1#ibranch_0_0"), "voltage");
    // LTRA port currents are named t1#i1 (no "#branch").
    EXPECT_EQ(label("t1#i1"), "v(t1#i1)");
    EXPECT_EQ(label("time"), "time");
    EXPECT_EQ(type("time"), "time");
    EXPECT_EQ(type("frequency"), "frequency");
}

// ------------------------------------------------------- operating point plot

TEST(RawNames, EventCircuitColumnsKeepOrderAndRepeatedLabels) {
    DCResult r;
    r.ngspice_columns = true;
    r.columns = {{"y1", false, 3.3}, {"a", false, 5.0}, {"vb#branch", true, 0.0},
                 {"auto_dac3#branch_1_0", true, -1e-3}, {"auto_dac3#branch_1_1", true, 2e-3}};
    // The maps are not what the plot is written from.
    r.node_voltages["v(a)"] = 99.0;
    const std::string path = temp_raw("columns");
    write_raw(path, r, "two dacs");
    EXPECT_EQ(raw_without_date(path),
              "Title: two dacs\n"
              "Plotname: Operating Point\n"
              "Flags: real\n"
              "No. Variables: 5\n"
              "No. Points: 1\n"
              "Variables:\n"
              "\t0\tv(y1)\tvoltage\n"
              "\t1\tv(a)\tvoltage\n"
              "\t2\ti(vb)\tcurrent\n"
              "\t3\ti(auto_dac3)\tcurrent\n"
              "\t4\ti(auto_dac3)\tcurrent\n"
              "Binary:\n" +
                  doubles({3.3, 5.0, 0.0, -1e-3, 2e-3}));
    std::remove(path.c_str());
}

// A purely digital .op has no analog vector: ngspice 47 writes the header with
// zero variables, one point and no payload (outitf.c fileInit, fileEnd).
TEST(RawNames, ZeroColumnOperatingPoint) {
    DCResult r;
    r.ngspice_columns = true;
    const std::string path = temp_raw("zero");
    write_raw(path, r, "digital only");
    EXPECT_EQ(raw_without_date(path),
              "Title: digital only\n"
              "Plotname: Operating Point\n"
              "Flags: real\n"
              "No. Variables: 0\n"
              "No. Points: 1\n"
              "Variables:\n"
              "Binary:\n");
    std::remove(path.c_str());
}

// Without event instances the plot is written from the maps as before.
TEST(RawNames, AnalogOperatingPointIsUnchanged) {
    DCResult r;
    r.node_voltages["v(b)"] = 1.0;
    r.node_voltages["v(a)"] = 2.0;
    r.branch_currents["i(v1)"] = -1e-3;
    const std::string path = temp_raw("analog");
    write_raw(path, r, "analog");
    EXPECT_EQ(raw_without_date(path),
              "Title: analog\n"
              "Plotname: Operating Point\n"
              "Flags: real\n"
              "No. Variables: 3\n"
              "No. Points: 1\n"
              "Variables:\n"
              "\t0\tv(a)\tvoltage\n"
              "\t1\tv(b)\tvoltage\n"
              "\t2\ti(v1)\tcurrent\n"
              "Binary:\n" +
                  doubles({2.0, 1.0, -1e-3}));
    std::remove(path.c_str());
}
