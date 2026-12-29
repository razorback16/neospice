// Self-heating of the VDMOS and of the diode (instance flag `thermal`) against
// ngspice 47: the electro-thermal solution in every analysis, the terminal
// forms, and the AC terms that ngspice 47 stamps wrongly
// (docs/source-compatibility.md, "Self-heating"), which are tested against the
// derivatives of ngspice 47's own DC solutions and against circuits without
// the defects.
#include "framework/live_reference.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

using namespace neospice;

namespace {

constexpr Tolerance kTol{1e-12, 1e-18};
// Several devices, gmin stepping or fold-back currents: rounding of the
// linear solution.
constexpr Tolerance kRounded{1e-9, 1e-13};
const std::string kTight =
    ".options reltol=1e-10 abstol=1e-16 vntol=1e-12 itl1=2000 itl2=2000\n";

void expect_same(const std::string& circuit, const std::string& analysis, Tolerance tol = kTol) {
    live::expect_match(circuit, analysis, tol, false);
}

struct TempDeck {
    explicit TempDeck(const std::string& text) {
        static int serial = 0;
        path = ::testing::TempDir() + "/neospice_heat_" + std::to_string(::getpid()) + "_" +
               std::to_string(serial++) + ".cir";
        std::ofstream(path) << text;
    }
    ~TempDeck() { std::remove(path.c_str()); }
    std::string path;
};

DCSweepResult reference_sweep(const std::string& deck) {
    TempDeck file(deck);
    NgspiceRunner ngspice;
    auto sweep = ngspice.run_dc_sweep(file.path);
    EXPECT_FALSE(sweep.sweep_values.empty()) << ngspice.diagnostics();
    return sweep;
}

template <class Result>
Result run_neospice(const std::string& deck) {
    Simulator sim;
    auto ckt = sim.parse(deck);
    return std::get<Result>(sim.run(ckt).analysis);
}

std::string number(double v) {
    char text[40];
    std::snprintf(text, sizeof text, "%.12g", v);
    return text;
}

// The derivative of every vector of ngspice 47 with respect to the DC value of
// `source` at `bias`: fourth-order central difference of a .dc sweep.
std::map<std::string, double> reference_derivatives(const std::string& circuit,
                                                    const std::string& source, double bias,
                                                    double h = 1e-3) {
    const auto sweep = reference_sweep(circuit + kTight + ".dc " + source + " " +
                                       number(bias - 2 * h) + " " + number(bias + 2.5 * h) + " " +
                                       number(h) + "\n.end\n");
    std::map<std::string, double> out;
    if (sweep.sweep_values.size() < 5) {
        ADD_FAILURE() << "sweep points: " << sweep.sweep_values.size();
        return out;
    }
    const auto add = [&](const auto& signals) {
        for (const auto& [name, v] : signals)
            out[name] = (v[0] - 8 * v[1] + 8 * v[3] - v[4]) / (12 * h);
    };
    add(sweep.voltages);
    add(sweep.currents);
    return out;
}

// The AC solution far below every pole, and the .tf transfer function, of
// neospice against those derivatives. `source` has "ac 1" in the circuit.
void expect_derivatives(const std::string& circuit, const std::string& source,
                        const std::map<std::string, double>& expected,
                        const std::vector<std::string>& signals, double rel = 2e-6) {
    SCOPED_TRACE(circuit.substr(0, circuit.find('\n')));
    const auto ac =
        run_neospice<ACResult>(circuit + kTight + ".ac lin 1 1u 1u\n.end\n");
    for (const std::string& name : signals) {
        ASSERT_TRUE(expected.count(name)) << name;
        const double e = expected.at(name);
        const auto actual =
            name[0] == 'v' ? ac.voltages.at(name)[0] : ac.currents.at(name)[0];
        EXPECT_NEAR(actual.real(), e, rel * std::abs(e)) << name;
        const auto tf = run_neospice<TFResult>(circuit + kTight + ".tf " + name + " " + source +
                                               "\n.end\n");
        EXPECT_NEAR(tf.transfer_function, e, rel * std::abs(e)) << ".tf " << name;
    }
}

void expect_dc_derivatives(const std::string& circuit, const std::string& source, double bias,
                           const std::vector<std::string>& signals, double h = 1e-3) {
    expect_derivatives(circuit, source, reference_derivatives(circuit, source, bias, h), signals);
}

const std::string kPowerParameters =
    "Kp=5.9 Lambda=.001 Theta=0.015 ksubthres=.27 Rd=61m Rs=18m Rg=3 Rds=1e7 Cgdmax=2.45n "
    "Cgdmin=10p a=0.3 Cgs=1.2n Is=60p N=1.1 Rb=14m XTI=3 Cjo=1.5n Vj=0.8 m=0.5 MU=-1.27 "
    "Rthjc=0.4 Cthj=1e-3 Rthca=10 mtriode=0.8 ";

struct Vdmos {
    std::string name;
    std::string model;  // the parameters after the model name MX
    bool p = false;
};

std::vector<Vdmos> vdmos_models() {
    return {
        {"n channel", "VDMOS nchan Vto=4 texp0=1.5 tcvth=-6.5m " + kPowerParameters},
        // vdmostemp.c adds tcvth to the threshold voltage without the polarity.
        {"p channel", "VDMOS pchan Vto=-4 texp0=1.5 tcvth=6.5m " + kPowerParameters, true},
        {"no series resistance",
         "VDMOS nchan Vto=3 Kp=2 Rthjc=1 Cthj=5e-4 Rthca=20 tcvth=-3m"},
        {"linear resistance temperature coefficients",
         "VDMOS nchan Vto=4 trd1=5m trd2=2e-5 trs1=3m trs2=1e-5 trb1=4m trb2=1e-5 trg1=2m tcvth=-6.5m " +
             kPowerParameters},
        {"quasi saturation", "VDMOS nchan Vto=4 texp0=1.5 Rq=0.5 Vq=5 texp1=2.3 tcvth=-6.5m " +
                                 kPowerParameters},
        {"soft recovery", "VDMOS nchan Vto=4 texp0=1.5 TT=50n VP=0.3 ttt1=1m tcvth=-6.5m " +
                              kPowerParameters},
        {"subthreshold coefficients and breakdown",
         "VDMOS nchan Vto=4 texp0=1.5 tksubthres1=2m tksubthres2=1e-6 subshift=0.05 BV=30 "
         "IBV=1m NBV=2 TT=50n tcvth=-6.5m " +
             kPowerParameters},
    };
}

std::string vdmos_circuit(const Vdmos& v, const std::string& sources) {
    std::string text = "VDMOS " + v.name +
                       "\nM1 d g 0 tj tc MX thermal\nRhs tc 0 5\nChs tc 0 1m\n.model MX " +
                       v.model + "\n" + sources;
    // '~' is the sign of the polarity.
    std::string out;
    for (char c : text) {
        if (c == '~') { if (v.p) out += '-'; }
        else out += c;
    }
    return out;
}

// The n-channel mirror image of a p-channel case.
Vdmos mirrored(const Vdmos& v) {
    if (!v.p) return v;
    Vdmos n = vdmos_models()[0];
    n.name = "mirror image of the " + v.name;
    return n;
}

// A p-channel circuit against its n-channel mirror image in ngspice 47: the
// temperatures are the same and every other quantity changes its sign.
template <class Map>
void mirror(Map& signals) {
    for (auto& [name, values] : signals) {
        if (name == "v(tj)" || name == "v(tc)") continue;
        if constexpr (std::is_same_v<std::decay_t<decltype(values)>, double>) values = -values;
        else for (auto& x : values) x = -x;
    }
}

void expect_mirrored(const Vdmos& v, const std::string& sources, const std::string& n_analysis,
                     const std::string& p_analysis, Tolerance tol = kTol) {
    SCOPED_TRACE(v.name + " " + p_analysis);
    const TempDeck file(vdmos_circuit(mirrored(v), sources) + n_analysis + "\n.end\n");
    const std::string deck = vdmos_circuit(v, sources) + p_analysis + "\n.end\n";
    NgspiceRunner ngspice;
    CompareResult cmp;
    if (n_analysis.rfind(".dc", 0) == 0) {
        auto expected = ngspice.run_dc_sweep(file.path);
        live::erase_internal_nodes(expected.voltages);
        mirror(expected.voltages);
        mirror(expected.currents);
        for (double& x : expected.sweep_values) x = -x;
        cmp = compare_dc_sweep(expected, run_neospice<DCSweepResult>(deck), tol);
    } else if (n_analysis.rfind(".tran", 0) == 0) {
        auto expected = ngspice.run_transient(file.path);
        live::erase_internal_nodes(expected.voltages);
        mirror(expected.voltages);
        mirror(expected.currents);
        const auto actual = run_neospice<TransientResult>(deck);
        EXPECT_EQ(actual.time, expected.time);
        cmp = compare_transient(expected, actual, tol);
    } else {
        auto expected = ngspice.run_dc(file.path);
        live::erase_internal_nodes(expected.node_voltages);
        mirror(expected.node_voltages);
        mirror(expected.branch_currents);
        cmp = compare_dc(expected, run_neospice<DCResult>(deck), tol);
    }
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

const std::string kDiode =
    "is=1e-9 n=1.4 rs=20m rth0=20 cth0=1e-3 cjo=100p tt=10n bv=50 trs1=2m";

std::string diode_circuit(const std::string& name, const std::string& parameters,
                          const std::string& sources, const std::string& instance = "") {
    return "diode " + name + "\nD1 a 0 tj dm " + instance + " thermal\n.model dm d " +
           parameters + "\n" + sources;
}

}  // namespace

TEST(VdmosSelfHeating, OperatingPointMatchesNgspice47) {
    for (const auto& v : vdmos_models())
        for (const std::string temperature : {"", ".temp 85\n"}) {
            const std::string sources = "VG g 0 ~5\nVD d 0 ~2\n";
            if (v.p) expect_mirrored(v, sources + temperature, ".op", ".op");
            else expect_same(vdmos_circuit(v, sources), temperature + ".op");
        }
}

TEST(VdmosSelfHeating, DcSweepsMatchNgspice47) {
    // Output and transfer characteristics, and reverse mode with a conducting
    // body diode.
    const std::vector<std::array<std::string, 3>> sweeps{
        {"VG g 0 ~5\nVD d 0 0\n", ".dc VD 0 4 0.1", ".dc VD 0 -4 -0.1"},
        {"VG g 0 0\nVD d 0 ~3\n", ".dc VG 3 5.5 0.05", ".dc VG -3 -5.5 -0.05"},
        {"VG g 0 ~5\nVD d 0 0\n", ".dc VD 0 -1 -0.02", ".dc VD 0 1 0.02"},
    };
    for (const auto& v : vdmos_models())
        for (const auto& [sources, n, p] : sweeps) {
            if (v.p) expect_mirrored(v, sources, n, p, kRounded);
            else expect_same(vdmos_circuit(v, sources), n);
        }
}

TEST(VdmosSelfHeating, TransientsMatchNgspice47) {
    const std::vector<std::array<std::string, 2>> runs{
        {"VG g 0 pulse(0 ~8 10u 1u 1u 2m 4m)\nVDD dd 0 ~12\nRL dd d 4\n", ".tran 10u 6m"},
        {"VG g 0 pulse(0 ~8 5u 0.2u 0.2u 20u 40u)\nVDD dd 0 ~24\nLL dd d 20u\n",
         ".tran 0.2u 120u"},
    };
    for (const auto& v : vdmos_models())
        for (const auto& [sources, tran] : runs) {
            if (v.p) expect_mirrored(v, sources, tran, tran);
            else expect_same(vdmos_circuit(v, sources), tran);
        }
}

// The p-channel device with the body diode off, directly against ngspice 47.
// The iterations differ (next test), so the solutions agree to the tolerance
// of the Newton loop.
TEST(VdmosSelfHeating, PChannelMatchesNgspice47) {
    const auto v = vdmos_models()[1];
    expect_same(vdmos_circuit(v, "VG g 0 -5\nVD d 0 0\n"), kTight + ".dc VD 0 -4 -0.1",
                {1e-7, 1e-11});
    expect_same(vdmos_circuit(v, "VG g 0 0\nVD d 0 -3\n"), kTight + ".dc VG -3 -5.5 -0.05",
                {1e-7, 1e-11});
}

// ngspice 47 stamps the body diode terms of the self-heating equations without
// the polarity: a p-channel device whose body diode heats it does not converge,
// its n-channel mirror image does.
TEST(VdmosSelfHeating, PChannelBodyDiodeIsTheMirrorImage) {
    const auto p = vdmos_models()[1];
    const std::string sources = "VG g 0 0\nVDR 0 d ~0.8\n";
    const TempDeck file(vdmos_circuit(p, sources) + ".op\n.end\n");
    bool converged = true;
    try {
        NgspiceRunner ngspice;
        converged = ngspice.run_dc(file.path).status.converged;
    } catch (const std::exception&) {
        converged = false;
    }
    EXPECT_FALSE(converged) << "ngspice 47 has no defect here";
    expect_mirrored(p, sources, ".op", ".op");
}

TEST(VdmosSelfHeating, InitialConditionsMatchNgspice47) {
    const auto v = vdmos_models()[0];
    std::string circuit = vdmos_circuit(v, "VG g 0 6\nVDD dd 0 12\nRL dd d 4\n");
    expect_same(circuit, ".ic v(d)=10 v(tj)=80 v(tc)=60\n.tran 1u 1m uic");
    circuit.replace(circuit.find(" thermal"), 8, " thermal ic=8,5");
    expect_same(circuit, ".tran 1u 1m uic");
}

// Three-, four- and five-terminal cards, M, TEMP and the MODEL-line flag. The
// first card with the flag needs five terminals (inp_vdmos_model).
TEST(VdmosSelfHeating, TerminalFormsMatchNgspice47) {
    const std::string circuit = "VDMOS terminal forms\n"
                                "M5 d5 g 0 tj5 tc5 MX m=3 thermal\n"
                                "M4 d4 g 0 tj4 MX thermal temp=50\n"
                                "M3 d3 g 0 MX thermal\n"
                                "M6 d6 g 0 tj6 tc6 MY\n"
                                "V5 d5 0 2\nV4 d4 0 2\nV3 d3 0 2\nV6 d6 0 2\n"
                                "VG g 0 pulse(5 6 10u 1u 1u 1m 2m)\n"
                                ".model MX " + vdmos_models()[0].model +
                                "\n.model MY " + vdmos_models()[2].model + " thermal\n";
    expect_same(circuit, ".op");
    expect_same(circuit, ".temp 60\n.op");
    expect_same(circuit, ".dc V5 0 3 0.1", kRounded);
    expect_same(circuit, ".tran 5u 2m", kRounded);
}

TEST(VdmosSelfHeating, SubcircuitMatchesNgspice47) {
    const std::string circuit = "VDMOS in a subcircuit\n"
                                ".subckt pw d g s t rh=3\n"
                                "M1 d g s t tci MP thermal\nR1 tci 0 {rh}\n"
                                ".model MP " + vdmos_models()[0].model + "\n.ends\n"
                                "X1 d g 0 tj pw rh=4\nVD d 0 2\nVG g 0 5\n";
    expect_same(circuit, ".op");
    expect_same(circuit, ".dc VD 0 4 0.1");
}

// DTEMP moves the ambient temperature of a self-heating device, as TEMP does.
// ngspice 47 ignores it there: the circuit with DTEMP is the one without.
TEST(VdmosSelfHeating, DtempMovesTheAmbientTemperature) {
    const auto deck = [](const std::string& instance) {
        return "VDMOS dtemp\nM1 d g 0 tj tc MX thermal " + instance + "\n.model MX " +
               vdmos_models()[0].model + "\nVG g 0 5\nVD d 0 2\n.op\n.end\n";
    };
    NgspiceRunner ngspice;
    const TempDeck with(deck("dtemp=40")), without(deck("")), equivalent(deck("temp=67"));
    const auto ignored = ngspice.run_dc(with.path);
    EXPECT_EQ(ignored.node_voltages.at("v(tj)"),
              ngspice.run_dc(without.path).node_voltages.at("v(tj)"));
    auto expected = ngspice.run_dc(equivalent.path);
    live::erase_internal_nodes(expected.node_voltages);
    const auto cmp =
        compare_dc(expected, run_neospice<DCResult>(deck("dtemp=40")), Tolerance{1e-12, 1e-15});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

TEST(VdmosSelfHeating, AcAndTfAreTheDerivativesOfNgspice47Dc) {
    struct Case { std::string sources, source; double bias; std::vector<std::string> signals; };
    const std::vector<Case> forward{
        {"VG g 0 ~5 ac 1\nVD d 0 ~2\n", "VG", 5, {"v(tj)", "v(tc)", "i(vd)"}},
        {"VG g 0 ~5\nVD d 0 ~2 ac 1\n", "VD", 2, {"v(tj)", "v(tc)", "i(vd)"}},
        {"VG g 0 0\nVDR 0 d ~0.7 ac 1\n", "VDR", 0.7, {"v(tj)", "i(vdr)"}},
    };
    // At a drain voltage where dRd/dVds is negligible: vdmosload.c leaves it out
    // of the conductances, with and without self-heating.
    const std::vector<Case> quasi_saturation{
        {"VG g 0 4.5 ac 1\nVD d 0 8\n", "VG", 4.5, {"v(tj)", "v(tc)", "i(vd)"}},
        {"VG g 0 0\nVDR 0 d 0.7 ac 1\n", "VDR", 0.7, {"v(tj)", "i(vdr)"}},
    };
    // Reverse mode, with lambda=0: in reverse mode vdmosload.c differentiates
    // 1 + lambda*vds with the wrong sign, with and without self-heating, and
    // neospice keeps that conductance.
    const std::vector<Case> reverse{
        {"VG g 0 ~5 ac 1\nVDR 0 d ~0.3\n", "VG", 5, {"v(tj)", "i(vdr)"}},
        {"VG g 0 ~5\nVDR 0 d ~0.3 ac 1\n", "VDR", 0.3, {"v(tj)", "i(vdr)"}},
    };
    const auto check = [](const Vdmos& v, const Case& c) {
        auto expected = reference_derivatives(vdmos_circuit(mirrored(v), c.sources), c.source, c.bias);
        if (v.p)
            for (auto& [name, x] : expected)
                if (name == "v(tj)" || name == "v(tc)") x = -x;
        expect_derivatives(vdmos_circuit(v, c.sources), c.source, expected, c.signals);
    };
    for (auto v : vdmos_models()) {
        for (const auto& c : v.name == "quasi saturation" ? quasi_saturation : forward) check(v, c);
        if (v.p) continue;  // its mirror image has lambda
        v.model += " lambda=0";
        for (const auto& c : reverse) check(v, c);
    }
}

// The frequency response of a device without series resistances from parts of
// ngspice 47: the AC solution with the junction held at its temperature, and
// the DC derivatives of the drain current. The dissipated power is Id*Vds.
TEST(VdmosSelfHeating, AcFrequencyResponseMatchesTheThermalNetwork) {
    for (const std::string polarity : {"nchan Vto=3", "pchan Vto=-3"}) {
        for (const double vds : {2.0, -0.3}) {
            SCOPED_TRACE(polarity + " " + number(vds));
            const double s = polarity[0] == 'p' ? -1 : 1;
            const std::string model = ".model MX VDMOS " + polarity +
                                      " Kp=2 Cgs=1n Cgdmax=1n Cgdmin=50p Cjo=1n "
                                      "Rthjc=1 Cthj=5e-4 Rthca=20 tcvth=" +
                                      (s < 0 ? "3m\n" : "-3m\n");
            const std::string sources = "VG g 0 " + number(5 * s) + " ac 1\nVD d 0 " +
                                        number(vds * s) + "\nRhs tc 0 5\n";
            const std::string free = "VDMOS free\nM1 d g 0 tj tc MX m=2 thermal\n" + model + sources;
            const double tj = run_neospice<DCResult>(free + kTight + ".op\n.end\n").voltage("tj");
            const std::string held = "VDMOS held\nM1 d g 0 tj tc MX m=2 thermal\nVT tj 0 " +
                                     number(tj) + "\n" + model + sources;
            const std::string sweep = ".ac dec 5 0.1 10meg\n.end\n";
            NgspiceRunner ngspice;
            const TempDeck held_ac(held + sweep);
            const auto isothermal = ngspice.run_ac(held_ac.path);
            const double gm = reference_derivatives(held, "VG", 5 * s).at("i(vd)");
            const double gt = reference_derivatives(held, "VT", tj).at("i(vd)");
            const auto actual = run_neospice<ACResult>(free + kTight + sweep);
            ASSERT_EQ(actual.frequency.size(), isothermal.frequency.size());
            for (std::size_t i = 0; i < actual.frequency.size(); ++i) {
                const std::complex<double> jw(0.0, 2 * M_PI * actual.frequency[i]);
                // Rthjc, Rthca and Cthj are those of two devices in parallel.
                const double r = 1.0 / 2 + 1 / (1 / 5.0 + 2 / 20.0);
                const std::complex<double> z = 1.0 / (jw * 2.0 * 5e-4 + 1 / r);
                const double power = -vds * s;  // of the source current i(vd)
                const auto t = z * power * gm / (1.0 - z * power * gt);
                const auto id = isothermal.current("vd")[i] + gt * t;
                EXPECT_LE(std::abs(actual.voltage("tj")[i] - t), 1e-6 * std::abs(t))
                    << actual.frequency[i];
                EXPECT_LE(std::abs(actual.current("vd")[i] - id), 1e-6 * std::abs(id))
                    << actual.frequency[i];
            }
        }
    }
}

// With the junction held at a voltage source the feedback terms do not act:
// ngspice 47's AC and noise results are right.
TEST(VdmosSelfHeating, HeldJunctionAcAndNoiseMatchNgspice47) {
    for (const auto& v : vdmos_models()) {
        const std::string held = vdmos_circuit(v, "VDD dd 0 ~4\nRL dd d 1\nVG g 0 ~5 ac 1\n"
                                                  "VT tj 0 90\n");
        expect_same(held, ".noise v(d) VG dec 3 1 10meg", {1e-10, 1e-30});
        const TempDeck file(held + ".ac dec 3 1 10meg\n.end\n");
        NgspiceRunner ngspice;
        const auto expected = ngspice.run_ac(file.path);
        const auto actual = run_neospice<ACResult>(held + ".ac dec 3 1 10meg\n.end\n");
        ASSERT_EQ(actual.frequency.size(), expected.frequency.size());
        for (std::size_t i = 0; i < expected.frequency.size(); ++i)
            for (const std::string source : {"vdd", "vg"}) {
                const auto e = expected.current(source)[i];
                EXPECT_LE(std::abs(actual.current(source)[i] - e), 1e-10 * std::abs(e))
                    << v.name << " i(" << source << ") at " << expected.frequency[i];
            }
    }
}

TEST(DiodeSelfHeating, DcMatchesNgspice47) {
    const std::vector<std::pair<std::string, std::string>> models{
        {"base", kDiode},
        {"no series resistance", "is=1e-9 n=1.4 rth0=20 cth0=1e-3"},
        {"knee currents and breakdown",
         "is=1e-9 n=1.4 ikf=0.5 ikr=1u rs=20m rth0=20 trs2=1e-5 bv=20 ibv=1m tcv=1m"},
        {"tlev=2", "is=1e-9 n=1.4 tlev=2 gap1=4.73e-4 gap2=636 eg=1.17 rs=20m rth0=20 tlevc=1 "
                   "cta=1m"},
        {"tunnel current", "is=1e-9 n=1.4 jtun=1e-8 jtunsw=1e-9 ntun=20 keg=0.5 rs=20m rth0=20"},
        {"sidewall resistance", "level=3 is=1e-9 jsw=1e-10 n=1.4 rs=20m rsw=30m rth0=20"},
        {"soft recovery", "is=1e-9 n=1.4 rs=20m rth0=20 tt=50n vp=0.3"},
    };
    for (const auto& [name, p] : models) {
        const std::string instance = name[0] == 's' && name[1] == 'i' ? "area=1.5 pj=2" : "";
        expect_same(diode_circuit(name, p, "V1 a 0 0.6\n", instance), ".op");
        expect_same(diode_circuit(name, p, "V1 a 0 0\n", instance), ".dc V1 -1 0.65 0.05");
        expect_same(diode_circuit(name, p, "I1 0 a 0\n", instance), ".dc I1 0 3 0.1");
        expect_same(diode_circuit(name, p, "V1 a 0 0\n", instance), ".dc V1 -18 -1 1", kRounded);
    }
    expect_same(diode_circuit("m, dtemp and external path", kDiode, "V1 a 0 0\nRx tj 0 30\n",
                              "m=3 dtemp=20"),
                ".temp 40\n.dc V1 -1 0.65 0.05");
}

TEST(DiodeSelfHeating, TransientsMatchNgspice47) {
    const std::vector<std::pair<std::string, std::string>> models{
        {"base", kDiode},
        {"tlev=2", "is=1e-9 n=1.4 tlev=2 gap1=4.73e-4 gap2=636 eg=1.17 rs=20m rth0=20 cth0=1e-3 "
                   "cjo=100p"},
        {"sidewall resistance",
         "level=3 is=1e-9 jsw=1e-10 n=1.4 rs=20m rsw=30m rth0=20 cth0=1e-3 cjo=100p"},
        {"soft recovery", "is=1e-9 n=1.4 rs=20m rth0=20 cth0=1e-3 cjo=100p tt=50n vp=0.3"},
    };
    for (const auto& [name, p] : models) {
        expect_same(diode_circuit(name, p, "V1 b 0 pulse(-5 5 10u 1u 1u 2m 4m)\nR1 b a 2\n",
                                  "area=1.5 pj=2"),
                    ".tran 20u 9m");
        expect_same(diode_circuit(name, p, "V1 b 0 sin(0 12 50)\nR1 b a 5\nR2 a 0 1k\n",
                                  "area=1.5 pj=2"),
                    ".tran 0.1m 60m");
    }
    expect_same(diode_circuit("uic", kDiode, "V1 b 0 5\nR1 b a 2\n", "m=2"),
                ".ic v(tj)=40 v(a)=0.3\n.tran 20u 9m uic");
    expect_same(diode_circuit("ic", kDiode, "V1 b 0 5\nR1 b a 2\n", "ic=0.4"),
                ".tran 20u 9m uic");
}

// A third node is the junction temperature rise whatever its name, the model
// is the first name that a .model card defines (INP2D), and without the flag
// or without RTH0 the node stays unconnected.
TEST(DiodeSelfHeating, TerminalFormsMatchNgspice47) {
    const std::string sources = "V1 a 0 0.6\n";
    expect_same("two nodes\nD1 a 0 dm thermal\n.model dm d " + kDiode + "\n" + sources, ".op");
    expect_same("no flag\nD1 a 0 tj dm\nR1 tj 0 1k\n.model dm d " + kDiode + "\n" + sources,
                ".op");
    expect_same("no rth0\nD1 a 0 tj dm thermal\nR1 tj 0 1k\n.model dm d is=1e-9\n" + sources,
                ".op");
    expect_same("flag on the model card\nD1 a 0 tj dm\n.model dm d thermal " + kDiode + "\n" +
                    sources,
                ".op");
    expect_same("off\nD1 a 0 tj dm off thermal area=2\n.model dm d " + kDiode + "\n" + sources,
                ".op");
    const std::string body = "X1 a 0 tj dd\nV1 b 0 pulse(-5 5 10u 1u 1u 2m 4m)\nR1 b a 2\n";
    const std::string card = ".model dq d " + kDiode + "\n";
    expect_same("port\n.subckt dd a k t\nD1 a k t dq thermal\n" + card + ".ends\n" + body,
                ".tran 20u 5m");
    expect_same("model outside\n.subckt dd a k t\nD1 a k t dq area=2 thermal\n.ends\n" + card +
                    body,
                ".op");
    expect_same("local node\n.subckt dd a k\nD1 a k t dq thermal\n.ends\n" + card +
                    "X1 a 0 dd\nX2 a 0 dd\nV1 b 0 5\nR1 b a 2\n",
                ".op");
}

// ngspice 47 keeps the thermal voltages of the sidewall current (NS) and of
// the recombination current (ISR) at the ambient temperature. The diode at a
// held temperature rise must be the diode without self-heating at that
// temperature.
TEST(DiodeSelfHeating, SidewallAndRecombinationCurrentsFollowTheJunction) {
    for (const std::string p :
         {"level=3 is=1e-9 jsw=1e-10 ns=1.6 n=1.4 rs=20m",
          "level=3 is=1e-9 jsw=1e-10 ns=1.6 n=1.4 rs=20m rsw=30m",
          "is=1e-9 n=1.4 isr=1e-7 nr=2 rs=20m m=0.4 vj=0.8"}) {
        SCOPED_TRACE(p);
        const std::string rest = "V1 a 0 0\n.model dm d " + p + " rth0=20\n" + kTight +
                                 ".dc V1 -1 0.8 0.1\n.end\n";
        const std::string hot = "D1 a 0 tj dm area=1.5 pj=2 thermal\nVT tj 0 60\n" + rest;
        const auto expected =
            reference_sweep("isothermal\nD1 a 0 dm area=1.5 pj=2 dtemp=60\n" + rest);
        const auto defect = reference_sweep("held\n" + hot);
        const auto actual = run_neospice<DCSweepResult>("held\n" + hot);
        double worst = 0.0;
        for (std::size_t i = 0; i < expected.sweep_values.size(); ++i) {
            const double e = expected.current("v1")[i];
            EXPECT_NEAR(actual.current("v1")[i], e, 1e-8 * std::abs(e) + 5e-14) << i;
            worst = std::max(worst, std::abs(defect.current("v1")[i] / e - 1));
        }
        EXPECT_GT(worst, 0.05) << "ngspice 47 has no defect here";
    }
}

// ngspice 47 stamps no heat capacitance in AC. With CTH0=0 and that capacitor
// in the circuit its AC and noise results are right.
TEST(DiodeSelfHeating, AcAndNoiseMatchAnExternalHeatCapacitor) {
    const std::vector<std::pair<std::string, std::string>> models{
        {"base", "is=1e-9 n=1.4 rs=20m rth0=20 cjo=100p tt=10n trs1=2m"},
        {"no series resistance", "is=1e-9 n=1.4 rth0=20 cjo=100p"},
        {"tunnel current", "is=1e-9 n=1.4 jtun=1e-8 ntun=20 rs=20m rth0=20"},
        {"soft recovery", "is=1e-9 n=1.4 rs=20m rth0=20 cjo=100p tt=50n vp=0.3"},
    };
    const std::string sources = "V1 b 0 3 ac 1\nR1 b a 2\n";
    for (const auto& [name, p] : models)
        for (const std::string instance : {"", "m=3 dtemp=20"}) {
            SCOPED_TRACE(name + " " + instance);
            const std::string circuit =
                diode_circuit(name, p + " cth0=1e-3 kf=1e-12", sources, instance);
            const std::string equivalent =
                diode_circuit(name, p + " kf=1e-12", sources + "Cth tj 0 1m\n", instance);
            live::expect_ac_equivalent(circuit, equivalent, ".temp 40\n.ac dec 3 0.1 1g",
                                       {"v(a)", "v(tj)"}, 1e-9);
            const std::string noise = ".temp 40\n.noise v(a) V1 dec 3 0.1 1g\n.end\n";
            NgspiceRunner ngspice;
            const TempDeck file(equivalent + noise);
            const auto cmp =
                compare_noise(ngspice.run_noise(file.path),
                              run_neospice<NoiseResult>(circuit + noise), {1e-9, 1e-30});
            EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        }
}

TEST(DiodeSelfHeating, AcAndTfAreTheDerivativesOfNgspice47Dc) {
    const std::vector<std::pair<std::string, std::string>> models{
        {"base", kDiode},
        {"knee currents", "is=1e-9 n=1.4 ikf=0.5 rs=20m rth0=20 cth0=1e-3 trs2=1e-5"},
        {"tlev=2", "is=1e-9 n=1.4 tlev=2 gap1=4.73e-4 gap2=636 eg=1.17 rs=20m rth0=20 cth0=1e-3"},
        {"tunnel current", "is=1e-9 n=1.4 jtun=1e-4 ntun=20 keg=0.5 rs=20m rth0=20"},
    };
    for (const auto& [name, p] : models)
        expect_dc_derivatives(diode_circuit(name, p, "V1 b 0 3 ac 1\nR1 b a 2\n"), "V1", 3,
                              {"v(tj)", "v(a)"});
    // Breakdown with a temperature dependent voltage.
    expect_dc_derivatives(
        diode_circuit("breakdown", "is=1e-9 n=1.4 bv=20 ibv=1m tcv=1m rs=20m rth0=20",
                      "V1 b 0 -30 ac 1\nR1 b a 50\n"),
        "V1", -30, {"v(tj)", "v(a)"}, 0.01);
}

// The sidewall branch has its own temperature terms, which ngspice 47 mixes up
// with those of the bottom junction. The reference is the derivative of
// ngspice 47's isothermal solution with respect to DTEMP.
TEST(DiodeSelfHeating, SidewallAcTermsAreTheDerivativesOfTheIsothermalSolution) {
    const std::string body = "V1 b 0 3\nR1 b a 2\n.model dm d level=3 is=1e-9 jsw=1e-9 ns=1.4 "
                             "n=1.4 rs=20m rsw=30m rth0=20\n" + kTight;
    constexpr double h = 1.0;
    std::vector<double> va, power;
    for (const double t : {-2 * h, -h, h, 2 * h}) {
        const TempDeck file("isothermal\nD1 a 0 dm area=1.5 pj=2 dtemp=" + number(t) + "\n" + body +
                            ".op\n.end\n");
        NgspiceRunner ngspice;
        const auto op = ngspice.run_dc(file.path);
        va.push_back(op.node_voltages.at("v(a)"));
        power.push_back(-op.branch_currents.at("i(v1)") * va.back());
    }
    const auto derivative = [&](const std::vector<double>& y) {
        return (y[0] - 8 * y[1] + 8 * y[2] - y[3]) / (12 * h);
    };
    // The source holds the junction: it carries the power less the heat flow
    // through RTH0.
    expect_derivatives("sidewall resistance\nD1 a 0 tj dm area=1.5 pj=2 thermal\nVT tj 0 0 ac 1\n" + body,
                       "VT",
                       {{"v(a)", derivative(va)}, {"i(vt)", derivative(power) - 1.0 / 20}},
                       {"v(a)", "i(vt)"});
}

TEST(SelfHeating, RefusalsMatchNgspice47) {
    const std::string vdmos = "V1 d 0 2\nV2 g 0 4\n.model MX VDMOS nchan Vto=3 Kp=2 Rthjc=1 "
                              "Rthca=2\n.op\n.end\n";
    const std::string diode = "V1 a 0 0.5\n.model dm d is=1e-9 rth0=10\n.op\n.end\n";
    const std::vector<std::array<std::string, 2>> decks{
        // inp_vdmos_model: the first card with the flag needs five nodes.
        {"three nodes\nM1 d g 0 MX thermal\n" + vdmos, "exactly 5 nodes"},
        {"four nodes\nM1 d g 0 tj MX thermal\n" + vdmos, "exactly 5 nodes"},
        {"subcircuit\n.subckt p d g\nM1 d g 0 MX thermal\n.ends\nX1 d g p\n" + vdmos,
         "exactly 5 nodes"},
        // The flag takes no value.
        {"value\nM1 d g 0 tj tc MX thermal=1\n" + vdmos, "unknown parameter (1)"},
        {"value\nD1 a 0 tj dm thermal=1\n" + diode, "unknown parameter (1)"},
        {"four nodes\nD1 a 0 tj tx dm thermal\n" + diode, "tx"},
        {"level 2\nD1 a 0 tj dm thermal\nV1 a 0 0.5\n.model dm d level=2 rth0=10\n.op\n.end\n",
         "level 2 is not supported"},
    };
    for (const auto& [deck, message] : decks) {
        SCOPED_TRACE(deck.substr(0, deck.find("\nV1")));
        const TempDeck file(deck);
        bool reference_runs = false;
        try {
#ifdef __APPLE__
            // 47 crashes in inp_rem_levels after this error, in the test process.
            if (message == "exactly 5 nodes") throw std::runtime_error("not run");
#endif
            NgspiceRunner ngspice;
            reference_runs = ngspice.run_dc(file.path).status.converged;
        } catch (const std::exception&) {
            reference_runs = false;
        }
        EXPECT_FALSE(reference_runs);
        try {
            run_neospice<DCResult>(deck);
            ADD_FAILURE() << "neospice accepts the deck";
        } catch (const std::exception& e) {
            EXPECT_NE(std::string(e.what()).find(message), std::string::npos) << e.what();
        }
    }
}

namespace {

// The operating point of `deck` in both simulators, or none where one stops.
struct Outcome {
    std::optional<DCResult> reference, actual;
    std::string message;
};

Outcome run_both(const std::string& deck, bool pspice) {
    Outcome out;
    const TempDeck file(deck);
    {
        NgspiceRunner ngspice;
        if (pspice) ngspice.command("set ngbehavior=ps");
        try {
            auto op = ngspice.run_dc(file.path);
            if (op.status.converged) out.reference = std::move(op);
        } catch (const std::exception&) {
        }
        if (pspice) ngspice.command("unset ngbehavior");
    }
    try {
        Simulator sim;
        if (pspice) sim.set_ngbehavior("ps");
        auto ckt = sim.parse(deck);
        out.actual = std::get<DCResult>(sim.run(ckt).analysis);
    } catch (const std::exception& e) {
        out.message = e.what();
    }
    return out;
}

void expect_same_outcome(const std::string& cards, bool pspice, const std::string& refusal) {
    const std::string deck = "d card\n" + cards +
                             "\nV1 a 0 0.5\nR9 tj 0 1k\n.model dm d is=1e-9 rth0=10\n.op\n.end\n";
    SCOPED_TRACE(cards + (pspice ? "\nps" : ""));
    const auto out = run_both(deck, pspice);
    ASSERT_EQ(out.reference.has_value(), refusal.empty());
    if (!refusal.empty()) {
        EXPECT_FALSE(out.actual.has_value()) << "neospice accepts the card";
        EXPECT_NE(out.message.find(refusal), std::string::npos) << out.message;
        return;
    }
    ASSERT_TRUE(out.actual.has_value()) << out.message;
    const auto cmp = compare_dc(*out.reference, *out.actual, kTol);
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

}  // namespace

// INPdevParse reads an unlabeled number, the area, only directly after the
// model name.
TEST(DiodeCard, NumberAfterAKeywordIsRefused) {
    for (const bool pspice : {false, true}) {
        const std::string user = "D2 a 0 dm\n";
        for (const std::string card :
             {"D1 a 0 tj dm thermal 2", "D1 a 0 dm thermal 2", "D1 a 0 dm off 2",
              "D1 a 0 dm area=3 2", "D1 a 0 dm m=2 2", "D1 a 0 tj dm thermal 2 area=3",
              "D1 a 0 dm 3 2"})
            expect_same_outcome(user + card, pspice, "unknown parameter (2)");
        for (const std::string card :
             {"D1 a 0 dm 2", "D1 a 0 dm 2 off", "D1 a 0 dm 2 m=2", "D1 a 0 tj dm 2 thermal",
              "D1 a 0 tj dm thermal area=2"})
            expect_same_outcome(user + card, pspice, "");
    }
}

// In PSpice mode get_number_terminals gives a D card without `thermal` two
// nodes. A third node hides the model name, and 47 drops a model that no other
// card names.
TEST(DiodeCard, ThirdNodeInPspiceModeNeedsThermal) {
    const std::string refusal = "could not find a valid modelname";
    for (const std::string card :
         {"D1 a 0 tj dm", "D1 a 0 tj dm area=2", "D1 a 0 tj dm 2", "D1 a 0 tj dm\nD2 a 0 tj dm",
          "X1 a 0 tj s\nX2 a 0 tj s\n.subckt s p n t\nD1 p n t dm\n.ends",
          "D1 a 0 tj dm\n.subckt s p n\nD1 p n dm\n.ends"}) {
        expect_same_outcome(card, true, refusal);
        if (card != "D1 a 0 tj dm 2") expect_same_outcome(card, false, "");
    }
    for (const std::string card :
         {"D1 a 0 tj dm thermal", "D1 a 0 tj dm\nD2 a 0 dm", "D1 a 0 tj dm area=2\nD2 a 0 dm",
          "D1 a 0 tj dm\nD2 a 0 tj dm thermal",
          "D1 a 0 tj dm\nX1 a 0 s\n.subckt s p n\nD1 p n dm\n.ends"})
        expect_same_outcome(card, true, "");
}
