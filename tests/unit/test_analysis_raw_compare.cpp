// The rawfile the neospice CLI writes for .noise, .tf and .pz against the one
// ngspice 47 writes in batch mode (-b -r): plot names, vector names, types,
// grid attributes, point counts and values.
//
// What ngspice 47 writes (the vectors guess_type of outitf.c names):
// - noisean.c: "Noise Spectral Density Curves" (frequency, onoise_spectrum,
//   inoise_spectrum, the densities as square roots), then for a sweep
//   "Integrated Noise" (v(onoise_total) and v(inoise_total) or
//   i(inoise_total)), whose totals Nintegrate (ninteg.c) computes for every
//   generator of every device separately;
// - tfanal.c: "Transfer Function", v(Transfer_function),
//   v(<input>#Input_impedance) and the output impedance;
// - pzan.c: "Pole-Zero Analysis", complex v(pole(n)) then v(zero(n)).
// .sens writes one vector per device parameter (cktsens.c); what neospice
// cannot write as 47 does is refused with an error, not left out.
//
// The ngspice on PATH must be the pinned ngspice 47 CLI.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "output/raw_writer.hpp"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

using namespace neospice;

namespace {

std::filesystem::path deck_dir() {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_analysis_raw_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    return dir;
}

std::string write_deck(const std::string& name, const std::string& text) {
    static std::atomic<int> counter{0};
    const auto path = deck_dir() / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

// Output and exit status of a shell command.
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
    std::string flags;
    std::vector<std::string> variables;  // "label<TAB>type[<TAB>grid=3]"
    std::size_t points = 0;
    std::vector<double> data;
};

std::vector<Plot> read_raw(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    std::vector<Plot> plots;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t binary = text.find("Binary:\n", pos);
        if (binary == std::string::npos) break;
        const std::string header = text.substr(pos, binary - pos);
        Plot plot;
        std::smatch m;
        if (std::regex_search(header, m, std::regex(R"(Plotname: ([^\n]*)\n)"))) plot.name = m[1];
        if (std::regex_search(header, m, std::regex(R"(Flags: ([^\n]*)\n)"))) plot.flags = m[1];
        std::size_t nvars = 0;
        if (std::regex_search(header, m, std::regex(R"(No\. Variables: ([0-9]+))")))
            nvars = std::stoul(m[1]);
        if (std::regex_search(header, m, std::regex(R"(No\. Points: *([0-9]+))")))
            plot.points = std::stoul(m[1]);
        std::istringstream lines(header.substr(header.find("Variables:\n") + 11));
        std::string line;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] != '\t') continue;
            const auto first = line.find('\t', 1);  // after the index
            plot.variables.push_back(line.substr(first + 1));
        }
        EXPECT_EQ(plot.variables.size(), nvars);
        const std::size_t doubles = plot.points * nvars * (plot.flags == "complex" ? 2 : 1);
        plot.data.resize(doubles);
        std::memcpy(plot.data.data(), text.data() + binary + 8, doubles * sizeof(double));
        plots.push_back(std::move(plot));
        pos = binary + 8 + doubles * sizeof(double);
    }
    return plots;
}

// ngspice 47 and the neospice CLI on one deck. `abs_floor` bounds the error of
// a value that is zero in one of the two (a pole-zero root at 0).
void expect_same_rawfile(const std::string& name, const std::string& deck_text,
                         double abs_floor = 0.0) {
    SCOPED_TRACE(name);
    const auto path = write_deck(name, deck_text);
    ASSERT_NE(run_command("ngspice -v").output.find("ngspice-47"), std::string::npos)
        << "the ngspice on PATH must be the pinned ngspice 47 CLI";
    const std::string ng_raw = path + ".ng.raw";
    const std::string neo_raw = path + ".neo.raw";
    run_command("ngspice -b " + path + " -r " + ng_raw);
    const auto cli = run_command(std::string(NEOSPICE_CLI_PATH) + " " + path + " -o " + neo_raw);
    ASSERT_EQ(cli.status, 0) << cli.output;

    const auto expected = read_raw(ng_raw);
    const auto actual = read_raw(neo_raw);
    ASSERT_FALSE(expected.empty());
    ASSERT_EQ(actual.size(), expected.size()) << "plots in the neospice rawfile";
    for (std::size_t p = 0; p < expected.size(); ++p) {
        SCOPED_TRACE("plot " + std::to_string(p) + " " + expected[p].name);
        EXPECT_EQ(actual[p].name, expected[p].name);
        EXPECT_EQ(actual[p].flags, expected[p].flags);
        EXPECT_EQ(actual[p].variables, expected[p].variables);
        EXPECT_EQ(actual[p].points, expected[p].points);
        ASSERT_EQ(actual[p].data.size(), expected[p].data.size());
        for (std::size_t i = 0; i < expected[p].data.size(); ++i) {
            const double want = expected[p].data[i], got = actual[p].data[i];
            EXPECT_LE(std::abs(got - want),
                      1e-6 * std::max(std::abs(got), std::abs(want)) + abs_floor)
                << "value " << i << ": neospice " << got << ", ngspice 47 " << want;
        }
    }
}

// The neospice CLI refuses the deck with an error that names `reason`.
// `ng47_writes`: ngspice 47 writes a plot for it, so the refusal is a feature
// neospice lacks; otherwise 47 writes none either (beginPlot fails a plot with
// no saved vector).
void expect_refused(const std::string& name, const std::string& deck_text,
                    const std::string& reason, bool ng47_writes = true) {
    SCOPED_TRACE(name);
    const auto path = write_deck(name, deck_text);
    const std::string ng_raw = path + ".ng.raw";
    const std::string neo_raw = path + ".neo.raw";
    run_command("ngspice -b " + path + " -r " + ng_raw);
    EXPECT_EQ(!read_raw(ng_raw).empty(), ng47_writes) << "ngspice 47 rawfile";
    const auto cli = run_command(std::string(NEOSPICE_CLI_PATH) + " " + path + " -o " + neo_raw);
    EXPECT_NE(cli.status, 0) << cli.output;
    EXPECT_NE(cli.output.find(reason), std::string::npos) << cli.output;
    EXPECT_FALSE(std::filesystem::exists(neo_raw) && std::filesystem::file_size(neo_raw) > 0);
}

} // namespace

TEST(AnalysisRawCompare, NoiseSinglePoint) {
    expect_same_rawfile("noise_single", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
r2 b 0 1k
.noise v(b) v1 lin 1 1k 1k
.end
)");
}

TEST(AnalysisRawCompare, NoiseSweepWithIntegratedPlot) {
    expect_same_rawfile("noise_dec", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
r2 b 0 1k
c1 b 0 1n
.noise v(b) v1 dec 2 1k 1meg
.end
)");
}

TEST(AnalysisRawCompare, NoiseCurrentInputIsCurrentDensity) {
    expect_same_rawfile("noise_isrc", R"(t
i1 0 a dc 0 ac 1
r1 a b 1k
r2 b 0 1k
c1 b 0 1n
.noise v(b) i1 oct 2 1k 4k
.end
)");
}

TEST(AnalysisRawCompare, NoiseLinearSweep) {
    expect_same_rawfile("noise_lin", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
.noise v(b) v1 lin 5 1k 400k
.end
)");
}

// Integration per generator: thermal and flicker of a resistor, with a model
// card, temperature coefficient and noisy=1.
TEST(AnalysisRawCompare, NoiseIntegratedResistorGenerators) {
    expect_same_rawfile("noise_res", R"(t
v1 a 0 dc 1 ac 1
r1 a b 1k
.model rm r(kf=1e-20 af=1.2 ef=1.1 tc1=0.001)
r2 b 0 rm 2k w=1u l=1u
r3 b c 500 noisy=1
c1 c 0 1n
.noise v(c) v1 dec 3 10 100k
.end
)");
}

TEST(AnalysisRawCompare, NoiseIntegratedSemiconductors) {
    expect_same_rawfile("noise_diode", R"(t
v1 a 0 dc 5 ac 1
r1 a b 1k
d1 b 0 dm
.model dm d(is=1e-14 rs=10 kf=1e-16 af=1.1 cjo=1p)
.noise v(b) v1 dec 3 10 100k
.end
)");
    expect_same_rawfile("noise_bjt", R"(t
vcc cc 0 5
vi in 0 dc 0.7 ac 1
rb in b 1k
rc cc c 2k
q1 c b 0 qm
.model qm npn(is=1e-15 bf=100 rb=100 rc=10 re=1 kf=1e-14 af=1 cje=1p cjc=1p)
.noise v(c) vi dec 3 10 100k
.end
)");
    expect_same_rawfile("noise_mos1", R"(t
vdd d 0 5
vg g 0 dc 2 ac 1
rd d o 2k
m1 o g 0 0 mm w=10u l=1u
.model mm nmos(level=1 vto=1 kp=1e-4 kf=1e-25 af=1.1 gamma=0.5)
.noise v(o) vg dec 3 10 100k
.end
)");
    expect_same_rawfile("noise_jfet", R"(t
vdd d 0 5
vg g 0 dc -1 ac 1
rd d o 2k
j1 o g 0 jm
.model jm njf(vto=-2 beta=1e-3 kf=1e-18 af=1.1 rd=10 rs=10)
.noise v(o) vg dec 3 10 100k
.end
)");
}

TEST(AnalysisRawCompare, TransferFunctionOutputForms) {
    expect_same_rawfile("tf_vout", R"(t
v1 a 0 1
r1 a b 1k
r2 b 0 1k
.tf v(b) v1
.end
)");
    // A node pair names the output impedance V(a,b); an I source is the input.
    expect_same_rawfile("tf_vpair", R"(t
V1 A 0 1
R1 a B 1k
R2 b 0 1k
I2 0 b 1m
.tf v(a,B) I2
.end
)");
    // A current output names <source>#Output_impedance.
    expect_same_rawfile("tf_iout", R"(t
V1 A 0 1
R1 a b 1k
R2 b 0 1k
Vo b c 0
R3 c 0 3k
.tf i(Vo) V1
.end
)");
}

TEST(AnalysisRawCompare, PoleZero) {
    expect_same_rawfile("pz_rc", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
.pz a 0 b 0 vol pol
.end
)");
    // A conjugate pair follows the real pole.
    expect_same_rawfile("pz_rlc", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
r2 b c 2k
c2 c 0 3n
l1 c d 1m
r3 d 0 100
.pz a 0 d 0 vol pol
.end
)", 1e-6);
    // Zeros after the poles, one at 0; the input is an AC V source, which
    // vsrcpzld.c leaves open.
    expect_same_rawfile("pz_highpass", R"(t
v1 a 0 dc 0 ac 1
c1 a b 1n
r1 b 0 1k
.pz a 0 b 0 vol pz
.end
)", 1e-6);
    expect_same_rawfile("pz_both", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
r2 b c 1k
c2 a c 2n
r3 c 0 1k
.pz a 0 c 0 vol pz
.end
)", 1e-6);
    // The input nodes are not at a source: they are held for the poles of a
    // voltage input, and the circuit's own determinant gives a current
    // input's.
    expect_same_rawfile("pz_inner_input", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
r2 b c 2k
c2 c 0 3n
.pz b 0 c 0 vol pol
.end
)", 1e-6);
    expect_same_rawfile("pz_current_input", R"(t
i1 0 a dc 0 ac 1
r1 a b 1k
c1 b 0 1n
r2 b c 2k
c2 c 0 3n
r0 a 0 10k
.pz a 0 c 0 cur pol
.end
)", 1e-6);
    // A DC source (no AC keyword) shorts its nodes.
    expect_same_rawfile("pz_dc_source", R"(t
v1 a 0 5
vac in 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
r2 in b 2k
c2 b 0 2n
.pz in 0 b 0 vol pz
.end
)", 1e-6);
}

// All analyses of one deck, in 47's job order (AC, DC, OP, TRAN, PZ, TF,
// NOISE) with the plots of the new analyses among them.
TEST(AnalysisRawCompare, JobOrderWithTheNewPlots) {
    expect_same_rawfile("job_order", R"(t
v1 a 0 dc 1 ac 1
r1 a b 1k
c1 b 0 1n
r2 b 0 1k
.noise v(b) v1 dec 2 1k 100k
.tf v(b) v1
.pz a 0 b 0 vol pol
.tran 1u 10u
.op
.ac dec 2 1k 100k
.end
)", 1e-6);
}

// What neospice cannot write as 47 does is an error, and no rawfile.
TEST(AnalysisRawCompare, UnwritablePlotsAreRefused) {
    expect_refused("sens", R"(t
v1 a 0 1
r1 a b 1k
r2 b 0 1k
.sens v(b)
.end
)", ".sens");
    expect_refused("noise_summary", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
r2 b 0 1k
c1 b 0 1n
.noise v(b) v1 dec 2 1k 1meg 1
.end
)", "points per summary");
    expect_refused("noise_keepopinfo", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
r2 b 0 1k
.options keepopinfo
.noise v(b) v1 lin 1 1k 1k
.end
)", "keepopinfo");
    expect_refused("pz_keepopinfo", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
.options keepopinfo
.pz a 0 b 0 vol pol
.end
)", "keepopinfo");
    expect_refused("tf_save", R"(t
v1 a 0 1
r1 a b 1k
r2 b 0 1k
.save v(b)
.tf v(b) v1
.end
)", ".save", false);
}

TEST(AnalysisRawCompare, WriteRawRefusesSensWithoutTouchingTheFile) {
    Simulator sim;
    auto ckt = sim.parse(R"(t
v1 a 0 1
r1 a b 1k
r2 b 0 1k
.sens v(b)
.end
)");
    const auto run = sim.run(ckt);
    const auto path = (deck_dir() / "sens_refused.raw").string();
    std::filesystem::remove(path);
    EXPECT_THROW(write_raw(path, run, ckt.title), UnsupportedInputError);
    EXPECT_FALSE(std::filesystem::exists(path));
}

// dot_noise (inp2dot.c) reads V(OUTPUT,REF): the output is v(out) - v(ref),
// and NInzIter drives the adjoint system with +1 at out and -1 at ref.
TEST(AnalysisRawCompare, NoiseDifferentialOutput) {
    expect_same_rawfile("noise_vab", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
r2 b c 1k
r3 c 0 1k
c1 b c 1n
.noise v(b,c) v1 dec 2 1k 1meg
.end
)");
    expect_same_rawfile("noise_vab_space", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
r2 b c 2k
r3 c 0 1k
.noise v(b, c) v1 lin 1 1k 1k
.end
)");
}

// beginPlot (outitf.c) keeps every vector when a .save card names all.
TEST(AnalysisRawCompare, SaveAllKeepsEveryVector) {
    expect_same_rawfile("save_all_op", R"(t
v1 a 0 dc 1
r1 a b 1k
r2 b 0 1k
.save all
.op
.end
)");
    expect_same_rawfile("save_all_noise", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
r2 b 0 1k
.save all
.noise v(b) v1 lin 1 1k 1k
.end
)");
}

// ngspice 47 runs a .control block in batch mode (here it alters r2 and runs
// its own op); neospice has no control-script interpreter and refuses it.
TEST(AnalysisRawCompare, ControlBlockIsRefused) {
    expect_refused("control_alter", R"(t
v1 a 0 dc 1
r1 a b 1k
r2 b 0 1k
.control
alter r2 3k
op
.endc
.op
.end
)", ".control");
}

// ngspice 47 sets any -D variable; the neospice CLI reads only ngbehavior.
TEST(AnalysisRawCompare, CliRefusesOtherDefines) {
    const auto path = write_deck("define_other", "t\nv1 a 0 1\nr1 a 0 1k\n.op\n.end\n");
    const auto cli = run_command(std::string(NEOSPICE_CLI_PATH) + " " + path + " -D foo=1 -o " + path + ".raw");
    EXPECT_NE(cli.status, 0) << cli.output;
    EXPECT_NE(cli.output.find("-D foo"), std::string::npos) << cli.output;
}

// PZinit (pzan.c) and NOISEan (noisean.c) checks that 47 makes before the
// operating point; 47 writes no plot for these decks.
TEST(AnalysisRawCompare, PoleZeroAndNoiseInputChecks) {
    expect_refused("pz_unity", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
.pz a 0 a 0 vol pz
.end
)", "transfer function is unity", false);
    expect_refused("pz_minus_one", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
.pz a b b a vol pz
.end
)", "transfer function is -1", false);
    expect_refused("pz_input_shorted", R"(t
v1 a 0 dc 0 ac 1
r1 a b 1k
c1 b 0 1n
.pz a a b 0 vol pz
.end
)", "input is shorted", false);
    expect_refused("pz_tline", R"(t
v1 a 0 dc 0 ac 1
r1 a b 50
t1 b 0 c 0 z0=50 td=1n
r2 c 0 50
.pz a 0 c 0 vol pz
.end
)", "transmission lines", false);
    expect_refused("noise_no_ac", R"(t
v1 a 0 dc 1
r1 a b 1k
r2 b 0 1k
.noise v(b) v1 lin 1 1k 1k
.end
)", "has no AC value", false);
}
