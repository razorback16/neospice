// The coupled lossy lines of ngspice 47 (P element, CPL model) against the
// linked ngspice 47. The time points of a transient must be equal, which
// covers the step limit the lines set and the steps that are taken again.
#include "framework/live_reference.hpp"

#include "core/circuit.hpp"
#include "devices/cpl.hpp"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

// Each comparison runs in a process of its own. CPLdelete (cpldelete.c) frees
// the node tree of the C code but keeps the pointer to it, so a second circuit
// with a CPL device in one process reads freed memory in ngspice 47.
void expect_match(const std::string& circuit, const std::string& analysis,
                  Tolerance tol = {1e-12, 1e-18}) {
    EXPECT_EXIT(
        {
            live::expect_match(circuit, analysis, tol);
            std::fflush(nullptr);
            std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "")
        << circuit.substr(0, circuit.find('\n')) << " / " << analysis;
}

void expect_all(const std::string& circuit, std::initializer_list<const char*> analyses) {
    for (const char* a : analyses) expect_match(circuit, a);
}

template <class Error>
std::string error_of(const std::string& deck) {
    Simulator sim;
    try {
        auto ckt = sim.parse(deck);
        (void)sim.run(ckt);
    } catch (const Error& e) {
        return e.what();
    }
    return {};
}

TransientResult transient(const std::string& deck) {
    Simulator sim;
    auto ckt = sim.parse(deck);
    return std::get<TransientResult>(sim.run(ckt).analysis);
}

// A pulse source that starts at 0 V, so no line carries a DC current when a
// transient starts (StartsFromTheOperatingPoint covers the other case).
const std::string kDrive = "v1 in 0 dc 0 pulse(0 1 1n 0.1n 0.1n 5n 12n)\n"
                           "r1 in a 50\nrl b 0 200\nr2 c 0 50\nrd d 0 100\nc1 b 0 0.1p\n";
const std::string kPair = "p1 a c 0 b d 0 pm\n";
const std::string kModel = ".model pm cpl r=0.2 0 0.2 l=9.13e-9 3.3e-9 9.13e-9 g=0 0 0 "
                           "c=3.65e-13 -9e-14 3.65e-13 length=10\n";
const std::string kLossy = ".model pm cpl\n+r=20 1\n+  18\n+l=9e-9 2e-9 8e-9 g=1e-3 1e-4 2e-3\n"
                           "+c=1e-12 -2e-13 0.9e-12 length=8\n";

} // namespace

// .tran 5n is longer than the delay of the lines, which then limit the step
// to 0.9 times the shortest one.
TEST(Cpl, TwoLines) {
    for (const std::string& model : {kModel, kLossy})
        expect_all("cpl two lines\n" + kDrive + kPair + model,
                   {".op", ".dc v1 -1 2 0.5", ".tran 0.1n 30n", ".tran 10p 30n 0 20p",
                    ".tran 5n 100n", ".options method=gear\n.tran 0.1n 20n",
                    ".temp 80\n.tran 0.1n 20n",
                    ".ic v(a)=0.5 v(b)=0.2 v(c)=-0.1\n.tran 0.1n 20n uic"});
}

// `.param c` does not end or extend the list of the model parameter before c.
TEST(Cpl, ParameterNamedLikeAModelParameter) {
    for (const char* param : {".param r=1", ".param l=1", ".param g=1", ".param c=1n"})
        expect_all("cpl and a parameter name\n" + kDrive + kPair + kModel + param + "\n",
                   {".op", ".tran 0.1n 10n"});
}

// Transfer functions with a pair of conjugate poles.
TEST(Cpl, ConjugatePoles) {
    expect_all("cpl conjugate poles\n" + kDrive + kPair +
                   ".model pm cpl r=20 2 20 l=3e-7 1e-7 3e-7 g=1 0.1 1 c=1e-10 -1e-11 1e-10 "
                   "length=1\n",
               {".op", ".tran 0.1n 20n"});
}

// One line, three lines, a device after another, and nodes at ground or
// shared by both ends.
TEST(Cpl, Dimensions) {
    expect_all("cpl one line\n" + kDrive +
                   "p1 a 0 b 0 pm\n.model pm cpl r=12 l=9e-9 g=0 c=0.5p length=12\n",
               {".op", ".tran 0.1n 30n"});
    expect_all("cpl three lines\n" + kDrive +
                   "rx x 0 50\nry y 0 75\np1 a c x 0 b d y 0 pm\n"
                   ".model pm cpl r=5 0.1 0 6 0.2 7 l=9e-9 3e-9 1e-9 9e-9 3e-9 9e-9 "
                   "g=1e-3 0 0 1e-3 0 2e-3 c=4e-13 -9e-14 -1e-14 4.1e-13 -9e-14 4e-13 length=10\n",
               {".op", ".tran 0.1n 30n"});
    expect_all("cpl in a row\n" + kDrive + kPair +
                   "p2 b d 0 e f 0 pm len=3\nre e 0 60\nrf f 0 70\n" + kLossy,
               {".op", ".tran 0.1n 30n"});
    expect_all("cpl ground\n" + kDrive + "p1 a 0 0 b d 0 pm\n" + kLossy,
               {".op", ".tran 0.1n 30n"});
    expect_all("cpl one node\n" + kDrive + "p1 a c 0 a d 0 pm\n" + kLossy,
               {".op", ".tran 0.1n 30n"});
}

// inpdomod.c and inp2y.c: a TXL model with R/L between 1.6e9 and 1.6e10 is a
// CPL model, and the Y card then a CPL device with one line.
TEST(Cpl, YCard) {
    const std::string model = "\n.model ym txl r=20 l=3e-9 g=1e-3 c=1e-12 length=3\n";
    for (const char* card : {"y1 a 0 b 0 ym", "y1 a 0 b 0 ym length=2", "p1 a 0 b 0 ym len=2"})
        expect_all("txl as cpl\n" + kDrive + card + model, {".op", ".tran 0.1n 20n"});
    Simulator sim;
    auto ckt = sim.parse("txl as cpl\n" + kDrive + "y1 a 0 b 0 ym" + model + ".op\n.end\n");
    EXPECT_NE(dynamic_cast<const CplLine*>(ckt.find_device_ptr("y1")), nullptr);
}

TEST(Cpl, Subcircuit) {
    const std::string circuit = "cpl in a subcircuit\n" + kDrive +
                                "x1 a c b d q\n.subckt q i j o p\np1 i j 0 o p 0 pm\n" + kLossy +
                                ".ends\n";
    expect_all(circuit, {".op", ".tran 0.1n 20n"});
    Simulator sim;
    auto ckt = sim.parse(circuit + ".op\n.end\n");
    const auto* lines = dynamic_cast<const CplLine*>(ckt.find_device_ptr("x1.p1"));
    ASSERT_NE(lines, nullptr);
    EXPECT_EQ(lines->dimension(), 2);
    EXPECT_EQ(ckt.device_info("x1.p1").type, "P");
    const auto op = std::get<DCResult>(sim.run(ckt).analysis);
    EXPECT_TRUE(op.branch_currents.count("i(p.x1.p1#branch1_0)"));
    EXPECT_TRUE(op.branch_currents.count("i(p.x1.p1#branch2_1)"));
}

// devmodtranslate (subckt.c) drops the LEN of a P card in a subcircuit, so 47
// takes the length of the model there. The reference has that length in the
// model.
TEST(Cpl, LengthInSubcircuit) {
    const auto circuit = [](const std::string& card, const std::string& length) {
        return "cpl length in a subcircuit\n" + kDrive +
               "x1 a c b d q\n.subckt q i j o p w=3\np1 i j 0 o p 0 pm " + card +
               "\n.model pm cpl r=20 1 18 l=9e-9 2e-9 8e-9 g=1e-3 1e-4 2e-3 "
               "c=1e-12 -2e-13 0.9e-12 length=" + length + "\n.ends\n";
    };
    expect_match(circuit("", "3"), ".tran 0.1n 20n");
    const auto model = transient(circuit("", "3") + ".tran 0.1n 20n\n.end\n");
    for (const char* card : {"len=3", "len 3"}) {
        const auto r = transient(circuit(card, "8") + ".tran 0.1n 20n\n.end\n");
        EXPECT_EQ(r.time, model.time) << card;
        EXPECT_EQ(r.voltages, model.voltages) << card;
        EXPECT_EQ(r.currents, model.currents) << card;
    }
}

// INP2P reads the length only directly after the model.
TEST(Cpl, CardForms) {
    for (const char* card : {"p1 a c q b d s pm length=3", "p1 a,c,q b,d,s pm len=3",
                             "p1 a c q b d s pm"})
        expect_match(std::string("cpl card ") + card + "\n" + kDrive + card +
                         "\nrq q 0 1\nrs s 0 1\n"
                         ".model pm cpl r=20,1,18 l = 9e-9 2e-9 8e-9 g=1e-3 1e-4 2e-3 7 7 "
                         "c=1e-12 -2e-13 0.9e-12 length=8 cpl\n",
                     ".tran 0.1n 10n");
    // The length as numparam writes it back into the card.
    expect_all("cpl length\n.param w=3\n" + kDrive + "p1 a c 0 b d 0 pm len={w}\n" + kLossy,
               {".op", ".tran 0.1n 20n"});
}

// Bipolar and MOS drivers of the ngspice decks (examples/TransmissionLines).
TEST(Cpl, MosDriver) {
    const std::string circuit =
        "cpl driver\n"
        "m1 0 g d 0 mn w=18u l=0.9u\nm2 vd g d vd mp w=36u l=1u\n"
        "m3 0 e o 0 mn w=18u l=0.9u\nm4 vd e o vd mp w=36u l=1u\n"
        "co o 0 0.05p\nce e 0 0.02p\ncf f 0 0.02p\nrq q 0 50\n"
        "p1 d q 0 e f 0 pm\nvdd vd 0 dc 5\nvs g 0 pulse(5 0 1n 0.2n 0.2n 15.8n 32n)\n"
        ".model mn nmos vto=0.8 kp=48u gamma=0.30 phi=0.55 tox=18000n\n"
        ".model mp pmos vto=-0.8 kp=21u gamma=0.45 phi=0.61 tox=18000n\n" +
        kModel;
    expect_all(circuit, {".op", ".dc vs 0 5 0.5"});
    expect_match(circuit, ".tran 0.2n 47n 0 0.1n", {1e-6, 1e-9});
}

// cplload.c starts the current history of the lines at zero whatever current
// they carry, so with constant sources the 47 transient leaves its own
// operating point. neospice starts it at the operating point.
TEST(Cpl, StartsFromTheOperatingPoint) {
    const auto r = transient("cpl constant sources\nv1 in 0 1\nr1 in a 50\nrl b 0 200\n"
                             "r2 c 0 50\nrd d 0 100\n" + kPair +
                             ".model pm cpl r=20 1 18 l=9e-9 2e-9 8e-9 g=0 0 0 "
                             "c=1e-12 -2e-13 0.9e-12 length=8\n.tran 0.1n 30n\n.end\n");
    for (const char* node : {"v(a)", "v(b)", "v(c)", "v(d)"}) {
        const auto& v = r.voltages.at(node);
        for (double value : v) ASSERT_NEAR(value, v.front(), 1e-11) << node;
    }
}

// cplload.c keeps picoseconds in an int, which overflows after 2.147 ms.
TEST(Cpl, LongRun) {
    const auto r = transient("cpl long run\nv1 in 0 sin(0 1 100)\nr1 in a 50\nrl b 0 200\n"
                             "p1 a 0 b 0 pm\n.model pm cpl r=0 l=1e-3 g=0 c=1e-8 length=50\n"
                             ".tran 10u 6m\n.end\n");
    const auto t = transient("t line\nv1 in 0 sin(0 1 100)\nr1 in a 50\nrl b 0 200\n"
                             "t1 a 0 b 0 z0=316.22776601683796 td=158.11388300841898u\n"
                             ".tran 10u 6m\n.end\n");
    EXPECT_NEAR(r.voltages.at("v(b)").back(), t.voltages.at("v(b)").back(), 2e-3);
    EXPECT_NEAR(r.voltages.at("v(a)").back(), t.voltages.at("v(a)").back(), 2e-3);
}

// The C code keeps its state in static variables and in lists that outlive a
// run. Here every run starts alone: a second one on the same circuit, one
// after an operating point, and runs on other threads give the same result.
TEST(Cpl, RunsAreIndependent) {
    const std::string circuit =
        "cpl runs\n.param len=8\n" + kDrive + "p1 a c 0 b d 0 pm len={len}\n" + kLossy;
    const std::string deck = circuit + ".tran 0.1n 20n\n.end\n";
    const auto first = transient(deck);
    const auto same = [&](const TransientResult& r) {
        EXPECT_EQ(r.time, first.time);
        EXPECT_EQ(r.voltages, first.voltages);
        EXPECT_EQ(r.currents, first.currents);
    };
    Simulator sim;
    auto ckt = sim.parse(deck);
    auto other = sim.parse(circuit + ".tran 0.1n 7n\n.end\n");
    for (int k = 0; k < 2; ++k) {
        same(sim.run_transient(ckt, 0.1e-9, 20e-9));
        (void)sim.run_transient(other, 0.1e-9, 7e-9);
        (void)sim.run_dc(ckt);
    }

    std::vector<SweepPoint> points(8);
    for (std::size_t i = 0; i < points.size(); ++i)
        points[i].parameters["len"] = i % 2 == 0 ? 8.0 : 5.0;
    const auto sweep = sim.run_sweep(deck, points, {.workers = 4});
    ASSERT_EQ(sweep.samples.size(), points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        ASSERT_TRUE(sweep.samples[i].error.empty()) << sweep.samples[i].error;
        const auto& r = std::get<TransientResult>(sweep.samples[i].result->analysis);
        if (i % 2 == 0) same(r);
        else EXPECT_NE(r.voltages, first.voltages);
    }
}

TEST(Cpl, RefusedCards) {
    const auto expect = [](const std::string& text, const std::string& card,
                           const std::string& analysis = ".op") {
        const std::string m = error_of<ParseError>("cpl\nv1 a 0 dc 1 ac 1\nr2 b 0 1k\nr3 c 0 1k\n"
                                                   "r4 d 0 1k\n" + card + "\n" + analysis +
                                                   "\n.end\n");
        EXPECT_NE(m.find(text), std::string::npos) << m;
    };
    const std::string p = "p1 a c 0 b d 0 pm\n.model pm cpl ";
    const std::string r = "r=1 0 1 ", l = "l=9n 2n 9n ", g = "g=0 0 0 ", c = "c=1p -0.2p 1p ";
    expect("series resistance not given", p + l + g + c + "length=1");
    expect("parallel conductance not given", p + r + l + c + "length=1");
    expect("series inductance not given", p + r + g + c + "length=1");
    expect("parallel capacitance not given", p + r + l + g + "length=1");
    expect("length must be given", p + r + l + g + c);
    expect("not positive definite", p + r + l + g + "c=1p 3p 1p length=1");
    expect("POLINT", p + r + l + g + c + "length=0");
    // 47 reads past the end of a short vector.
    expect("2 values", p + "r=1 0 " + l + g + c + "length=1");
    expect("Unable to find definition of model", "p1 a c 0 b d 0 none");
    expect("Unable to find definition of model 2", "p1 a c 0 b d 0 pm m=2\n.model pm cpl r=1");
    expect("incorrect model type", "p1 a c 0 b d 0 rm\n.model rm r");
    expect("model name is not found", "p1 a c 0 b d 0 pm foo\n.model pm cpl r=1");
    expect("temperature expressions on CPL models",
           p + "r={1+temper} 0 1 " + l + g + c + "length=1");
    // 47 has no transfer function between lines that are not coupled at all
    // and stops at the first transient load.
    expect("Forbidden combination", p + r + "l=9n 0 9n g=0 0 0 c=1p 0 1p length=1",
           ".tran 0.1n 1n");
    // Without an AC load the branch equations of the lines are empty in 47:
    // .ac ends with a singular matrix, .noise with a failed assertion and .pz
    // with an input that is shorted.
    const std::string line = p + r + l + g + c + "length=1";
    expect("no small-signal model", line, ".ac dec 1 1k 1meg");
    expect("no small-signal model", line, ".noise v(b) v1 dec 1 1k 1meg");
    expect("no small-signal model", line, ".pz a 0 b 0 vol pz");
}
