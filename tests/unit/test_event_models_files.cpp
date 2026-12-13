// d_source, d_state and d_ram (src/event/models/digital/{d_source,d_state,d_ram}.cpp).
//
// The data files and decks are written to a scratch directory and run through
// the Simulator, so the models see the run file context of plan D9 (deck
// directory, NGSPICE_INPUT_DIR). The values asserted are the ones the ngspice
// 47 goldens of tests/circuits/mixed_signal/models/file_sources hold for the
// same decks (the comparison of the whole fixtures is
// tools/compare_transient_reference.py --dir); these tests pin the model
// behaviours one at a time:
//   - d_source: the table rows, every strength, the depth-0 table (plan D9
//     revision: outputs Uu, no event queued, exit 0), a missing file and the
//     three read errors (the run continues, outputs keep their load defaults),
//     NGSPICE_INPUT_DIR as the only place of the file;
//   - d_state: the counter, reset, reset_state, the upper-case suffix quirk of
//     its cnv_get_spice_value, the non-contiguous state message, and the
//     cm_cexit(1) paths (missing file, unknown tokens) ending the run with
//     RunTerminatedError carrying ngspice's messages;
//   - d_ram: ic 0/1/2, write then read, deselect, unknown address, two select
//     lines with select_value.
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "event/event_result.hpp"
#include "event/kernel.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace neospice;

namespace {

struct TempDir {
    fs::path path;
    explicit TempDir(const std::string& tag) {
        path = fs::temp_directory_path() / ("neospice_files_" + tag + "_" + std::to_string(::getpid()));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

struct EnvGuard {
    std::optional<std::string> saved;
    explicit EnvGuard(const std::optional<std::string>& value) {
        if (const char* v = std::getenv("NGSPICE_INPUT_DIR")) saved = v;
        if (value) ::setenv("NGSPICE_INPUT_DIR", value->c_str(), 1);
        else ::unsetenv("NGSPICE_INPUT_DIR");
    }
    ~EnvGuard() {
        if (saved) ::setenv("NGSPICE_INPUT_DIR", saved->c_str(), 1);
        else ::unsetenv("NGSPICE_INPUT_DIR");
    }
};

void write_file(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

const char* kDac = ".model dac1 dac_bridge (out_low=0 out_high=5 out_undef=2.5)\n";

std::string dacs(std::initializer_list<const char*> nodes) {
    std::string s;
    for (const char* n : nodes) {
        s += std::string("a_") + n + " [" + n + "] [o_" + n + "] dac1\nr_" + n + " o_" + n + " 0 1k\n";
    }
    return s + kDac;
}

// A run of `deck` (written as <dir>/deck.cir); the transient's or .op's events.
struct Ran {
    SimulationResult result;
    const event::EventResult* events = nullptr;
    std::vector<event::EventKernel::Diagnostic> messages;
};

Ran run_deck(const fs::path& dir, const std::string& body) {
    write_file(dir / "deck.cir", "test deck\n" + body + ".end\n");
    Simulator sim;
    Circuit ckt = sim.load((dir / "deck.cir").string());
    Ran r;
    r.result = sim.run(ckt);
    r.events = transient_events(r.result);
    if (!r.events) r.events = operating_point_events(r.result);
    if (const event::EventKernel* k = ckt.event_kernel()) r.messages = k->diagnostics();
    return r;
}

// The retained value of `node` at the last entry of time <= t (or the first).
std::string value_at(const event::EventResult& ev, const std::string& node, double t) {
    const event::EventNodeResult* n = ev.find(node);
    if (!n) return "<no node>";
    std::string v = "<none>";
    for (const event::EventPoint& p : n->points) {
        if (p.time <= t) v = p.text;
    }
    return v;
}

std::string final_value(const event::EventResult& ev, const std::string& node) {
    const event::EventNodeResult* n = ev.find(node);
    if (!n || !n->final_point()) return "<none>";
    return n->final_point()->text;
}

bool has_message(const Ran& r, const std::string& needle) {
    for (const auto& m : r.messages) {
        if (m.text.find(needle) != std::string::npos) return true;
    }
    return false;
}

}  // namespace

// ---------------------------------------------------------------- d_source

TEST(DSource, TableRowsDriveTheOutputs) {
    TempDir tmp("dsrc_rows");
    write_file(tmp.path / "t.txt",
               "* time d0 d1\n0n 0s 1s\n5n 1s 1s\n10n 1r Us\n15n 0z 1z\n20n Uu 0u\n30n 1u 1s\n");
    Ran r = run_deck(tmp.path,
                     "a1 [d0 d1] src1\n.model src1 d_source (input_file=\"t.txt\")\n" + dacs({"d0", "d1"}) +
                         ".tran 1n 40n\n");
    ASSERT_NE(r.events, nullptr);
    EXPECT_EQ(value_at(*r.events, "d0", 0.0), "0s");
    EXPECT_EQ(value_at(*r.events, "d1", 0.0), "1s");
    EXPECT_EQ(value_at(*r.events, "d0", 6e-9), "1s");
    EXPECT_EQ(value_at(*r.events, "d0", 11e-9), "1r");
    EXPECT_EQ(value_at(*r.events, "d1", 11e-9), "Us");
    EXPECT_EQ(value_at(*r.events, "d0", 16e-9), "0z");
    EXPECT_EQ(value_at(*r.events, "d1", 16e-9), "1z");
    EXPECT_EQ(value_at(*r.events, "d0", 21e-9), "Uu");
    EXPECT_EQ(value_at(*r.events, "d1", 21e-9), "0u");
    EXPECT_EQ(final_value(*r.events, "d0"), "1u");
    EXPECT_EQ(final_value(*r.events, "d1"), "1s");
}

TEST(DSource, OperatingPointTakesTheTimeZeroRow) {
    TempDir tmp("dsrc_op");
    write_file(tmp.path / "t.txt", "0n 1s 0s\n5n 0s 1s\n");
    Ran r = run_deck(tmp.path,
                     "a1 [d0 d1] src1\n.model src1 d_source (input_file=\"t.txt\")\n" + dacs({"d0", "d1"}) +
                         ".op\n");
    ASSERT_NE(r.events, nullptr);
    EXPECT_EQ(final_value(*r.events, "d0"), "1s");
    EXPECT_EQ(final_value(*r.events, "d1"), "0s");
}

TEST(DSource, WithoutATimeZeroRowTheOutputsAreUndetermined) {
    TempDir tmp("dsrc_nodc");
    write_file(tmp.path / "t.txt", "5n 1s\n10n 0s\n");
    Ran r = run_deck(tmp.path,
                     "a1 [d0] src1\n.model src1 d_source (input_file=\"t.txt\")\n" + dacs({"d0"}) + ".tran 1n 20n\n");
    ASSERT_NE(r.events, nullptr);
    EXPECT_EQ(value_at(*r.events, "d0", 0.0), "Uu");
    EXPECT_EQ(value_at(*r.events, "d0", 6e-9), "1s");
    EXPECT_EQ(final_value(*r.events, "d0"), "0s");
}

// Plan D9 (revised by phase6-defects item 5): a table with no data rows has
// depth 0; the model tests the depth before reading the table, gives Uu at the
// first call, queues no event, and the run succeeds.
TEST(DSource, EmptyTableGivesUndeterminedAndTheRunSucceeds) {
    TempDir tmp("dsrc_depth0");
    write_file(tmp.path / "t.txt", "* nothing but comments\n* here\n");
    for (const char* analysis : {".op\n", ".tran 1n 20n\n"}) {
        Ran r = run_deck(tmp.path, "a1 [d0 d1] src1\n.model src1 d_source (input_file=\"t.txt\")\n" +
                                       dacs({"d0", "d1"}) + analysis);
        ASSERT_NE(r.events, nullptr) << analysis;
        EXPECT_EQ(final_value(*r.events, "d0"), "Uu") << analysis;
        EXPECT_EQ(final_value(*r.events, "d1"), "Uu") << analysis;
        EXPECT_FALSE(has_message(r, "not read successfully")) << analysis;
    }
}

TEST(DSource, MissingFileContinuesWithItsMessages) {
    TempDir tmp("dsrc_missing");
    Ran r = run_deck(tmp.path, "a1 [d0] src1\n.model src1 d_source (input_file=\"nofile.txt\")\n" +
                                   dacs({"d0"}) + ".op\n");
    EXPECT_TRUE(has_message(r, "cannot open file nofile.txt"));
    EXPECT_TRUE(has_message(r, "D_SOURCE: source.in file was not read successfully."));
    EXPECT_TRUE(has_message(r, " dsource will return only its initial state.\n"));
}

TEST(DSource, ReadErrorsHaveTheirMessages) {
    struct Case {
        const char* content;
        const char* message;
    };
    const Case cases[] = {
        {"0n 0s 1s\n5n 1s\n", " d_source word length and number of columns in file differ.\n"},
        {"0n 0s 1s\n10n 1s 1s\n5n 0s 0s\n", " Time values in first column have to increase monotonically.\n"},
        {"0n 0s 1s\n5n 2s 1s\n", " Unknown bit value.\n"},
    };
    for (const Case& c : cases) {
        TempDir tmp("dsrc_err");
        write_file(tmp.path / "t.txt", c.content);
        Ran r = run_deck(tmp.path, "a1 [d0 d1] src1\n.model src1 d_source (input_file=\"t.txt\")\n" +
                                       dacs({"d0", "d1"}) + ".tran 1n 10n\n");
        EXPECT_TRUE(has_message(r, c.message)) << c.content;
        EXPECT_TRUE(has_message(r, " dsource will return only its initial state.\n")) << c.content;
    }
}

TEST(DSource, FileFoundOnlyThroughNgspiceInputDir) {
    TempDir tmp("dsrc_env");
    write_file(tmp.path / "envdir" / "e.txt", "0n 1s\n10n 0s\n");
    write_file(tmp.path / "deck" / "placeholder", "");
    const std::string body = "a1 [d0] src1\n.model src1 d_source (input_file=\"e.txt\")\n" + dacs({"d0"}) +
                             ".tran 1n 20n\n";
    {
        EnvGuard env(std::nullopt);
        Ran r = run_deck(tmp.path / "deck", body);
        EXPECT_TRUE(has_message(r, "cannot open file e.txt"));
    }
    {
        EnvGuard env((tmp.path / "envdir").string());
        Ran r = run_deck(tmp.path / "deck", body);
        ASSERT_NE(r.events, nullptr);
        EXPECT_FALSE(has_message(r, "cannot open file"));
        EXPECT_EQ(value_at(*r.events, "d0", 0.0), "1s");
        EXPECT_EQ(final_value(*r.events, "d0"), "0s");
    }
}

// ----------------------------------------------------------------- d_state

namespace {

const char* kCounter =
    "* 2-bit up/down counter\n0 0s 0s 0 -> 3\n        1 -> 1\n1 0s 1z 0 -> 0\n        1 -> 2\n"
    "2 1z 0s 0 -> 1\n        1 -> 3\n3 1z 1z 0 -> 2\n3 1z 1z 1 -> 0\n";

const char* kStim =
    "* time clk up rst\n0n 0s 1s 0s\n10n 1s 1s 0s\n20n 0s 1s 0s\n30n 1s 1s 0s\n40n 0s 1s 0s\n"
    "50n 1s 0s 0s\n60n 0s 0s 0s\n70n 1s 0s 0s\n80n 0s 0s 1s\n85n 0s 0s 0s\n90n 1s 1s 0s\n100n 0s 1s 0s\n";

std::string state_deck(const std::string& state_params, const std::string& reset = "rst") {
    return std::string("a_stim [clk up rst] stim1\n.model stim1 d_source (input_file=\"stim.txt\")\n") +
           "a1 [up] clk " + reset + " [q0 q1] st1\n.model st1 d_state (" + state_params + ")\n" +
           dacs({"q0", "q1"}) + ".tran 1n 120n\n";
}

}  // namespace

TEST(DState, CounterFollowsTheClockEdges) {
    TempDir tmp("dstate");
    write_file(tmp.path / "c.in", kCounter);
    write_file(tmp.path / "stim.txt", kStim);
    Ran r = run_deck(tmp.path, state_deck("state_file=\"c.in\""));
    ASSERT_NE(r.events, nullptr);
    // State 0 at DC: outputs 0s 0s. Up edges at 10n, 30n take it 0 -> 1 -> 2
    // (clk_delay 1n), the down edges at 50n, 70n back, reset at 80n.
    EXPECT_EQ(value_at(*r.events, "q0", 0.0), "0s");
    EXPECT_EQ(value_at(*r.events, "q1", 0.0), "0s");
    EXPECT_EQ(value_at(*r.events, "q0", 12e-9), "0s");
    EXPECT_EQ(value_at(*r.events, "q1", 12e-9), "1z");
    EXPECT_EQ(value_at(*r.events, "q0", 32e-9), "1z");
    EXPECT_EQ(value_at(*r.events, "q1", 32e-9), "0s");
    EXPECT_EQ(value_at(*r.events, "q0", 52e-9), "0s");
    EXPECT_EQ(value_at(*r.events, "q1", 52e-9), "1z");
    EXPECT_EQ(value_at(*r.events, "q0", 72e-9), "0s");
    EXPECT_EQ(value_at(*r.events, "q1", 72e-9), "0s");
}

TEST(DState, ResetStateAndUnconnectedReset) {
    TempDir tmp("dstate_rs");
    write_file(tmp.path / "c.in", kCounter);
    write_file(tmp.path / "stim.txt", kStim);
    Ran r = run_deck(tmp.path, state_deck("state_file=\"c.in\" reset_state=2"));
    ASSERT_NE(r.events, nullptr);
    EXPECT_EQ(value_at(*r.events, "q0", 0.0), "1z");
    EXPECT_EQ(value_at(*r.events, "q1", 0.0), "0s");
    Ran n = run_deck(tmp.path, state_deck("state_file=\"c.in\"", "NULL"));
    ASSERT_NE(n.events, nullptr);
    EXPECT_EQ(value_at(*n.events, "q0", 0.0), "0s");
}

// d_state's cnv_get_spice_value lower-cases a suffix only if it is already
// lower case (cfunc.mod:410), so "1K" is 1 (an upper-case suffix does not
// scale) and "1k" is 1000, which names no state.
TEST(DState, UpperCaseSuffixDoesNotScale) {
    TempDir tmp("dstate_suffix");
    write_file(tmp.path / "stim.txt", kStim);
    write_file(tmp.path / "up.in", "0 0s 0s 0 -> 0\n        1 -> 1K\n1 1s 1s 0 -> 0\n        1 -> 1K\n");
    Ran up = run_deck(tmp.path, state_deck("state_file=\"up.in\""));
    ASSERT_NE(up.events, nullptr);
    EXPECT_EQ(value_at(*up.events, "q0", 12e-9), "1s");  // 0 -> state 1 on the first up edge
    write_file(tmp.path / "lo.in", "0 0s 0s 0 -> 0\n        1 -> 1k\n1 1s 1s 0 -> 0\n        1 -> 1k\n");
    Ran lo = run_deck(tmp.path, state_deck("state_file=\"lo.in\""));
    ASSERT_NE(lo.events, nullptr);
    // 1k = 1000: no entry for that state, so its outputs are the table's index 0 row.
    EXPECT_EQ(value_at(*lo.events, "q0", 12e-9), "0s");
}

TEST(DState, NonContiguousStateSendsTheIndexErrorAndContinues) {
    TempDir tmp("dstate_nc");
    write_file(tmp.path / "stim.txt", kStim);
    write_file(tmp.path / "n.in", "0 0s 0s 0 -> 1\n1 1s 0s 0 -> 0\n0 0s 1s 1 -> 1\n");
    Ran r = run_deck(tmp.path, state_deck("state_file=\"n.in\""));
    EXPECT_TRUE(has_message(r, "D_STATE: An error exists in the ordering of states"));
}

namespace {

// Runs the deck and expects the run to end with cm_cexit(1); returns the error.
void expect_exit1(const fs::path& dir, const std::string& body, std::vector<std::string> needles) {
    write_file(dir / "deck.cir", "test deck\n" + body + ".end\n");
    Simulator sim;
    Circuit ckt = sim.load((dir / "deck.cir").string());
    try {
        (void)sim.run(ckt);
        FAIL() << "the run did not end";
    } catch (const RunTerminatedError& e) {
        EXPECT_EQ(e.exit_code(), 1);
        std::string all;
        for (const auto& m : e.messages()) all += m.text;
        for (const std::string& n : needles) {
            EXPECT_NE(all.find(n), std::string::npos) << n << " missing from:\n" << all;
        }
    }
}

}  // namespace

TEST(DState, FileProblemsEndTheRunWithExitOne) {
    TempDir tmp("dstate_exit");
    write_file(tmp.path / "stim.txt", kStim);
    // Missing file (cfunc.mod:1701-1705).
    expect_exit1(tmp.path, state_deck("state_file=\"nofile.in\""),
                 {"D_STATE: failed to open state file."});
    // Wrong token count.
    write_file(tmp.path / "t.in", "0 0s 0s 0 -> 1\n1 1s 0s 0 ->\n");
    expect_exit1(tmp.path, state_deck("state_file=\"t.in\""),
                 {"Number of tokens is incorrect in line", "D_STATE: state file was not read successfully."});
    // Unknown output token.
    write_file(tmp.path / "o.in", "0 0s 9s 0 -> 1\n1 1s 0s 0 -> 0\n");
    expect_exit1(tmp.path, state_deck("state_file=\"o.in\""), {"Token 9s is unknown in line"});
    // Unknown input value.
    write_file(tmp.path / "i.in", "0 0s 0s q -> 1\n1 1s 0s 0 -> 0\n");
    expect_exit1(tmp.path, state_deck("state_file=\"i.in\""), {"Bit value q is unknown in line"});
}

// ------------------------------------------------------------------- d_ram

namespace {

const char* kRamStim =
    "* time wen a0 a1 d0 d1 sel\n0n 0s 0s 0s 0s 0s 1s\n10n 1s 1s 0s 0s 1s 1s\n20n 0s 1s 0s 0s 1s 1s\n"
    "30n 0s 0s 0s 0s 0s 1s\n40n 1s 0s 1s 1s 1s 1s\n50n 0s 0s 1s 1s 1s 1s\n60n 0s 0s 1s 1s 1s 0s\n"
    "70n 0s 0s 1s 1s 1s 1s\n80n 0s Us 0s 1s 1s 1s\n90n 1s Us 0s 1s 0s 1s\n100n 0s 1s 0s 1s 0s 1s\n"
    "110n 0s 0s 0s 1s 0s 1s\n";

std::string ram_deck(const std::string& ram_params) {
    return std::string("a_stim [wen a0 a1 d0 d1 sel] stim1\n.model stim1 d_source (input_file=\"stim.txt\")\n") +
           "a1 [d0 d1] [q0 q1] [a0 a1] wen [sel] ram1\n.model ram1 d_ram (" + ram_params + ")\n" +
           dacs({"q0", "q1"}) + ".tran 1n 120n\n";
}

}  // namespace

TEST(DRam, WriteReadDeselectAndUnknownAddress) {
    TempDir tmp("dram");
    write_file(tmp.path / "stim.txt", kRamStim);
    Ran r = run_deck(tmp.path, ram_deck("ic=0 read_delay=1n"));
    ASSERT_NE(r.events, nullptr);
    // DC: selected, write_en low: STRONG ic.
    EXPECT_EQ(value_at(*r.events, "q0", 0.0), "0s");
    // Write of word 01 at 10n (a0=1, d1=1): high impedance carrying the data.
    EXPECT_EQ(value_at(*r.events, "q1", 15e-9), "1z");
    // Read it back at 20n (write_en low): STRONG.
    EXPECT_EQ(value_at(*r.events, "q1", 25e-9), "1s");
    // Word 00 was never written: ic.
    EXPECT_EQ(value_at(*r.events, "q1", 35e-9), "0s");
    // Deselect at 60n: Uz.
    EXPECT_EQ(value_at(*r.events, "q0", 65e-9), "Uz");
    // An unknown address reads Us; a write to it makes the whole ram unknown.
    EXPECT_EQ(value_at(*r.events, "q0", 85e-9), "Us");
    EXPECT_EQ(value_at(*r.events, "q1", 95e-9), "Uz");
}

TEST(DRam, InitialValueOfUnwrittenWords) {
    for (int ic : {0, 1, 2}) {
        TempDir tmp("dram_ic");
        write_file(tmp.path / "stim.txt", kRamStim);
        Ran r = run_deck(tmp.path, ram_deck("ic=" + std::to_string(ic)));
        ASSERT_NE(r.events, nullptr);
        const char* expect[] = {"0s", "1s", "Us"};
        EXPECT_EQ(value_at(*r.events, "q0", 0.0), expect[ic]) << "ic=" << ic;
    }
}

TEST(DRam, OperatingPointOutputsAreStrongIcWhenSelected) {
    TempDir tmp("dram_op");
    Ran r = run_deck(tmp.path,
                     "a1 [d0 d1] [q0 q1] [a0 a1] wen [sel] ram1\n.model ram1 d_ram (ic=1 read_delay=1n)\n"
                     "a_pd0 d0 pd1\na_pd1 d1 pd1\na_pd2 a0 pd1\na_pd3 a1 pd1\na_pd4 wen pd1\n"
                     "a_pu sel pu1\n.model pd1 d_pulldown\n.model pu1 d_pullup\n" +
                         dacs({"q0", "q1"}) + ".op\n");
    ASSERT_NE(r.events, nullptr);
    EXPECT_EQ(final_value(*r.events, "q0"), "1s");
    EXPECT_EQ(final_value(*r.events, "q1"), "1s");
}

TEST(DRam, SelectValueMatchesTheSelectLines) {
    TempDir tmp("dram_sel");
    write_file(tmp.path / "stim.txt",
               "* time wen a0 d0 d1 s0 s1\n0n 0s 0s 0s 0s 0s 1s\n10n 1s 1s 1s 0s 0s 1s\n20n 0s 1s 1s 0s 0s 1s\n"
               "30n 0s 1s 1s 0s 1s 1s\n40n 0s 1s 1s 0s 0s 1s\n");
    Ran r = run_deck(tmp.path,
                     "a_stim [wen a0 d0 d1 s0 s1] stim1\n.model stim1 d_source (input_file=\"stim.txt\")\n"
                     "a1 [d0 d1] [q0 q1] [a0] wen [s0 s1] ram1\n.model ram1 d_ram (ic=0 select_value=2 read_delay=1n)\n" +
                         dacs({"q0", "q1"}) + ".tran 1n 80n\n");
    ASSERT_NE(r.events, nullptr);
    // s0=0, s1=1 selects (select_value 2 = binary 10: s0 compared with bit 0, s1 with bit 1).
    EXPECT_EQ(value_at(*r.events, "q0", 0.0), "0s");
    // Word 1 written at 10n (a0=1, d0=1) reads back 1 at 20n.
    EXPECT_EQ(value_at(*r.events, "q0", 15e-9), "1z");
    EXPECT_EQ(value_at(*r.events, "q0", 25e-9), "1s");
    // s0 high at 30n deselects: outputs Uz.
    EXPECT_EQ(value_at(*r.events, "q0", 35e-9), "Uz");
    EXPECT_EQ(value_at(*r.events, "q0", 45e-9), "1s");
}
