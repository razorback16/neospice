// d_fdiv, d_lut, d_genlut and d_pwm (src/event/models/digital/) against
// ngspice 47 (task 6.8). The fixtures are tests/circuits/mixed_signal/models/
// lut_pwm/*.cir with their goldens in lut_pwm/goldens.
//
// - Transient decks (d_*_tran, d_pwm_bad_table, d_pwm_order): the kernel
//   replay of tests/framework/tran_replay.hpp drives the real kernel, the
//   real models and the hybrid adapters from the golden's analog decisions;
//   every trace record, the node histories and the code-model messages must
//   equal the golden's.
// - .op decks (d_*_op): solve_dc runs the deck; the event node histories
//   must equal the history golden and the analog vectors the raw golden
//   (the DC tolerance of test_event_elaborate.cpp).
// - d_pwm_ac has a golden only: event AC runs after phase 6 wave 4, so it is
//   checked at the phase gate.
// - d_pwm_order: the golden's analog_call order within one iteration is the
//   DEVices load order, which confirms the load slot of d_pwm (98).
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "core/dc.hpp"
#include "event/kernel.hpp"
#include "event/types.hpp"
#include "framework/evt_trace.hpp"
#include "framework/tran_replay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
using namespace neospice::event;
namespace et = neospice::test::evt_trace;
namespace tr = neospice::test::tran_replay;

namespace {

const std::string kDir = std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/models/lut_pwm/";

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// ---- transient replays ----------------------------------------------------

tr::Case tran_case(const std::string& stem) {
    tr::Case c;
    c.set = "lut_pwm";
    c.stem = stem;
    c.deck = kDir + stem + ".cir";
    c.golden_dir = kDir + "goldens";
    return c;
}

void expect_tran_replay(const std::string& stem) {
    const tr::Result r = tr::replay(tran_case(stem));
    ASSERT_FALSE(r.skipped) << r.skip_reason;
    EXPECT_TRUE(r.exact) << stem << ": first difference after " << r.records_compared << " of "
                         << r.golden_records << " records\n  " << r.first_diff;
}

// d_fdiv: div_factor 1 to 5, i_count at each end, high_cycles below, at and
// above div_factor, a slow and a three-level clock.
TEST(EventModelsLutPwm, FdivTran) { expect_tran_replay("d_fdiv_tran"); }

// d_lut: 1 to 4 and 8 input tables, short, long and non-binary strings,
// three-level stimulus.
TEST(EventModelsLutPwm, LutTran) { expect_tran_replay("d_lut_tran"); }

// d_genlut: delay vectors shorter, equal and longer than the port counts,
// absent delays (1e-9), strength-only output changes, input delays.
TEST(EventModelsLutPwm, GenlutTran) { expect_tran_replay("d_genlut_tran"); }

// d_pwm: control ramp, control steps (missed transitions and temporary
// breakpoints), negative init_phase.
TEST(EventModelsLutPwm, PwmTran) { expect_tran_replay("d_pwm_tran"); }

// d_pwm INIT messages (malformed tables, duty cycles 0 and 1).
TEST(EventModelsLutPwm, PwmBadTable) { expect_tran_replay("d_pwm_bad_table"); }

// d_pwm among the other hybrids: the load order of the golden.
TEST(EventModelsLutPwm, PwmLoadOrder) { expect_tran_replay("d_pwm_order"); }

// The analog_call names of the first iteration of d_pwm_order are the DEVices
// load order: adc_bridge (slot 77), dac_bridge (78), bidi_bridge (79), d_osc
// (94), d_pwm (98), each type's instances in reverse card order. neospice
// sorts by the slot in Circuit::ngspice_devices_index; the replay above
// proves neospice produces this order.
TEST(EventModelsLutPwm, PwmSlotFromGoldenOrder) {
    const std::vector<et::Record> trace = et::read_trace(kDir + "goldens/d_pwm_order.trace.jsonl.gz");
    std::vector<std::string> names;
    long first_n = -1;
    for (const et::Record& r : trace) {
        if (r["r"].str() != "analog_call") continue;
        if (first_n >= 0 && r["time"].str() != "0x0p+0") break;
        if (first_n >= 0 && r["mode"].integer() != 544) break;
        if (first_n < 0) first_n = r["n"].integer();
        names.push_back(r["name"].str());
    }
    // a7: adc; a8: adc (dir); a6: dac; a5: bidi; a4, a3: d_osc; a2, a1: d_pwm.
    const std::vector<std::string> expected = {"a7", "a8", "a6", "a5", "a4", "a3", "a2", "a1"};
    EXPECT_EQ(names, expected);
}

// ---- .op decks ------------------------------------------------------------

void expect_op_matches(const std::string& stem) {
    Simulator sim;
    sim.define_variable("ngbehavior=psa");
    testing::internal::CaptureStdout();
    Circuit ckt = sim.load(kDir + stem + ".cir");
    DCResult result = solve_dc(ckt);
    testing::internal::GetCapturedStdout();
    ASSERT_TRUE(ckt.has_event_instances());
    const EventKernel& k = *ckt.event_kernel();

    const std::vector<et::Record> hist = et::read_trace(kDir + "goldens/" + stem + ".history.jsonl.gz");
    ASSERT_FALSE(hist.empty());
    const auto& nodes = hist.back()["nodes"].array();
    ASSERT_EQ(static_cast<int>(nodes.size()), k.counts().num_nodes);
    for (const et::Value& node : nodes) {
        const int idx = static_cast<int>(node["node"].integer());
        EXPECT_EQ(k.node_info(idx).name, node["name"].str());
        const auto ours = k.node_history(idx);
        const auto& entries = node["entries"].array();
        ASSERT_EQ(ours.size(), entries.size()) << node["name"].str();
        for (std::size_t i = 0; i < entries.size(); ++i)
            EXPECT_EQ(digital_to_string(ours[i].value.digital), entries[i]["val"].str())
                << node["name"].str();
    }

    // The raw golden: one point, names in "Variables:", binary doubles.
    const std::string text = read_file(kDir + "goldens/" + stem + ".raw");
    std::size_t pos = text.find("No. Variables:");
    ASSERT_NE(pos, std::string::npos);
    const int nvars = std::atoi(text.c_str() + pos + 14);
    pos = text.find("Variables:\n", pos);
    std::istringstream vars(text.substr(pos + 11));
    std::vector<std::string> names;
    for (int i = 0; i < nvars; ++i) {
        std::string line, name;
        int index;
        std::getline(vars, line);
        std::istringstream ls(line);
        ls >> index >> name;
        names.push_back(name);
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
        EXPECT_LE(std::fabs(g - o),
                  1e-3 * std::max(std::fabs(g), std::fabs(o)) + (current ? 1e-12 : 1e-6))
            << names[i] << " golden " << g << " ours " << o;
    }

    // The code-model messages equal the "Instance: ... Message: ..." lines of
    // the golden stdout.
    std::vector<std::string> ours;
    for (const EventKernel::Diagnostic& d : k.diagnostics()) {
        std::istringstream in(d.text);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("Instance: ", 0) == 0) ours.push_back(line);
    }
    std::vector<std::string> golden;
    {
        std::istringstream in(read_file(kDir + "goldens/" + stem + ".stdout"));
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("Instance: ", 0) == 0) golden.push_back(line);
    }
    EXPECT_EQ(ours, golden);
}

// Initial count at each end (and out of range), high_cycles past div_factor.
TEST(EventModelsLutPwm, FdivOp) { expect_op_matches("d_fdiv_op"); }
// Table sizes 1 to 3 and 8, short and long strings, unknown input.
TEST(EventModelsLutPwm, LutOp) { expect_op_matches("d_lut_op"); }
// Several outputs, 'z' and undetermined entries, short and long strings.
TEST(EventModelsLutPwm, GenlutOp) { expect_op_matches("d_genlut_op"); }
// init_phase -180 to 359 and clamped duty cycles at the time-0 calls.
TEST(EventModelsLutPwm, PwmOp) { expect_op_matches("d_pwm_op"); }

}  // namespace
