// ngspice 47 comparisons for the B3SOIPD device (src/spicelib/devices/bsim3soi_pd,
// BSIMPD 2.2.3), which INPdomodel selects for LEVEL 57. The three B3SOI test files
// (bsim3soipd, bsim3soifd, bsim3soidd) have the same text apart from the device
// table and the cases that only one device has.
//
// inp2m.c binds the fifth, sixth and seventh terminal of an instance by
// position to the fields in the order the b3soi*def.h headers declare them
// (bNodeExt, tempNodeExt, pNodeExt), which is not the order B3SOI*names lists.
// The decks give each of those nodes its own voltage so that a wrong binding
// changes the operating point. The device-internal nodes (m1#body and the
// like) are left out of the reference, as neospice does not report them.
// B3SOI_SHOW_ERROR=1 prints the largest error of every case.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/device.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

struct Dev {
    const char* tag;       // file suffix: pd, fd, dd
    int level;
    NgspiceDeviceType type;
};
const Dev kDev{"pd", 57, NgspiceDeviceType::b3soipd};

const Tolerance kTight{1e-12, 1e-18};

template <typename Map>
void erase_internal(Map& signals) {
    std::erase_if(signals, [](const auto& item) { return item.first.find('#') != std::string::npos; });
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The 47 model card of the device (tests/circuits/b3soi), with the given
// parameters replaced or added. `pmos` selects the PMOS card.
std::string model_card(const Dev& dev, bool pmos, const std::string& name,
                       const std::map<std::string, std::string>& overrides = {}) {
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/b3soi/" + (pmos ? "p" : "n") +
                             dev.tag + ".mod";
    std::ifstream f(path);
    std::string line, body;
    while (std::getline(f, line))
        if (!line.empty() && line[0] == '+') body += " " + line.substr(1);
    std::vector<std::pair<std::string, std::string>> params;
    static const std::regex kv(R"(([A-Za-z0-9_]+)\s*=\s*([-+0-9.eE]+))");
    for (std::sregex_iterator it(body.begin(), body.end(), kv), end; it != end; ++it)
        params.emplace_back(lower((*it)[1]), (*it)[2]);
    for (const auto& [k, v] : overrides) {
        bool found = false;
        for (auto& p : params)
            if (p.first == lower(k)) { p.second = v; found = true; }
        if (!found) params.emplace_back(lower(k), v);
    }
    std::ostringstream os;
    os << ".model " << name << (pmos ? " pmos" : " nmos") << " level=" << dev.level << "\n";
    for (const auto& [k, v] : params) os << "+ " << k << "=" << v << "\n";
    return os.str();
}

// Instance line of the terminals: 4 to 7 nodes after the source. Each extra
// node gets its own source or resistor so that it takes part in the circuit.
struct Wiring {
    const char* name;
    const char* nodes;     // after "m1 d g s e"
    const char* extras;    // circuit lines for the extra nodes
};

const Wiring kWirings[] = {
    {"4node", "", ""},
    {"5node", " n5", "v5 n5 0 0.15\n"},
    {"6node", " n5 n6", "v5 n5 0 0.15\nr6 n6 0 2k\n"},
    {"7node", " n5 n6 n7", "v5 n5 0 0.15\nr6 n6 0 2k\nv7 n7 0 -0.1\n"},
};

std::string nmos_bias(const char* inst_tail, const std::string& model, const Wiring& w) {
    return std::string("b3soi nmos bias\nvd d 0 1.2\nvg g 0 0.9\nvs s 0 0\nve e 0 -0.2\n") +
           w.extras + "m1 d g s e" + w.nodes + " nm w=10u l=0.25u " + inst_tail + "\n" + model;
}

std::string pmos_bias(const char* inst_tail, const std::string& model, const Wiring& w) {
    return std::string("b3soi pmos bias\nvd d 0 -1.2\nvg g 0 -0.9\nvs s 0 0\nve e 0 0.2\n") +
           w.extras + "m1 d g s e" + w.nodes + " pm w=10u l=0.25u " + inst_tail + "\n" + model;
}

// `circuit` is a deck without analysis card and .end; `analysis` is the one .dc,
// .ac, .tran or .noise card (option cards may precede it). Both simulators run
// the deck and every vector of the analysis is compared; transient time points
// must be equal bit for bit.
void expect_op(const Dev& dev, const std::string& circuit);
void expect_dc(const Dev& dev, const std::string& circuit, const std::string& analysis);
void expect_ac(const Dev& dev, const std::string& circuit, const std::string& analysis);
void expect_tran(const Dev& dev, const std::string& circuit, const std::string& analysis);
void expect_noise(const Dev& dev, const std::string& circuit, const std::string& analysis);

// ngspice 47 does not solve the operating point of `circuit` and neither does
// neospice. 47 may end the process on a NaN (controlled_exit), which would
// detach the linked library for every later case, so 47 runs as the CLI here.
void expect_both_fail_op(const std::string& circuit, const std::string& message);

// Floating body and the three body-contact forms, N and P type, the body of
// each at its own voltage.
TEST(B3soiPd, TerminalFormsOperatingPoint) {
    const Dev& dev = kDev;
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        expect_op(dev, nmos_bias("", model_card(dev, false, "nm"), w));
        expect_op(dev, pmos_bias("", model_card(dev, true, "pm"), w));
    }
}


// Output characteristics of both polarities in the four terminal forms.
TEST(B3soiPd, OutputCharacteristicDcSweep) {
    const Dev& dev = kDev;
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        expect_dc(dev, nmos_bias("", model_card(dev, false, "nm"), w), ".dc vd 0 1.5 0.15 vg 0.5 1.1 0.3");
        expect_dc(dev, pmos_bias("", model_card(dev, true, "pm"), w), ".dc vd 0 -1.5 -0.15 vg -0.5 -1.1 -0.3");
    }
}

// Transfer curve at temperatures other than 27 C and a multiplier of three.
TEST(B3soiPd, TemperatureAndMultiplierTransferCurve) {
    const Dev& dev = kDev;
    for (const char* temp : {"0", "85", "125"}) {
        SCOPED_TRACE(temp);
        const Wiring& w = kWirings[0];
        expect_dc(dev, nmos_bias("m=3", model_card(dev, false, "nm"), w), std::string(".temp ") + temp + "\n.dc vg 0 1.5 0.1");
        expect_dc(dev, pmos_bias("m=3", model_card(dev, true, "pm"), w), std::string(".temp ") + temp + "\n.dc vg 0 -1.5 -0.1");
    }
}

// Source and drain series resistance nodes (sheet resistance with NRD, NRS)
// and the junction geometry instance parameters.
TEST(B3soiPd, SeriesResistanceAndJunctionGeometry) {
    const Dev& dev = kDev;
    const auto mod = model_card(dev, false, "nm", {{"rsh", "25"}, {"cjswg", "6e-10"}});
    const char* inst = "nrd=2 nrs=3 ad=4p as=5p pd=6u ps=7u";
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        expect_op(dev, nmos_bias(inst, mod, w));
        expect_dc(dev, nmos_bias(inst, mod, w), ".dc vd 0 1.5 0.25 vg 0.6 1.2 0.3");
        expect_ac(dev, nmos_bias(inst, mod, w), ".ac dec 4 1e5 1e10");
    }
}

// Small-signal admittances, N and P, with the body floating and tied.
TEST(B3soiPd, SmallSignalAc) {
    const Dev& dev = kDev;
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        std::string n = nmos_bias("", model_card(dev, false, "nm"), w);
        n = std::string("b3soi ac n\n") + n.substr(n.find('\n') + 1);
        n.replace(n.find("vg g 0 0.9"), 10, "vg g 0 0.9 ac 1");
        expect_ac(dev, n, ".ac dec 5 1e3 1e11");
        std::string p = pmos_bias("m=2", model_card(dev, true, "pm"), w);
        p.replace(p.find("vd d 0 -1.2"), 11, "vd d 0 -1.2 ac 1");
        expect_ac(dev, p, ".ac dec 5 1e3 1e11");
    }
}

// Transient response of a loaded stage, with the charges of the body and the
// junctions, at 70 C.
TEST(B3soiPd, SwitchingTransient) {
    const Dev& dev = kDev;
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        // B3SOIDD with a floating body and m = 2 at 70 C: 47 stops at the start of the
        // transient ("Timestep too small", t = 1.5e-17), and neospice stops there too.
        const char* m = (dev.level == 56 && w.nodes[0] == '\0') ? "1" : "2";
        const std::string text = std::string("b3soi stage\nvdd vdd 0 1.5\nvg g 0 pulse(0 1.5 1n 0.2n 0.2n 2n 6n)\n"
                                             "ve e 0 0\nrl vdd d 2k\ncl d 0 20f\n") + w.extras +
                                 "m1 d g 0 e" + w.nodes + " nm w=10u l=0.25u m=" + m + "\n" +
                                 model_card(dev, false, "nm");
        expect_tran(dev, text, ".temp 70\n.tran 50p 8n");
    }
}

// Self heating: the temperature node of the shmod 1 models, its thermal
// capacitance in a transient, and an external node for it where the device
// takes one.
TEST(B3soiPd, SelfHeating) {
    const Dev& dev = kDev;
    const auto mod = model_card(dev, false, "nm", {{"shmod", "1"}, {"rth0", "0.015"}, {"cth0", "1e-6"}});
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        expect_op(dev, nmos_bias("", mod, w));
        expect_dc(dev, nmos_bias("", mod, w), ".dc vd 0 1.5 0.25");
        expect_ac(dev, nmos_bias("", mod, w), ".ac dec 3 1e3 1e9");
    }
    const std::string stage = std::string("b3soi selfheat\nvdd vdd 0 1.5\nvg g 0 pulse(0 1.5 1n 0.1n 0.1n 4n 9n)\n"
                                          "ve e 0 0\nrl vdd d 1k\n") +
                              // B3SOIDD's floating body does not start in 47 here ("Timestep too small").
                              (dev.level == 56 ? "v5 n5 0 0.1\nm1 d g 0 e n5" : "m1 d g 0 e") +
                              " nm w=10u l=0.25u rth0=0.02 cth0=2e-9\n" + mod;
    expect_tran(dev, stage, ".tran 50p 9n");
    expect_tran(dev, stage + (dev.level == 56 ? "m2 d g 0 e n5" : "m2 d g 0 e") + " nm w=5u l=0.25u rth0=0 m=2\n", ".tran 50p 9n");
}

// Initial conditions: the ic vector of up to five values and uic.
TEST(B3soiPd, InitialConditionsWithUic) {
    const Dev& dev = kDev;
    for (const char* ic : {"ic=0.8", "ic=0.8,0.9", "ic=0.8,0.9,0.1", "ic=0.8,0.9,0.1,-0.2",
                           "ic=0.8,0.9,0.1,-0.2,0.05"}) {
        SCOPED_TRACE(ic);
        for (const Wiring& w : {kWirings[0], kWirings[3]}) {
            const std::string text = std::string("b3soi uic\nvg g 0 0.9\nvd d 0 0.8\nve e 0 -0.2\nrl d x 5k\ncx x 0 10f\n") +
                                     w.extras + "m1 d g 0 e" + w.nodes + " nm w=10u l=0.25u " + ic + "\n" +
                                     model_card(dev, false, "nm");
            expect_tran(dev, text, ".tran 100p 3n uic");
        }
    }
    // off: the device starts in its off state in the operating point.
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        expect_op(dev, nmos_bias("off", model_card(dev, false, "nm"), w));
        expect_dc(dev, nmos_bias("off", model_card(dev, false, "nm"), w), ".dc vd 0 1.5 0.5");
    }
}

// Mode selectors: mobility, capacitance, noise and body-current model flags.
TEST(B3soiPd, ModelSelectors) {
    const Dev& dev = kDev;
    const Wiring& w = kWirings[0];
    for (const char* mob : {"0", "1", "2", "3"})
        for (const char* cap : {"2", "3"}) {
            SCOPED_TRACE(std::string("mobmod ") + mob + " capmod " + cap);
            const auto n = model_card(dev, false, "nm", {{"mobmod", mob}, {"capmod", cap}});
            expect_dc(dev, nmos_bias("", n, w), ".dc vd 0 1.5 0.25 vg 0.5 1.1 0.3");
            expect_ac(dev, nmos_bias("", n, w), ".ac dec 2 1e6 1e10");
            const auto p = model_card(dev, true, "pm", {{"mobmod", mob}, {"capmod", cap}});
            expect_dc(dev, pmos_bias("", p, w), ".dc vd 0 -1.5 -0.25 vg -0.5 -1.1 -0.3");
        }
}

// Noise at the drain for every noise model, N and P, floating and tied body.
TEST(B3soiPd, Noise) {
    const Dev& dev = kDev;
    for (const char* noimod : {"1", "2", "3", "4"})
        for (const Wiring& w : {kWirings[0], kWirings[3]}) {
            SCOPED_TRACE(std::string("noimod ") + noimod + " " + w.name);
            const std::map<std::string, std::string> ov = {{"noimod", noimod}, {"kf", "1e-26"}, {"af", "1.1"},
                                                           {"noif", "1.5"}, {"rsh", "30"}};
            std::string n = nmos_bias("nrd=1 nrs=1", model_card(dev, false, "nm", ov), w);
            n.replace(n.find("vd d 0 1.2"), 10, "vdd dd 0 1.2\nrl dd d 3k");
            n.replace(n.find("vg g 0 0.9"), 10, "vg g 0 0.9 ac 1");
            expect_noise(dev, n, ".noise v(d) vg dec 4 10 1e9");
            std::string p = pmos_bias("m=2", model_card(dev, true, "pm", ov), w);
            p.replace(p.find("vd d 0 -1.2"), 11, "vdd dd 0 -1.2\nrl dd d 3k");
            p.replace(p.find("vg g 0 -0.9"), 11, "vg g 0 -0.9 ac 1");
            expect_noise(dev, p, ".noise v(d) vg dec 4 10 1e9");
        }
}

// rbody and rbsh both zero is an ideal body tie; otherwise the device adds a
// body node and a body resistor. B3SOIFD has no body resistor current (Ibp is
// 0 in b3soifdld.c), which leaves that node floating: 47 ends on a NaN
// ("YOU TURKEY"), and neospice reports the operating point as not converged.
TEST(B3soiPd, BodyContactModelWithRbody) {
    const Dev& dev = kDev;
    // B3SOIDD with a body resistor takes tens of seconds and millions of
    // iterations to settle in 47 (rbsh > 0 does not settle: its last digits
    // depend on where the iteration stops), so one such operating point stands
    // for it.
    if (dev.level == 56) {
        expect_op(dev, nmos_bias("nrb=2", model_card(dev, false, "nm", {{"rbody", "10"}}), kWirings[1]));
    }
    for (const char* rb : {"0", "10", "1e3"})
        for (const char* rbsh : {"0", "5"}) {
            if (dev.level == 56 && (std::string(rb) != "0" || std::string(rbsh) != "0")) continue;
            SCOPED_TRACE(std::string("rbody ") + rb + " rbsh " + rbsh);
            const auto mod = model_card(dev, false, "nm", {{"rbody", rb}, {"rbsh", rbsh}});
            const bool ideal = std::string(rb) == "0" && std::string(rbsh) == "0";
            for (const Wiring& w : {kWirings[1], kWirings[2], kWirings[3]}) {
                SCOPED_TRACE(w.name);
                const char* frbody = dev.level == 57 ? "nrb=2 frbody=0.8" : "nrb=2";
                if (dev.level == 55 && !ideal) {
                    expect_both_fail_op(nmos_bias("nrb=2", mod, w), "YOU TURKEY");
                    continue;
                }
                expect_op(dev, nmos_bias("nrb=2", mod, w));
                expect_dc(dev, nmos_bias(frbody, mod, w), ".dc vg 0.3 1.2 0.3");
            }
        }
}

// .dc over the temperature: the model is prepared again at every point.
TEST(B3soiPd, TemperatureSweep) {
    const Dev& dev = kDev;
    expect_dc(dev, nmos_bias("", model_card(dev, false, "nm"), kWirings[0]), ".dc temp 0 100 25");
    expect_dc(dev, pmos_bias("m=2", model_card(dev, true, "pm"), kWirings[3]), ".dc temp 0 100 25");
}

// An instance parameter on the .model line is the default of every instance
// of the model (inpgmod.c); the instance line overrides it.
TEST(B3soiPd, InstanceParametersOnTheModelLine) {
    const Dev& dev = kDev;
    std::map<std::string, std::string> params = {{"nrb", "3"}, {"rsh", "20"}, {"nrd", "2"}, {"nrs", "1"}};
    if (dev.level == 57) params["frbody"] = "0.6";   // an instance parameter of B3SOIPD only
    const auto mod = model_card(dev, false, "nm", params);
    for (const Wiring& w : {kWirings[1], kWirings[3]}) {
        SCOPED_TRACE(w.name);
        expect_op(dev, nmos_bias("", mod, w));
        expect_dc(dev, nmos_bias("nrd=4 nrb=1", mod, w), ".dc vg 0.4 1.2 0.4");
    }
}

// The instance parameters of b3soi*ask.c: currents and conductances are
// reported times m, rth0 divided by it, cth0 times it.
TEST(B3soiPd, QueriesScaleWithTheMultiplier) {
    const Dev& dev = kDev;
    Simulator sim;
    const auto run = [&](const char* m) {
        auto ckt = sim.parse(std::string("query\nvd d 0 1.0\nvg g 0 0.9\nve e 0 0\nv5 n5 0 0\nr6 n6 0 1k\nv7 n7 0 0\n"
                                         "m1 d g 0 e n5 n6 n7 nm w=10u l=0.25u rth0=0.03 cth0=1e-7 m=") + m + "\n" +
                             model_card(dev, false, "nm") + ".tran 1p 5p\n.end\n");
        sim.run(ckt);
        return ckt;
    };
    auto c3 = run("3");
    auto c1 = run("1");
    const Device* m1 = c3.devices().front().get();
    const Device* m2 = c1.devices().front().get();
    for (const auto& d : c3.devices()) if (d->name() == "m1") m1 = d.get();
    for (const auto& d : c1.devices()) if (d->name() == "m1") m2 = d.get();
    for (const char* key : {"ids", "gm", "gds", "cth0"}) {
        SCOPED_TRACE(key);
        ASSERT_TRUE(m1->query_param(key).has_value());
        ASSERT_NE(*m2->query_param(key), 0.0);
        EXPECT_NEAR(*m1->query_param(key) / *m2->query_param(key), 3.0, 1e-6);
    }
    for (const char* key : {"vth", "vdsat", "w", "l", "vgs"})
        EXPECT_NEAR(*m1->query_param(key), *m2->query_param(key), 1e-9 * std::fabs(*m2->query_param(key))) << key;
    // b3soidd ask.c has no case for m.
    const auto m_value = m1->query_param("m");
    EXPECT_EQ(m_value.has_value(), dev.level != 56);
    if (m_value) EXPECT_EQ(*m_value, 3.0);
    EXPECT_FALSE(m1->query_param("mult_i").has_value());
    EXPECT_NEAR(*m1->query_param("rth0") / *m2->query_param("rth0"), 1.0 / 3.0, 1e-12);
}

// A deck file that is removed with the object.
struct Deck {
    std::string path;
    ~Deck() { std::remove(path.c_str()); }
};

Deck write_deck(const std::string& circuit, const std::string& analysis, const char* suffix) {
    static int serial = 0;
    Deck deck;
    deck.path = ::testing::TempDir() + "/neospice_b3soi_" + suffix + std::to_string(::getpid()) + "_" +
                std::to_string(serial++) + ".cir";
    std::ofstream f(deck.path);
    f << circuit;
    if (circuit.back() != '\n') f << '\n';
    f << analysis << "\n.end\n";
    return deck;
}

// Every M instance of the deck is the device under test, in its 47 slot.
void expect_devices(const Dev& dev, Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices())
        if (d->name()[0] == 'm') {
            EXPECT_EQ(d->ngspice_device_type(), dev.type) << d->name();
            ++count;
        }
    EXPECT_GT(count, 0);
}

void expect_passed(const std::string& title, const CompareResult& cmp) {
    EXPECT_TRUE(cmp.passed) << title << ": " << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
    if (std::getenv("B3SOI_SHOW_ERROR")) {
        double abs_err = 0, norm_err = 0;
        for (const auto& sig : cmp.signals) {
            abs_err = std::max(abs_err, sig.max_absolute_error);
            norm_err = std::max(norm_err, sig.max_normalized_error);
        }
        std::fprintf(stderr, "B3SOI_ERROR|%s|%d signals|abs %.3e|normalized %.3e\n", title.c_str(),
                     static_cast<int>(cmp.signals.size()), abs_err, norm_err);
    }
}

void expect_op(const Dev& dev, const std::string& circuit) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / .op";
    SCOPED_TRACE(title);
    const Deck deck = write_deck(circuit, ".op", "op_");
    NgspiceRunner ngspice;
    Simulator sim;
    try {
        auto ckt = sim.load(deck.path);
        expect_devices(dev, ckt);
        auto expected = ngspice.run_dc(deck.path);
        ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
        erase_internal(expected.node_voltages);
        erase_internal(expected.branch_currents);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<DCResult>(run.analysis));
        const auto cmp = compare_dc(expected, std::get<DCResult>(run.analysis), kTight);
        expect_passed(title, cmp);
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(), cmp.signals.size());
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}

void expect_dc(const Dev& dev, const std::string& circuit, const std::string& analysis) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    const Deck deck = write_deck(circuit, analysis, "dc_");
    NgspiceRunner ngspice;
    Simulator sim;
    try {
        auto ckt = sim.load(deck.path);
        expect_devices(dev, ckt);
        auto expected = ngspice.run_dc_sweep(deck.path);
        ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
        erase_internal(expected.voltages);
        erase_internal(expected.currents);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
        expect_passed(title, compare_dc_sweep(expected, std::get<DCSweepResult>(run.analysis), kTight));
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}

void expect_ac(const Dev& dev, const std::string& circuit, const std::string& analysis) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    const Deck deck = write_deck(circuit, analysis, "ac_");
    NgspiceRunner ngspice;
    Simulator sim;
    try {
        auto ckt = sim.load(deck.path);
        expect_devices(dev, ckt);
        auto expected = ngspice.run_ac(deck.path);
        ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
        erase_internal(expected.voltages);
        erase_internal(expected.currents);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
        expect_passed(title, compare_ac(expected, std::get<ACResult>(run.analysis), kTight));
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}

void expect_tran(const Dev& dev, const std::string& circuit, const std::string& analysis) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    const Deck deck = write_deck(circuit, analysis, "tran_");
    NgspiceRunner ngspice;
    Simulator sim;
    try {
        auto ckt = sim.load(deck.path);
        expect_devices(dev, ckt);
        auto expected = ngspice.run_transient(deck.path);
        ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
        erase_internal(expected.voltages);
        erase_internal(expected.currents);
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
        const auto& actual = std::get<TransientResult>(run.analysis);
        ASSERT_EQ(actual.time, expected.time);
        expect_passed(title, compare_transient(expected, actual, kTight));
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}

void expect_noise(const Dev& dev, const std::string& circuit, const std::string& analysis) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    const Deck deck = write_deck(circuit, analysis, "noise_");
    NgspiceRunner ngspice;
    Simulator sim;
    try {
        auto ckt = sim.load(deck.path);
        expect_devices(dev, ckt);
        const auto expected = ngspice.run_noise(deck.path);
        ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
        const auto run = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
        expect_passed(title, compare_noise(expected, std::get<NoiseResult>(run.analysis), kTight));
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}

void expect_both_fail_op(const std::string& circuit, const std::string& message) {
    SCOPED_TRACE(circuit.substr(0, circuit.find('\n')));
    const Deck deck = write_deck(circuit, ".op", "fail_");
    std::string out;
    if (FILE* pipe = popen(("ngspice -b " + deck.path + " 2>&1").c_str(), "r")) {
        char buffer[512];
        while (std::fgets(buffer, sizeof buffer, pipe)) out += buffer;
        pclose(pipe);
    }
    EXPECT_NE(out.find(message), std::string::npos) << "ngspice 47 output:\n" << out;
    EXPECT_EQ(out.find("Node                                  Voltage"), std::string::npos) << out;
    Simulator sim;
    bool solved = true;
    try {
        auto ckt = sim.load(deck.path);
        solved = sim.run_dc(ckt).status.converged;
    } catch (const std::exception&) {
        solved = false;
    }
    EXPECT_FALSE(solved) << "neospice solved a circuit ngspice 47 cannot";
}

}  // namespace
