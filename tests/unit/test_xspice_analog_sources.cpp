// The XSPICE analog code models s_xfer, sine, square, triangle, oneshot,
// delay, pwlts, filesource and ota against the linked ngspice 47, with the
// noise parameters of gain (MIFnoise). Where ngspice 47 reads memory that is
// not its own (see the head of each model's file) the tests check neospice
// alone.
#include "framework/live_reference.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace neospice;

namespace {

const std::string kSXfer = R"(* s_xfer
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 dc 0.2 pulse(0 1 10u 1u 1u 100u 250u)
r1 in 0 1k
a1 in o1 s1
.model s1 s_xfer(num_coeff=[1] den_coeff=[1 1.414 1] denormalized_freq=6283 gain=2 in_offset=0.1)
r2 o1 0 1k
a2 %vd(p in) %vd(o2 0) s2
.model s2 s_xfer(num_coeff=[0.5 0 2] den_coeff=[1e-9 2e-5 1.5] int_ic=[0.1 0.2])
r3 o2 0 1k
a3 %vd(p in) %i o3 s3
.model s3 s_xfer(num_coeff=[3 1 0.5 0.1] den_coeff=[2 5 3 1] int_ic=[0.1 0.2 0.3] denormalized_freq=1e4 gain=1e-1)
r4 o3 0 1k
a4 %i ci o4 s4
.model s4 s_xfer(num_coeff=[1 0] den_coeff=[1 1000] gain=1k)
rci p ci 1k
r5 o4 0 1k
)";

const std::string kSine = R"(* sine
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 dc 1.7 pulse(0 1.5 10u 1u 1u 100u 250u)
r1 in 0 1k
r9 p 0 1k
a1 in o1 s1
.model s1 sine(cntl_array=[-1 0 1 5] freq_array=[10 1k 3k 9k] out_low=-2 out_high=3)
r2 o1 0 1k
a2 %vd(p in) %id(o2 0) s2
.model s2 sine
r3 o2 0 1
c3 o2 0 1n
a3 %vnam(v2) o3 s3
.model s3 sine(cntl_array=[-1m 0] freq_array=[5k 20k])
r4 o3 0 1k
)";

const std::string kSquare = R"(* square
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 dc 1.7 pulse(0 1.5 10u 1u 1u 100u 250u)
r1 in 0 1k
r9 p 0 1k
a1 in o1 s1
.model s1 square(cntl_array=[-1 0 1 5] freq_array=[10 1k 3k 9k] out_low=-2 out_high=3 duty_cycle=0.2 rise_time=5u fall_time=10u)
r2 o1 0 1k
a2 %vd(p in) %id(o2 0) s2
.model s2 square
r3 o2 0 1
c3 o2 0 1n
a3 %vnam(v2) o3 s3
.model s3 square(cntl_array=[-1m 0] freq_array=[5k 20k] duty_cycle=0.9 rise_time=1u fall_time=0.5u)
r4 o3 0 1k
)";

const std::string kTriangle = R"(* triangle
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 dc 1.7 pulse(0 1.5 10u 1u 1u 100u 250u)
r1 in 0 1k
r9 p 0 1k
a1 in o1 s1
.model s1 triangle(cntl_array=[-1 0 1 5] freq_array=[10 1k 3k 9k] out_low=-2 out_high=3 duty_cycle=0.2)
r2 o1 0 1k
a2 %vd(p in) %id(o2 0) s2
.model s2 triangle
r3 o2 0 1
c3 o2 0 1n
a3 %vnam(v2) o3 s3
.model s3 triangle(cntl_array=[-1m 0] freq_array=[5k 20k] duty_cycle=0.9)
r4 o3 0 1k
)";

const std::string kOneshot = R"(* oneshot
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
v2 p 0 dc 0.2 pulse(0 1.5 10u 1u 1u 30u 90u)
v3 clr 0 dc 0 pulse(0 1 310u 1u 1u 20u 1)
r1 in 0 1k
r9 p 0 1k
r8 clr 0 1k
a1 p in clr o1 s1
.model s1 oneshot(cntl_array=[-1 0 1 5] pw_array=[1u 20u 60u 90u] out_low=-0.5 out_high=3 rise_time=2u fall_time=3u rise_delay=4u fall_delay=5u clk_trig=0.7)
r2 o1 0 1k
a2 %vd(p in) null null %id(o2 0) s2
.model s2 oneshot(pw_array=[25u 30u] retrig=true pos_edge_trig=false)
r3 o2 0 1
c3 o2 0 1n
a3 %vnam(v2) null clr o3 s3
.model s3 oneshot(cntl_array=[1 2] pw_array=[150u 160u] retrig=true clk_trig=-0.5m rise_time=0 fall_time=1u)
r4 o3 0 1k
a4 p in null o4 s4
.model s4 oneshot(cntl_array=[-0.2 0.2] pw_array=[0 200u] retrig=true)
r5 o4 0 1k
)";

const std::string kDelay = R"(* delay
v1 in 0 dc 0.5 ac 1 sin(0.5 1 5k)
v2 p 0 dc 0.2 pulse(0 1.5 10u 1u 1u 30u 90u)
r1 in 0 1k
r9 p 0 1k
a1 in o1 null s1
.model s1 delay(delay=33u)
r2 o1 0 1k
a2 %vd(p in) %vd(o2 0) p s2
.model s2 delay(has_delay_cnt=true delmin=10u delmax=80u)
r3 o2 0 1
c3 o2 0 1n
a3 %vnam(v2) o3 %i(q) s3
.model s3 delay(delay=33u)
rq p q 1meg
r4 o3 0 1k
a4 in o4 null s4
.model s4 delay
r5 o4 0 1k
a5 in o5 null s5
.model s5 delay(delay=20u buffer_size=40)
r6 o5 0 1k
a6 in o6 p s6
.model s6 delay(has_delay_cnt=true)
r7 o6 0 1k
)";

const std::string kPwlts = R"(* pwlts
v1 in 0 dc 0.5 ac 1 sin(0.5 1 5k)
r1 in o3 1k
a1 o1 s1
.model s1 pwlts(x_array=[-1u 20u 100u 110u 250u] y_array=[0 1 2 -1 5])
r2 o1 0 1k
a2 %id(o2 0) s2
.model s2 pwlts(x_array=[10u 40u 100u 170u] y_array=[1 3 2 -1 7] input_domain=5u fraction=false limit=true)
r3 o2 0 1
c3 o2 0 1n
a3 %vd(o3 o2) s3
.model s3 pwlts(x_array=[0 1] y_array=[1 3] limit=true input_domain=0.2)
r4 o3 0 1k
a4 %i o4 s4
.model s4 pwlts(x_array=[0 30u 50u] y_array=[1m 3m 1m] input_domain=0.5)
r5 o4 0 1k
)";

const std::string kFileSource = R"(* filesource
v1 in 0 dc 0.5 ac 1 sin(0.5 1 5k)
r1 in 0 1k
a1 %i[o1 o2] s1
.model s1 filesource(file="@Data One.txt" amploffset=[0 0] amplscale=[1m 1m])
r2 o1 0 1k
r3 o2 0 1k
a2 %id([o3 in o4 0]) s2
.model s2 filesource(file="@Data One.txt" amploffset=[1m 0.5m] amplscale=[1u 2m] amplstep=true timescale=0.5 timeoffset=7u)
r4 o3 0 1k
r5 o4 0 1k
a3 [o5] s3
.model s3 filesource(file="@rel.txt" amploffset=[1] amplscale=[0.5] timescale=1e-5 timeoffset=3u timerelative=true)
r6 o5 0 1k
c6 o5 0 1n
)";

const std::string kOta = R"(* ota
v1 in 0 dc 0.05 ac 1 sin(0.01 0.1 5k)
r1 in a 1k
a1 %gd(a b) %g(o1) s1
.model s1 ota(gm=2m rout=100k rin=1meg)
r2 o1 0 10k
c2 o1 0 1n
r3 o1 b 10k
r4 b 0 1k
a2 %gd(o1 0) %g o2 s2
.model s2 ota
r5 o2 0 1k
)";

const std::string kMixed = R"(* subcircuit and digital models
v1 in 0 dc 0.5 ac 1 sin(0.5 1 1k)
r1 in 0 1k
.subckt blk a b params: g=1 fr=2k
a1 %v a %v m sx
.model sx s_xfer(num_coeff=[{g}] den_coeff=[{1/(6.28*fr)} 1])
rm m 0 2k
a2 m b sq
.model sq square(cntl_array=[-1 1] freq_array=[{fr} {5*fr}] out_low=0 out_high=2 rise_time=1u fall_time=1u)
rb b 0 1k
.ends
x1 in o1 blk g=0.5
x2 in o2 blk fr=5k
aa [o1 o2] [d1 d2] adc
.model adc adc_bridge(in_low=0.8 in_high=1.2 rise_delay=1u fall_delay=2u)
ab [d1 d2] d3 nn
.model nn d_nand(rise_delay=5u fall_delay=3u)
ac [d3] [o3] dac
.model dac dac_bridge(out_low=0 out_high=2 t_rise=1u t_fall=2u)
a2 o3 null null o4 os
.model os oneshot(pw_array=[20u 30u] rise_time=1u fall_time=1u)
r4 o4 0 1k
a3 o4 o5 null dl
.model dl delay(delay=15u)
r5 o5 0 1k
a4 o6 pp
.model pp pwlts(x_array=[0 100u 200u] y_array=[0 1 0])
r6 o6 0 1k
a5 o6 o7 tr
.model tr triangle(freq_array=[5k 10k])
r7 o7 0 1k
)";

// s_xfer filters in a loop around a voltage-controlled oscillator.
const std::string kLoop = R"(* oscillator loop with diode
v1 ref 0 dc 0.3 ac 1 pulse(0.3 0.8 50u 1u 1u 100u 250u)
a1 %vd(ref fb) c lp
.model lp s_xfer(num_coeff=[1 2e4] den_coeff=[1 1e4 1e6] gain=0.5 int_ic=[0 1e-6])
a2 c o vco
.model vco sine(cntl_array=[-1 0 1] freq_array=[5k 20k 60k])
r1 o x 1k
d1 x y dm
.model dm d(is=1e-14 cjo=10p tt=5n)
r2 y 0 1k
c2 y 0 20n
a3 y fb s2
.model s2 s_xfer(num_coeff=[1] den_coeff=[1e-5 1] gain=0.7)
r3 fb 0 1k
r4 c 0 1k
)";

std::string temp_dir() {
    static const std::string dir = [] {
        const std::string d =
            ::testing::TempDir() + "/neospice_filesource_" + std::to_string(::getpid());
        std::filesystem::create_directories(d);
        return d;
    }();
    return dir;
}

void write_file(const std::string& name, const std::string& text) {
    std::ofstream(temp_dir() + "/" + name) << text;
}

// `circuit` with every '@' (a data file name) replaced by the test directory.
std::string with_files(std::string circuit) {
    write_file("Data One.txt",
               "* c\n# c\n; c\n0 1, 5\n10u,2k=3\n\n 20u ( -1meg  7m )\n50u 3e-1 2mil 99\n"
               "100u -2 1\n200u 4 -4.5\n600u 1 2\n2m 2 3\n4m 1 1\n");
    write_file("rel.txt", "1 2\n2 3\n3 -5\n0.5 6\n10 7\n50 -1\n500 4\n");
    for (std::size_t at; (at = circuit.find('@')) != std::string::npos;)
        circuit.replace(at, 1, temp_dir() + "/");
    return circuit;
}

void expect_all_analyses(const std::string& circuit) {
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".dc v1 -1 1 0.1");
    live::expect_match(circuit, ".ac dec 5 1 1meg");
    live::expect_match(circuit, ".tran 5u 1m");
    live::expect_match(circuit, ".tran 1u 300u uic");
    live::expect_match(circuit, ".tran 2u 600u 100u 3u");
    live::expect_match(circuit, ".options convlimit convstep=0.1 convabsstep=0.05\n.tran 2u 300u");
    live::expect_match(circuit, ".options ramptime=50u\n.tran 2u 300u");
}

void expect_noise(const std::string& circuit) {
    SCOPED_TRACE(circuit.substr(0, circuit.find('\n')));
    const std::string path = temp_dir() + "/noise.cir";
    std::ofstream(path) << circuit << ".end\n";
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_noise(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-13, 1e-30});
    EXPECT_FALSE(cmp.signals.empty());
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

TransientResult transient(const std::string& deck) {
    Simulator sim;
    auto ckt = sim.parse(deck);
    return std::get<TransientResult>(sim.run(ckt).analysis);
}

void expect_same(const TransientResult& a, const TransientResult& b) {
    EXPECT_EQ(a.time, b.time);
    EXPECT_EQ(a.voltages, b.voltages);
    EXPECT_EQ(a.currents, b.currents);
}

// The run ends with a message that holds `text`.
void expect_refused(const std::string& deck, const std::string& text) {
    try {
        transient(deck);
        FAIL() << "expected an error with: " << text;
    } catch (const RunTerminatedError& e) {
        std::string all;
        for (const auto& m : e.messages()) all += m.text;
        EXPECT_NE(all.find(text), std::string::npos) << all;
        EXPECT_EQ(e.exit_code(), 1);
    }
}

// A deck with a control voltage of -3 V below every default control array.
std::string low_control(const std::string& cards) {
    return "low control voltage\nv1 in 0 dc -3 sin(-3 1 1k)\nr1 in 0 1k\n" + cards +
           "\nr2 o 0 1k\n";
}

// The run matches ngspice 47 and its warnings hold `text`.
void expect_message(const std::string& cards, const std::string& text) {
    const std::string circuit = low_control(cards);
    live::expect_match(circuit, ".tran 5u 50u");
    std::string all;
    for (const auto& w : transient(circuit + ".tran 5u 50u\n.end\n").status.warnings) all += w;
    EXPECT_NE(all.find(text), std::string::npos) << cards << "\n" << all;
}

}  // namespace

TEST(XspiceAnalogSources, SXferMatchesNgspice47) {
    expect_all_analyses(kSXfer);
    live::expect_match(kSXfer, ".options reltol=1e-5 abstol=1e-13\n.tran 2u 300u");
}
TEST(XspiceAnalogSources, SineMatchesNgspice47) { expect_all_analyses(kSine); }
TEST(XspiceAnalogSources, SquareMatchesNgspice47) { expect_all_analyses(kSquare); }
TEST(XspiceAnalogSources, TriangleMatchesNgspice47) { expect_all_analyses(kTriangle); }
TEST(XspiceAnalogSources, OneshotMatchesNgspice47) { expect_all_analyses(kOneshot); }
TEST(XspiceAnalogSources, DelayMatchesNgspice47) { expect_all_analyses(kDelay); }
TEST(XspiceAnalogSources, PwltsMatchesNgspice47) { expect_all_analyses(kPwlts); }
TEST(XspiceAnalogSources, FileSourceMatchesNgspice47) {
    expect_all_analyses(with_files(kFileSource));
}
TEST(XspiceAnalogSources, OtaMatchesNgspice47) { expect_all_analyses(kOta); }
TEST(XspiceAnalogSources, SubcircuitWithDigitalModelsMatchesNgspice47) {
    expect_all_analyses(kMixed);
}
TEST(XspiceAnalogSources, OscillatorLoopMatchesNgspice47) { expect_all_analyses(kLoop); }

TEST(XspiceAnalogSources, OtaNoiseMatchesNgspice47) {
    const std::string circuit = R"(* ota noise
v1 in 0 dc 0.05 ac 1
r1 in a 1k
a1 %gd(a b) %g(o1) s1
.model s1 ota(gm=2m rout=100k rin=1meg en=20n in_noise=1p enk=100 ink=1k incm=0.5p incmk=300)
r2 o1 0 10k
c2 o1 0 1n
r3 o1 b 10k
r4 b 0 1k
.noise v(o1) v1 dec 5 1 1meg
)";
    expect_noise(circuit);
    std::string off = circuit;
    off.replace(off.find("incmk=300"), 9, "noise_programmatic=false");
    expect_noise(off);
    expect_noise(R"(* two ota and digital models at 60 C
.temp 60
i1 0 a dc 1u ac 1
r1 a 0 1k
a1 %gd(a 0) %g(b) s1
a2 %gd(0 b) %g(c) s2
.model s1 ota(gm=2m rin=100k en=20n)
.model s2 ota(gm=1m rout=10k incm=1p incmk=10k in_noise=3p noise_programmatic=true)
r2 b 0 2k
r3 c 0 3k
aa [c] [d] ad
.model ad adc_bridge(in_low=0.1 in_high=0.2)
ab [d] [e] da
.model da dac_bridge
re e 0 1k
.noise v(c) i1 dec 4 10 100k
)");
}

// noise_voltage, noise_current, noise_corner and noise_exponent.
TEST(XspiceAnalogSources, GainNoiseMatchesNgspice47) {
    expect_noise(R"(* gain noise
v1 in 0 dc 0.05 ac 1
r1 in a 1k
r5 a 0 1k
a1 a o g
.model g gain(gain=5 noise_voltage=100n noise_current=2p noise_corner=1k noise_exponent=1.2)
r2 o x 10k
r3 x 0 10k
a2 %id(a x) %vd(y x) g2
.model g2 gain(gain=1k noise_voltage=50n noise_corner=100)
a3 x z g3
.model g3 gain(gain=2 noise_current=5p)
ry y z 1k
.noise v(y,z) v1 dec 5 1 1meg
)");
}

TEST(XspiceAnalogSources, Messages) {
    expect_message("a1 in o s\n.model s sine", "SINE: Extrapolated frequency limited");
    expect_message("a1 in o s\n.model s sine(cntl_array=[0 1 2])", "SINE: Size of control array");
    expect_message("a1 in o s\n.model s square", "SQUARE: Frequency extrapolation limited");
    expect_message("a1 in o s\n.model s square(freq_array=[0 1 2])",
                   "SQUARE: Size of control array");
    expect_message("a1 in o s\n.model s triangle", "TRIANGLE: Extrapolated Minimum Frequency");
    expect_message("a1 in o s\n.model s triangle(freq_array=[0 1 2])",
                   "TRIANGLE: Size of control array");
    expect_message("a1 in in null o s\n.model s oneshot(cntl_array=[0 1] pw_array=[1u 20u])",
                   "ONESHOT: Extrapolated Pulse-Width");
    expect_message("a1 in in null o s\n.model s oneshot(cntl_array=[0 1 3])",
                   "ONESHOT: Size of control array");
    expect_message("a1 in o s\n.model s s_xfer(num_coeff=[1 2 3] den_coeff=[1 2])",
                   "S_XFER: Numerator coefficient array size");
    expect_message("a1 o s\n.model s pwlts(x_array=[0 1u 10u] y_array=[1 2 3] input_domain=0.5 "
                   "fraction=false)",
                   "PWL: Violation of 50% rule");
    expect_message("a1 in o null s\n.model s delay(delay=-1u)", "Negative delay not allowed");
    expect_message("a1 in o in s\n.model s delay(has_delay_cnt=true delmin=60u delmax=30u)",
                   "max delay smaller than min delay");
    expect_message("a1 in o in s\n.model s delay(has_delay_cnt=true delmin=20u delmax=1m)",
                   "max delay greater than final sim time");
}

// File lookup and the reading of the lines, with the reference. The outputs are
// currents: two voltage outputs would have the one result name i(a1).
TEST(XspiceAnalogSources, FileSourceFiles) {
    const auto deck = [](const std::string& file) {
        return low_control("a1 %i[o p] s\nr3 p 0 1k\n.model s filesource(file=\"" + file +
                           "\" amploffset=[0 0] amplscale=[1m 1m])");
    };
    write_file("Text.txt", "0 1 2\nfoo 2 3\n2u 3 4 junk\n30u 4 5\n1m 1 1\n");
    // The value that is not a number shifts the rows after it: 3m is a time.
    write_file("Value.txt", "0 1 2\n1u 2 abc\n2u 3 4\n3u 4 5\n1m 1 1\n2m 1 1\n3m 1 1\n");
    // Before the first time of the file the output is the second row.
    write_file("late.txt", "20u 1 2\n30u 3 4\n1m 1 1\n");
    const auto warnings = [](const TransientResult& r) {
        std::string all;
        for (const auto& w : r.status.warnings) all += w;
        return all;
    };
    for (const char* name : {"Text.txt", "Value.txt", "late.txt"})
        live::expect_match(deck(temp_dir() + "/" + name), ".tran 5u 50u");
    const std::string card = ".tran 5u 50u\n.end\n";
    EXPECT_NE(warnings(transient(deck(temp_dir() + "/Text.txt") + card)).find("the time values"),
              std::string::npos);
    EXPECT_NE(warnings(transient(deck(temp_dir() + "/Value.txt") + card)).find("the data values"),
              std::string::npos);
    EXPECT_EQ(transient(deck(temp_dir() + "/late.txt") + card).voltage("o").front(), -3.0);

    // Relative to the directory of the deck, then NGSPICE_INPUT_DIR.
    const auto want = transient(deck(temp_dir() + "/Text.txt") + card);
    std::ofstream(temp_dir() + "/rel.cir") << deck("Text.txt") << card;
    Simulator sim;
    auto ckt = sim.load(temp_dir() + "/rel.cir");
    expect_same(std::get<TransientResult>(sim.run(ckt).analysis), want);
    expect_refused(deck("Text.txt") + card, "cannot open file Text.txt");
    ::setenv("NGSPICE_INPUT_DIR", temp_dir().c_str(), 1);
    expect_same(transient(deck("Text.txt") + card), want);
    ::unsetenv("NGSPICE_INPUT_DIR");
    // The case of a quoted name is kept (a default macOS volume ignores it).
    if (!std::ifstream(temp_dir() + "/text.txt")) expect_refused(deck(temp_dir() + "/text.txt") + card, "cannot open file");

    // ngspice 47 reads a null pointer here.
    write_file("short.txt", "0 1 2\n1u 2\n2u 3 4\n");
    expect_refused(deck(temp_dir() + "/short.txt") + card,
                   "short.txt, line 2: a time and 2 data value(s)");
    write_file("separators.txt", " ,,\n0 1 2\n");
    expect_refused(deck(temp_dir() + "/separators.txt") + card, "separators.txt, line 1");
}

// ngspice 47 reads memory it did not initialize after the last row; neospice
// takes it as 0, and starts at the first row again in the next analysis.
TEST(XspiceAnalogSources, FileSourceAfterTheLastRow) {
    write_file("end.txt", "0 1\n10u 2\n20u 3\n");
    const std::string circuit = "end of file\na1 [o] s\n.model s filesource(file=\"" + temp_dir() +
                                "/end.txt\" amploffset=[0] amplscale=[1])\nr1 o 0 1k\n";
    const auto r = transient(circuit + ".tran 1u 40u\n.end\n");
    const auto& v = r.voltage("o");
    for (std::size_t i = 0; i < r.time.size(); ++i) {
        if (r.time[i] <= 20e-6)
            EXPECT_NEAR(v[i], 1.0 + r.time[i] / 10e-6, 1e-9);
        else
            EXPECT_EQ(v[i], 0.0);
    }
    expect_same(transient(circuit + ".tran 1u 40u\n.tran 2u 60u\n.end\n"), r);
}

// One denominator coefficient: no state, a gain. ngspice 47 reads a null
// pointer, so the reference is the model gain.
TEST(XspiceAnalogSources, SXferOfOrderZeroIsAGain) {
    const std::string head = "order 0\nv1 in 0 dc 1 ac 1 sin(0 1 10k)\nr1 in 0 1k\na1 in o s\n";
    const std::string tail = "\nr2 o 0 1k\n.tran 1u 200u\n.end\n";
    const auto a = transient(
        head + ".model s s_xfer(gain=2 in_offset=0.5 num_coeff=[3] den_coeff=[4])" + tail);
    const auto b = transient(head + ".model s gain(gain=1.5 in_offset=0.5)" + tail);
    expect_same(a, b);
}

TEST(XspiceAnalogSources, ParameterArraysThatAreTooShortAreRefused) {
    expect_refused(low_control("a1 in o s\n.model s s_xfer(num_coeff=[3] den_coeff=[1 2 3 4] "
                               "int_ic=[0.1])") + ".tran 1u 10u\n.end\n",
                   "int_ic has 1 value(s) for 3 integrators");
    expect_refused(low_control("a1 o s\n.model s pwlts(x_array=[0 1m 2m 3m] y_array=[0 1])") +
                       ".tran 1u 10u\n.end\n",
                   "y_array has 2 values for the 4 values of x_array");
    expect_refused(low_control("a1 in o null s\n.model s delay(delay=0.2m buffer_size=5)") +
                       ".tran 10u 1m\n.end\n",
                   "buffer_size=5");
}

// A transient after another analysis of the same job is the transient alone.
// ngspice 47 keeps the state of the first analysis (see the models' files).
TEST(XspiceAnalogSources, TransientAfterAnotherAnalysis) {
    const std::string tran = ".tran 5u 200u\n";
    for (const std::string* circuit :
         {&kSXfer, &kSine, &kSquare, &kTriangle, &kOneshot, &kDelay}) {
        SCOPED_TRACE(circuit->substr(0, circuit->find('\n')));
        const auto alone = transient(*circuit + tran + ".end\n");
        expect_same(transient(*circuit + ".op\n" + tran + ".end\n"), alone);
        expect_same(transient(*circuit + ".ac dec 2 1 1k\n" + tran + ".end\n"), alone);
        expect_same(transient(*circuit + tran + ".tran 5u 300u\n.end\n"), alone);
    }
}
