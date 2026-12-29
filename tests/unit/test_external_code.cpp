// d_process and d_cosim (event/external_code.hpp): the permission, the
// comparison with live ngspice 47, and the release of programs and libraries.
//
// Both simulators start the same program (external/process_program.cpp) and
// load the same library (external/cosim_library.cpp). The logs these write
// hold what each simulator sent, with exact times.
#include "api/neospice.hpp"
#include "core/types.hpp"
#include "event/external_code.hpp"
#include "event/kernel.hpp"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;
namespace fs = std::filesystem;

namespace {

std::string replace(std::string text, const std::string& from, const std::string& to) {
    std::size_t at = 0;
    bool found = false;
    while ((at = text.find(from, at)) != std::string::npos) {
        text.replace(at, from.size(), to);
        at += to.size();
        found = true;
    }
    EXPECT_TRUE(found) << from;
    return text;
}

int open_descriptors() {
    int n = 0;
    for ([[maybe_unused]] const auto& e : fs::directory_iterator("/proc/self/fd")) ++n;
    return n;
}

bool has_children() {
    int status = 0;
    return ::waitpid(-1, &status, WNOHANG) >= 0 || errno != ECHILD;
}

// Works in its own directory, where the program is ./prog and the library
// ./lib.so: ngspice 47 lowercases a .model line with more than two quotes, so
// a path in it must not need uppercase letters.
class ExternalCode : public ::testing::Test {
protected:
    void SetUp() override {
        old_ = fs::current_path();
        dir_ = fs::path(::testing::TempDir()) / ("neospice_external_" + std::to_string(::getpid()));
        fs::remove_all(dir_);
        fs::create_directories(dir_);
        fs::current_path(dir_);
        fs::create_symlink(NEOSPICE_TEST_PROCESS, "prog");
        fs::create_symlink(NEOSPICE_TEST_COSIM, "lib.so");
        sim_.set_allow_external_code(true);
    }
    void TearDown() override {
        fs::current_path(old_);
        fs::remove_all(dir_);
    }

    static std::string log(const std::string& file) {
        std::ifstream f(file);
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    }
    // Without the last line, "cleanup" or "end", which 47 does not reach
    // before the process ends.
    static std::string calls(const std::string& file) {
        std::string text = log(file);
        for (const char* last : {"cleanup\n", "end\n"})
            if (text.ends_with(last)) text.resize(text.size() - std::string(last).size());
        return text;
    }

    // One deck in both command line programs, each in its own process: every
    // vector and point of the raw file, the events of `nodes` as `eprint`
    // prints them, and the log (LOGFILE in the deck). The linked ngspice
    // library is not used for d_cosim: the model reads memory that 47 never
    // sets (cmevt.c:132-138), which a second circuit in one process finds used;
    // and 47 leaves the programs of d_process as zombies.
    void expect_same(const std::string& deck, const std::vector<std::string>& nodes) {
        SCOPED_TRACE(deck.substr(0, deck.find('\n')));
        const bool logs = deck.find("LOGFILE") != std::string::npos;
        for (const char* file : {"ref.log", "own.log", "ref.raw", "own.raw"}) fs::remove(file);
        const auto text = [&](const char* file) {
            return logs ? replace(deck, "LOGFILE", file) : deck;
        };
        std::string names, list;
        for (const auto& n : nodes) {
            names += " " + n;
            list += (list.empty() ? "" : ",") + n;
        }
        std::ofstream("own.cir") << text("own.log");
        std::ofstream("ref.cir") << replace(text("ref.log"), "\n.end\n",
                                            "\n.control\nrun\nset filetype=binary\n"
                                            "write ref.raw\neprint" + names +
                                            "\nquit\n.endc\n.end\n");
        ASSERT_EQ(std::system("ngspice -b -n ref.cir > ref.txt 2>&1"), 0) << log("ref.txt");
        ASSERT_EQ(std::system((std::string(NEOSPICE_CLI_PATH) +
                               " own.cir -o own.raw --allow-external-code --eprint " + list +
                               " > own.txt 2>&1").c_str()), 0)
            << log("own.txt");

        const auto expected = read_raw("ref.raw");
        const auto actual = read_raw("own.raw");
        ASSERT_FALSE(expected.empty());
        ASSERT_EQ(actual.size(), expected.size());
        for (const auto& [name, values] : expected) {
            const auto it = actual.find(name);
            ASSERT_NE(it, actual.end()) << name;
            EXPECT_EQ(it->second, values) << name;
        }
        EXPECT_EQ(data_rows(log("own.txt")), data_rows(log("ref.txt")));
        EXPECT_NE(data_rows(log("ref.txt")), "");
        if (logs) {
            EXPECT_EQ(calls("own.log"), calls("ref.log"));
            EXPECT_GT(calls("own.log").size(), 100u);
        }
    }

    // The vectors of the one plot of a binary raw file. The imaginary part of
    // the AC frequency is left out: 47 writes uninitialized memory there
    // (cktacdum.c:26,33).
    static std::map<std::string, std::vector<double>> read_raw(const std::string& file) {
        const std::string text = log(file);
        std::map<std::string, std::vector<double>> vectors;
        const std::size_t binary = text.find("Binary:\n");
        if (binary == std::string::npos) return vectors;
        const std::size_t parts = text.find("Flags: complex") < binary ? 2 : 1;
        std::vector<std::string> names;
        std::istringstream lines(text.substr(text.find("Variables:\n") + 11,
                                             binary - text.find("Variables:\n") - 11));
        for (std::string index, name, rest; lines >> index >> name && std::getline(lines, rest);)
            names.push_back(name);
        const char* at = text.data() + binary + 8;
        const char* const end = text.data() + text.size();
        const std::size_t row = names.size() * parts * sizeof(double);
        for (; static_cast<std::size_t>(end - at) >= row; at += row)
            for (std::size_t i = 0; i < names.size() * parts; ++i) {
                double value = 0.0;
                std::memcpy(&value, at + i * sizeof value, sizeof value);
                if (parts == 2 && i == 1) continue;
                vectors[names[i / parts]].push_back(value);
            }
        return vectors;
    }

    // The rows of an eprint text, from its heading to the messages.
    static std::string data_rows(const std::string& text) {
        std::istringstream in(text);
        std::string rows;
        bool inside = false;
        for (std::string line; std::getline(in, line);) {
            if (line.starts_with("**** Results Data")) inside = true;
            if (line.starts_with("**** Messages")) break;
            if (inside && !line.empty()) rows += line + "\n";
        }
        return rows;
    }

    std::string failure(const std::string& deck) {
        try {
            auto ckt = sim_.parse(deck);
            sim_.run(ckt);
        } catch (const std::exception& e) {
            return e.what();
        }
        return "";
    }

    Simulator sim_;
    fs::path dir_, old_;
};

const std::string kClocks = R"(
V1 c 0 PULSE(0 5 50n 1n 1n 49n 100n)
V2 a 0 PULSE(0 5 130n 20n 20n 90n 210n)
V3 b 0 PULSE(0 5 330n 20n 20n 190n 410n)
V4 r 0 PULSE(0 5 730n 20n 20n 100n 900n)
aad [c a b r] [clk da db rst] ad
.model ad adc_bridge(in_low=1 in_high=2)
.model dac dac_bridge(out_low=0 out_high=3 out_undef=1.1)
)";

const std::string kProcess = "d_process, nine inputs and ten outputs" + kClocks + R"(
ap [da db da ~db da da da db da] clk rst [y0 y1 y2 y3 y4 y5 y6 y7 y8 y9] prog
.model prog d_process(process_file="./prog" process_params=["9" "10" "count" "LOGFILE"] clk_delay=3n)
ada [y0 y1 y2 y8 y9] [o0 o1 o2 o8 o9] dac
r0 o0 0 1k
r1 o1 0 1k
r2 o2 0 1k
r8 o8 0 1k
r9 o9 f 1k
c9 f 0 20p
.tran 10n 2u
.end
)";
const std::vector<std::string> kOutputs = {"y0", "y1", "y2", "y3", "y4",
                                           "y5", "y6", "y7", "y8", "y9"};

const std::string kGate = "d_cosim, an oscillator in the library" + kClocks + R"(
adut [da] [y] g1
.model g1 d_cosim simulation="./lib" lib_args=["LOGFILE"] sim_args=["gate" "37"] delay=2n
ada [y] [o1] dac
r1 o1 f 1k
c2 f 0 50p
.tran 10n 2u
.end
)";

const std::string kWires = "d_cosim, inputs to outputs and inouts" + kClocks + R"(
ap1 pu puu
.model puu d_pullup
arx db pu pd tri
.model tri d_tristate
ainv ~db q2 buf
.model buf d_buffer(rise_delay=3n fall_delay=5n)
adut [da pu q2 ~db] [y1 y2 y3 y4] [io1 io2] g1
.model g1 d_cosim simulation="./lib.so" lib_args=["LOGFILE"] sim_args=["wires" "4" "2"] queue_size=6
apd io1 pd2
.model pd2 d_pulldown
adx db da io2 tri
ada [y1 y2 y3 y4 io1 io2] [o1 o2 o3 o4 o5 o6] dac
r1 o1 0 1k
r2 o2 0 1k
r3 o3 0 1k
r4 o4 0 1k
r5 o5 0 1k
r6 o6 0 1k
.tran 10n 2u
.end
)";
const std::vector<std::string> kWireNodes = {"y1", "y2", "y3", "y4", "io1", "io2"};

std::string without_log(const std::string& deck) { return replace(deck, "LOGFILE", "-"); }
std::string card(const std::string& deck, const std::string& analysis) {
    return replace(deck, ".tran 10n 2u", analysis);
}

}  // namespace

// ------------------------------------------------------------- permission

TEST_F(ExternalCode, IsRefusedByDefault) {
    for (const std::string& deck : {kProcess, kGate}) {
        Simulator sim;
        EXPECT_FALSE(sim.allow_external_code());
        try {
            sim.parse(deck);
            ADD_FAILURE() << "accepted";
        } catch (const UnsupportedInputError& e) {
            const std::string what = e.what();
            EXPECT_NE(what.find("off by default"), std::string::npos) << what;
            EXPECT_NE(what.find("--allow-external-code"), std::string::npos) << what;
            EXPECT_NE(what.find("set_allow_external_code"), std::string::npos) << what;
        }
    }
    EXPECT_FALSE(fs::exists("LOGFILE") || fs::exists("logfile"));
}

TEST_F(ExternalCode, ANetlistCannotAllowIt) {
    for (const char* line : {".options allow_external_code=1", ".options allow-external-code",
                             ".param allow_external_code=1"}) {
        Simulator sim;
        EXPECT_THROW(sim.parse(replace(kProcess, ".tran", std::string(line) + "\n.tran")),
                     UnsupportedInputError)
            << line;
    }
    EXPECT_FALSE(fs::exists("logfile"));
}

TEST_F(ExternalCode, AModelThatNoCardUsesIsNotRefused) {
    Simulator sim;
    auto ckt = sim.parse("unused\nv1 1 0 1\nr1 1 0 1k\n"
                         ".model p d_process(process_file=\"./prog\")\n.op\n.end\n");
    EXPECT_NO_THROW(sim.run(ckt));
}

TEST_F(ExternalCode, TheKernelRefusesWithoutTheParser) {
    // The second check: a permission withdrawn after the circuit was parsed.
    for (const std::string& deck : {without_log(kProcess), without_log(kGate)}) {
        auto ckt = sim_.parse(deck);
        ckt.event_kernel()->set_external_code_allowed(false);
        EXPECT_THROW(sim_.run(ckt), RunTerminatedError);
    }
    EXPECT_FALSE(has_children());
}

TEST_F(ExternalCode, TheCliNeedsItsFlag) {
    { std::ofstream("deck.cir") << without_log(kProcess); }
    const std::string cli = std::string(NEOSPICE_CLI_PATH) + " deck.cir -o deck.raw";
    if (!fs::exists(NEOSPICE_CLI_PATH)) GTEST_SKIP() << "no CLI in this build";
    EXPECT_NE(std::system((cli + " > out.txt 2>&1").c_str()), 0);
    EXPECT_NE(log("out.txt").find("--allow-external-code"), std::string::npos) << log("out.txt");
    EXPECT_FALSE(fs::exists("deck.raw"));
    EXPECT_EQ(std::system((cli + " --allow-external-code > out.txt 2>&1").c_str()), 0)
        << log("out.txt");
    EXPECT_TRUE(fs::exists("deck.raw"));
}

TEST_F(ExternalCode, StepPointsKeepThePermission) {
    const std::string deck = replace(without_log(kProcess), ".tran 10n 2u",
                                     ".param td=3n\n.step param td list 3n 9n\n.tran 10n 1u");
    auto ckt = sim_.parse(replace(deck, "clk_delay=3n", "clk_delay={td}"));
    EXPECT_NO_THROW(sim_.run(ckt));
    EXPECT_FALSE(has_children());
}

// ------------------------------------------------------ live ngspice 47

TEST_F(ExternalCode, ProcessTransientEqualsNgspice) { expect_same(kProcess, kOutputs); }

TEST_F(ExternalCode, ProcessWithoutInputsAndResetEqualsNgspice) {
    expect_same(replace(replace(kProcess, "ap [da db da ~db da da da db da] clk rst",
                                "ap null clk null"),
                        "\"9\" \"10\"", "\"0\" \"10\""),
                kOutputs);
}

TEST_F(ExternalCode, ProcessThatEndsEarlyEqualsNgspice) {
    // The last request gets no answer: a message, and the run goes on.
    expect_same(replace(kProcess, "\"count\" \"LOGFILE\"", "\"mute\" \"LOGFILE\" \"19\""), kOutputs);
}

TEST_F(ExternalCode, ProcessOpDcAcEqualNgspice) {
    const std::string deck = replace(without_log(kProcess), "V2 a 0 ", "V2 a 0 dc 3 ac 1 ");
    for (const char* analysis : {".op", ".dc V2 0 5 1", ".ac dec 3 1k 1meg"})
        expect_same(card(deck, analysis), kOutputs);
}

TEST_F(ExternalCode, CosimTransientEqualsNgspice) {
    expect_same(kGate, {"da", "y"});
    expect_same(kWires, kWireNodes);
}

TEST_F(ExternalCode, CosimReportingLateEqualsNgspice) {
    // The library reports 5 ns before its own time.
    expect_same(replace(kGate, "\"gate\"", "\"past\""), {"da", "y"});
}

TEST_F(ExternalCode, CosimQueueOverflowEqualsNgspice) {
    const std::string fast =
        replace(card(kWires, ".tran 100n 1u"), "PULSE(0 5 130n 20n 20n 90n 210n)",
                "PULSE(0 5 1n 1n 1n 5n 13n)");
    expect_same(fast, kWireNodes);
    // Below the number of inputs: 47 warns and takes a larger queue.
    expect_same(replace(fast, "queue_size=6", "queue_size=5"), kWireNodes);
}

TEST_F(ExternalCode, CosimPortMismatchEqualsNgspice) {
    expect_same(replace(kWires, "\"wires\" \"4\" \"2\"", "\"wires\" \"2\" \"1\""), kWireNodes);
}

TEST_F(ExternalCode, CosimOpDcAcEqualNgspice) {
    const std::string deck = replace(without_log(kWires), "V2 a 0 ", "V2 a 0 dc 3 ac 1 ");
    for (const char* analysis : {".op", ".dc V2 0 5 0.5", ".ac dec 3 1k 1meg"})
        expect_same(card(deck, analysis), kWireNodes);
}

TEST_F(ExternalCode, CosimWaveformsWithoutInputEqualNgspice) {
    // delay.v and pwm.v of examples/xspice/verilator.
    const std::string ring = R"(ring of delays
adut null [ d4 d3 d2 d1 d0 ] ring
.model ring d_cosim simulation="./lib" lib_args=["LOGFILE"] sim_args=["delay"]
v1 in 0 1
r1 in 0 1k
.tran 2u 40u
.end
)";
    expect_same(ring, {"d4", "d3", "d2", "d1", "d0"});
    expect_same(R"(pulse width modulator
adut null [ out ] pwm
.model pwm d_cosim simulation="./lib" lib_args=["LOGFILE"] sim_args=["pwm" "50" "20"]
abridge [out] [ana] dac
.model dac dac_bridge
r1 ana smooth 1k
c1 smooth 0 10n
.tran 10u 2m
.end
)",
                {"out"});
}

TEST_F(ExternalCode, CosimSarAdcEqualsNgspice) {
    // The feedback loop of examples/xspice/verilator/adc.cir: comparator,
    // library, capacitors.
    expect_same(R"(successive approximation with a comparator in the loop
vcc vcc 0 3.3
vck ck 0 pulse 0 3.3 0.1u 5n 5n 0.49u 1u
vst st 0 pulse 0 3.3 0.2u 10n 10n 1.3u 10u
vin in 0 pulse 0 3 0 20u 20u 1u 41u
aad [ck st] [clk start] ad
.model ad adc_bridge(in_low=1 in_high=2)
ssample in t smp 0 tg
.model tg sw vt=1.5 ron=2k
acomp [%vd(t vcc)] [comp] cmp
.model cmp adc_bridge in_low=0 in_high=0
adut [clk comp start] [sample valid ~d5 ~d4 ~d3 ~d2 ~d1 ~d0] dut
.model dut d_cosim simulation="./lib" lib_args=["LOGFILE"] sim_args=["adc"]
ada [sample d5 d4 d3 d2 d1 d0] [smp a5 a4 a3 a2 a1 a0] dac
.model dac dac_bridge(out_low=0 out_high=3.3)
cs5 t a5 1p
cs4 t a4 0.5p
cs3 t a3 0.25p
cs2 t a2 0.125p
cs1 t a1 62.5f
cs0 t a0 31.25f
cl t 0 31.25f
.tran 100n 40u
.end
)",
                {"valid", "comp", "d5", "d4", "d3", "d2", "d1", "d0"});
}

TEST_F(ExternalCode, TwoCosimInstancesInTheOrderOfTheirPlaces) {
    const std::string two = "two libraries" + kClocks + R"(
adut1 [da] [y1] g1
adut2 [da] [y2] g2
.model g1 d_cosim simulation="./lib" lib_args=["LOGFILE"] sim_args=["gate" "37"] PLACE1
.model g2 d_cosim simulation="./lib" lib_args=["LOGFILE"] sim_args=["gate" "23"] PLACE2
ada [y1 y2] [o1 o2] dac
r1 o1 0 1k
r2 o2 f 1k
c2 f 0 50p
.tran 10n 2u
.end
)";
    const auto places = [&](const std::string& a, const std::string& b) {
        return replace(replace(two, "PLACE1", a), "PLACE2", b);
    };
    expect_same(replace(places("irreversible=2", "irreversible=1"), "\"LOGFILE\"", "\"-\""),
                {"y1", "y2"});
    expect_same(replace(places("irreversible=1", "irreversible=2"), "\"LOGFILE\"", "\"-\""),
                {"y1", "y2"});
    // Both with the default place: 47 loses the first instance and reads an
    // entry it never set (cm.c:812-826, a crash). neospice keeps both, in the
    // order of the deck, as with places 2 and 1.
    const auto run = [&](const std::string& deck) {
        auto ckt = sim_.parse(without_log(deck));
        const auto r = sim_.run(ckt);
        const auto& t = std::get<TransientResult>(r.analysis);
        bool warned = false;
        for (const std::string& w : t.status.warnings)
            warned |= w.find("Duplicate value 1 in cm_irreversible()") != std::string::npos;
        EXPECT_EQ(warned, deck.find("irreversible") == std::string::npos);
        return std::pair{t.time, t.voltages};
    };
    EXPECT_EQ(run(places("", "")), run(places("irreversible=2", "irreversible=1")));
}

// ---------------------------------------------------------- without 47

TEST_F(ExternalCode, AnAnswerInPiecesIsReadToItsEnd) {
    // 47 calls read() once and takes a short count for an error
    // (d_process/cfunc.mod:237), so its result depends on the scheduling.
    const auto run = [&](const std::string& mode) {
        auto ckt = sim_.parse(replace(without_log(kProcess), "\"count\"", mode));
        const auto r = sim_.run(ckt);
        const auto& t = std::get<TransientResult>(r.analysis);
        return std::pair{t.time, t.voltages};
    };
    EXPECT_EQ(run("\"parts\""), run("\"count\""));
}

TEST_F(ExternalCode, ProcessOverNamedPipes) {
    ASSERT_EQ(::mkfifo("link_in", 0600), 0);
    ASSERT_EQ(::mkfifo("link_out", 0600), 0);
    ASSERT_EQ(std::system("./prog 9 10 count fifo.log < link_in > link_out &"), 0);
    const std::string deck = without_log(kProcess);
    const auto run = [&](const std::string& text) {
        auto ckt = sim_.parse(text);
        const auto r = sim_.run(ckt);
        const auto& t = std::get<TransientResult>(r.analysis);
        return std::pair{t.time, t.voltages};
    };
    const int before = open_descriptors();
    const auto piped = run(replace(deck, "./prog", "link|"));
    EXPECT_EQ(open_descriptors(), before);
    EXPECT_EQ(piped, run(deck));
}

TEST_F(ExternalCode, ErrorsEndTheRunAndReleaseTheProgram) {
    const int before = open_descriptors();
    const std::string deck = without_log(kProcess);
    const std::vector<std::string> bad = {
        replace(deck, "\"count\"", "\"version\""),
        replace(deck, "\"count\"", "\"silent\""),
        replace(deck, "\"count\" \"-\"", "\"quit\" \"-\" \"7\""),
        replace(deck, "\"9\" \"10\"", "\"9\" \"11\""),
        replace(deck, "\"./prog\"", "\"./noprog\""),
        replace(deck, "process_file=\"./prog\"", ""),
        replace(deck, "\"./prog\"", "\"nopipe|\""),
        replace(without_log(kGate), "\"gate\" \"37\"", "\"broken\"")};
    for (const std::string& text : bad) {
        EXPECT_NE(failure(text), "") << text;
        EXPECT_FALSE(has_children()) << text;
        EXPECT_EQ(open_descriptors(), before) << text;
    }
}

TEST_F(ExternalCode, AMissingLibraryLeavesTheOutputsUnchanged) {
    // 47 reports it and goes on.
    expect_same(replace(without_log(kGate), "\"./lib\"", "\"./nolib\""),
                {"da", "y"});
}

TEST_F(ExternalCode, ProgramsAndLibrariesEndWithTheRun) {
    const int before = open_descriptors();
    for (int i = 0; i < 3; ++i) {
        auto ckt = sim_.parse(replace(kProcess, "LOGFILE", "p.log"));
        sim_.run(ckt);
        // The circuit still lives.
        EXPECT_FALSE(has_children());
        EXPECT_EQ(open_descriptors(), before);
        EXPECT_TRUE(log("p.log").ends_with("end\n"));
        // It can run again.
        fs::remove("p.log");
        sim_.run(ckt);
        EXPECT_TRUE(log("p.log").ends_with("end\n"));
    }
    fs::remove("c.log");
    auto ckt = sim_.parse(card(replace(kGate, "LOGFILE", "c.log"), ".tran 10n 300n"));
    sim_.run(ckt);
    EXPECT_TRUE(log("c.log").ends_with("cleanup\n"));
    EXPECT_EQ(open_descriptors(), before);
}

TEST_F(ExternalCode, TwoProgramsEndWithoutWaitingForEachOther) {
    std::string deck = without_log(kProcess);
    deck = replace(deck, "ada [y0", "ap2 null clk null [z0 z1] prog2\n"
                                    ".model prog2 d_process(process_file=\"./prog\" "
                                    "process_params=[\"0\" \"2\" \"count\"])\nada [y0");
    auto ckt = sim_.parse(deck);
    const auto start = std::chrono::steady_clock::now();
    sim_.run(ckt);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(4));
    EXPECT_FALSE(has_children());
}

TEST_F(ExternalCode, AProgramThatDoesNotEndIsStopped) {
    auto ckt = sim_.parse(replace(without_log(kProcess), "\"count\"", "\"stay\""));
    sim_.run(ckt);
    EXPECT_FALSE(has_children());
}
