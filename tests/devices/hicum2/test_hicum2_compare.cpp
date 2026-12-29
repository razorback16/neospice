// ngspice 47 comparisons for HICUM level 2 (src/spicelib/devices/hicum2), which
// INPdomodel selects for an NPN or PNP card with LEVEL=8. The parameter set is
// the one of examples/hicum2 of ngspice 47. Where a test names a defect of
// ngspice 47, docs/hicum2-compatibility.md describes it, and the reference is
// an equivalent circuit that the defect does not touch.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <limits>
#include <numbers>
#include <string>
#include <variant>
#include <vector>

#include "api/neospice.hpp"
#include "devices/hicum2/hicum2_device.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"

using namespace neospice;

namespace {

const std::string kCard = R"(+ c10=9.074e-030 qp0=1.008e-013 ich=0 hf0=40 hfe=10.01 hfc=20.04 hjei=3.382 ahjei=3 rhjei=2
+ hjci=0.2 ibeis=1.328e-019 mbei=1.027 ireis=1.5e-015 mrei=2 ibeps=1.26e-019 mbep=1.042
+ ireps=1.8e-015 mrep=1.8 mcf=1 tbhrec=1e-010 ibcis=4.603e-017 mbci=1.15 ibcxs=0 mbcx=1
+ ibets=0.02035 abet=24 tunode=1 favl=18.96 qavl=5.092e-014 alfav=-0.0024 alqav=-0.0006284
+ kavl=0.0 alkav=0.0 rbi0=4.444 rbx=2.568 fgeo=0.7409 fdqr0=0 fcrbi=0 fqi=1 re=1.511
+ rcx=2.483 itss=1.143e-017 msf=1.056 iscs=4.60106e-015 msc=1.018 tsf=0 rsu=500 csu=6.4e-014
+ cjei0=8.869e-015 vdei=0.714 zei=0.2489 ajei=1.65 cjep0=2.178e-015 vdep=0.8501 zep=0.2632
+ ajep=1.6 cjci0=3.58e-015 vdci=0.8201 zci=0.2857 vptci=1.79 cjcx0=6.299e-015 vdcx=0.8201
+ zcx=0.2863 vptcx=1.977 fbcpar=0.3 fbepar=1 cjs0=2.6e-014 vds=0.9997 zs=0.4295 vpts=100
+ cscp0=1.4e-014 vdsp=0 zsp=0.35 vptsp=4 t0=2.089e-013 dt0h=8e-014 tbvl=8.25e-014
+ tef0=3.271e-013 gtfe=3.548 thcs=5.001e-012 ahc=0.05 fthc=0.7 rci0=9.523 vlim=0.6999
+ vces=0.01 vpt=2 aick=1e-3 delck=2 tr=0 vcbar=0.04 icbar=0.01 acbar=1.5 cbepar=2.609e-014
+ cbcpar=1.64512e-014 flnqs=0 alqf=0.166667 alit=0.333333 kf=.3e-16 af=.75 cfbe=-1 flcono=0
+ kfre=0.0 afre=2.0 latb=0.0 latl=0.0 vgb=0.91 alt0=0.004 kt0=6.588e-005 zetaci=0.58
+ alvs=0.001 alces=-0.2286 zetarbi=0.3002 zetarbx=0.06011 zetarcx=-0.02768 zetare=-0.9605
+ zetacx=0 vge=1.17 vgc=1.17 vgs=1.049 f1vg=-0.000102377 f2vg=0.00043215 zetact=5
+ zetabet=4.892 alb=0 dvgbe=0 zetahjei=-0.5 zetavgbe=0.7 flsh=0 rth=1113.4 cth=6.841e-012
+ zetarth=0 alrth=0.002 flcomp=2.3 tnom=26.85
)";

// The card with `changes` ("+ flsh=1") after it: a later value wins in both
// simulators.
std::string model(const std::string& changes = "", const std::string& type = "npn",
                  const std::string& name = "hic") {
    return ".model " + name + " " + type + " level=8\n" + kCard +
           (changes.empty() ? "" : "+ " + changes + "\n");
}

struct DeckFile {
    std::string path;
    explicit DeckFile(const std::string& text) {
        static int serial = 0;
        path = ::testing::TempDir() + "/neospice_hicum2_" + std::to_string(::getpid()) + "_" +
               std::to_string(serial++) + ".cir";
        std::ofstream(path) << text;
    }
    ~DeckFile() { std::remove(path.c_str()); }
    DeckFile(const DeckFile&) = delete;
};

template <typename Map>
void erase_internal_signals(Map& signals) {
    std::erase_if(signals, [](const auto& item) {
        return item.first.find('#') != std::string::npos;
    });
}

DCSweepResult sweep47(const std::string& text) {
    NgspiceRunner ng;
    DeckFile deck(text);
    auto r = ng.run_dc_sweep(deck.path);
    erase_internal_signals(r.voltages);
    erase_internal_signals(r.currents);
    return r;
}
ACResult ac47(const std::string& text) {
    NgspiceRunner ng;
    DeckFile deck(text);
    auto r = ng.run_ac(deck.path);
    erase_internal_signals(r.voltages);
    return r;
}
TransientResult tran47(const std::string& text) {
    NgspiceRunner ng;
    DeckFile deck(text);
    auto r = ng.run_transient(deck.path);
    erase_internal_signals(r.voltages);
    return r;
}
template <class Result>
Result run(const std::string& text) {
    Simulator sim;
    auto ckt = sim.parse(text);
    return std::get<Result>(sim.run(ckt).analysis);
}

void expect_passed(const CompareResult& cmp) {
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_FALSE(cmp.signals.empty());
}

// Runs `circuit` + `analysis` in both simulators. For .dc the absolute
// tolerance is the one of a current in A.
void expect_match(const std::string& circuit, const std::string& analysis, Tolerance tol) {
    SCOPED_TRACE(circuit.substr(0, circuit.find('\n')) + " / " + analysis);
    const std::string text = circuit + analysis + "\n.end\n";
    const std::string kind = analysis.substr(0, analysis.find(' '));
    if (kind == ".op") {
        NgspiceRunner ng;
        DeckFile deck(text);
        auto expected = ng.run_dc(deck.path);
        erase_internal_signals(expected.node_voltages);
        expect_passed(compare_dc(expected, run<DCResult>(text), tol));
    } else if (kind == ".dc") {
        const auto expected = sweep47(text);
        ASSERT_FALSE(expected.sweep_values.empty());
        const auto actual = run<DCSweepResult>(text);
        ASSERT_EQ(validate_dc_sweep_data(expected, actual), "");
        // An absolute floor of its own kind for voltages and currents: Newton
        // resolves neither below its VNTOL and ABSTOL.
        const auto check = [&](const auto& reference, const auto& values, double floor) {
            for (const auto& [name, x] : reference)
                for (std::size_t i = 0; i < x.size(); ++i)
                    EXPECT_NEAR(values.at(name)[i], x[i], tol.relative * std::abs(x[i]) + floor)
                        << name << " at point " << i;
        };
        check(expected.voltages, actual.voltages, 1e6 * tol.absolute);
        check(expected.currents, actual.currents, tol.absolute);
    } else if (kind == ".ac") {
        const auto expected = ac47(text);
        ASSERT_FALSE(expected.frequency.empty());
        expect_passed(compare_ac(expected, run<ACResult>(text), tol));
    } else if (kind == ".tran") {
        const auto expected = tran47(text);
        ASSERT_FALSE(expected.time.empty());
        expect_passed(compare_transient(expected, run<TransientResult>(text), tol));
    } else if (kind == ".noise") {
        NgspiceRunner ng;
        DeckFile deck(text);
        const auto expected = ng.run_noise(deck.path);
        ASSERT_FALSE(expected.onoise_spectrum.empty());
        expect_passed(compare_noise(expected, run<NoiseResult>(text), tol));
    } else {
        FAIL() << "unknown analysis " << kind;
    }
}

bool refused47(const std::string& text) {
    NgspiceRunner ng;
    DeckFile file(text);
    try {
        const auto r = ng.run_dc(file.path);
        return !r.status.converged || r.node_voltages.empty();
    } catch (const std::exception&) {
        return true;
    }
}

double max_relative(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() != b.size() || a.empty()) return std::numeric_limits<double>::infinity();
    double worst = 0.0, scale = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        worst = std::max(worst, std::abs(a[i] - b[i]));
        scale = std::max(scale, std::abs(a[i]));
    }
    return worst / scale;
}

struct Variant {
    const char* name;
    const char* changes;   // to the model card
    const char* instance;  // element-line parameters
    const char* temp;      // .options temp
};

// Parameter sets that switch the branches of hicumL2.cpp and hicumL2temp.cpp.
const Variant kVariants[] = {
    {"Base", "", "", "27"},
    {"SelfHeating", "flsh=1 zetarth=0.5", "area=2 m=3", "-40"},
    {"SelfHeatingAllPower", "flsh=2 re=0 cth=0", "temp=80", "100"},
    {"Nqs", "flnqs=1", "dt=15 area=0.5", "27"},
    {"NqsSelfHeating", "flnqs=1 flsh=1 alit=0.5 alqf=0.3", "", "-40"},
    {"TunnelInternalNode", "tunode=0 ibets=0.05", "area=2 m=3", "100"},
    {"FlickerPeriphery", "cfbe=-2 kfre=1e-15 af=1.2", "temp=80", "27"},
    {"AvalancheKavl", "kavl=0.2 alkav=1e-3 flcomp=2.4", "dt=15 area=0.5", "-40"},
    {"SubstrateTransistor", "ibcxs=1e-17 mbcx=1.1 vdsp=0.6 tsf=1e-9 itss=1e-16", "", "100"},
    {"BaseResistance", "fdqr0=0.1 fcrbi=0.4 fqi=0.8", "area=2 m=3", "27"},
    {"NoResistances", "rcx=0 rbx=0 re=0 rsu=0 rbi0=0", "dt=15 area=0.5", "100"},
    {"CollapsedCollector", "rcx=0 rsu=0", "", "-40"},
    {"NoBarrier", "vcbar=0 icbar=0 acbar=0", "area=2 m=3", "100"},
    {"Lateral", "latb=0.5 latl=1.0", "temp=80", "27"},
    {"IchReverse", "ich=5e-3 mcf=1.05 mrei=2.1 tr=1e-9", "dt=15 area=0.5", "-40"},
    {"Compatibility21", "flcomp=2.1 itss=0", "", "100"},
    {"Nominal50", "tnom=50 dvgbe=0.05 alb=1e-4 kt0=1e-4", "area=2 m=3", "27"},
    {"NoCapacitances", "cbepar=0 cbcpar=0 cjs0=0 csu=0 cjcx0=0 cjep0=0 cjci0=0 cjei0=0",
     "temp=80", "-40"},
    {"PunchThrough", "vptci=100 vptcx=100 vpts=0.5 vptsp=100", "dt=15 area=0.5", "100"},
    {"ZeroTransitTime", "t0=0 tef0=0 thcs=0", "", "27"},
    {"HighCurrent", "hf0=1 ahjei=0 rhjei=1 delck=1.5", "area=2 m=3", "-40"},
};

// Newton stops at different points where the corrected low-current derivative
// acts. The large-signal comparisons iterate to a small RELTOL and allow three
// times that value.
constexpr const char* kTight = "reltol=1e-7 abstol=1e-15 vntol=1e-9";

std::string variant_circuit(const Variant& v, const std::string& ic = "",
                            const std::string& options = "reltol=1e-6") {
    return std::string(v.name) + "\nvb b 0 0.8 ac 1 pulse(0.6 0.9 20p 10p 10p 300p 600p)\n"
           "vc cc 0 2\nrc cc c 100\nrb b bb 50\nvs s 0 " + (ic.empty() ? "-0.5" : "0") +
           "\nq1 c bb 0 s tj hic " + v.instance + ic +
           "\nrt tj 0 1e6\n.options " + options + " temp=" + v.temp + "\n" + model(v.changes);
}

class Hicum2Variants : public ::testing::TestWithParam<Variant> {};

}  // namespace

TEST_P(Hicum2Variants, OperatingPoint) {
    expect_match(variant_circuit(GetParam(), "", kTight), ".op", {1e-10, 1e-15});
}
TEST_P(Hicum2Variants, DcSweep) {
    expect_match(variant_circuit(GetParam(), "", kTight), ".dc vb 0.2 1.1 0.02 vc 0 3 1",
                 {3e-7, 1e-15});
}
TEST_P(Hicum2Variants, Ac) {
    expect_match(variant_circuit(GetParam()), ".ac dec 5 1k 1t", {1e-9, 1e-15});
}
TEST_P(Hicum2Variants, Transient) {
    expect_match(variant_circuit(GetParam()), ".tran 5p 700p", {3e-6, 1e-3});
}
TEST_P(Hicum2Variants, UicTransient) {
    expect_match(variant_circuit(GetParam(), " ic=0.6,1.5,0"), ".tran 5p 300p uic", {3e-6, 1e-3});
}
TEST_P(Hicum2Variants, Noise) {
    expect_match(variant_circuit(GetParam()), ".noise v(c) vb dec 3 1 100g", {1e-9, 1e-30});
}

INSTANTIATE_TEST_SUITE_P(Hicum2Compare, Hicum2Variants, ::testing::ValuesIn(kVariants),
                         [](const auto& info) { return std::string(info.param.name); });

// Forward and reverse Gummel, output curves with the thermal node outside the
// device, and gear integration of the amplifier: the decks of examples/hicum2.
TEST(Hicum2Compare, ExampleDecks) {
    expect_match("hic2_gum\nvb b 0 1.2\nvc c 0 1.0\nvs s 0 0\nq1 c b 0 s hic\n"
                 ".options gmin=1e-14 abstol=1e-15\n" + model(),
                 ".dc vb 0.2 1.2 0.01", {1e-6, 1e-15});
    expect_match("hic2_gum_inv\nvb b 0 1.2\nve e 0 1.0\nvs s 0 0\nq1 0 b e s hic\n.options reltol=1e-6\n" + model(),
                 ".dc vb 0.4 1.2 0.01", {3e-6, 1e-13});
    expect_match("hic2_out\nib 0 b 1u\nvc c 0 1.8\nvs s 0 0\nq1 c b 0 s tj hic\n" +
                     model("flsh=1"),
                 ".dc vc 0 1.8 0.01 ib 1u 10u 1u", {1e-6, 1e-15});
    expect_match("hic2_ft\nvce n1 0 1\nvgain n1 c 0\nf 0 n2 vgain -2\nl n2 b 1g\nc n2 0 1g\n"
                 "ib 0 b dc 0 ac 1\nic 0 c 14m\nq1 c b 0 hic\n" + model(),
                 ".ac dec 100 1meg 800g", {1e-10, 1e-15});
    expect_match("hic2_tran\nvcc n2 0 2.5\nvin n1 0 pulse 0 50m 0 5p 5p 4n 8n\nrs n1 in 50\n"
                 "c1 in b 1n\nr1 n2 c 180\nr2 c b 5k\nq1 c b 0 0 hic\nc2 c out 100p\n"
                 "r3 out 0 1k\n.ic v(c)=0.9\n.options method=gear reltol=1e-6\n" + model(),
                 ".tran 2p 20n", {1e-9, 1e-12});
    expect_match("hic2_noise\nvcc n4 0 26\nvin n1 0 ac 1\nccouple n1 b 1\nibias 0 b 100u\n"
                 "rload n4 c 1k noisy=0\nq1 c b 0 0 hic\n" + model(),
                 ".noise v(c) vin dec 10 10 10g", {1e-9, 1e-30});
}

// .tf, .dc TEMP and .pz. The excess phase node of .pz carries a charge.
TEST(Hicum2Compare, TransferFunctionTemperatureSweepAndPoles) {
    const std::string circuit = "small signal\nvb b 0 0.8 ac 1\nvc cc 0 2\nrc cc c 100\n"
                                "rb b bb 50\nq1 c bb 0 0 hic\n.options reltol=1e-8\n";
    expect_match(circuit + model(), ".dc temp -40 120 20", {1e-7, 1e-15});
    Simulator sim;
    const auto last_values = [](const std::string& text, const std::string& plot) {
        NgspiceRunner ng;
        DeckFile deck(text);
        ng.load(deck.path);
        ng.command("run");
        return ng.read_last_values(plot);
    };
    {
        const std::string text = circuit + model() + ".tf v(c) vb\n.end\n";
        const auto expected = last_values(text, "tf");
        auto ckt = sim.parse(text);
        const auto actual = std::get<TFResult>(sim.run(ckt).analysis);
        const double gain = expected.at("transfer_function");
        EXPECT_NEAR(actual.transfer_function, gain, 1e-9 * std::abs(gain));
    }
    for (const std::string changes : {"", "flsh=1 flnqs=1"}) {
        const std::string text = circuit + model(changes) + ".pz b 0 c 0 vol pol\n.end\n";
        const auto expected = last_values(text, "pz");
        auto ckt = sim.parse(text);
        const auto actual = std::get<PZResult>(sim.run(ckt).analysis);
        ASSERT_EQ(actual.poles.size(), expected.size()) << changes;
        for (const auto& [name, value] : expected) {
            double nearest = std::numeric_limits<double>::infinity();
            for (const auto& pole : actual.poles)
                nearest = std::min(nearest, std::abs(pole.real() - value));
            EXPECT_LE(nearest, 1e-6 * std::abs(value)) << changes << " " << name;
        }
    }
}

// With FLSH=0 the device has no matrix element for the thermal node. A node
// that no other element reaches is 0 in every analysis.
TEST(Hicum2Compare, UnusedThermalNode) {
    const std::string circuit = "thermal node\nvb b 0 0.8 ac 1\nvc cc 0 2\nrc cc c 100\n"
                                "q1 c b 0 0 tj hic\n.options reltol=1e-8\n" + model("flnqs=1");
    expect_match(circuit, ".op", {1e-10, 1e-15});
    expect_match(circuit, ".ac dec 3 1k 100g", {1e-9, 1e-15});
    expect_match(circuit, ".noise v(c) vb dec 3 1 100g", {1e-9, 1e-30});
}

// The initial conditions that a card does not give come from the node values
// (hicum2getic.c). Without a substrate diode the sign defect of VCS in the
// ngspice 47 load has no effect.
TEST(Hicum2Compare, UicFromNodeValues) {
    const std::string no_substrate = "cjs0=0 iscs=0 itss=0 cscp0=0";
    expect_match("getic\nv1 vcc 0 5\nrc vcc c 1k\nrb vcc b 100k\nq1 c b 0 hic\n"
                 "rc2 vcc c2 1k\nrb2 vcc b2 100k\nq2 c2 b2 0 hic ic=0.7,2\n"
                 "rc3 vcc c3 1k\nrb3 vcc b3 100k\nq3 c3 b3 0 hic ic=0.2,0.5\n"
                 ".ic v(b)=0.7 v(c)=2 v(b3)=0.75 v(c3)=3\n" + model(no_substrate),
                 ".tran 1p 200p uic", {1e-5, 1e-9});
}

// OFF, an omitted substrate and a substrate bias, several instances of one
// card with their own area, multiplier and temperature.
TEST(Hicum2Compare, SharedCardOperatingPoint) {
    expect_match("shared card\nvcc v 0 2\nvb b 0 0.82\nr1 v c1 200\nr2 v c2 200\nr3 v c3 200\n"
                 "vs s 0 -1\nq1 c1 b 0 hic\nq2 c2 b 0 s hic 2 m=2 off\n"
                 "q3 c3 b 0 s t3 hic temp=60 area=0.5\nrt t3 0 1k\n" + model("temp=40"),
                 ".op", {1e-10, 1e-14});
}

// ngspice 47 applies the model type twice to the branch voltages, so its PNP
// device runs at reversed voltages and does not converge. A PNP device with
// every source negated must be the exact mirror of the NPN device.
TEST(Hicum2Compare, PnpMirrorsNpnOfNgspice47) {
    const auto circuit = [](double s, const std::string& analysis, const std::string& changes) {
        const auto n = [s](double v) { return std::to_string(s * v); };
        return "mirror\nvb b 0 " + n(0.82) + " ac 1 pulse(" + n(0.6) + " " + n(0.9) +
               " 20p 10p 10p 300p 600p)\nvc cc 0 " + n(2) + "\nrc cc c 100\nrb b bb 50\nvs s 0 " +
               n(-0.5) + "\nq1 c bb 0 s tj hic area=1.5 m=2 ic=" + n(0.6) + "," + n(1.5) + "," +
               n(2.0) + "\n.options reltol=1e-6 temp=50\n" +
               model(changes, s > 0 ? "npn" : "pnp") + analysis + "\n.end\n";
    };
    const auto check = [](const auto& npn, const auto& pnp) {
        for (const auto& [name, expected] : npn.voltages) {
            if (name.find('#') != std::string::npos) continue;
            auto actual = pnp.voltages.at(name);
            if (name.find("tj") == std::string::npos)
                for (double& v : actual) v = -v;
            if (*std::max_element(expected.begin(), expected.end(),
                                  [](double a, double b) { return std::abs(a) < std::abs(b); }) == 0)
                continue;
            EXPECT_LE(max_relative(expected, actual), 1e-6) << name;
        }
        for (const auto& [name, expected] : npn.currents) {
            auto actual = pnp.currents.at(name);
            for (double& v : actual) v = -v;
            EXPECT_LE(max_relative(expected, actual), 1e-5) << name;
        }
    };
    for (const std::string changes : {"flsh=1", "flnqs=1", "flsh=2 re=0 flnqs=1 fcrbi=0.3"}) {
        SCOPED_TRACE(changes);
        std::string card = ".dc vb 0.2 1.0 0.02", mirrored = ".dc vb -0.2 -1.0 -0.02";
        check(sweep47(circuit(1, card, changes)),
              run<DCSweepResult>(circuit(-1, mirrored, changes)));
        for (const std::string tran : {".tran 5p 700p", ".tran 5p 300p uic"}) {
            // ngspice 47 reads icVCS with the wrong sign; see below.
            auto reference = circuit(1, tran, changes);
            const auto at = reference.find(",2.000000");
            reference.replace(at, 9, ",-2.000000");
            const auto expected = tran47(reference);
            const auto actual = run<TransientResult>(circuit(-1, tran, changes));
            ASSERT_EQ(expected.time.size(), actual.time.size());
            check(expected, actual);
        }
        // Small-signal quantities have no polarity.
        const auto ac_card = std::string(".ac dec 3 1k 100g");
        const auto expected = ac47(circuit(1, ac_card, changes + " fcrbi=0"));
        const auto actual = run<ACResult>(circuit(-1, ac_card, changes + " fcrbi=0"));
        ASSERT_EQ(expected.frequency.size(), actual.frequency.size());
        for (const std::string node : {"c", "bb"})
            for (std::size_t i = 0; i < expected.frequency.size(); ++i)
                EXPECT_LE(std::abs(expected.voltage(node)[i] - actual.voltage(node)[i]),
                          1e-8 * std::abs(expected.voltage(node)[i]))
                    << node << " " << expected.frequency[i];
        const auto noise_card = std::string(".noise v(c) vb dec 3 1 100g");
        NgspiceRunner ng;
        DeckFile deck(circuit(1, noise_card, changes));
        expect_passed(compare_noise(ng.run_noise(deck.path),
                                    run<NoiseResult>(circuit(-1, noise_card, changes)),
                                    {1e-6, 1e-30}));
    }
}

// The derivative of the low-current branch (calc_it_initial) is wrong in
// ngspice 47: its .ac transconductance is not the slope of its own .dc.
TEST(Hicum2Compare, LowCurrentTransconductanceIsTheDcSlope) {
    const std::string circuit = "low current\nvb b 0 0.6 ac 1\nvc c 0 1\nq1 c b 0 0 hic\n"
                                ".options reltol=1e-10 abstol=1e-20 vntol=1e-13\n" + model();
    const auto dc = sweep47(circuit + ".dc vb 0.59999 0.600011 1e-5\n.end\n");
    ASSERT_EQ(dc.sweep_values.size(), 3u);
    const auto& i = dc.currents.at("i(vc)");
    const double slope = (i[2] - i[0]) / 2e-5;
    const std::string ac = circuit + ".ac lin 1 1 1\n.end\n";
    const double gm47 = ac47(ac).currents.at("i(vc)")[0].real();
    const double gm = run<ACResult>(ac).currents.at("i(vc)")[0].real();
    EXPECT_NEAR(gm / slope, 1.0, 1e-4);
    EXPECT_GT(std::abs(gm47 / slope - 1.0), 1e-2) << "ngspice 47 no longer shows the defect";
}

// With FLCOMP < 2.3 ngspice 47 replaces ITSS(T) by its temperature derivative.
// At TNOM the derivative is ITSS * (3/T + VGB/(T*Vt)) / MSF, so ngspice 47 with
// ITSS divided by that factor is the reference.
TEST(Hicum2Compare, SubstrateTransferCurrentWithFlcomp22) {
    const double t = 300.0, vt = 1.38064852e-23 * t / 1.6021766208e-19;
    const double factor = (3 / t + 0.91 / (t * vt)) / 1.056;
    char itss[64];
    std::snprintf(itss, sizeof itss, "flcomp=2.2 itss=%.17g", 1.143e-17 / factor);
    const std::string circuit = "itss\nvc c 0 0\nvb b 0 0.8\nvs s 0 0.1\nq1 c b 0 s hic\n"
                                ".options temp=26.85 reltol=1e-9 abstol=1e-18\n";
    const std::string card = ".dc vc -0.8 1 0.1 vb 0.5 0.9 0.1\n.end\n";
    const auto expected = sweep47(circuit + model(itss) + card);
    const auto actual = run<DCSweepResult>(circuit + model("flcomp=2.2") + card);
    const auto original = sweep47(circuit + model("flcomp=2.2") + card);
    for (const std::string name : {"i(vc)", "i(vb)", "i(vs)"})
        EXPECT_LE(max_relative(expected.currents.at(name), actual.currents.at(name)), 1e-7)
            << name;
    EXPECT_GT(max_relative(expected.currents.at("i(vs)"), original.currents.at("i(vs)")), 0.1);
}

// ngspice 47 limits the device temperature near -100 C with an exponent that
// overflows: it has no solution below -99 C. The limited temperature is
// continuous, so the two sides of -99 C agree, and a lower temperature gives
// the characteristics at the limit.
TEST(Hicum2Compare, LowTemperatureLimit) {
    const auto deck = [](const std::string& temp) {
        return "low temperature\nvb b 0 1\nvc c 0 1\nq1 c b 0 0 hic\n.options temp=" + temp +
               "\n" + model() + ".dc vb 0.8 1.1 0.05\n.end\n";
    };
    const auto above = sweep47(deck("-98.9999"));
    const auto below = run<DCSweepResult>(deck("-99.0001"));
    ASSERT_FALSE(above.sweep_values.empty());
    for (const std::string name : {"i(vc)", "i(vb)"})
        EXPECT_LE(max_relative(above.currents.at(name), below.currents.at(name)), 1e-4) << name;
    const auto at_150 = run<DCSweepResult>(deck("-150")).currents.at("i(vc)");
    const auto at_200 = run<DCSweepResult>(deck("-200")).currents.at("i(vc)");
    for (double i : at_150) EXPECT_TRUE(std::isfinite(i));
    EXPECT_LE(max_relative(at_150, at_200), 1e-6);
}

// hicum2conv.c takes the voltage of RE with the wrong sign. With FLSH=2 the
// test never passes when RE is not zero, and ngspice 47 finds no operating
// point. The reference has RE outside the device and its power as a source
// into the thermal node.
TEST(Hicum2Compare, SelfHeatingWithEmitterResistance) {
    const std::string bias = "re power\nvb b 0 0.85\nvc c 0 1.5\n";
    const std::string card = ".dc vb 0.7 0.95 0.01\n.end\n";
    const auto expected = sweep47(bias +
                                  "q1 c b e 0 tj hic\nre e 0 1.511\nbp 0 tj i=v(e)*v(e)/1.511\n" +
                                  model("flsh=2 re=0") + card);
    const auto actual = run<DCSweepResult>(bias + "q1 c b 0 0 tj hic\n" +
                                           model("flsh=2 zetare=0") + card);
    ASSERT_EQ(expected.sweep_values.size(), actual.sweep_values.size());
    EXPECT_LE(max_relative(expected.voltages.at("v(tj)"), actual.voltages.at("v(tj)")), 1e-9);
    for (const std::string name : {"i(vc)", "i(vb)"})
        EXPECT_LE(max_relative(expected.currents.at(name), actual.currents.at(name)), 1e-9)
            << name;
}

// The third IC value is V(c)-V(s) in hicum2getic.c and in the parameter
// description; the load of ngspice 47 uses it as V(s)-V(c).
TEST(Hicum2Compare, CollectorSubstrateInitialCondition) {
    const auto deck = [](const std::string& vcs) {
        return "vcs\nvb b 0 pulse(0.7 0.9 10p 5p 5p 50p 100p)\nvcc cc 0 1.5\nrc cc c 100\n"
               "vs s 0 0\nq1 c b 0 s hic ic=0.7,1.2" + vcs + "\n" + model() +
               ".tran 1p 200p uic\n.end\n";
    };
    const auto expected = tran47(deck(",-1.2"));
    const auto actual = run<TransientResult>(deck(",1.2"));
    ASSERT_EQ(expected.time.size(), actual.time.size());
    EXPECT_LE(max_relative(expected.voltages.at("v(c)"), actual.voltages.at("v(c)")), 1e-5);
    EXPECT_NE(tran47(deck(",1.2")).time.size(), expected.time.size());
}

// hicum2acld.c swaps the signs of the temperature terms of CRBI. The reference
// is the response of ngspice 47 to a small sine in a transient analysis.
TEST(Hicum2Compare, CrbiTemperatureTermInAc) {
    const std::string card = model("favl=0 flsh=1 cth=0 fgeo=0 fcrbi=10 rbi0=200 rth=3000");
    const std::string rest = "\nvc c 0 1.5\nq1 c b 0 0 hic\n";
    const auto tran = tran47("crbi\nvb b 0 sin(0.88 1e-4 1g)" + rest +
                             ".options reltol=1e-6 vntol=1e-12 abstol=1e-16\n" + card +
                             ".tran 1p 4n 2n 1p\n.end\n");
    const auto& t = tran.time;
    const auto& i = tran.currents.at("i(vc)");
    double mean = 0.0;
    for (double v : i) mean += v / static_cast<double>(i.size());
    std::complex<double> sum = 0.0;
    const auto term = [&](std::size_t k) {
        return (i[k] - mean) * std::polar(1.0, -2 * std::numbers::pi * 1e9 * t[k]);
    };
    for (std::size_t k = 1; k < t.size(); ++k)
        if (t[k - 1] >= 3e-9 - 1e-16) sum += 0.5 * (term(k) + term(k - 1)) * (t[k] - t[k - 1]);
    const std::complex<double> expected = sum * 2.0e9 * std::complex<double>(0, 1) / 1e-4;
    const std::string ac = "crbi\nvb b 0 0.88 ac 1" + rest + card + ".ac lin 1 1g 1g\n.end\n";
    const auto actual = run<ACResult>(ac).currents.at("i(vc)")[0];
    const auto original = ac47(ac).currents.at("i(vc)")[0];
    EXPECT_LE(std::abs(actual / expected - 1.0), 1e-3);
    EXPECT_GT(std::abs(original / expected - 1.0), 2e-2);
}

// hicum2ask.c, with AREA, M, a temperature and self-heating.
TEST(Hicum2Compare, InstanceQueries) {
    const std::vector<std::string> same = {
        "area", "temp", "m", "vbiei", "vbpbi", "vbici", "vciei", "it", "ic", "ie", "is", "iavl",
        "ibei", "ibci", "rcx_t", "re_t", "rbi", "rb", "gmi", "gms", "rpii", "rpix", "rmui",
        "rmux", "roi", "betaac", "ick", "p", "tk", "dtsh"};
    // Capacitances are set by the small-signal load, which ngspice 47 runs
    // after .op and neospice before .ac.
    const std::vector<std::string> small_signal = {"cpii", "cpix", "cmui", "cmux", "ccs", "crbi",
                                                   "tf"};
    std::string saves;
    for (const auto* list : {&same, &small_signal})
        for (const auto& key : *list) saves += " @q1[" + key + "]";
    const std::string circuit =
        "queries\nvb b 0 0.82 ac 1\nvc c 0 0.9\nvs s 0 -0.3\nve e 0 0.01\n"
        "q1 c b e s hic area=1.5 m=3\n.options temp=50 reltol=1e-9 abstol=1e-15\n" + model("flsh=1 fcrbi=0.3");
    NgspiceRunner ng;
    DeckFile deck(circuit + ".save all" + saves + "\n.op\n.end\n");
    const auto expected = ng.run_dc(deck.path);
    Simulator sim;
    const auto value = [&](const Circuit& ckt, const std::string& key) {
        return ckt.find_device_ptr("q1")->query_param(key).value_or(
            std::numeric_limits<double>::quiet_NaN());
    };
    auto op = sim.parse(circuit + ".op\n.end\n");
    const auto result = sim.run_dc(op);
    for (const auto& key : same) {
        const auto it = expected.node_voltages.find("v(@q1[" + key + "])");
        ASSERT_NE(it, expected.node_voltages.end()) << key;
        EXPECT_NEAR(value(op, key), it->second, 1e-9 * std::abs(it->second)) << key;
    }
    auto ac = sim.parse(circuit + ".ac lin 1 1 1\n.end\n");
    sim.run(ac);
    for (const auto& key : small_signal) {
        const auto it = expected.node_voltages.find("v(@q1[" + key + "])");
        ASSERT_NE(it, expected.node_voltages.end()) << key;
        EXPECT_NEAR(value(ac, key), it->second, 1e-9 * std::abs(it->second)) << key;
    }
    // ngspice 47 reads vbe, vbc and vce at wrong state offsets and leaves the
    // peripheral base current out of ib; the terminals give the values. The
    // state currents have no recombination and tunnelling part.
    EXPECT_NEAR(value(op, "vbe"), 0.81, 1e-9);
    EXPECT_NEAR(value(op, "vbc"), -0.08, 1e-9);
    EXPECT_NEAR(value(op, "vce"), 0.89, 1e-9);
    const double ib = -result.branch_currents.at("i(vb)");
    EXPECT_NEAR(value(op, "ib"), ib, 2e-3 * ib);
    EXPECT_DOUBLE_EQ(value(op, "betadc"), value(op, "ic") / value(op, "ib"));
    EXPECT_FALSE(op.find_device_ptr("q1")->query_param("nosuchparameter").has_value());
}

// The transit frequency of hicum2ask.c misses a pair of parentheses. |h21| of
// the device in ngspice 47, extrapolated from 1/10 of it, is the reference.
TEST(Hicum2Compare, TransitFrequencyQuery) {
    const std::string circuit = "ft\nvb b 0 0.88 ac 1\nvc c 0 1\nq1 c b 0 0 hic\n" + model();
    const auto ac = ac47(circuit + ".ac lin 1 10g 10g\n.end\n");
    const double h21 = std::abs(ac.currents.at("i(vc)")[0] / ac.currents.at("i(vb)")[0]);
    Simulator sim;
    auto ckt = sim.parse(circuit + ".ac lin 1 10g 10g\n.end\n");
    sim.run(ckt);
    const double ft = ckt.find_device_ptr("q1")->query_param("ft").value_or(0.0);
    EXPECT_NEAR(ft / (h21 * 10e9), 1.0, 0.1);
}

// LEVEL=8 selects the device, in the HICUM2 slot of DEVices (dev.c), with four
// or five nodes and the parameters of HICUMpTable.
TEST(Hicum2Compare, CardSelectionAndRefusals) {
    const auto deck = [](const std::string& element, const std::string& card) {
        return "card\nvb b 0 0.8\nvc c 0 1\n" + element + "\n.model qx npn level=8 " + card +
               "\n.options reltol=1e-6\n.op\n.end\n";
    };
    Simulator sim;
    for (const std::string element :
         {"q1 c b 0 qx", "q1 c b 0 0 qx", "q1 c b 0 0 tj qx", "q1 c b 0 qx 2 m=2 dt=3",
          "q1 c b 0 qx ic=0.6,1,1", "q1 c b 0 qx temp=40"}) {
        const auto text = deck(element, "version=2.4.0");
        auto ckt = sim.parse(text);
        const auto* q = dynamic_cast<const HICUM2Device*>(ckt.find_device_ptr("q1"));
        ASSERT_NE(q, nullptr) << element;
        EXPECT_EQ(q->ngspice_device_type(), NgspiceDeviceType::hicum2);
        EXPECT_EQ(q->state_vars(), 126);
        NgspiceRunner ng;
        DeckFile file(text);
        const auto expected = ng.run_dc(file.path);
        for (const std::string branch : {"i(vc)", "i(vb)"}) {
            const double i = expected.branch_currents.at(branch);
            EXPECT_NEAR(run<DCResult>(text).branch_currents.at(branch), i, 1e-6 * std::abs(i))
                << element;
        }
    }
    for (const auto& [element, card] : std::vector<std::pair<std::string, std::string>>{
             {"q1 c b 0 qx dtemp=3", ""},      // the instance offset is DT
             {"q1 c b 0 qx tk=300", ""},       // listed in the table, not settable
             {"q1 c b 0 qx areab=2", ""},      // Gummel-Poon only
             {"q1 c b 0 qx ic=0.6,1,1,1", ""},
             {"q1 c b 0 qx", "type=1"}}) {     // listed in the table, not settable
        const auto text = deck(element, card);
        EXPECT_THROW((void)sim.parse(text), ParseError) << element << " / " << card;
        EXPECT_TRUE(refused47(text)) << element << " / " << card;
    }
}
