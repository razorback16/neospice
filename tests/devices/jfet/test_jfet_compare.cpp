// JFET (level 1) ngspice 47 comparison suite.
//
// Covers the ngspice 47 JFET behaviour that older translations lacked:
//   - emission coefficient N in the gate junctions (DC and transient),
//   - DC-sweep charge evaluation without integration (MODEDCTRANCURVE),
//   - XTI, EG, VTOTC and BETATCE temperature parameters, instance TEMP/DTEMP,
//   - AREA and M scaling, including the AREA*M query,
//   - jfetnoi.c series-resistance noise, NLEV=3 and instance temperature.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <variant>
#include <vector>

using namespace neospice;

namespace {

std::string circuit(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

template <typename Map>
void strip_internal(Map& m) {
    for (auto it = m.begin(); it != m.end();) {
        if (it->first.find('#') != std::string::npos &&
            it->first.find("#branch") == std::string::npos)
            it = m.erase(it);
        else
            ++it;
    }
}

// Read @<device>[<param>] values from the ngspice 47 circuit that is currently
// loaded. One wrapper serves all queries: its destructor removes the circuit.
std::map<std::string, double> ngspice_device_values(
        const std::vector<std::pair<std::string, std::string>>& queries) {
    NgspiceLib lib;
    std::map<std::string, double> values;
    for (const auto& [device, param] : queries) {
        const std::string vec = "@" + device + "[" + param + "]";
        const auto info = lib.get_vec_info(vec);
        if (!info || info->v_length != 1 || !info->v_realdata)
            throw std::runtime_error("ngspice 47 has no value for " + vec);
        values[device + "." + param] = info->v_realdata[0];
    }
    return values;
}

// Describe the worst signal of a comparison for failure messages.
std::string describe(const CompareResult& cmp) {
    std::string out = cmp.worst_signal + " normalized error " + std::to_string(cmp.worst_error);
    for (const auto& sig : cmp.signals) {
        if (sig.name != cmp.worst_signal) continue;
        char buf[256];
        std::snprintf(buf, sizeof buf, " at %.6g%s: ngspice 47 %.12g, neospice %.12g",
                      sig.worst_coordinate, sig.coordinate_unit.c_str(),
                      sig.reference_at_worst, sig.actual_at_worst);
        out += buf;
    }
    return out;
}

const Device* find_device(const Circuit& ckt, const std::string& lower_name) {
    for (const auto& dev : ckt.devices()) {
        std::string n = dev->name();
        for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (n == lower_name) return dev.get();
    }
    return nullptr;
}

void expect_close(double actual, double expected, double rel, double abs, const std::string& what) {
    EXPECT_LE(std::fabs(actual - expected), abs + rel * std::fabs(expected))
        << what << ": neospice " << actual << " ngspice 47 " << expected;
}

} // namespace

class JFETValidation : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;
};

// ---------------------------------------------------------------------------
// Emission coefficient N (jfetload.c vt_temp, jfettemp.c vtn)
// ---------------------------------------------------------------------------

TEST_F(JFETValidation, EmissionCoefficientGateCurrentDc) {
    const auto path = circuit("jfet_n2_dc.cir");
    auto reference = ngspice_.run_dc(path);
    const double ig_ref = ngspice_device_values({{"j1", "ig"}}).at("j1.ig");
    strip_internal(reference.node_voltages);
    strip_internal(reference.branch_currents);

    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);

    const auto cmp = compare_dc(reference, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << describe(cmp);

    const Device* j1 = find_device(ckt, "j1");
    ASSERT_NE(j1, nullptr);
    const auto ig = j1->query_param("ig");
    ASSERT_TRUE(ig.has_value());
    expect_close(*ig, ig_ref, 1e-9, 1e-18, "@j1[ig]");
}

TEST_F(JFETValidation, EmissionCoefficientGateCurrentTransient) {
    const auto path = circuit("jfet_n2_tran.cir");
    auto reference = ngspice_.run_transient(path);
    strip_internal(reference.voltages);
    strip_internal(reference.currents);

    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(run.analysis));
    const auto& actual = std::get<TransientResult>(run.analysis);

    const auto cmp = compare_transient(reference, actual, {1e-4, 1e-9});
    EXPECT_TRUE(cmp.passed) << describe(cmp);
}

// ---------------------------------------------------------------------------
// DC sweep: charges are evaluated but not integrated (ngspice 47 jfetload.c)
// ---------------------------------------------------------------------------

TEST_F(JFETValidation, DcSweepEvaluatesChargesWithoutIntegration) {
    const auto path = circuit("jfet_dc_sweep_caps.cir");
    auto reference = ngspice_.run_dc_sweep(path);
    const auto charges = ngspice_device_values(
        {{"j1", "qgs"}, {"j1", "qgd"}, {"j1", "cqgs"}, {"j1", "cqgd"}});
    // The last point leaves depletion charge on both junctions. Before the
    // ngspice 47 port the charges were never evaluated during a sweep (zero).
    ASSERT_GT(std::fabs(charges.at("j1.qgs")), 1e-13);
    ASSERT_GT(std::fabs(charges.at("j1.qgd")), 1e-13);
    strip_internal(reference.voltages);
    strip_internal(reference.currents);

    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<DCSweepResult>(run.analysis));
    const auto& actual = std::get<DCSweepResult>(run.analysis);

    // neospice starts each sweep point from the previous solution with
    // MODEINITFIX; ngspice 47 dctrcurv.c rotates the states and starts from
    // the MODEINITPRED extrapolation. Both stop inside the Newton tolerance,
    // so the final iterates differ by a few parts in 1e9 (see
    // docs/device-migration-status.md). The bound covers that divergence only.
    const auto cmp = compare_dc_sweep(reference, actual, {1e-7, 1e-15});
    EXPECT_TRUE(cmp.passed) << describe(cmp);

    const Device* j1 = find_device(ckt, "j1");
    ASSERT_NE(j1, nullptr);
    for (const auto& [id, expected] : charges) {
        const auto key = id.substr(id.find('.') + 1);
        const auto value = j1->query_param(key);
        ASSERT_TRUE(value.has_value()) << key;
        expect_close(*value, expected, 1e-7, 1e-24, "@j1[" + key + "]");
    }
}

// ---------------------------------------------------------------------------
// Temperature: XTI, EG, VTOTC, BETATCE, N, TCV/BEX, instance TEMP/DTEMP
// ---------------------------------------------------------------------------

TEST_F(JFETValidation, TemperatureParametersAndInstanceTemperature) {
    const auto path = circuit("jfet_temp.cir");
    auto reference = ngspice_.run_dc(path);
    const auto temps = ngspice_device_values(
        {{"j1", "temp"}, {"j2", "temp"}, {"j3", "temp"}, {"j4", "temp"}});
    strip_internal(reference.node_voltages);
    strip_internal(reference.branch_currents);

    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);

    const auto cmp = compare_dc(reference, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << describe(cmp);

    for (const auto& [id, expected] : temps) {
        const auto name = id.substr(0, id.find('.'));
        const Device* dev = find_device(ckt, name);
        ASSERT_NE(dev, nullptr) << name;
        const auto t = dev->query_param("temp");
        ASSERT_TRUE(t.has_value()) << name;
        expect_close(*t, expected, 1e-12, 1e-9, "@" + name + "[temp]");
    }
}

// ---------------------------------------------------------------------------
// AREA and M
// ---------------------------------------------------------------------------

TEST_F(JFETValidation, AreaAndMultiplierAc) {
    const auto path = circuit("jfet_area_m_ac.cir");
    auto reference = ngspice_.run_ac(path);
    const auto geometry = ngspice_device_values(
        {{"j1", "area"}, {"j1", "m"}, {"j2", "area"}, {"j2", "m"}});
    strip_internal(reference.voltages);
    strip_internal(reference.currents);

    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
    const auto cmp = compare_ac(reference, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << describe(cmp);

    for (const auto& [id, expected] : geometry) {
        const auto dot = id.find('.');
        const Device* dev = find_device(ckt, id.substr(0, dot));
        ASSERT_NE(dev, nullptr) << id;
        const auto value = dev->query_param(id.substr(dot + 1));
        ASSERT_TRUE(value.has_value()) << id;
        EXPECT_DOUBLE_EQ(*value, expected) << id;
    }
}

// ---------------------------------------------------------------------------
// Noise: jfetnoi.c rd/rs thermal, NLEV=3 channel noise, DTEMP, AREA and M
// ---------------------------------------------------------------------------

TEST_F(JFETValidation, NoiseSeriesResistanceNlev3AndInstanceTemperature) {
    const auto path = circuit("jfet_noise_rd_rs_temp.cir");
    const auto reference = ngspice_.run_noise(path);

    auto ckt = sim_.load(path);
    const auto run = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto& actual = std::get<NoiseResult>(run.analysis);
    ASSERT_TRUE(actual.status.converged);

    const auto cmp = compare_noise(reference, actual, {1e-8, 1e-20});
    EXPECT_TRUE(cmp.passed) << describe(cmp);
}

// ---------------------------------------------------------------------------
// OFF: ngspice 47 applies it through JFETpTable. jfetload.c keeps
// VGS=VGD=0 under MODEINITFIX for an OFF device and, as in SPICE3, still
// flags nonconvergence there, so ngspice 47 reaches the operating point
// through its transient-OP fallback. The solution must still agree.
// ---------------------------------------------------------------------------

TEST_F(JFETValidation, OffFlagOperatingPoint) {
    const auto path = circuit("jfet_off.cir");
    auto reference = ngspice_.run_dc(path);
    const double off = ngspice_device_values({{"j1", "off"}}).at("j1.off");
    ASSERT_EQ(off, 1.0);
    strip_internal(reference.node_voltages);
    strip_internal(reference.branch_currents);

    auto ckt = sim_.load(path);
    const auto actual = sim_.run_dc(ckt);
    ASSERT_TRUE(actual.status.converged);
    const auto cmp = compare_dc(reference, actual, {1e-9, 1e-15});
    EXPECT_TRUE(cmp.passed) << describe(cmp);

    const Device* j1 = find_device(ckt, "j1");
    ASSERT_NE(j1, nullptr);
    ASSERT_TRUE(j1->query_param("off").has_value());
    EXPECT_EQ(*j1->query_param("off"), off);
}
