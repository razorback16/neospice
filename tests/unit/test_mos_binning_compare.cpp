// Binned MOS models against ngspice 47.
//
// An M card names "nch" where the deck has .model nch.1, nch.2, ... with LMIN,
// LMAX, WMIN and WMAX, and 47 INPgetModBin (spicelib/parser/inpgmod.c) takes
// the bin that holds the scaled L and W. The bins of a deck differ in VTH0, so
// the operating point tells which bin was taken.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

using namespace neospice;

namespace {

const std::string kBsim3 = "level=8 version=3.3.0 tox=4n";
const std::string kBsim4 = "level=14 version=4.8.2 toxe=4n";

std::string write_file(const std::string& name, const std::string& text) {
    static const auto dir = [] {
        auto d = std::filesystem::temp_directory_path() /
                 ("neospice_mos_binning_" + std::to_string(::getpid()));
        std::filesystem::create_directories(d);
        return d;
    }();
    static std::atomic<int> counter{0};
    const auto path = dir / (name + "_" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

std::string bin(const std::string& name, const std::string& model, const std::string& l,
                const std::string& w, const std::string& vth0) {
    const auto range = [](const std::string& key, const std::string& r) {
        const auto colon = r.find(':');
        return " " + key + "min=" + r.substr(0, colon) + " " + key + "max=" + r.substr(colon + 1);
    };
    return ".model " + name + " " + model + range("l", l) + range("w", w) +
           (vth0.empty() ? "" : " vth0=" + vth0) + "\n";
}

// Four bins that share the edges L = 0.5u and W = 2u.
std::string four_bins(const std::string& model = "nmos " + kBsim3) {
    return bin("nch.1", model, "0.18u:0.5u", "0.5u:2u", "0.37") +
           bin("nch.2", model, "0.18u:0.5u", "2u:20u", "0.44") +
           bin("nch.3", model, "0.5u:2u", "0.5u:2u", "0.51") +
           bin("nch.4", model, "0.5u:2u", "2u:20u", "0.58");
}

std::string wide_bin(const std::string& name, const std::string& w = "0.5u:20u") {
    return bin(name, "nmos " + kBsim3, "0.18u:2u", w, "0.8");
}

std::string deck(const std::string& body) {
    return "binning\nvdd vdd 0 1.5\nvg g 0 1\n" + body + "\n.op\n.end\n";
}

// One transistor per geometry, each with its own drain node.
std::string mosfets(const std::vector<std::string>& geometries, const std::string& model = "nch") {
    std::string text;
    int i = 0;
    for (const auto& geometry : geometries) {
        const std::string n = std::to_string(++i);
        text += "m" + n + " d" + n + " g 0 0 " + model + " " + geometry + "\nr" + n + " vdd d" + n +
                " 100\n";
    }
    return text;
}

const std::vector<std::string> kOneEach = {"w=1u l=0.3u", "w=5u l=0.3u", "w=1u l=1u",
                                           "w=5u l=1u"};

struct Case {
    std::string name;
    std::string body;
};

void expect_matches(const std::vector<Case>& cases) {
    NgspiceRunner ngspice;
    for (const auto& [name, body] : cases) {
        SCOPED_TRACE(name);
        const auto path = write_file(name, deck(body));
        const auto expected = ngspice.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
        Simulator sim;
        auto ckt = sim.load(path);
        const auto actual = sim.run_dc(ckt);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_dc(expected, actual, {1e-12, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                  cmp.signals.size());
    }
}

// The batch output of the ngspice 47 CLI (a deck error detaches the shared
// library, see test_options_scale_compare.cpp).
std::string ngspice_batch(const std::string& path) {
    FILE* pipe = popen(("ngspice -b " + path + " 2>&1").c_str(), "r");
    if (!pipe) return {};
    std::string out;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) out += buffer;
    pclose(pipe);
    return out;
}

void expect_both_refuse(const std::vector<Case>& cases) {
    const std::string message = "could not find a valid modelname";
    for (const auto& [name, body] : cases) {
        SCOPED_TRACE(name);
        const auto path = write_file(name, deck(body));
        const auto output = ngspice_batch(path);
        EXPECT_NE(output.find(message), std::string::npos) << output;
        try {
            Simulator().load(path);
            ADD_FAILURE() << "neospice accepts the deck";
        } catch (const ParseError& e) {
            EXPECT_NE(std::string(e.what()).find(message), std::string::npos) << e.what();
        }
    }
}

double drain(const DCResult& result) { return result.voltage("d1"); }

double drain_of(const std::string& body) {
    Simulator sim;
    auto ckt = sim.parse(deck(body));
    return drain(sim.run_dc(ckt));
}

} // namespace

// Each model of the decks below gives the same device another drain voltage.
TEST(MosBinningCompare, BinnedDevices) {
    const std::string pmos =
        bin("pch.1", "pmos " + kBsim4, "0.18u:0.5u", "2u:20u", "-0.4") +
        bin("pch.2", "pmos " + kBsim4, "0.5u:2u", "0.5u:2u", "-0.5") +
        "vpg pg 0 0.4\nm1 d1 pg vdd vdd pch w=1u l=1u\nr1 d1 0 100\n"
        "m2 d2 pg vdd vdd pch w=5u l=0.3u\nr2 d2 0 100";
    // The HiSIM threshold follows VFBC. HiSIM_HV needs a longer channel.
    const auto hisim = [](const std::string& model, const std::string& short_l,
                          const std::string& long_l) {
        std::string text;
        int n = 0;
        for (const auto& l : {short_l, long_l})
            for (const char* w : {"0.5u:2u", "2u:20u"}) {
                ++n;
                text += bin("nch." + std::to_string(n), "nmos " + model + "=-0." +
                            std::to_string(80 + 4 * n), l, w, "");
            }
        return text;
    };
    expect_matches({
        {"bsim3", four_bins() + mosfets(kOneEach)},
        {"bsim3v32", four_bins("nmos level=49 version=3.2.4 tox=4n") + mosfets(kOneEach)},
        {"bsim4", four_bins("nmos " + kBsim4) + mosfets(kOneEach)},
        {"bsim4v5", four_bins("nmos level=54 version=4.5 toxe=4n") + mosfets(kOneEach)},
        {"bsim4v7", four_bins("nmos level=54 version=4.7 toxe=4n") + mosfets(kOneEach)},
        {"hisim2", hisim("level=68 vfbc", "0.18u:0.5u", "0.5u:2u") + mosfets(kOneEach)},
        {"hisimhv", hisim("level=73 version=2.2 tox=7n nsubc=1e16 vfbc", "1u:4u", "4u:20u") +
                        mosfets({"w=1u l=2u", "w=5u l=2u", "w=1u l=5u", "w=5u l=5u"})},
        {"pmos", pmos},
    });
}

// Both edges belong to a bin, with an absolute tolerance of 1e-9 m, and the
// last card of the deck wins where two bins hold the device.
TEST(MosBinningCompare, EdgesAndTolerance) {
    const std::vector<std::string> edges = {
        "w=2u l=0.3u",         "w=1u l=0.5u",         "w=2u l=0.5u",
        "w=0.5u l=0.18u",      "w=20u l=2u",          "w=2.0005u l=0.5u",
        "w=2.002u l=0.502u",   "w=1.9995u l=0.4995u", "w=1.998u l=0.498u",
        "w=20.0009u l=2.0009u", "w=0.4991u l=0.1791u"};
    expect_matches({{"bsim3", four_bins() + mosfets(edges)},
                    {"bsim4", four_bins("nmos " + kBsim4) + mosfets(edges)}});
    expect_both_refuse({
        {"w_low", four_bins() + mosfets({"w=0.4989u l=1u"})},
        {"w_high", four_bins() + mosfets({"w=20.0011u l=1u"})},
        {"l_low", four_bins() + mosfets({"w=1u l=0.1789u"})},
        {"l_high", four_bins() + mosfets({"w=1u l=2.0011u"})},
    });
}

TEST(MosBinningCompare, OverlapDuplicateAndExactName) {
    const std::string exact = ".model nch nmos level=8 version=3.3.0 vth0=0.9 tox=4n\n";
    auto with_exact = kOneEach;
    with_exact.push_back("w=100u l=1u");
    expect_matches({
        {"later_bin", four_bins() + wide_bin("nch.7") + mosfets(kOneEach)},
        {"earlier_bin", wide_bin("nch.7") + four_bins() + mosfets(kOneEach)},
        {"bins_last", mosfets(kOneEach) + four_bins() + wide_bin("nch.10", "0.5u:1.5u")},
        {"duplicate_name", four_bins() + wide_bin("nch.1") + mosfets(kOneEach)},
        {"exact_after", four_bins() + exact + mosfets(with_exact)},
        {"exact_before", exact + four_bins() + mosfets(with_exact)},
        {"explicit_bin", four_bins() + mosfets(kOneEach, "nch.2")},
        {"other_names", four_bins() + wide_bin("nch.a") + wide_bin("nch.1.5") + mosfets(kOneEach)},
        {"unknown_version",
         four_bins() + bin("nch.7", "nmos level=8 version=9.9", "0.18u:2u", "0.5u:20u", "0.8") +
             mosfets(kOneEach)},
        {"no_wmax",
         four_bins() + ".model nch.7 nmos level=8 lmin=0.18u lmax=2u wmin=0.5u vth0=0.8\n" +
             mosfets(kOneEach)},
        {"other_type", four_bins() + ".model nch.9 d is=1e-14\n" + mosfets(kOneEach)},
    });
}

TEST(MosBinningCompare, NoBinHoldsTheDevice) {
    std::vector<Case> cases = {
        {"no_w", four_bins() + mosfets({"l=1u"})},
        {"no_l", four_bins() + mosfets({"w=1u"})},
        {"no_limits", ".model nch.1 nmos level=8 vth0=0.4\n" + mosfets({"w=1u l=1u"})},
    };
    // 47 does not bin the other MOS levels.
    for (const char* level : {"1", "2", "3", "6", "9", "10"})
        cases.push_back({"level" + std::string(level),
                         ".model nch.1 nmos level=" + std::string(level) +
                             " lmin=0.18u lmax=2u wmin=0.5u wmax=20u\n" + mosfets({"w=1u l=1u"})});
    expect_both_refuse(cases);
}

// L and W carry `.options scale`. NF divides W when WNFLAG on the card, or
// else the wnflag variable, is not 0.
TEST(MosBinningCompare, ScaleFingersAndMultiplier) {
    std::vector<Case> cases = {
        {"scale", ".options scale=1u\n" + four_bins() +
                      mosfets({"w=1 l=0.3", "w=5 l=0.3", "w=1 l=1", "w=5 l=1"})},
        {"multiplier", four_bins() + mosfets({"w=1u l=1u m=3", "w=5u l=0.3u m=0.5"})},
        {"subckt_option", four_bins("nmos " + kBsim4) +
                              ".subckt a d g\n.options wnflag=1\nm1 d g 0 0 nch w=5u l=1u nf=3\n"
                              ".ends\nx1 d1 g a\nr1 vdd d1 100"},
    };
    for (const std::string flag : {"", " wnflag=0", " wnflag=1"})
        for (const std::string option :
             {"", ".options wnflag=1\n", ".options wnflag=0\n", ".options wnflag\n",
              ".options wnflag=0.9\n", ".options wnflag=1.9\n"})
            cases.push_back({"fingers", option + four_bins("nmos " + kBsim4) +
                                            mosfets({"w=5u l=1u nf=3" + flag,
                                                     "w=3u l=0.3u nf=3" + flag})});
    expect_matches(cases);

    // A variable set outside the deck.
    const auto body = four_bins("nmos " + kBsim4) + mosfets({"w=5u l=1u nf=3"});
    Simulator sim;
    sim.set_variable("wnflag", FrontEndVariable::number(1));
    auto ckt = sim.parse(deck(body));
    EXPECT_EQ(drain(sim.run_dc(ckt)), drain_of(".options wnflag=1\n" + body));
    EXPECT_NE(drain_of(body), drain_of(".options wnflag=1\n" + body));
}

TEST(MosBinningCompare, SubcircuitScopes) {
    const std::string open = ".subckt inv d g ww=1u ll=1u\n";
    const std::string close = "m1 d g 0 0 nch w={ww} l={ll}\n.ends\n";
    const auto use = [](const std::vector<std::string>& params) {
        std::string text;
        int i = 0;
        for (const auto& p : params) {
            const std::string n = std::to_string(++i);
            text += "x" + n + " d" + n + " g inv " + p + "\nr" + n + " vdd d" + n + " 100\n";
        }
        return text;
    };
    const std::vector<std::string> sizes = {"", "ww=5u ll=0.3u", "ww=1u ll=0.5u"};
    const std::string exact = ".model nch nmos level=8 version=3.3.0 vth0=0.9 tox=4n\n";
    const std::string nested =
        ".subckt inv d g\n" + four_bins() + ".subckt inner d g w=1u l=1u\n@" +
        "m1 d g 0 0 nch w={w} l={l}\n.ends inner\nx1 d g inner\nx2 d g inner w=5u l=0.3u\n"
        ".ends inv\n";
    const auto nest = [&](const std::string& inner_bins) {
        auto text = nested;
        text.replace(text.find('@'), 1, inner_bins);
        return text;
    };
    std::string split = four_bins();
    for (const auto& [from, to] : {std::pair<std::string, std::string>{"wmax=2u", "wmax={ww*2}"},
                                   {"wmin=2u", "wmin={ww*2}"}})
        for (std::size_t p; (p = split.find(from)) != std::string::npos;)
            split.replace(p, from.size(), to);
    expect_matches({
        {"local", open + four_bins() + close + use(sizes)},
        {"global", four_bins() + open + close + use(sizes)},
        {"local_hides_global", four_bins() + open + wide_bin("nch.1") + close + use(sizes)},
        {"local_hides_exact", exact + open + four_bins() + close + use(sizes) +
                                  "m9 d9 g 0 0 nch w=1u l=1u\nr9 vdd d9 100"},
        {"local_exact", four_bins() + open + exact + close + use(sizes) +
                            "m9 d9 g 0 0 nch w=1u l=1u\nr9 vdd d9 100"},
        {"nested", nest("") + use({""})},
        {"nested_inner_bins", nest(wide_bin("nch.1")) + use({""})},
        {"limits_from_parameters", open + split + close + use({"", "ww=0.7u", "ww=9u"})},
    });
    expect_both_refuse({{"local_bins_miss", exact + four_bins() + open +
                                                wide_bin("nch.1", "0.5u:3u") + close +
                                                use({"ww=5u"})}});
}

TEST(MosBinningCompare, ExpressionsAndCardForms) {
    expect_matches({
        {"expressions", ".param ww=3u ll='0.25u*2' k=2\n" + four_bins() +
                            mosfets({"w={ww*k} l='ll+0.01u'", "w='ww/k' l={ll}", "l = 1u w = ww",
                                     "w=1u w=5u l=1u l=0.3u", "ad=1p l=1u as=1p w=5u pd=2u off"})},
        {"case_and_commas", four_bins() + "M1 D1,G,0,0 NCH W=1U L=1U\nr1 vdd d1 100\n"
                                "m2 d2 g 0 0 nch w=5u l=1u\nr2 vdd d2 100"},
        {"dotted_name", bin("sky.nch.1", "nmos " + kBsim3, "0.18u:2u", "0.5u:2u", "0.4") +
                            bin("sky.nch.2", "nmos " + kBsim3, "0.18u:2u", "2u:20u", "0.5") +
                            mosfets(kOneEach, "sky.nch")},
        {"conditional", ".param sel=1\n.if (sel==1)\n" + four_bins() +
                            ".else\n.model nch nmos level=1\n.endif\n" + mosfets(kOneEach)},
        // The braces of the other top-level semiconductor cards.
        {"other_cards", ".param a=2\n.model dm d is=1e-14\n.model qm npn\n.model jm njf\n"
                        "d1 g d1 dm area={a*1.5}\nr1 d1 0 100\nq1 vdd g e1 qm area='a+1'\n"
                        "r2 e1 0 100\nj1 vdd 0 s1 jm area={a}\nr3 s1 0 100"},
    });
}

// Every way to change L or W after the deck is written takes the bin again.
TEST(MosBinningCompare, ParameterChangesTakeTheBinAgain) {
    const auto body = [](const std::string& w) {
        return ".param w=" + w + "\n" + four_bins() + mosfets({"w={w} l=1u"});
    };
    const double narrow = drain_of(body("1u")), wide = drain_of(body("5u"));
    ASSERT_NE(narrow, wide);
    expect_matches({{"narrow", body("1u")}, {"wide", body("5u")}});

    Simulator sim;
    std::vector<SweepPoint> points(12);
    for (std::size_t i = 0; i < points.size(); ++i)
        points[i].parameters["w"] = i % 3 == 0 ? 1e-6 : i % 3 == 1 ? 5e-6 : 50e-6;
    const auto sweep = sim.run_sweep(deck(body("1u")), points, {.workers = 4});
    ASSERT_EQ(sweep.samples.size(), points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& sample = sweep.samples[i];
        if (i % 3 == 2) {
            EXPECT_NE(sample.error.find("could not find a valid modelname"), std::string::npos);
            continue;
        }
        ASSERT_TRUE(sample.error.empty()) << sample.error;
        EXPECT_EQ(drain(std::get<DCResult>(sample.result->analysis)), i % 3 == 0 ? narrow : wide);
    }

    auto stepped = deck(body("1u"));
    stepped.insert(stepped.find(".op"), ".step param w 1u 5u 4u\n");
    auto ckt = sim.parse(stepped);
    const auto result = sim.run(ckt);
    ASSERT_TRUE(result.step);
    ASSERT_EQ(result.step->results.size(), 2u);
    EXPECT_EQ(drain(std::get<DCResult>(result.step->results[0].analysis)), narrow);
    EXPECT_EQ(drain(std::get<DCResult>(result.step->results[1].analysis)), wide);

    // The W of a device cannot be set directly, so no stale bin can result.
    SweepPoint device;
    device.device_values["m1"] = 5e-6;
    EXPECT_FALSE(sim.run_sweep(deck(body("1u")), {device}).samples[0].error.empty());
}

TEST(MosBinningCompare, CircuitApi) {
    const std::string w[] = {"1u", "5u", "2u"};
    const double width[] = {1e-6, 5e-6, 2e-6};
    const auto library = write_file(
        "library", four_bins() + ".subckt inv d g w=1u\nm1 d g 0 0 nch w={w} l=1u\n.ends\n");
    for (int i = 0; i < 3; ++i) {
        SCOPED_TRACE(w[i]);
        const double expected = drain_of(four_bins() + mosfets({"w=" + w[i] + " l=1u"}));
        for (const bool include : {true, false}) {
            Circuit ckt;
            const auto vdd = ckt.node("vdd"), g = ckt.node("g"), d = ckt.node("d1");
            if (include) {
                ckt.include(library);
            } else {
                std::istringstream cards(four_bins());
                for (std::string card; std::getline(cards, card);) ckt.model(card);
            }
            ckt.V("vdd", vdd, GND, 1.5);
            ckt.V("vg", g, GND, 1.0);
            ckt.R("r1", vdd, d, 100);
            ckt.M("m1", d, g, GND, GND, "NCH", width[i], 1e-6);
            EXPECT_THROW(ckt.M("m2", d, g, GND, GND, "nch", 50e-6, 1e-6), std::invalid_argument);
            ckt.finalize();
            EXPECT_NEAR(drain(Simulator().run_dc(ckt)), expected, 1e-12);
        }
        Circuit ckt;
        ckt.include(library);
        ckt.V("vdd", ckt.node("vdd"), GND, 1.5);
        ckt.V("vg", ckt.node("g"), GND, 1.0);
        ckt.R("r1", ckt.node("vdd"), ckt.node("d1"), 100);
        ckt.X("x1", "inv", {"d1", "g"}, {{"w", w[i]}});
        ckt.finalize();
        EXPECT_NEAR(drain(Simulator().run_dc(ckt)), expected, 1e-12);
    }
}

TEST(MosBinningCompare, SweepAcAndTransient) {
    const std::string body = "binning\n.options temp=85\nvdd vdd 0 1.5\nvg g 0 1 ac 1 "
                             "pulse(0 1.5 1n 0.1n 0.1n 5n 10n)\n" +
                             four_bins("nmos " + kBsim4) + mosfets(kOneEach);
    NgspiceRunner ngspice;
    Simulator sim;
    const auto check = [&](const CompareResult& cmp) {
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    };
    {
        const auto path = write_file("dc", body + ".dc vg 0 1.5 0.1\n.end\n");
        const auto expected = ngspice.run_dc_sweep(path);
        auto ckt = sim.load(path);
        check(compare_dc_sweep(expected, std::get<DCSweepResult>(sim.run(ckt).analysis),
                               {1e-12, 1e-15}));
    }
    {
        const auto path = write_file("ac", body + ".ac dec 3 1k 1g\n.end\n");
        const auto expected = ngspice.run_ac(path);
        auto ckt = sim.load(path);
        check(compare_ac(expected, std::get<ACResult>(sim.run(ckt).analysis), {1e-12, 1e-15}));
    }
    {
        const auto path = write_file("tran", body + ".tran 0.1n 20n\n.end\n");
        const auto expected = ngspice.run_transient(path);
        auto ckt = sim.load(path);
        check(compare_transient(expected, std::get<TransientResult>(sim.run(ckt).analysis),
                                {1e-9, 1e-12}));
    }
}
