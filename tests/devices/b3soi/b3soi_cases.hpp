// ngspice 47 comparisons for the three older SOI devices: B3SOIPD (LEVEL 57,
// BSIMPD 2.2.3), B3SOIFD (LEVEL 55, BSIMFD 2.1) and B3SOIDD (LEVEL 56,
// BSIMDD 2.1). Each case runs one deck through neospice and the linked
// ngspice 47 library with b3soi_live.hpp.
//
// inp2m.c binds the fifth, sixth and seventh terminal of an instance by
// position to the fields in the order the b3soi*def.h headers declare them
// (bNodeExt, tempNodeExt, pNodeExt), which is not the order B3SOI*names lists.
// The decks give each of those nodes its own voltage so that a wrong binding
// changes the operating point.
#pragma once
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/b3soi/b3soi_live.hpp"

#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;

namespace b3soi_cases {

struct Dev {
    const char* tag;       // file suffix: pd, fd, dd
    int level;
    NgspiceDeviceType type;
};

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

class B3soiCompare : public ::testing::TestWithParam<Dev> {
protected:
    void match(const std::string& circuit, const std::string& analysis, Tolerance tol = {1e-12, 1e-18}) {
        b3soi::expect_match(circuit, analysis, GetParam().type, tol);
    }

    std::string nmos_bias(const char* inst_tail, const std::string& model, const Wiring& w,
                          const char* node_extra = "") {
        return std::string("b3soi nmos bias\nvd d 0 1.2\nvg g 0 0.9\nvs s 0 0\nve e 0 -0.2\n") +
               w.extras + node_extra + "m1 d g s e" + w.nodes + " nm w=10u l=0.25u " +
               inst_tail + "\n" + model;
    }
    std::string pmos_bias(const char* inst_tail, const std::string& model, const Wiring& w) {
        return std::string("b3soi pmos bias\nvd d 0 -1.2\nvg g 0 -0.9\nvs s 0 0\nve e 0 0.2\n") +
               w.extras + "m1 d g s e" + w.nodes + " pm w=10u l=0.25u " + inst_tail + "\n" + model;
    }
};

}  // namespace b3soi_cases

using b3soi_cases::B3soiCompare;
using b3soi_cases::Dev;
using b3soi_cases::kWirings;
using b3soi_cases::model_card;
using b3soi_cases::Wiring;

// Floating body and the three body-contact forms, N and P type, the body of
// each at its own voltage.
TEST_P(B3soiCompare, TerminalFormsOperatingPoint) {
    const Dev& dev = GetParam();
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        match(nmos_bias("", model_card(dev, false, "nm"), w), ".op");
        match(pmos_bias("", model_card(dev, true, "pm"), w), ".op");
    }
}


// Output characteristics of both polarities in the four terminal forms.
TEST_P(B3soiCompare, OutputCharacteristicDcSweep) {
    const Dev& dev = GetParam();
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        match(nmos_bias("", model_card(dev, false, "nm"), w), ".dc vd 0 1.5 0.15 vg 0.5 1.1 0.3");
        match(pmos_bias("", model_card(dev, true, "pm"), w), ".dc vd 0 -1.5 -0.15 vg -0.5 -1.1 -0.3");
    }
}

// Transfer curve at temperatures other than 27 C and a multiplier of three.
TEST_P(B3soiCompare, TemperatureAndMultiplierTransferCurve) {
    const Dev& dev = GetParam();
    for (const char* temp : {"0", "85", "125"}) {
        SCOPED_TRACE(temp);
        const Wiring& w = kWirings[0];
        match(nmos_bias("m=3", model_card(dev, false, "nm"), w), std::string(".temp ") + temp + "\n.dc vg 0 1.5 0.1");
        match(pmos_bias("m=3", model_card(dev, true, "pm"), w), std::string(".temp ") + temp + "\n.dc vg 0 -1.5 -0.1");
    }
}

// Source and drain series resistance nodes (sheet resistance with NRD, NRS)
// and the junction geometry instance parameters.
TEST_P(B3soiCompare, SeriesResistanceAndJunctionGeometry) {
    const Dev& dev = GetParam();
    const auto mod = model_card(dev, false, "nm", {{"rsh", "25"}, {"cjswg", "6e-10"}});
    const char* inst = "nrd=2 nrs=3 ad=4p as=5p pd=6u ps=7u";
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        match(nmos_bias(inst, mod, w), ".op");
        match(nmos_bias(inst, mod, w), ".dc vd 0 1.5 0.25 vg 0.6 1.2 0.3");
        match(nmos_bias(inst, mod, w), ".ac dec 4 1e5 1e10");
    }
}

// Small-signal admittances, N and P, with the body floating and tied.
TEST_P(B3soiCompare, SmallSignalAc) {
    const Dev& dev = GetParam();
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        std::string n = nmos_bias("", model_card(dev, false, "nm"), w);
        n = std::string("b3soi ac n\n") + n.substr(n.find('\n') + 1);
        n.replace(n.find("vg g 0 0.9"), 10, "vg g 0 0.9 ac 1");
        match(n, ".ac dec 5 1e3 1e11");
        std::string p = pmos_bias("m=2", model_card(dev, true, "pm"), w);
        p.replace(p.find("vd d 0 -1.2"), 11, "vd d 0 -1.2 ac 1");
        match(p, ".ac dec 5 1e3 1e11");
    }
}

// Transient response of a loaded stage, with the charges of the body and the
// junctions, at 70 C.
TEST_P(B3soiCompare, SwitchingTransient) {
    const Dev& dev = GetParam();
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        const std::string text = std::string("b3soi stage\nvdd vdd 0 1.5\nvg g 0 pulse(0 1.5 1n 0.2n 0.2n 2n 6n)\n"
                                             "ve e 0 0\nrl vdd d 2k\ncl d 0 20f\n") + w.extras +
                                 "m1 d g 0 e" + w.nodes + " nm w=10u l=0.25u m=2\n" +
                                 model_card(dev, false, "nm");
        match(text, ".temp 70\n.tran 50p 8n", {1e-9, 1e-15});
    }
}

// Self heating: the temperature node of the shmod 1 models, its thermal
// capacitance in a transient, and an external node for it where the device
// takes one.
TEST_P(B3soiCompare, SelfHeating) {
    const Dev& dev = GetParam();
    const auto mod = model_card(dev, false, "nm", {{"shmod", "1"}, {"rth0", "0.015"}, {"cth0", "1e-6"}});
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        match(nmos_bias("", mod, w), ".op");
        match(nmos_bias("", mod, w), ".dc vd 0 1.5 0.25");
        match(nmos_bias("", mod, w), ".ac dec 3 1e3 1e9");
    }
    const std::string stage = std::string("b3soi selfheat\nvdd vdd 0 1.5\nvg g 0 pulse(0 1.5 1n 0.1n 0.1n 4n 9n)\n"
                                          "ve e 0 0\nrl vdd d 1k\nm1 d g 0 e nm w=10u l=0.25u rth0=0.02 cth0=2e-9\n") +
                              mod;
    match(stage, ".tran 50p 9n", {1e-9, 1e-15});
    match(stage + "m2 d g 0 e nm w=5u l=0.25u rth0=0 m=2\n", ".tran 50p 9n", {1e-9, 1e-15});
}

// Initial conditions: the ic vector of up to five values and uic.
TEST_P(B3soiCompare, InitialConditionsWithUic) {
    const Dev& dev = GetParam();
    for (const char* ic : {"ic=0.8", "ic=0.8,0.9", "ic=0.8,0.9,0.1", "ic=0.8,0.9,0.1,-0.2",
                           "ic=0.8,0.9,0.1,-0.2,0.05"}) {
        SCOPED_TRACE(ic);
        for (const Wiring& w : {kWirings[0], kWirings[3]}) {
            const std::string text = std::string("b3soi uic\nvg g 0 0.9\nvd d 0 0.8\nve e 0 -0.2\nrl d x 5k\ncx x 0 10f\n") +
                                     w.extras + "m1 d g 0 e" + w.nodes + " nm w=10u l=0.25u " + ic + "\n" +
                                     model_card(dev, false, "nm");
            match(text, ".tran 100p 3n uic", {1e-9, 1e-15});
        }
    }
    // off: the device starts in its off state in the operating point.
    for (const Wiring& w : kWirings) {
        SCOPED_TRACE(w.name);
        match(nmos_bias("off", model_card(dev, false, "nm"), w), ".op");
        match(nmos_bias("off", model_card(dev, false, "nm"), w), ".dc vd 0 1.5 0.5");
    }
}

// Mode selectors: mobility, capacitance, noise and body-current model flags.
TEST_P(B3soiCompare, ModelSelectors) {
    const Dev& dev = GetParam();
    const Wiring& w = kWirings[0];
    for (const char* mob : {"0", "1", "2", "3"})
        for (const char* cap : {"2", "3"}) {
            SCOPED_TRACE(std::string("mobmod ") + mob + " capmod " + cap);
            const auto n = model_card(dev, false, "nm", {{"mobmod", mob}, {"capmod", cap}});
            match(nmos_bias("", n, w), ".dc vd 0 1.5 0.25 vg 0.5 1.1 0.3");
            match(nmos_bias("", n, w), ".ac dec 2 1e6 1e10");
            const auto p = model_card(dev, true, "pm", {{"mobmod", mob}, {"capmod", cap}});
            match(pmos_bias("", p, w), ".dc vd 0 -1.5 -0.25 vg -0.5 -1.1 -0.3");
        }
}

// Noise at the drain for every noise model, N and P, floating and tied body.
TEST_P(B3soiCompare, Noise) {
    const Dev& dev = GetParam();
    for (const char* noimod : {"1", "2", "3", "4"})
        for (const Wiring& w : {kWirings[0], kWirings[3]}) {
            SCOPED_TRACE(std::string("noimod ") + noimod + " " + w.name);
            const std::map<std::string, std::string> ov = {{"noimod", noimod}, {"kf", "1e-26"}, {"af", "1.1"},
                                                           {"noif", "1.5"}, {"rsh", "30"}};
            std::string n = nmos_bias("nrd=1 nrs=1", model_card(dev, false, "nm", ov), w);
            n.replace(n.find("vd d 0 1.2"), 10, "vdd dd 0 1.2\nrl dd d 3k");
            n.replace(n.find("vg g 0 0.9"), 10, "vg g 0 0.9 ac 1");
            match(n, ".noise v(d) vg dec 4 10 1e9", {1e-9, 1e-30});
            std::string p = pmos_bias("m=2", model_card(dev, true, "pm", ov), w);
            p.replace(p.find("vd d 0 -1.2"), 11, "vdd dd 0 -1.2\nrl dd d 3k");
            p.replace(p.find("vg g 0 -0.9"), 11, "vg g 0 -0.9 ac 1");
            match(p, ".noise v(d) vg dec 4 10 1e9", {1e-9, 1e-30});
        }
}

// Parameter errors: ngspice 47 and neospice refuse the same instance lines.
TEST_P(B3soiCompare, BodyContactModelWithRbody) {
    const Dev& dev = GetParam();
    // rbody and rbsh both zero is an ideal body tie; nonzero adds a body node.
    for (const char* rb : {"0", "10", "1e3"})
        for (const char* rbsh : {"0", "5"}) {
            SCOPED_TRACE(std::string("rbody ") + rb + " rbsh " + rbsh);
            const auto mod = model_card(dev, false, "nm", {{"rbody", rb}, {"rbsh", rbsh}});
            for (const Wiring& w : {kWirings[1], kWirings[2], kWirings[3]}) {
                SCOPED_TRACE(w.name);
                match(nmos_bias("nrb=2", mod, w), ".op");
                match(nmos_bias("nrb=2 frbody=0.8", mod, w), ".dc vg 0.3 1.2 0.3");
            }
        }
}

// .dc over the temperature: the model is prepared again at every point.
TEST_P(B3soiCompare, TemperatureSweep) {
    const Dev& dev = GetParam();
    match(nmos_bias("", model_card(dev, false, "nm"), kWirings[0]), ".dc temp 0 100 25");
    match(pmos_bias("m=2", model_card(dev, true, "pm"), kWirings[3]), ".dc temp 0 100 25");
}

// An instance parameter on the .model line is the default of every instance
// of the model (inpgmod.c); the instance line overrides it.
TEST_P(B3soiCompare, InstanceParametersOnTheModelLine) {
    const Dev& dev = GetParam();
    const auto mod = model_card(dev, false, "nm", {{"nrb", "3"}, {"frbody", "0.6"}, {"rsh", "20"}, {"nrd", "2"}, {"nrs", "1"}});
    for (const Wiring& w : {kWirings[1], kWirings[3]}) {
        SCOPED_TRACE(w.name);
        match(nmos_bias("", mod, w), ".op");
        match(nmos_bias("nrd=4 nrb=1", mod, w), ".dc vg 0.4 1.2 0.4");
    }
}

// The instance parameters of b3soi*ask.c: currents and conductances are
// reported times m, rth0 divided by it, cth0 times it.
TEST_P(B3soiCompare, QueriesScaleWithTheMultiplier) {
    const Dev& dev = GetParam();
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
    for (const char* key : {"ids", "gm", "gds", "gmbs", "cth0"}) {
        SCOPED_TRACE(key);
        ASSERT_TRUE(m1->query_param(key).has_value());
        ASSERT_NE(*m2->query_param(key), 0.0);
        EXPECT_NEAR(*m1->query_param(key) / *m2->query_param(key), 3.0, 1e-6);
    }
    for (const char* key : {"vth", "vdsat", "w", "l", "vgs"})
        EXPECT_NEAR(*m1->query_param(key), *m2->query_param(key), 1e-9 * std::fabs(*m2->query_param(key))) << key;
    EXPECT_EQ(*m1->query_param("m"), 3.0);
    EXPECT_FALSE(m1->query_param("mult_i").has_value());
    EXPECT_NEAR(*m1->query_param("rth0") / *m2->query_param("rth0"), 1.0 / 3.0, 1e-12);
}
