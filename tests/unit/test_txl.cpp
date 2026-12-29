// The lossy transmission line of ngspice 47 (Y element, TXL model) against
// the linked ngspice 47. The time points of a transient must be equal, which
// covers the step limit the line sets and the steps that are taken again.
#include "framework/live_reference.hpp"

#include "core/circuit.hpp"
#include "devices/txl.hpp"

#include <cmath>
#include <initializer_list>
#include <string>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

void expect_all(const std::string& circuit, std::initializer_list<const char*> analyses) {
    for (const char* a : analyses) live::expect_match(circuit, a);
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
                           "r1 in a 50\nrl b 0 200\nc1 b 0 0.1p\n";
const std::string kLossy = ".model ym txl r=12.45 l=8.972e-9 g=0 c=0.468e-12 length=16\n";

} // namespace

// Pade approximation with real poles. .tran 5n is longer than the delay of
// the line, which then limits the step to 0.9 times its delay.
TEST(Txl, LossyLine) {
    expect_all("txl lossy\n" + kDrive + "y1 a 0 b 0 ym\n" + kLossy,
               {".op", ".dc v1 -1 2 0.5", ".tran 0.1n 30n", ".tran 10p 30n 0 20p",
                ".tran 5n 100n", ".options method=gear\n.tran 0.1n 20n",
                ".temp 80\n.tran 0.1n 20n", ".ic v(a)=0.5 v(b)=0.2\n.tran 0.1n 20n uic"});
}

// R/L below 5e5 and G below 0.01: ReadTxL takes the line as lossless.
TEST(Txl, LosslessLine) {
    expect_all("txl lossless\n" + kDrive +
                   "y1 a 0 b 0 ym\n.model ym txl r=0.001 l=9e-9 g=0 c=0.4e-12 length=10\n",
               {".op", ".dc v1 -1 2 0.5", ".tran 0.1n 30n", ".tran 10p 30n 0 20p",
                ".tran 5n 100n", ".ic v(a)=0.5 v(b)=0.2\n.tran 0.1n 20n uic"});
}

// Shunt conductance, LEN on the card, two lines in a row, a line with both
// ends on one node, and a propagation function with conjugate poles.
TEST(Txl, LineVariants) {
    expect_all("txl two lines\n" + kDrive +
                   "y1 a 0 b 0 ym len=8\ny2 b 0 c 0 ym\nrc c 0 75\n"
                   ".model ym txl r=13 l=9e-9 g=1e-3 c=0.468e-12 length=5\n",
               {".op", ".dc v1 0 1 1", ".tran 0.1n 30n"});
    expect_all("txl one node\n" + kDrive +
                   "y1 a 0 a 0 ym\nr2 a b 10\n.model ym txl r=12 l=9e-9 g=0 c=0.4e-12 length=10\n",
               {".op", ".tran 0.1n 30n"});
    expect_all("txl conjugate poles\n" + kDrive +
                   "y1 a 0 b 0 ym\n.model ym txl r=20 l=3e-7 g=1 c=1e-10 length=1\n",
               {".op", ".tran 0.1n 5n"});
}

TEST(Txl, Subcircuit) {
    const std::string circuit =
        "txl in subcircuits\n" + kDrive +
        "x1 a b q params: w=4\n"
        ".subckt q i o w=2\ny1 i 0 m 0 ym len={w}\nx2 m o r\n"
        ".model ym txl r=12 l=9e-9 g=0 c=0.4p length=2\n.ends\n"
        ".subckt r i o\ny1 i 0 o 0 ym\n.model ym txl r=1 l=9e-9 g=0 c=0.8p length=2\n.ends\n";
    expect_all(circuit, {".op", ".tran 0.1n 20n"});
    Simulator sim;
    auto ckt = sim.parse(circuit + ".op\n.end\n");
    const auto* line = dynamic_cast<const TxlLine*>(ckt.find_device_ptr("x1.y1"));
    ASSERT_NE(line, nullptr);
    EXPECT_EQ(line->length(), 4.0);
    EXPECT_EQ(ckt.device_info("x1.y1").type, "Y");
    const auto op = std::get<DCResult>(sim.run(ckt).analysis);
    EXPECT_TRUE(op.branch_currents.count("i(y.x1.y1#branch1)"));
    EXPECT_TRUE(op.branch_currents.count("i(y.x1.x2.y1#branch2)"));
}

// The MOS inverter decks of ngspice (examples/TransmissionLines), with the
// nonlinear load that makes every step take several iterations.
TEST(Txl, MosDriver) {
    expect_all("txl driver\n"
               "m5 0 g d 0 mn w=18u l=0.9u\nm6 vd g d vd mp w=36u l=1u\n"
               "cn2 d 0 0.025398e-12\ncn3 e 0 0.007398e-12\ny1 d 0 e 0 ym\n"
               "vdd vd 0 dc 5\nvs g 0 pulse(0 5 15.9n 0.2n 0.2n 15.8n 32n)\n"
               ".model mn nmos vto=0.8 kp=48u gamma=0.30 phi=0.55 lambda=0 cgso=0 cgdo=0 cj=0 "
               "cjsw=0 tox=18000n ld=0\n"
               ".model mp pmos vto=-0.8 kp=21u gamma=0.45 phi=0.61 lambda=0 cgso=0 cgdo=0 cj=0 "
               "cjsw=0 tox=18000n ld=0\n" +
                   kLossy,
               {".op", ".dc vs 0 5 0.5"});
    live::expect_match("txl driver from rest\n"
                       "m5 0 g d 0 mn w=18u l=0.9u\nm6 vd g d vd mp w=36u l=1u\n"
                       "cn2 d 0 0.025398e-12\ncn3 e 0 0.007398e-12\ny1 d 0 e 0 ym\n"
                       "vdd vd 0 dc 5\nvs g 0 pulse(5 0 1n 0.2n 0.2n 15.8n 32n)\n"
                       ".model mn nmos vto=0.8 kp=48u gamma=0.30 phi=0.55 tox=18000n\n"
                       ".model mp pmos vto=-0.8 kp=21u gamma=0.45 phi=0.61 tox=18000n\n" +
                           kLossy,
                       ".tran 0.2n 47n 0 0.1n", {1e-6, 1e-9});
}

// inpdomod.c and inp2y.c: a line with R/L above 1.6e10 becomes three pi
// sections. ngspice 47 gives each resistor 3/(R*length) instead of
// R*length/3, so the reference here is the written-out network.
TEST(Txl, HighResistanceLineBecomesPiSections) {
    const std::string drive = "v1 in 0 dc 1 ac 1 pulse(0 1 1n 0.1n 0.1n 5n 12n)\n"
                              "r1 in a 50\nrl b g 200\nrg g 0 5\n";
    const std::string sections =
        "txl pi sections\n" + drive +
        "ra a txlnd1y1 300\nrb txlnd1y1 txlnd2y1 300\nrc txlnd2y1 b 300\n"
        "ca a g 0.25p\ncb txlnd1y1 g 0.5p\ncc txlnd2y1 g 0.5p\ncd b g 0.25p\n";
    expect_all(sections, {".op", ".tran 0.1n 20n", ".ac dec 5 1meg 1g"});
    const std::string line = "txl high resistance\n" + drive +
                             "y1 a g b 0 ym\n.model ym txl r=450 l=1e-9 g=0 c=0.75p length=2\n";
    const auto expected = transient(sections + ".tran 0.1n 20n\n.end\n");
    const auto actual = transient(line + ".tran 0.1n 20n\n.end\n");
    ASSERT_EQ(actual.time, expected.time);
    for (const char* node : {"v(a)", "v(b)", "v(txlnd1y1)", "v(txlnd2y1)", "v(g)"})
        EXPECT_EQ(actual.voltages.at(node), expected.voltages.at(node)) << node;
}

// txlload.c starts the current history of a line at zero whatever current it
// carries, so with constant sources the 47 transient leaves its own operating
// point (v(b) falls from 0.445 V to 0.228 V). neospice starts it at the
// operating point.
TEST(Txl, StartsFromTheOperatingPoint) {
    const auto held = [](const std::string& model, double tolerance) {
        const auto r = transient("txl constant sources\nv1 in 0 1\nr1 in a 50\nrl b 0 200\n"
                                 "y1 a 0 b 0 ym\n" + model + ".tran 0.1n 30n\n.end\n");
        for (const char* node : {"v(a)", "v(b)"}) {
            const auto& v = r.voltages.at(node);
            for (double value : v) ASSERT_NEAR(value, v.front(), tolerance) << node;
        }
    };
    held(kLossy, 3e-4);
    held(".model ym txl r=0.001 l=3e-7 g=0 c=1e-10 length=1\n", 1e-5);
}

// txlload.c keeps picoseconds in an int, which overflows after 2.147 ms.
TEST(Txl, LongRun) {
    const auto r = transient("txl long run\nv1 in 0 sin(0 1 100)\nr1 in a 50\nrl b 0 200\n"
                             "y1 a 0 b 0 ym\n.model ym txl r=0 l=1e-3 g=0 c=1e-8 length=50\n"
                             ".tran 10u 6m\n.end\n");
    const auto t = transient("t line\nv1 in 0 sin(0 1 100)\nr1 in a 50\nrl b 0 200\n"
                             "t1 a 0 b 0 z0=316.22776601683796 td=158.11388300841898u\n"
                             ".tran 10u 6m\n.end\n");
    EXPECT_NEAR(r.voltages.at("v(b)").back(), t.voltages.at("v(b)").back(), 2e-3);
    EXPECT_NEAR(r.voltages.at("v(a)").back(), t.voltages.at("v(a)").back(), 2e-3);
}

// OPtran has a step limit of its own; the transient that starts from it keeps
// the limit of its .tran card, and the history of the line starts again.
TEST(Txl, TransientAfterOptran) {
    const std::string circuit = "txl after optran\n" + kDrive + "y1 a 0 b 0 ym\n" + kLossy;
    const auto plain = transient(circuit + ".tran 0.1n 20n\n.end\n");
    const auto optran = transient(circuit + ".options noopiter gminsteps=0 srcsteps=0\n"
                                            ".tran 0.1n 20n\n.end\n");
    EXPECT_EQ(optran.time, plain.time);
    EXPECT_EQ(optran.voltages, plain.voltages);
}

// The C code keeps its state in static variables and in lists that outlive a
// run. Here every run starts alone: a second one on the same circuit, one
// after an operating point, and runs on other threads give the same result.
TEST(Txl, RunsAreIndependent) {
    const std::string circuit = "txl runs\n.param len=16\n" + kDrive +
                                "y1 a 0 b 0 ym len={len}\n" + kLossy;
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
        points[i].parameters["len"] = i % 2 == 0 ? 16.0 : 9.0;
    const auto sweep = sim.run_sweep(deck, points, {.workers = 4});
    ASSERT_EQ(sweep.samples.size(), points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        ASSERT_TRUE(sweep.samples[i].error.empty()) << sweep.samples[i].error;
        const auto& r = std::get<TransientResult>(sweep.samples[i].result->analysis);
        if (i % 2 == 0) same(r);
        else EXPECT_NE(r.voltages, first.voltages);
    }
}

// INP2Y reads LEN only directly after the model and ignores other fields.
TEST(Txl, CardForms) {
    for (const char* card : {"ym len=3 m=2", "ym length=3", "ym m=2 len=3", "ym len 3"})
        live::expect_match(std::string("txl card ") + card + "\n" + kDrive + "y1 a q b s " + card +
                               "\nrq q 0 1\nrs s 0 1\n"
                               ".model ym txl r=10 l=1e-8 g=0 c=1e-12 length=1 txl\n",
                           ".tran 0.1n 10n");
    // The length as numparam writes it back into the card.
    expect_all("txl length\n.param w=3\n" + kDrive + "y1 a 0 b 0 ym len={w}\n" + kLossy,
               {".op", ".tran 0.1n 20n"});
}

TEST(Txl, RefusedCards) {
    const auto message = [](const std::string& card, const std::string& analysis = ".op") {
        return error_of<ParseError>("txl\nv1 a 0 dc 1 ac 1\n" + card + "\nr2 b 0 1k\n" + analysis +
                                    "\n.end\n");
    };
    const auto expect = [&](const std::string& text, const std::string& card,
                            const std::string& analysis = ".op") {
        const std::string m = message(card, analysis);
        EXPECT_NE(m.find(text), std::string::npos) << m;
    };
    const std::string y = "y1 a 0 b 0 ym\n.model ym txl ";
    expect("series resistance not given", y + "l=1e-8 g=0 c=1p length=1");
    expect("parallel conductance not given", y + "r=1 l=1e-8 c=1p length=1");
    expect("series inductance not given", y + "r=1 g=0 c=1p length=1");
    expect("parallel capacitance not given", y + "r=1 l=1e-8 g=0 length=1");
    expect("length must be given", y + "r=1 l=1e-8 g=0 c=1p");
    expect("zero length", y + "r=1 l=1e-8 g=0 c=1p length=0");
    expect("Unable to find definition of model", "y1 a 0 b 0 none");
    expect("incorrect model type", "y1 a 0 b 0 rm\n.model rm r");
    expect("model name is not found", "y1 a 0 b 0");
    expect("temperature expressions on TXL models",
           y + "r={1+temper} l=1e-8 g=0 c=1p length=1");
    // 47 loads its transient companion model into the AC matrix, and the
    // operating point into the right-hand side: v(b) is then not zero in a
    // circuit without an AC source.
    const std::string line = y + "r=1 l=1e-8 g=0 c=1p length=1";
    expect("no small-signal model", line, ".ac dec 1 1k 1meg");
    expect("no small-signal model", line, ".noise v(b) v1 dec 1 1k 1meg");
    expect("no small-signal model", line, ".pz a 0 b 0 vol pz");
}
