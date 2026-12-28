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
        // ngspice 47 defect: CKTacDump sets only freqData.rValue
        // (cktacdum.c:26,33) and OUTpData writes the complex scale as
        // refValue->cValue (outitf.c:684-686), so the imaginary part of the
        // AC frequency is uninitialized stack memory. It is 0 in most runs
        // and a varying value after the keepopinfo plot (seen: 4.7e-310,
        // 5.0e-310). The defect-free value is 0, which neospice writes.
        const bool complex_scale = expected[p].flags == "complex" &&
                                   !expected[p].variables.empty() &&
                                   expected[p].variables[0].rfind("frequency\t", 0) == 0;
        const std::size_t row = 2 * expected[p].variables.size();
        for (std::size_t i = 0; i < expected[p].data.size(); ++i) {
            if (complex_scale && i % row == 1) {
                EXPECT_EQ(actual[p].data[i], 0.0) << "imaginary part of frequency " << i / row;
                continue;
            }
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
    expect_same_rawfile("noise_vdmos", R"(t
vdd d 0 12
vg g 0 dc 2 ac 1
rd d o 100
m1 o g 0 0 mm m=3
.model mm vdmos(vto=1.9 rd=50m rs=60m rg=3 kp=12.5 kf=1e-24 af=1.2 cgdmax=1n cgdmin=100p cgs=500p)
.noise v(o) vg dec 3 10 10meg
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

// .options keepopinfo: AC, noise and .pz write the operating point as one
// more real plot before their own (acan.c:155-166 "AC Operating Point",
// noisean.c:221-234 "NOISE Operating Point", pzan.c:53-65 "Distortion
// Operating Point"): CKTdump of CKTrhsOld after CKTop and the MODEINITSMSIG
// CKTload, every node and branch vector, one point, no scale vector.
static std::string read_fixture(const std::string& name) {
    std::ifstream in(std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/analog_keepopinfo/" + name);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

TEST(AnalysisRawCompare, KeepOpInfoAcNonlinear) {
    expect_same_rawfile("keepopinfo_ac_diode", read_fixture("keepopinfo_ac_diode.cir"));
}

TEST(AnalysisRawCompare, KeepOpInfoNoiseNonlinear) {
    expect_same_rawfile("keepopinfo_noise_bjt", read_fixture("keepopinfo_noise_bjt.cir"));
}

TEST(AnalysisRawCompare, KeepOpInfoPoleZeroNonlinear) {
    expect_same_rawfile("keepopinfo_pz_mos", read_fixture("keepopinfo_pz_mos.cir"), 1e-6);
}

// AC, .op and noise of one job, each with its own plot in run order.
TEST(AnalysisRawCompare, KeepOpInfoJobOrder) {
    expect_same_rawfile("keepopinfo_job_order", read_fixture("keepopinfo_job_order.cir"));
}

// noopac skips CKTop, yet the plot is written: CKTrhsOld is zero for the AC
// that runs first and the real part of the AC's last solution for the noise.
TEST(AnalysisRawCompare, KeepOpInfoNoopacDumpsTheJobVector) {
    expect_same_rawfile("keepopinfo_noopac", read_fixture("keepopinfo_noopac.cir"));
}

// A .save card keeps only the saved vectors in the operating-point plot as in
// the AC plot (outitf.c beginPlot pass 1).
TEST(AnalysisRawCompare, KeepOpInfoAcWithSave) {
    expect_same_rawfile("keepopinfo_ac_save", R"(t
.options keepopinfo
v1 a 0 dc 1 ac 1
r1 a b 1k
d1 b c dm
r2 c 0 100
.model dm d
.save v(b) v(c)
.ac dec 1 1k 10k
.end
)");
}

// The single-analysis writer writes the plot too; without keepopinfo none.
TEST(AnalysisRawCompare, KeepOpInfoSingleAnalysisWriter) {
    Simulator sim;
    auto ckt = sim.parse(read_fixture("keepopinfo_ac_diode.cir"));
    const auto run = sim.run(ckt);
    const auto& ac = std::get<ACResult>(run.analysis);
    ASSERT_TRUE(ac.keepopinfo_plot);
    EXPECT_NEAR(ac.keepopinfo_plot->voltage("a"), 1.0, 1e-12);
    const auto path = (deck_dir() / "keepopinfo_single.raw").string();
    write_raw(path, ac, "t");
    const auto plots = read_raw(path);
    ASSERT_EQ(plots.size(), 2u);
    EXPECT_EQ(plots[0].name, "AC Operating Point");
    EXPECT_EQ(plots[0].flags, "real");
    EXPECT_EQ(plots[0].points, 1u);
    EXPECT_EQ(plots[1].name, "AC Analysis");

    auto plain = sim.parse(R"(t
v1 a 0 dc 1 ac 1
r1 a b 1k
d1 b 0 dm
.model dm d
.noise v(b) v1 dec 1 1k 10k
.pz a 0 b 0 vol pol
.ac dec 1 1k 10k
.end
)");
    const auto plain_run = sim.run(plain);
    ASSERT_EQ(plain_run.earlier_analyses.size(), 2u);
    EXPECT_FALSE(std::get<ACResult>(plain_run.earlier_analyses[0]).keepopinfo_plot);
    EXPECT_FALSE(std::get<PZResult>(plain_run.earlier_analyses[1]).keepopinfo_plot);
    EXPECT_FALSE(std::get<NoiseResult>(plain_run.analysis).keepopinfo_plot);
}

// An event circuit's noise writes its operating point from the event
// operating point (noisean.c:171-182, 221-234), in ngspice 47's vector order.
TEST(AnalysisRawCompare, KeepOpInfoEventNoise) {
    expect_same_rawfile("keepopinfo_event_noise", R"(t
vac in 0 dc 1 ac 1
r1 in x 1k
r2 x 0 1k
a1 [x] [d] adc1
.model adc1 adc_bridge (in_low=0.3 in_high=0.3)
a2 d db inv1
.model inv1 d_inverter (rise_delay=1n fall_delay=1n)
a3 [db] [y] dac1
.model dac1 dac_bridge (out_low=0 out_high=1)
ry y x 10k
.options keepopinfo
.noise v(x) vac dec 3 100 10k
.end
)");
}

// .pz of a circuit with event instances is refused (no event pole-zero
// driver), not run with an unset event kernel.
TEST(AnalysisRawCompare, EventPoleZeroIsRefused) {
    Simulator sim;
    auto ckt = sim.parse(R"(t
vac in 0 dc 1 ac 1
r1 in x 1k
r2 x 0 1k
a1 [x] [d] adc1
.model adc1 adc_bridge (in_low=0.3 in_high=0.3)
a3 [d] [y] dac1
.model dac1 dac_bridge (out_low=0 out_high=1)
ry y x 10k
.options keepopinfo
.pz in 0 x 0 vol pol
.end
)");
    EXPECT_THROW(sim.run(ckt), UnsupportedInputError);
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
