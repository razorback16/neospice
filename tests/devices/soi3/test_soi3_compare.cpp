// SOI3 (STAG, LEVEL=60, M element with front gate, back gate, body and
// thermal terminals) against the linked ngspice 47: .op, .dc, .ac, .tran and
// .noise with several model and instance parameter sets, self-heating with one
// to five thermal time constants, no thermal network (RT=0), N and P types,
// UIC, temperature, M and the parameter queries.
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include "parser/netlist_parser.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace neospice;

namespace {

const std::string kBase =
    "tof=20n tob=400n tb=100n nsub=2e16 u0=500 lambda=0.05 theta=0.1";

struct Model {
    const char* name;
    std::string params;
};

const std::vector<Model> kModels = {
    {"a", kBase},
    {"b", kBase + " rd=10 rs=15 rsh=5 cbd=1e-15 cbs=1e-15 is=1e-12 js=1e-4 cgfso=1e-10 "
                  "cgfdo=1e-10 cgfbo=1e-11 cgbso=1e-10 cgbdo=1e-10 cgbbo=1e-11 cj=1e-4 "
                  "pb=0.7 mj=0.4 fc=0.5"},
    {"c", kBase + " sigma=0.02 vsat=1e5 k=1.5 chifb=-0.001 chiphi=-0.0005 deltaw=0.1u "
                  "deltal=0.05u tnom=30 etad=1.2 chid=0.002 dvt=1"},
    {"d", kBase + " alpha0=1e-3 beta0=1.92e6 lm=0.5u lm1=0.1 lm2=0.1 eta=1.1 chibeta=0.001"},
    {"e", kBase + " betabjt=50 tauf=1n taur=2n betaexp=2 tauexp=0.1 is=1e-13 is1=1e-14 "
                  "etad1=1.3"},
    {"f", "tof=20n tob=400n tb=100n nsub=2e16 u0=500 lx=0.2u vp=1.5 mexp=2 vsat=8e4 "
          "rdw=20 rsw=20 fmin=0.5"},
    {"g", kBase + " kox=1.0 shsi=800 dsi=2300 rta=5e-9 cta=1e-4 vfbf=-0.9 gamma=0.8 "
                  "phi=0.7 nqff=1e10 nqfb=2e10 nssf=1e10 nssb=1e10 tpg=-1"},
};

struct Instance {
    const char* name;
    const char* params;
};

const std::vector<Instance> kInstances = {
    {"p", "l=1u w=10u"},
    {"q", "l=0.5u w=20u m=2 as=1e-12 ad=1e-12 ab=2e-12 nrd=2 nrs=3"},
    {"r", "l=1u w=10u temp=60 rt=3000 ct=1e-9 rt1=2000 ct1=5e-10 rt2=1000 ct2=2e-10"},
    {"s", "l=1u w=10u rt=0"},
};

std::string common_source(const std::string& model, const std::string& inst,
                          const std::string& type = "nsoi") {
    return "soi3 common source\n"
           "vd d 0 dc 1.5\n"
           "vgf gf 0 dc 0.8 ac 1 pulse(0 1.5 0.2n 0.5n 0.5n 2n 4n)\n"
           "vgb gb 0 dc 0.2\n"
           "rl d dd 50\n"
           "m1 dd gf 0 gb 0 t nm " + inst + "\n"
           "cl dd 0 50f\n"
           ".model nm " + type + " level=60 " + model + "\n";
}

// Transient runs that 47 itself stops with "Timestep too small": neospice
// stops at the same time point in every one of them (see the doc), so there is
// nothing to compare.
bool both_stop_in_transient(const std::string& model, const std::string& inst) {
    static const char* const kStops[] = {"a q", "a r", "b p", "b q", "b r", "b s", "d q",
                                         "d r", "e q", "e r", "g p", "g q", "g r", "g s"};
    const std::string key = model + " " + inst;
    for (const char* k : kStops)
        if (key == k) return true;
    return false;
}

const char* const kAnalyses[] = {
    ".op",
    ".dc vd 0 3 0.5 vgf 0 1.5 0.5",
    ".ac dec 6 1k 10g",
    ".tran 0.05n 6n",
};

// Defined after the grid test.
void match(const std::string& circuit, const std::string& analysis,
           Tolerance tol = {1e-12, 1e-18});

} // namespace

class Soi3Grid : public ::testing::TestWithParam<std::pair<int, int>> {};

TEST_P(Soi3Grid, MatchesNgspice47) {
    const auto [mi, ii] = GetParam();
    const std::string circuit = common_source(kModels[mi].params, kInstances[ii].params);
    SCOPED_TRACE(std::string(kModels[mi].name) + "/" + kInstances[ii].name);
    for (const char* analysis : kAnalyses) {
        const std::string a = analysis;
        if (a.rfind(".tran", 0) == 0 &&
            both_stop_in_transient(kModels[mi].name, kInstances[ii].name))
            continue;
        // Model C's AC solve differs from 47's by 1e-12 relative in the rounding
        // of the complex LU; every other AC result is within 1e-13.
        const Tolerance tol = (a.rfind(".ac", 0) == 0 && std::string(kModels[mi].name) == "c")
                                  ? Tolerance{1e-10, 1e-18}
                                  : Tolerance{1e-12, 1e-18};
        match(circuit, a, tol);
    }
}

INSTANTIATE_TEST_SUITE_P(
    ModelsAndInstances, Soi3Grid,
    ::testing::ValuesIn([] {
        std::vector<std::pair<int, int>> grid;
        for (int m = 0; m < static_cast<int>(kModels.size()); ++m)
            for (int i = 0; i < static_cast<int>(kInstances.size()); ++i)
                grid.emplace_back(m, i);
        return grid;
    }()),
    [](const ::testing::TestParamInfo<std::pair<int, int>>& info) {
        return std::string(kModels[info.param.first].name) + "_" +
               kInstances[info.param.second].name;
    });

namespace {
// live::expect_match with the device-internal node vectors of 47 ("m1#drain",
// "m1#tout1") left out of the reference: neospice does not publish internal
// nodes. The vectors of every other node and branch must match.
void match(const std::string& circuit, const std::string& analysis, Tolerance tol) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_soi3_" +
                             std::to_string(::getpid()) + "_" + std::to_string(serial++) + ".cir";
    {
        std::ofstream f(path);
        f << circuit;
        if (circuit.back() != '\n') f << '\n';
        f << analysis << "\n.end\n";
    }
    struct Remove {
        std::string path;
        ~Remove() { std::remove(path.c_str()); }
    } remove{path};
    const auto strip = [](auto& map) {
        for (auto it = map.begin(); it != map.end();)
            it = it->first.find('#') != std::string::npos ? map.erase(it) : std::next(it);
    };
    const std::size_t card = analysis.rfind("\n.") == std::string::npos ? 0 : analysis.rfind("\n.") + 1;
    const std::string kind = analysis.substr(card, analysis.find_first_of(" \n", card) - card);
    const auto check = [&](const CompareResult& cmp) {
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    };
    NgspiceRunner ngspice;
    Simulator sim;
    try {
        if (kind == ".op") {
            auto expected = ngspice.run_dc(path);
            strip(expected.node_voltages);
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<DCResult>(run.analysis));
            const auto& actual = std::get<DCResult>(run.analysis);
            check(compare_dc(expected, actual, tol));
        } else if (kind == ".dc") {
            auto expected = ngspice.run_dc_sweep(path);
            ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
            strip(expected.voltages);
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
            const auto& actual = std::get<DCSweepResult>(run.analysis);
            EXPECT_EQ(actual.signal_names(), expected.signal_names());
            check(compare_dc_sweep(expected, actual, tol));
        } else if (kind == ".ac") {
            auto expected = ngspice.run_ac(path);
            ASSERT_FALSE(expected.frequency.empty()) << ngspice.diagnostics();
            strip(expected.voltages);
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
            const auto& actual = std::get<ACResult>(run.analysis);
            EXPECT_EQ(actual.signal_names(), expected.signal_names());
            check(compare_ac(expected, actual, tol));
        } else if (kind == ".tran") {
            auto expected = ngspice.run_transient(path);
            ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
            strip(expected.voltages);
            auto ckt = sim.load(path);
            const auto run = sim.run(ckt);
            ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
            const auto& actual = std::get<TransientResult>(run.analysis);
            ASSERT_EQ(actual.time, expected.time);
            EXPECT_EQ(actual.signal_names(), expected.signal_names());
            check(compare_transient(expected, actual, tol));
        } else {
            FAIL() << "unknown analysis card " << kind;
        }
    } catch (const std::exception& e) {
        FAIL() << e.what();
    }
}


} // namespace

class Soi3 : public ::testing::Test {};

// Body at ground, thermal node t floating: a source between drain and ground
// sets the bias; `extra` follows the .model line.
static std::string deck(const std::string& inst, const std::string& model,
                        const std::string& type = "nsoi", double vd = 1.5,
                        double vgf = 0.8, double vgb = 0.2,
                        const std::string& extra = "") {
    char head[256];
    std::snprintf(head, sizeof head,
                  "soi3 deck\nvd d 0 dc %g\nvgf gf 0 dc %g ac 1 pulse(0 1.5 0.2n 0.5n 0.5n 2n 4n)\n"
                  "vgb gb 0 dc %g\nrl d dd 50\n", vd, vgf, vgb);
    return std::string(head) + "m1 dd gf 0 gb 0 t nm " + inst + "\ncl dd 0 50f\n.model nm " +
           type + " level=60 " + model + "\n" + extra;
}

// SOI3noise: thermal noise of the drain and source resistances at the circuit
// temperature plus the self-heating rise, the channel noise and the three
// flicker models selected by NLEV.
TEST_F(Soi3, NoiseMatches) {
    for (int nlev = 0; nlev <= 2; ++nlev) {
        SCOPED_TRACE(nlev);
        const std::string circuit =
            deck("l=1u w=10u m=2", kBase + " rd=10 rs=10 kf=1e-24 af=1.1 latdiff=0.05u nlev=" +
                                       std::to_string(nlev));
        const std::string path = ::testing::TempDir() + "/neospice_soi3_noise.cir";
        { std::ofstream f(path); f << circuit << ".noise v(dd) vgf dec 5 1e3 1e9\n.end\n"; }
        NgspiceRunner ngspice;
        const auto expected = ngspice.run_noise(path);
        Simulator sim;
        auto ckt = sim.load(path);
        const auto actual = sim.run(ckt);
        ASSERT_TRUE(std::holds_alternative<NoiseResult>(actual.analysis));
        const auto cmp = compare_noise(expected, std::get<NoiseResult>(actual.analysis), {1e-9, 1e-30});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        std::remove(path.c_str());
    }
}

TEST_F(Soi3, SelfHeatingNoise) {
    const std::string circuit =
        deck("l=1u w=10u rt=3000 ct=1e-9", kBase + " kf=1e-24 nlev=1");
    const std::string path = ::testing::TempDir() + "/neospice_soi3_noise_t.cir";
    { std::ofstream f(path); f << circuit << ".noise v(dd) vgf dec 5 1e3 1e9\n.end\n"; }
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_noise(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto actual = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(actual.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(actual.analysis), {1e-9, 1e-30});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    std::remove(path.c_str());
}

TEST_F(Soi3, PChannel) {
    match(deck("l=1u w=10u", kBase, "psoi", -1.5, -0.8, -0.2), ".dc vd 0 -3 -0.5 vgf 0 -1.5 -0.5");
    match(deck("l=1u w=10u", kBase + " alpha0=1e-3", "psoi", -1.5, -0.8, -0.2), ".tran 0.05n 3n");
    match(deck("l=1u w=10u", kBase, "psoi", -1.5, -0.8, -0.2), ".ac dec 5 1k 1g");
}

TEST_F(Soi3, OffAndInitialConditions) {
    match(deck("l=1u w=10u off", kBase), ".op");
    match(deck("l=1u w=10u ic=1,0.6,0.1,0", kBase), ".tran 0.05n 3n uic");
    match(deck("l=1u w=10u icvds=1.2 icvgfs=0.7 icvgbs=0.1 icvbs=0", kBase + " rd=10 rs=10"),
          ".dc vd 0 1 0.5");
}

// The instance temperature is TEMP (Celsius) or the circuit temperature; the
// self-heating rise adds to it; a temperature sweep moves the circuit
// temperature only.
TEST_F(Soi3, Temperature) {
    const std::string m = kBase + " chifb=-0.001 chiphi=-0.0005";
    match(deck("l=1u w=10u", m + " tnom=40", "nsoi", 1.5, 0.8, 0.2, ".temp 90\n"), ".dc vd 0 3 0.5");
    match(deck("l=1u w=10u temp=50", m, "nsoi", 1.5, 0.8, 0.2, ".options temp=0\n"), ".op");
    match(deck("l=1u w=10u", m), ".dc temp -40 120 40");
    match(deck("l=1u w=10u rt=3000 ct=1e-9", m), ".dc temp -40 120 40");
}

// No L and W: the defaults of .options defl and defw are used (soi3temp.c
// reads them after the setup, which fixed RT from the given value here).
TEST_F(Soi3, DefaultGeometry) {
    match(deck("rt=2000 ct=1e-9", kBase), ".op");
    match(deck("rt=2000 ct=1e-9", kBase, "nsoi", 1.5, 0.8, 0.2, ".options defl=2u defw=15u\n"),
          ".dc vd 0 3 0.5");
    match(deck("rt=2000", kBase + " rd=5"), ".op");
}

// Five thermal time constants, the model's RTA/CTA scaling and impact ionisation.
TEST_F(Soi3, ThermalNetwork) {
    match(deck("l=1u w=10u rt=2000 ct=1e-9 rt1=1000 ct1=1e-10 rt2=500 ct2=1e-11 rt3=300 "
               "ct3=1e-12 rt4=100 ct4=1e-13", kBase + " alpha0=2e-3 lm=1u"),
          ".tran 0.05n 3n");
    match(deck("l=1u w=10u", kBase + " alpha0=2e-3 lm=1u rta=1e-8 cta=1e-4"),
          ".dc vd 0 3 0.25 vgf 0.5 1.5 0.5");
    match(deck("l=1u w=10u m=3", kBase + " rd=10 rs=10 alpha0=1e-3"),
          ".dc vd 0 3 0.25 vgf 0.5 1.5 0.5");
}

// SOI3ask: instance and operating-point parameters against 47's, after .op.
TEST_F(Soi3, ParameterQueries) {
    const char* const names[] = {"l", "w", "m", "as", "ad", "ab", "nrs", "nrd", "rt", "ct",
                                 "von", "vfbf", "vfbb", "vdsat", "id", "ibs", "ibd", "gmbs",
                                 "gmf", "gmb", "gds", "gbd", "gbs", "vbd",
                                 "vbs", "vgfs", "vgbs", "vds", "sourceconductance",
                                 "drainconductance", "cbd0", "cbs0"};
    std::string circuit = deck("l=1u w=10u m=2 as=1e-12 ad=2e-12 ab=3e-12 nrd=2 nrs=3 rt=2000 "
                               "ct=1e-9",
                               kBase + " rd=10 rs=15 cbd=1e-15 cbs=1e-15 is=1e-12");
    circuit += ".save all";
    for (const char* n : names) circuit += std::string(" @m1[") + n + "]";
    circuit += "\n.op\n.end\n";
    const std::string path = ::testing::TempDir() + "/neospice_soi3_query.cir";
    { std::ofstream f(path); f << circuit; }

    NgspiceRunner ngspice;
    ngspice.load(path);
    ngspice.command("run");
    const auto reference = ngspice.read_last_values("op");

    Simulator sim;
    auto ckt = sim.load(path);
    (void)sim.run(ckt);
    Device* m1 = nullptr;
    for (auto& d : ckt.devices())
        if (d->name() == "m1" || d->name() == "M1") m1 = d.get();
    ASSERT_NE(m1, nullptr);
    for (const char* n : names) {
        const std::string key = std::string("@m1[") + n + "]";
        const auto it = reference.find(key);
        ASSERT_NE(it, reference.end()) << key << "\n" << ngspice.diagnostics();
        const auto value = m1->query_param(n);
        ASSERT_TRUE(value.has_value()) << key;
        EXPECT_NEAR(*value, it->second, 1e-12 * std::fabs(it->second) + 1e-30) << key;
    }
    std::remove(path.c_str());
}

// An SOI3 element needs all six terminals: 47 leaves the missing ones at -1
// and aborts in the sparse matrix. A type name other than NSOI or PSOI is an
// unrecognized parameter and leaves the N type.
TEST_F(Soi3, RefusesWhatNgspice47Aborts) {
    Simulator sim;
    const std::string model = ".model nm nsoi level=60 " + kBase + "\n.op\n.end\n";
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nm1 d d 0 d nm l=1u w=10u\n" + model), ParseError);
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nm1 d d 0 d d nm l=1u w=10u\n" + model), ParseError);
    EXPECT_NO_THROW(sim.parse("x\nvd d 0 1\nm1 d d 0 d d t nm l=1u w=10u\n" + model));
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nm1 d d 0 d d t t nm l=1u w=10u\n" + model), ParseError);
    // ic takes at most four values; the unknown parameter is rejected.
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nm1 d d 0 d d t nm l=1u w=10u ic=1,2,3,4,5\n" + model),
                 ParseError);
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nm1 d d 0 d d t nm l=1u w=10u foo=1\n" + model),
                 ParseError);
    // The N type of a NMOS-named card (47: "unrecognized parameter (nmos)").
    match(deck("l=1u w=10u", kBase, "nmos"), ".op");
    match(deck("l=1u w=10u", kBase, "pmos"), ".op");
}
