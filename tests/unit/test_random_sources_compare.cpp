// The TRNOISE and TRRANDOM waveforms of V and I sources against the ngspice 47
// CLI, bit for bit.
//
// ngspice 47 fills its pool of normal variates from its process id (initw,
// wallace.c), also under `.options seed=`, and without a seed every random
// source follows from that id. The tests start ngspice through a shell that
// prints its process id and then becomes ngspice, and give the id to neospice
// in the front-end variable `rndprocess`.
//
// The ngspice on PATH must be the pinned ngspice 47 CLI.

#include <gtest/gtest.h>
#include "api/neospice.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

std::string write_deck(const std::string& text) {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_random_sources_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    static std::atomic<int> counter{0};
    const auto path = dir / ("deck_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

struct Run {
    std::string output;
    int status = -1;
};

Run run_command(const std::string& cmd) {
    Run run;
    FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
    if (!pipe) return run;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) run.output += buffer;
    run.status = pclose(pipe);
    return run;
}

struct Plot {
    std::string name;
    std::size_t points = 0;
    // By name: the simulators list the vectors in different orders. A complex
    // vector holds real and imaginary parts in turn.
    std::map<std::string, std::vector<double>> vectors;
};

std::vector<Plot> read_raw(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    std::vector<Plot> plots;
    std::size_t pos = 0;
    for (std::size_t binary; (binary = text.find("Binary:\n", pos)) != std::string::npos;) {
        const std::string header = text.substr(pos, binary - pos);
        Plot plot;
        std::smatch m;
        if (std::regex_search(header, m, std::regex(R"(Plotname: ([^\n]*)\n)"))) plot.name = m[1];
        if (std::regex_search(header, m, std::regex(R"(No\. Points: *([0-9]+))")))
            plot.points = std::stoul(m[1]);
        const bool complex = header.find("Flags: complex") != std::string::npos;
        std::istringstream lines(header.substr(header.find("Variables:\n") + 11));
        std::vector<std::string> names;
        for (std::string line; std::getline(lines, line);) {
            if (line.empty() || line[0] != '\t') continue;
            const auto first = line.find('\t', 1) + 1;
            std::string name = line.substr(first, line.find('\t', first) - first);
            // The scale of a DC sweep has another name in ngspice 47
            // (docs/source-compatibility.md).
            names.push_back(names.empty() ? "scale" : std::move(name));
        }
        const std::size_t width = complex ? 2 : 1;
        std::vector<double> data(plot.points * names.size() * width);
        std::memcpy(data.data(), text.data() + binary + 8, data.size() * sizeof(double));
        for (std::size_t i = 0; i < data.size(); ++i) {
            const std::size_t column = i / width % names.size();
            // ngspice 47 leaves the imaginary part of the frequency unset.
            if (complex && column == 0 && i % 2 == 1) continue;
            plot.vectors[names[column]].push_back(data[i]);
        }
        pos = binary + 8 + data.size() * sizeof(double);
        plots.push_back(std::move(plot));
    }
    return plots;
}

struct Ngspice {
    std::vector<Plot> plots;
    std::string process;
    std::string output;
};

// `rawfile`: ngspice writes this file itself (from a .control block).
Ngspice run_ngspice(const std::string& deck, std::string rawfile = {}) {
    const auto path = write_deck(deck);
    const bool batch = rawfile.empty();
    if (batch) rawfile = path + ".ng.raw";
    Ngspice ng;
    ng.output = run_command("sh -c 'echo process=$$; exec ngspice -b -n " +
                            (batch ? "-r " + rawfile + " " : std::string()) + path + "'")
                    .output;
    EXPECT_NE(ng.output.find("process="), std::string::npos);
    ng.process = ng.output.substr(8, ng.output.find('\n') - 8);
    ng.plots = read_raw(rawfile);
    return ng;
}

std::vector<Plot> run_neospice(const std::string& deck, const std::string& process) {
    const auto path = write_deck(deck);
    const auto cli = run_command(std::string(NEOSPICE_CLI_PATH) + " " + path +
                                 " -D rndprocess=" + process + " -o " + path + ".neo.raw");
    EXPECT_EQ(cli.status, 0) << cli.output;
    return read_raw(path + ".neo.raw");
}

void expect_identical(const std::vector<Plot>& actual, const std::vector<Plot>& expected,
                      const std::string& output) {
    ASSERT_FALSE(expected.empty()) << output;
    ASSERT_EQ(actual.size(), expected.size());
    for (std::size_t p = 0; p < expected.size(); ++p) {
        SCOPED_TRACE("plot " + std::to_string(p) + " " + expected[p].name);
        EXPECT_EQ(actual[p].name, expected[p].name);
        ASSERT_GT(expected[p].points, 0u);
        ASSERT_EQ(actual[p].points, expected[p].points);
        ASSERT_EQ(actual[p].vectors.size(), expected[p].vectors.size());
        for (const auto& [name, values] : expected[p].vectors) {
            ASSERT_TRUE(actual[p].vectors.count(name)) << name;
            EXPECT_TRUE(actual[p].vectors.at(name) == values) << name << " differs";
        }
    }
}

void expect_same(const std::string& deck) {
    SCOPED_TRACE(deck);
    ASSERT_NE(run_command("ngspice -v").output.find("ngspice-47"), std::string::npos)
        << "the ngspice on PATH must be the pinned ngspice 47 CLI";
    const auto ng = run_ngspice(deck);
    expect_identical(run_neospice(deck, ng.process), ng.plots, ng.output);
}

// Every kind of random source, V and I, with pulses between them: the order in
// which they draw decides every value.
const std::string kSources = R"(random sources
V1 1 0 DC 0 AC 1 TRNOISE(1m 1n 1 1m 5m 18n 30n)
V2 2 0 TRNOISE(1m 2n 0 0 5m 3n 4n)
V3 3 0 TRRANDOM(2 10n 0 1 0.5)
V4 4 0 DC 1 TRRANDOM(1 7n 5n 2 1)
I1 5 0 trnoise(0 0 0 0 10m 20n 40n)
I2 6 0 DC 1m trrandom(3 10n 5n 1m 2m)
I3 7 0 TRNOISE(1m 1n 1.5 1m 5m 40n)
VP 8 0 PULSE(0 1 5n 1n 1n 10n 50n)
IP 9 0 PULSE(0 1m 5n 1n 1n 10n 50n)
R1 1 a 1k
D1 a 0 dm
.model dm d is=1e-14 cjo=1p
R2 2 0 1k
R3 3 b 1k
C3 b 0 1p
R4 4 0 1k
R5 5 0 1k
R6 6 0 1k
R7 7 0 1k
R8 8 0 1k
R9 9 0 1k
)";

std::string sources(const std::string& cards) { return kSources + cards + "\n.end\n"; }

std::string single(const std::string& source, const std::string& cards) {
    return "one random source\n" + source + "\nR1 1 0 1k\nC1 1 0 1f\n" + cards + "\n.end\n";
}

TransientResult transient(Simulator& sim, Circuit& ckt) {
    return std::get<TransientResult>(sim.run(ckt).analysis);
}

const std::string kNoisy =
    "noise\nV1 1 0 TRNOISE(1m 1n 1 1m 5m 18n 30n)\nI1 0 2 TRRANDOM(4 5n 0 3)\n"
    ".param r=1k\nR1 1 0 {r}\nR2 2 0 {r}\n";

} // namespace

// neospice draws the numbers of glibc's rand() on every platform. ngspice draws
// those of its C library, so the numbers are the same only with glibc.
class RandomSourcesCompare : public ::testing::Test {
    void SetUp() override {
#ifndef __GLIBC__
        GTEST_SKIP() << "ngspice uses another rand()";
#endif
    }
};

TEST_F(RandomSourcesCompare, TransientNoiseOfOneSource) {
    for (const std::string source :
         {"V1 1 0 DC 0 TRNOISE(1m 1n 0 0)", "V1 1 0 DC 0.5 TRNOISE(0 1n 1 1m)",
          "V1 1 0 trnoise 0.05 0.5n 1.7 0.05", "V1 1 0 DC TRNOISE(1m 1n 0.4 1m)",
          "V1 1 0 TRNOISE(0 0 0 0 5m 18n 30n)", "I1 1 0 DC 1m TRNOISE(1u 1n 0 0)",
          "I1 1 0 TRNOISE(0 1n 1 1u)", "I1 1 0 TRNOISE(1u 1n 1.0 1u 5u 20n 10n)",
          "I1 1 0 TRNOISE(0 0 0 0 5u 18n 30n)"})
        expect_same(single(source, ".tran 1n 300n"));
}

TEST_F(RandomSourcesCompare, TransientRandomOfOneSource) {
    for (const std::string name : {"V1", "I1"})
        for (const std::string values :
             {"(1 10n)", "(1 10n 5n 2 0.5)", "(2 10n 0 1 0.5)", "(3 7n 0 2 1)", "(4 9n 3n 3 1)",
              "(2 10n 0 1) DC 2"})
            expect_same(single(name + " 1 0 TRRANDOM" + values, ".tran 1n 300n"));
}

TEST_F(RandomSourcesCompare, SourcesDrawInNgspiceOrder) {
    expect_same(sources(".tran 1n 300n"));
    expect_same(sources(".tran 1n 300n uic"));
    expect_same(sources(".options method=gear\n.tran 1n 300n 100n 0.3n"));
}

TEST_F(RandomSourcesCompare, SubcircuitSourcesDrawInNgspiceOrder) {
    expect_same(R"(subcircuits
.subckt n a c ts=1n
Vn a b trnoise(1m {ts} 0 0 3m 9n 20n)
Rn b c 1
In a c trrandom(3 5n 0 1u)
.ends
X1 1 0 n
X2 2 1 n ts=2n
R2 2 0 1k
.tran 1n 200n
.end
)");
}

// eval_opt: the first card with a valid seed decides, and the last one on it.
TEST_F(RandomSourcesCompare, SeedOption) {
    for (const std::string options :
         {".options seed=9", ".options seed = 12 reltol=1e-4", ".options seed=12.7",
          ".options seed=9\n.options seed=11", ".options seed=0", ".options seed=abc\n.opt SEED=4",
          ".options seed=4294967299", ".options seedinfo seed=6"})
        expect_same(sources(options + "\n.tran 1n 100n"));
    // INPdoOpts, which reads a card with braces, has no seed option.
    const std::string braced = sources(".param q=5\n.options seed={q}\n.tran 1n 100n");
    EXPECT_TRUE(run_ngspice(braced).plots.empty());
    EXPECT_THROW(Simulator().parse(braced), ParseError);
}

TEST_F(RandomSourcesCompare, NotrnoiseSilencesTrnoise) {
    expect_same(sources(".options notrnoise\n.tran 1n 100n"));
    expect_same(sources(".options notrnoise=1\n.tran 1n 100n"));  // not a flag: no effect
}

TEST_F(RandomSourcesCompare, StaticAnalysesReadTheWaveformAtTimeZero) {
    expect_same(sources(".op"));
    expect_same(sources(".dc V1 0 1 0.1"));
    expect_same(sources(".dc V3 0 1 0.1"));
    expect_same(sources(".dc I1 0 1m 0.1m"));
    expect_same(sources(".ac dec 5 1 1k"));
    expect_same(sources(".op\n.ac dec 5 1 1k\n.dc V1 0 1 0.1\n.tran 1n 200n"));
}

// OPtran accepts its points at time 0, where the RTS sources draw new times
// and every source requests its breakpoints.
TEST_F(RandomSourcesCompare, TransientOperatingPoint) {
    const std::string options = ".options noopiter gminsteps=0 srcsteps=0\n.tran 1n 200n";
    expect_same(sources(options));
    expect_same(single("I1 0 1 TRNOISE(0 0 0 0 5u 18n 30n)\nD1 1 0 dm\n.model dm d", options));
}

TEST_F(RandomSourcesCompare, CircuitsWithCodeModelsAndEvents) {
    expect_same(sources(R"(abr [b] [d1] adc
.model adc adc_bridge(in_low=0.2 in_high=0.8)
ainv d1 d2 inv
.model inv d_inverter(rise_delay=1n fall_delay=1n)
adac [d2] [o2] dac
.model dac dac_bridge(out_low=0 out_high=1)
Ro o2 0 1k
.tran 1n 200n)"));
    expect_same(sources("again %v(b) %v(o3) g1\n.model g1 gain(gain=2)\nRo o3 0 1k\n.tran 1n 200n"));
}

// Two .tran cards run last card first and continue the generator. ngspice 47
// keeps VSRCbreak_time between them, so its second transient misses the
// breakpoints up to that time (a defect, docs/source-compatibility.md). Two
// `tran` commands run the same analyses without it.
TEST_F(RandomSourcesCompare, SecondTransientContinuesTheGenerator) {
    const std::string raw = write_deck("") + ".control.raw";
    const auto ng = run_ngspice(kSources + ".control\ntran 2n 100n\nwrite " + raw +
                                    "\ntran 1n 200n\nset appendwrite\nwrite " + raw +
                                    "\n.endc\n.end\n",
                                raw);
    ASSERT_EQ(ng.plots.size(), 2u) << ng.output;
    const auto neo = run_neospice(sources(".tran 1n 200n\n.tran 2n 100n"), ng.process);
    expect_identical(neo, ng.plots, ng.output);
}

TEST_F(RandomSourcesCompare, RefusedInput) {
    // A breakpoint in the past ends the run of both simulators.
    const auto deck = single("V1 1 0 TRRANDOM(1)", ".tran 1n 100n");
    const auto ng = run_ngspice(deck);
    EXPECT_NE(ng.output.find("run simulation(s) aborted"), std::string::npos) << ng.output;
    Simulator sim;
    auto ckt = sim.parse(deck);
    EXPECT_THROW(sim.run(ckt), SimulationError);
    // ngspice 47 crashes on no value and does not end with a negative step.
    for (const std::string source :
         {"V1 1 0 TRNOISE()", "I1 1 0 TRRANDOM", "V1 1 0 TRNOISE(1m -1n 0 0)"})
        EXPECT_THROW(Simulator().parse(single(source, ".tran 1n 100n")), ParseError) << source;
}

TEST(RandomSources, RepeatedRunsRepeat) {
    const std::string deck = kNoisy + ".options seed=7\n.tran 1n 200n\n.end\n";
    Simulator sim;
    auto ckt = sim.parse(deck);
    const auto first = transient(sim, ckt);
    const auto second = transient(sim, ckt);
    EXPECT_EQ(first.time, second.time);
    EXPECT_TRUE(first.voltage("1") == second.voltage("1"));
    EXPECT_TRUE(first.voltage("2") == second.voltage("2"));
    Simulator other;
    auto again = other.parse(deck);
    EXPECT_TRUE(transient(other, again).voltage("1") == first.voltage("1"));
}

// The seed also stands for the process id, so another seed gives other white
// and 1/f noise.
TEST(RandomSources, SeedChangesTheNoise) {
    Simulator sim;
    const std::string card = "noise\nV1 1 0 TRNOISE(1m 1n 0 0)\nR1 1 0 1\n.tran 1n 50n\n";
    auto a = sim.parse(card + ".options seed=1\n.end\n");
    auto b = sim.parse(card + ".options seed=2\n.end\n");
    auto none = sim.parse(card + ".end\n");
    const auto va = transient(sim, a).voltage("1");
    EXPECT_FALSE(va == transient(sim, b).voltage("1"));
    EXPECT_FALSE(transient(sim, none).voltage("1").empty());
}

// The generator belongs to the circuit: interleaved circuits, threads and the
// C library's rand() do not touch each other.
TEST(RandomSources, CircuitsAreIndependent) {
    const std::string deck = kNoisy + ".options seed=7\n.tran 1n 200n\n.end\n";
    std::srand(5);
    const int untouched = std::rand();
    std::srand(5);

    Simulator sim;
    auto reference = sim.parse(deck);
    const auto expected = transient(sim, reference).voltage("1");
    auto a = sim.parse(deck);
    auto b = sim.parse(deck);
    EXPECT_TRUE(transient(sim, b).voltage("1") == expected);
    EXPECT_TRUE(transient(sim, a).voltage("1") == expected);

    std::vector<std::vector<double>> results(8);
    std::vector<std::thread> threads;
    for (auto& result : results)
        threads.emplace_back([&deck, &result] {
            Simulator own;
            auto ckt = own.parse(deck);
            result = transient(own, ckt).voltage("1");
        });
    for (auto& t : threads) t.join();
    for (const auto& result : results) EXPECT_TRUE(result == expected);

    EXPECT_EQ(std::rand(), untouched);
}

// Every point of a sweep starts from the seed of the deck, for any number of
// workers.
TEST(RandomSources, SweepPointsStartFromTheSeed) {
    const std::string deck = kNoisy + ".options seed=7\n.tran 1n 200n\n.end\n";
    std::vector<SweepPoint> points(6);
    for (std::size_t i = 0; i < points.size(); ++i) points[i].parameters["r"] = 1000.0;
    Simulator sim;
    auto ckt = sim.parse(deck);
    const auto expected = transient(sim, ckt).voltage("2");
    for (const unsigned workers : {1u, 4u}) {
        const auto batch = sim.run_sweep(deck, points, {.workers = workers});
        ASSERT_EQ(batch.samples.size(), points.size());
        for (const auto& sample : batch.samples) {
            ASSERT_TRUE(sample.error.empty()) << sample.error;
            EXPECT_TRUE(std::get<TransientResult>(sample.result->analysis).voltage("2") ==
                        expected);
        }
    }
}
