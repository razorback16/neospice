// MESA (Z element, NMF/PMF models of LEVEL 2, 3 and 4) against the linked
// ngspice 47: .op, .dc, .ac and .tran of every level with several parameter
// sets, instance geometries and temperatures, the internal resistance nodes,
// the frequency-dependent output conductance, UIC and OFF, and the parameter
// queries. 47's MESA registers no noise routine, so a noise analysis matches
// as well. The decks of 47's tests/mesa directory are run by the same
// comparison in the last group.
#include "framework/live_reference.hpp"

#include "api/neospice.hpp"
#include "parser/netlist_parser.hpp"

#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace neospice;

namespace {

struct Model {
    const char* name;
    const char* params;
};

// One model per level without parasitics, and one with every internal node
// (RD, RS, RG, RI, RF, RDI, RSI) and the temperature parameters.
const Model kModels[] = {
    {"l2", "level=2"},
    {"l2r", "level=2 rd=31 rs=31 rg=5 ri=3 rf=4 rdi=2 rsi=2.5 rtc1=0.002 rtc2=1e-6"},
    {"l2t", "level=2 rd=20 rs=20 vto=-0.8 tvto=0.002 teta0=400 teta1=2 tlambda=300 tmu=300 "
            "xtm0=-1.2 phib1=0.0005 xchi=0.01 tf=27 flo=1e6 delfo=2e5 lambdahf=0.09 ag=0.1 "
            "ks=0.01 vsg=-1"},
    {"l3", "level=3 rd=25 rs=25 rg=4"},
    {"l3r", "level=3 rdi=10 rsi=10 rf=2 ri=2 mu1=0.5 mu2=0.3 xtm1=1 xtm2=2 xtm0=-0.5 tc=0.3 "
            "alpha=0.02 lambdahf=0.1 flo=2e6 delfo=5e5"},
    {"l4", "level=4 rd=25 rs=25 rg=4 ri=2 rf=2"},
    {"l4r", "level=4 rdi=10 rsi=10 epsi=1e-10 nmax=3e16 gamma=2.5 mu1=0.5 mu2=0.3 teta0=500 "
            "tlambda=250 lambdahf=0.12 flo=1e7 delfo=1e6"},
};

struct Instance {
    const char* name;
    const char* params;
};

const Instance kInstances[] = {
    {"a", "l=0.7u w=20u"},
    {"b", "l=1u w=30u m=3"},
    {"c", "l=0.5u w=10u dtemp=30 m=2"},
    {"d", "l=1u w=20u ts=60 td=70"},
};

std::string common_source(const std::string& model, const std::string& inst,
                          const std::string& type = "nmf") {
    return "mesa common source\n"
           "vds vd 0 dc 2\n"
           "vgs gt 0 dc -0.6 ac 1 pulse(-1.4 0.1 0.2n 0.5n 0.5n 2n 4n)\n"
           "rl vd dn 100\n"
           "z1 dn gt 0 m " + inst + "\n"
           "cl dn 0 100f\n"
           ".model m " + type + " " + model + "\n";
}

const char* const kAnalyses[] = {
    ".op",
    ".dc vds 0 3 0.25 vgs -1.4 0.2 0.4",
    ".ac dec 8 1k 100g",
    ".tran 0.05n 6n",
};


// Defined after the grid test. See its comment.
void match(const std::string& circuit, const std::string& analysis,
           Tolerance tol = {1e-12, 1e-18});

} // namespace

class MesaGrid : public ::testing::TestWithParam<std::pair<int, int>> {};

TEST_P(MesaGrid, MatchesNgspice47) {
    const auto [mi, ii] = GetParam();
    const std::string circuit = common_source(kModels[mi].params, kInstances[ii].params);
    SCOPED_TRACE(std::string(kModels[mi].name) + "/" + kInstances[ii].name);
    for (const char* analysis : kAnalyses) match(circuit, analysis);
}

INSTANTIATE_TEST_SUITE_P(
    ModelsAndInstances, MesaGrid,
    ::testing::ValuesIn([] {
        std::vector<std::pair<int, int>> grid;
        for (int m = 0; m < static_cast<int>(std::size(kModels)); ++m)
            for (int i = 0; i < static_cast<int>(std::size(kInstances)); ++i)
                grid.emplace_back(m, i);
        return grid;
    }()),
    [](const ::testing::TestParamInfo<std::pair<int, int>>& info) {
        return std::string(kModels[info.param.first].name) + "_" +
               kInstances[info.param.second].name;
    });

namespace {

// live::expect_match with the device-internal node vectors of 47 ("z1#gate",
// "z1#gd") left out of the reference: neospice does not publish internal
// nodes. The vectors of every other node and branch must match.
void match(const std::string& circuit, const std::string& analysis, Tolerance tol) {
    const std::string title = circuit.substr(0, circuit.find('\n')) + " / " + analysis;
    SCOPED_TRACE(title);
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_mesa_" +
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

class Mesa : public ::testing::Test {};

// ic=icvds, icvgs under UIC at each level; the .ic and instance conditions.
TEST_F(Mesa, UicInitialConditions) {
    match(common_source("level=2 rd=20 rs=20 rg=3", "l=1u w=20u icvds=1 icvgs=-0.4") +
                           ".ic v(dn)=1\n",
                       ".tran 0.05n 3n uic");
    match(common_source("level=3 rdi=5 rsi=5", "l=1u w=20u icvds=1.5 icvgs=-0.3"),
                       ".tran 0.05n 3n uic");
    match(common_source("level=4 rf=5 ri=5", "l=1u w=20u"), ".tran 0.05n 3n uic");
}

TEST_F(Mesa, OffDevice) {
    match(common_source("level=2 rd=20 rs=20", "l=1u w=20u off"), ".op");
    match(common_source("level=3 rd=20 rs=20", "l=1u w=20u off"),
                       ".tran 0.05n 3n");
}

// 47's MESA supports the N type only: a PMF model is reported and run as NMF.
TEST_F(Mesa, PmfRunsAsNmf) {
    match(common_source("level=2 rd=20 rs=20", "l=1u w=20u", "pmf"), ".op");
    match(common_source("level=3", "l=1u w=20u", "pmf"),
                       ".dc vgs -1.4 0.2 0.1");
}

// The instance temperatures TD and TS come from the circuit temperature of
// the setup; a temperature sweep moves only the model temperature.
TEST_F(Mesa, TemperatureOfCircuitAndInstance) {
    match(common_source("level=2 rd=20 rs=20 tvto=0.002 phib1=0.0004 tlambda=330 "
                                     "teta0=500 teta1=1", "l=1u w=20u") + ".temp 85\n",
                       ".dc vds 0 3 0.25");
    match(common_source("level=3 rdi=10 rsi=10 rtc1=0.003 rtc2=2e-6 xtm0=-1 "
                                     "teta0=500 tlambda=330", "l=1u w=20u dtemp=15") +
                           ".options temp=-30 tnom=40\n",
                       ".op");
    match(common_source("level=4 rdi=10 rsi=10 rtc1=0.003 xtm0=-1.2", "l=1u w=20u"),
                       ".dc temp -40 120 20");
    match(common_source("level=2 rd=10 rs=10 tvto=0.003 rtc1=0.002",
                                     "l=1u w=20u dtemp=-20 m=2"),
                       ".dc temp -40 120 20");
    match(common_source("level=2 rd=10 rs=10 tf=100 flo=1e6 delfo=1e5 lambdahf=0.1",
                                     "l=1u w=20u") + ".options temp=70\n",
                       ".ac dec 5 1e3 1e11");
    match(common_source("level=3 rd=10 rs=10", "l=1u w=20u ts=40 td=60") +
                           ".options temp=90\n",
                       ".op");
}

// DELFO, FLO and LAMBDAHF: the output conductance moves with frequency.
TEST_F(Mesa, FrequencyDependentOutputConductance) {
    match(common_source("level=3 delfo=3e6 flo=1e8 lambdahf=0.3 rd=10 rs=10 rf=3 ri=3",
                                     "l=1u w=20u m=2"),
                       ".ac lin 40 1e6 3e9");
    match(common_source("level=4 delfo=3e6 flo=1e8 lambdahf=0.3", "l=1u w=20u m=0.5"),
                       ".ac lin 40 1e6 3e9");
    match(common_source("level=2 delfo=1e9 flo=2e9 lambdahf=0.2 tf=60", "l=1u w=20u"),
                       ".ac dec 10 1e6 1e11");
}

// Sidegating (KS, VSG) and the gate correction current (AG).
TEST_F(Mesa, SidegatingAndGateCurrent) {
    match(common_source("level=3 ks=0.05 vsg=-1.5 ag=0.2", "l=1u w=20u"),
                       ".dc vgs -1.4 0.2 0.1");
    match(common_source("level=3 ks=0.05 vsg=-1.5 rs=30 rsi=4 ag=0.2", "l=1u w=20u"),
                       ".dc vgs -1.4 0.2 0.1");
}

// Reverse operation (drain below source) takes the inverse branch of MESAload.
TEST_F(Mesa, ReverseOperation) {
    for (const char* level : {"level=2", "level=3", "level=4"}) {
        const std::string circuit = std::string("mesa reverse\n"
                                                "vds vd 0 dc -1\n"
                                                "vgs gt 0 dc -0.3 ac 1\n"
                                                "z1 vd gt 0 m l=1u w=20u\n"
                                                ".model m nmf ") + level + " rd=10 rs=10\n";
        match(circuit, ".dc vds -2 2 0.1 vgs -1 0 0.5");
        match(circuit, ".ac dec 5 1e6 1e10");
    }
}

// Instances of one model share its temperature pass; each keeps its own
// geometry, M and temperatures. 47's MESAload reverses every later instance
// of a call once one of them has VDS < 0 (docs/source-compatibility.md), so
// the instance 47 loads first, the last one listed, sits between two voltage
// sources: with RD = RS = 0 its VDS is fixed positive and nothing follows it
// reversed. Instances of the other Z-card devices load in calls of their own.
TEST_F(Mesa, SharedModelSeveralInstances) {
    const std::string circuit =
        "mesa instances\n"
        "vdd vd 0 3\n"
        "vin gi 0 dc 0.1 ac 1 pulse(-1.5 0.2 0.1n 0.4n 0.4n 1.5n 4n)\n"
        "rl1 vd dn 150\n"
        "z1 dn gi 0 m l=1u w=20u\n"
        "z2 vd gi 0 m l=0.5u w=40u m=2 dtemp=10\n"
        ".model m nmf level=2 rg=2 ri=2 rf=2 rtc1=0.002\n";
    for (const char* a : {".op", ".dc vdd 1 3 0.5 vin -1.5 0.5 0.5", ".ac dec 8 1k 100g",
                          ".tran 0.05n 6n"})
        match(circuit, a);
}

// MESA next to the other Z-card devices: each type loads in its own call and
// in the DEVices order of 47 (MES, MESA, ...), which fixes the matrix order.
TEST_F(Mesa, BesideOtherZCardDevices) {
    const std::string circuit =
        "mesa with mes, hfet1, hfet2\n"
        "vdd vd 0 3\n"
        "vin gx 0 dc 0.1 ac 1 pulse(-1.5 0.2 0.1n 0.4n 0.4n 1.5n 4n)\n"
        "rin gx gi 1k\n"
        "rl1 vd d1 150\nrl2 vd d2 150\nrl3 vd d3 150\nrl4 vd d4 150\n"
        "z1 d1 gi 0 ma l=1u w=20u\n"
        "z2 d2 gi 0 mb\n"
        "z3 d3 gi 0 mc l=1u w=20u\n"
        "z4 d4 gi 0 md l=1u w=20u\n"
        ".model ma nmf level=3 rd=10 rs=10 rg=2\n"
        ".model mb nmf level=1 rd=10 rs=10\n"
        ".model mc nhfet level=5 rd=10 rs=10\n"
        ".model md nhfet level=6 rd=10 rs=10\n";
    for (const char* a : {".op", ".dc vdd 1 3 0.5 vin -1.5 0.5 0.5", ".ac dec 8 1k 100g",
                          ".tran 0.05n 6n"})
        match(circuit, a);
}

// 47 gives MESA no noise routine: the device adds nothing to a noise analysis.
TEST_F(Mesa, NoiseAnalysisMatches) {
    const std::string circuit =
        common_source("level=2 rd=10 rs=10 rg=2", "l=1u w=20u");
    const std::string path = ::testing::TempDir() + "/neospice_mesa_noise.cir";
    {
        std::ofstream f(path);
        f << circuit << ".noise v(dn) vgs dec 5 1e3 1e9\n.end\n";
    }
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

// MESAask: the instance and operating-point parameters against 47's. After
// .op the bias values are compared; the charges, which 47 sets in the small-
// signal load, after .ac.
TEST_F(Mesa, ParameterQueries) {
    const char* const bias[] = {"vgs", "vgd", "cg", "cd", "cgd", "gm", "gds", "ggs", "ggd", "cs",
                                "l", "w", "m", "td", "ts", "dtemp", "icvds", "icvgs"};
    const char* const charges[] = {"qgs", "cqgs", "qgd", "cqgd"};
    for (const char* level : {"level=2", "level=3", "level=4"}) {
        for (const bool ac : {false, true}) {
            SCOPED_TRACE(std::string(level) + (ac ? " ac" : " op"));
            const auto names = ac ? std::vector<std::string>(std::begin(charges), std::end(charges))
                                  : std::vector<std::string>(std::begin(bias), std::end(bias));
            std::string circuit = std::string("mesa query\nvds vd 0 dc 2\nvgs gt 0 dc -0.6 ac 1\n"
                                              "rl vd dn 100\n"
                                              "z1 dn gt 0 m l=1u w=20u m=2 td=50 ts=40 dtemp=3\n"
                                              ".model m nmf ") + level +
                                  " rd=10 rs=10 rg=2 ri=2 rf=2\n.save all";
            for (const auto& n : names) circuit += " @z1[" + n + "]";
            circuit += ac ? "\n.ac lin 1 1meg 1meg\n.end\n" : "\n.op\n.end\n";
            const std::string path = ::testing::TempDir() + "/neospice_mesa_query.cir";
            { std::ofstream f(path); f << circuit; }

            NgspiceRunner ngspice;
            ngspice.load(path);
            ngspice.command("run");
            const auto reference = ngspice.read_last_values(ac ? "ac" : "op");

            Simulator sim;
            auto ckt = sim.load(path);
            (void)sim.run(ckt);
            Device* z1 = nullptr;
            for (auto& d : ckt.devices())
                if (d->name() == "z1" || d->name() == "Z1") z1 = d.get();
            ASSERT_NE(z1, nullptr);
            for (const auto& n : names) {
                const std::string key = "@z1[" + n + "]";
                const auto it = reference.find(key);
                ASSERT_NE(it, reference.end()) << key << "\n" << ngspice.diagnostics();
                const auto value = z1->query_param(n);
                ASSERT_TRUE(value.has_value()) << key;
                EXPECT_NEAR(*value, it->second, 1e-12 * std::fabs(it->second) + 1e-30) << key;
            }
            std::remove(path.c_str());
        }
    }
}

// What 47 rejects on a MESA element line is rejected here: its instance table
// has no AREA, IC or TEMP parameter, and an unlabeled value would be AREA.
TEST_F(Mesa, RefusesWhatNgspice47Refuses) {
    Simulator sim;
    const std::string tail = ".model m nmf level=2\n.op\n.end\n";
    EXPECT_NO_THROW(sim.parse("x\nvd d 0 1\nz1 d 0 0 m l=1u w=10u td=30 ts=31 dtemp=2 "
                              "icvds=1 icvgs=-1 off\n" + tail));
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nz1 d 0 0 m ic=1,0.5\n" + tail), ParseError);
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nz1 d 0 0 m 2\n" + tail), ParseError);
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nz1 d 0 0 m area=2\n" + tail), ParseError);
    EXPECT_THROW(sim.parse("x\nvd d 0 1\nz1 d 0 0 m temp=40\n" + tail), ParseError);
}

// The decks of 47's tests/mesa directory that finish in 47.
TEST_F(Mesa, NgspiceTestDecks) {
    // ngspice 47's MESAload declares INVERSE once per call and never clears
    // it, so one instance with VDS < 0 reverses every later instance of the
    // call (docs/source-compatibility.md). In the original deck the depletion
    // load z2 loads first and reverses z1 during the first iterations; the
    // deck below lists z2 first, which makes 47 load z1 first, and z1 never
    // has VDS < 0. The same circuit, without the defect.
    match("* DCFL GaAs MESFET gate\n"
          "vdd vd 0 dc 3\nvin dn 0 dc 0\n"
          "z2 vd gt gt depl l=1u w=10u\nz1 gt dn 0 enha l=1u w=10u\n"
          ".model enha nmf level=2 rd=31 rs=31 vto=0.1 astar=0\n"
          ".model depl nmf level=2 rd=31 rs=31 vto=-1.0 astar=0\n",
          ".dc vin 0 3.0 0.05");
    match("* mesa11\nvds vd 0\nvids vd gt dc 0\nvgs dn 0 dc 0\n"
                       "z1 gt dn 0 mesmod l=1u w=20u\n"
                       ".model mesmod nmf level=2\n",
                       ".dc vds 0 2 0.05 vgs -1.2 0 0.4");
    match("* mesa13\nvds vd 0 dc 0\nvgs gt 0 dc 0\n"
                       "z1 0 gt 0 mesmod l=1u w=20u\n"
                       ".model mesmod nmf(level=2 rd=31 rs=31 rg=10)\n",
                       ".dc vgs -3 0.4 0.05");
    match("* mesa21\nvds vd 0 dc 0\nvgs gt 0 dc 0\n"
                       "z1 dn gt 0 mesmod l=1u w=150u\nvid vd dn dc 0\n"
                       ".model mesmod nmf level=3 rdi=2.7 rsi=2.7 mu=0.2 m=2.2 vto=-2.04\n",
                       ".dc vds 0 4 0.05 vgs -1.5 0.5 0.5");
    match("* mesa15\nvds vd 0 dc 2\nvgs dn 0 dc 0\nvids vd gt dc 0\n"
                       "z1 gt dn 0 mesmod l=1u w=20u ts=400 td=400\n"
                       ".model mesmod nmf level=2 rd=31 rs=31\n",
                       ".dc vgs -3 0 0.05");
}

