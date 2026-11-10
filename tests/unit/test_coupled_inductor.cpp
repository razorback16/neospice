#include <gtest/gtest.h>
#include "devices/coupled_inductor.hpp"
#include "devices/inductor.hpp"
#include "core/matrix.hpp"
#include "core/circuit.hpp"
#include "core/ckt_mode.hpp"
#include "parser/netlist_parser.hpp"
#include "core/ac.hpp"
#include "core/dc.hpp"
#include "core/transient.hpp"
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <variant>

using namespace neospice;

// ---------------------------------------------------------------------------
// Unit tests: CoupledInductor device
// ---------------------------------------------------------------------------

TEST(CoupledInductor, Construction) {
    Inductor l1("L1", 0, 1, 1e-3);
    Inductor l2("L2", 2, 3, 1e-3);
    CoupledInductor k("K1", &l1, &l2, 0.5);
    EXPECT_EQ(k.coupling(), 0.5);
    EXPECT_DOUBLE_EQ(k.mutual_inductance(), 0.5 * std::sqrt(1e-3 * 1e-3));
    EXPECT_DOUBLE_EQ(k.mutual_inductance(), 0.5e-3);
}

TEST(CoupledInductor, MutualInductanceDifferentValues) {
    Inductor l1("L1", 0, 1, 1e-3);
    Inductor l2("L2", 2, 3, 4e-3);
    CoupledInductor k("K1", &l1, &l2, 1.0);
    // M = k * sqrt(L1 * L2) = 1.0 * sqrt(1e-3 * 4e-3) = sqrt(4e-6) = 2e-3
    EXPECT_DOUBLE_EQ(k.mutual_inductance(), 2e-3);
}

TEST(CoupledInductor, CouplingAboveOneAccepted) {
    // ngspice 47 mutparam.c takes any coefficient; MUTtemp only reports
    // |k| > 1 in its inductive-system check.
    Inductor l1("L1", 0, 1, 1e-3);
    Inductor l2("L2", 2, 3, 1e-3);
    CoupledInductor k("K1", &l1, &l2, 1.5);
    EXPECT_DOUBLE_EQ(k.mutual_inductance(), 1.5e-3);
    CoupledInductor kn("K2", &l1, &l2, -1.5);
    EXPECT_DOUBLE_EQ(kn.mutual_inductance(), -1.5e-3);
}

TEST(CoupledInductor, MutualFollowsInductTemperatureScaleNotMultiplier) {
    // muttemp.c: M = k * sqrt(fabs(INDinduct1 * INDinduct2)), with INDinduct
    // after INDtemp (TC and SCALE) and before the division by M.
    Inductor l1("L1", 0, 1, 1e-3);
    l1.set_tc1(0.01);
    l1.set_multiplier(2.0);
    Inductor l2("L2", 2, 3, -4e-3);
    l2.set_scale(2.0);
    CoupledInductor k("K1", &l1, &l2, 0.5);
    const double tnom = 300.15;
    const double temp = tnom + 10.0;
    l1.process_temperature(temp, tnom);
    l2.process_temperature(temp, tnom);
    k.process_temperature(temp, tnom);
    const double ind1 = 1e-3 * (1.0 + 0.01 * 10.0);
    const double ind2 = -4e-3 * 2.0;
    EXPECT_DOUBLE_EQ(l1.induct(), ind1);
    EXPECT_DOUBLE_EQ(l1.inductance(), ind1 / 2.0);
    EXPECT_DOUBLE_EQ(k.mutual_inductance(), 0.5 * std::sqrt(std::fabs(ind1 * ind2)));
}

TEST(CoupledInductor, NegativeCouplingAllowed) {
    Inductor l1("L1", 0, 1, 1e-3);
    Inductor l2("L2", 2, 3, 1e-3);
    // Negative coupling should be allowed (dot reversal)
    EXPECT_NO_THROW(CoupledInductor("K1", &l1, &l2, -0.5));
}

TEST(CoupledInductor, StampPattern) {
    // L1: nodes 0,1, branch 4
    // L2: nodes 2,3, branch 5
    // K adds entries at (4,5) and (5,4)
    Inductor l1("L1", 0, 1, 1e-3);
    l1.set_branch_index(4);
    Inductor l2("L2", 2, 3, 1e-3);
    l2.set_branch_index(5);

    CoupledInductor k("K1", &l1, &l2, 0.5);
    SparsityBuilder builder(6);
    l1.stamp_pattern(builder);
    l2.stamp_pattern(builder);
    k.stamp_pattern(builder);
    auto pattern = builder.build();

    // K element adds 2 entries: (br1, br2) and (br2, br1)
    // Each inductor adds 5 entries (np-br, nn-br, br-np, br-nn, br-br)
    // Total: 5 + 5 + 2 = 12
    EXPECT_EQ(pattern.nnz(), 12);
}

TEST(CoupledInductor, ACStamp) {
    // Build a small 6-var system with two inductors and coupling
    Inductor l1("L1", 0, 1, 1e-3);
    l1.set_branch_index(4);
    Inductor l2("L2", 2, 3, 1e-3);
    l2.set_branch_index(5);
    CoupledInductor k("K1", &l1, &l2, 0.5);

    SparsityBuilder builder(6);
    l1.stamp_pattern(builder);
    l2.stamp_pattern(builder);
    k.stamp_pattern(builder);
    auto pattern = builder.build();

    NumericMatrix G(pattern);
    NumericMatrix C(pattern);
    l1.assign_offsets(pattern);
    l2.assign_offsets(pattern);
    k.assign_offsets(pattern);

    std::vector<double> voltages(6, 0.0);
    l1.ac_stamp(voltages, G, C);
    l2.ac_stamp(voltages, G, C);
    k.ac_stamp(voltages, G, C);

    // Check mutual coupling in C matrix
    double M = 0.5 * std::sqrt(1e-3 * 1e-3);  // 0.5e-3
    EXPECT_DOUBLE_EQ(C.value(pattern.offset(4, 5)), -M);  // (br1, br2)
    EXPECT_DOUBLE_EQ(C.value(pattern.offset(5, 4)), -M);  // (br2, br1)

    // Self-inductance in C should still be there
    EXPECT_DOUBLE_EQ(C.value(pattern.offset(4, 4)), -1e-3);  // L1
    EXPECT_DOUBLE_EQ(C.value(pattern.offset(5, 5)), -1e-3);  // L2
}

TEST(CoupledInductor, DCNoStamp) {
    // At DC, K element should not stamp anything
    Inductor l1("L1", 0, 1, 1e-3);
    l1.set_branch_index(4);
    Inductor l2("L2", 2, 3, 1e-3);
    l2.set_branch_index(5);
    CoupledInductor k("K1", &l1, &l2, 0.5);

    SparsityBuilder builder(6);
    l1.stamp_pattern(builder);
    l2.stamp_pattern(builder);
    k.stamp_pattern(builder);
    auto pattern = builder.build();

    NumericMatrix mat(pattern);
    k.assign_offsets(pattern);

    std::vector<double> voltages(6, 0.0);
    std::vector<double> rhs(6, 0.0);
    k.evaluate(voltages, mat, rhs);

    // No transient enabled, so no stamps should be added
    EXPECT_DOUBLE_EQ(mat.value(pattern.offset(4, 5)), 0.0);
    EXPECT_DOUBLE_EQ(mat.value(pattern.offset(5, 4)), 0.0);
}

TEST(CoupledInductor, TransientStamp) {
    // indload.c: both cross terms take -MUTfactor * CKTag[0].
    Inductor l1("L1", 0, 1, 1e-3);
    l1.set_branch_index(4);
    Inductor l2("L2", 2, 3, 1e-3);
    l2.set_branch_index(5);
    CoupledInductor k("K1", &l1, &l2, 0.5);

    SparsityBuilder builder(6);
    l1.stamp_pattern(builder);
    l2.stamp_pattern(builder);
    k.stamp_pattern(builder);
    auto pattern = builder.build();

    NumericMatrix mat(pattern);
    k.assign_offsets(pattern);

    IntegratorCtx ctx;
    ctx.mode = MODETRAN_BIT;
    ctx.order = 2;
    ctx.ag[0] = 2.0 / 1e-4;
    const IntegratorCtx* previous = tls_integrator_ctx;
    tls_integrator_ctx = &ctx;
    std::vector<double> voltages(6, 0.0);
    std::vector<double> rhs(6, 0.0);
    k.evaluate(voltages, mat, rhs);
    tls_integrator_ctx = previous;

    const double M = 0.5e-3;
    EXPECT_DOUBLE_EQ(mat.value(pattern.offset(4, 5)), -M * ctx.ag[0]);
    EXPECT_DOUBLE_EQ(mat.value(pattern.offset(5, 4)), -M * ctx.ag[0]);
    EXPECT_DOUBLE_EQ(rhs[4], 0.0);
    EXPECT_DOUBLE_EQ(rhs[5], 0.0);
}

// ---------------------------------------------------------------------------
// Parser tests
// ---------------------------------------------------------------------------

TEST(CoupledInductorParser, BasicKElement) {
    const char* netlist = R"(
Test K element
V1 in 0 1.0
L1 in mid 10mH
L2 mid 0 10mH
K1 L1 L2 0.99
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    // Should have 4 devices: V1, L1, L2, K1
    EXPECT_EQ(ckt.devices().size(), 4u);

    // Find the CoupledInductor
    CoupledInductor* ki = nullptr;
    for (auto& dev : ckt.devices()) {
        if (auto* k = dynamic_cast<CoupledInductor*>(dev.get())) {
            ki = k;
            break;
        }
    }
    ASSERT_NE(ki, nullptr);
    EXPECT_DOUBLE_EQ(ki->coupling(), 0.99);
    EXPECT_EQ(ki->inductor1()->name(), "L1");
    EXPECT_EQ(ki->inductor2()->name(), "L2");
}

TEST(CoupledInductorParser, UnknownInductorThrows) {
    const char* netlist = R"(
Test K element bad ref
L1 1 0 10mH
K1 L1 L_nonexistent 0.5
.op
.end
)";
    // ngspice 47: "k1: coupling to non-existent inductor l_nonexistent."
    NetlistParser parser;
    EXPECT_THROW(parser.parse(netlist), ParseError);
}

TEST(CoupledInductorParser, CaseInsensitive) {
    const char* netlist = R"(
Test K case insensitive
V1 in 0 1.0
l1 in mid 10mH
l2 mid 0 10mH
k1 l1 l2 0.5
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    CoupledInductor* ki = nullptr;
    for (auto& dev : ckt.devices()) {
        if (auto* k = dynamic_cast<CoupledInductor*>(dev.get())) {
            ki = k;
            break;
        }
    }
    ASSERT_NE(ki, nullptr);
    EXPECT_DOUBLE_EQ(ki->coupling(), 0.5);
}

// ---------------------------------------------------------------------------
// AC analysis: ideal transformer (k=1)
// ---------------------------------------------------------------------------

TEST(CoupledInductorAC, IdealTransformerVoltageRatio) {
    // Ideal transformer: V2/V1 = sqrt(L2/L1) = N2/N1
    // L1 = 1mH, L2 = 4mH → N2/N1 = 2 → V2 should be ~2*V1
    //
    // Circuit:
    //   V1 (AC=1) drives primary winding L1 through a small resistance.
    //   L2 is loaded with a resistor.
    //
    //         R1=1     L1=1mH
    //   V1 --/\/\/--+--LLLL--+-- GND
    //               |        |
    //               | K=0.999|
    //               |        |
    //   Vout -------+--LLLL--+-- GND
    //               |  L2=4mH|
    //              [R2=1k]
    //               |
    //              GND
    //
    // At frequency f, the transformer couples:
    // V_secondary / V_primary ≈ sqrt(L2/L1) = 2
    const char* netlist = R"(
Ideal transformer AC test
V1 in 0 DC 0 AC 1
R1 in pri 1
L1 pri 0 1mH
L2 sec 0 4mH
K1 L1 L2 0.999
R2 sec 0 1k
.ac lin 1 1k 1k
.end
)";

    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    auto result = solve_ac(ckt, AnalysisCommand::LIN, 1, 1e3, 1e3);
    ASSERT_EQ(result.frequency.size(), 1u);

    auto it_sec = result.voltages.find("v(sec)");
    ASSERT_NE(it_sec, result.voltages.end());
    double v_sec_mag = std::abs(it_sec->second[0]);

    // With k=0.999, high-frequency, large load resistance:
    // The voltage ratio should be approximately sqrt(L2/L1) = 2
    // Allow some deviation since k < 1 and there's a source resistance
    EXPECT_NEAR(v_sec_mag, 2.0, 0.3);
}

TEST(CoupledInductorAC, LooseCouplingLowerGain) {
    // Same circuit but with k=0.5 — gain should be much lower than k=0.999
    const char* netlist_tight = R"(
Tight coupling
V1 in 0 DC 0 AC 1
R1 in pri 1
L1 pri 0 1mH
L2 sec 0 4mH
K1 L1 L2 0.999
R2 sec 0 1k
.ac dec 1 10k 10k
.end
)";

    const char* netlist_loose = R"(
Loose coupling
V1 in 0 DC 0 AC 1
R1 in pri 1
L1 pri 0 1mH
L2 sec 0 4mH
K1 L1 L2 0.5
R2 sec 0 1k
.ac dec 1 10k 10k
.end
)";

    NetlistParser parser;
    auto ckt_tight = parser.parse(netlist_tight);
    auto ckt_loose = parser.parse(netlist_loose);

    auto result_tight = solve_ac(ckt_tight, AnalysisCommand::LIN, 1, 1e4, 1e4);
    auto result_loose = solve_ac(ckt_loose, AnalysisCommand::LIN, 1, 1e4, 1e4);

    double v_tight = std::abs(result_tight.voltages.at("v(sec)")[0]);
    double v_loose = std::abs(result_loose.voltages.at("v(sec)")[0]);

    // Tight coupling should give higher secondary voltage than loose coupling
    EXPECT_GT(v_tight, v_loose);
}

// ---------------------------------------------------------------------------
// AC analysis: verify mutual inductance impedance
// ---------------------------------------------------------------------------

TEST(CoupledInductorAC, MutualImpedanceValue) {
    // Two identical inductors L=1mH with k=0.5 → M = 0.5mH
    // At f=1kHz, ω = 2π*1000
    // jωM = j * 2π*1000 * 0.5e-3 = j * π ≈ j*3.14159
    //
    // Simple test: two inductors in series-aiding configuration
    // L_total = L1 + L2 + 2M (series aiding)
    // With L1=L2=1mH, M=0.5mH: L_total = 3mH
    //
    // Circuit: V1 AC=1 -> L1 -> L2 -> R -> GND, with K coupling L1 & L2
    // At frequency f, impedance = R + jω*(L1+L2+2M)
    //
    // But we need to be careful: the SPICE coupling adds the M terms
    // automatically, and the total impedance seen is as if the
    // inductors have an additional mutual coupling.
    //
    // Let's just verify that the current magnitude changes correctly.
    // Without coupling: |Z| = sqrt(R^2 + (ω*(L1+L2))^2)
    // With coupling k=0.5: |Z| depends on dot orientation.
    //
    // Use a reference circuit without coupling and verify the difference.

    const char* netlist_uncoupled = R"(
Uncoupled inductors in series
V1 in 0 DC 0 AC 1
L1 in mid 1mH
L2 mid out 1mH
R1 out 0 100
.ac lin 1 1k 1k
.end
)";

    const char* netlist_coupled = R"(
Coupled inductors in series
V1 in 0 DC 0 AC 1
L1 in mid 1mH
L2 mid out 1mH
K1 L1 L2 0.5
R1 out 0 100
.ac lin 1 1k 1k
.end
)";

    NetlistParser parser;
    auto ckt_unc = parser.parse(netlist_uncoupled);
    auto ckt_cpl = parser.parse(netlist_coupled);

    auto res_unc = solve_ac(ckt_unc, AnalysisCommand::LIN, 1, 1e3, 1e3);
    auto res_cpl = solve_ac(ckt_cpl, AnalysisCommand::LIN, 1, 1e3, 1e3);

    // Current through V1
    auto i_unc = std::abs(res_unc.currents.at("i(v1)")[0]);
    auto i_cpl = std::abs(res_cpl.currents.at("i(v1)")[0]);

    // Series aiding: L_eff = L1 + L2 + 2M = 2mH + 2*0.5mH = 3mH
    // Higher inductance → higher impedance → lower current
    EXPECT_LT(i_cpl, i_unc);

    // Verify ratio approximately
    double omega = 2.0 * M_PI * 1e3;
    double z_unc = std::sqrt(100.0*100.0 + std::pow(omega * 2e-3, 2));
    double z_cpl = std::sqrt(100.0*100.0 + std::pow(omega * 3e-3, 2));
    double expected_ratio = z_unc / z_cpl;  // i_cpl/i_unc * (1/1) since V=1
    double actual_ratio = i_cpl / i_unc;

    EXPECT_NEAR(actual_ratio, expected_ratio, 0.05);
}

// ---------------------------------------------------------------------------
// DC test: coupled inductors are transparent at DC
// ---------------------------------------------------------------------------

TEST(CoupledInductorDC, ShortCircuitAtDC) {
    // Both inductors are short circuits at DC, K element adds nothing
    const char* netlist = R"(
DC test with coupled inductors
V1 in 0 5
L1 in mid 10mH
L2 mid out 10mH
K1 L1 L2 0.99
R1 out 0 100
.op
.end
)";
    NetlistParser parser;
    auto ckt = parser.parse(netlist);

    auto result = solve_dc(ckt);
    // Current = 5V / 100Ω = 50mA (inductors are short at DC)
    EXPECT_NEAR(result.node_voltages.at("v(out)"), 5.0, 1e-6);
    EXPECT_NEAR(result.branch_currents.at("i(v1)"), -0.05, 1e-6);
}

// ---------------------------------------------------------------------------
// Mutual flux in the inductor state (indload.c)
// ---------------------------------------------------------------------------

namespace {

// Evaluates l1 with its own state slots and returns its flux, state0[0].
double inductor_flux(Inductor& l1, Inductor& l2, int mode,
                     const std::vector<double>& voltages) {
    SparsityBuilder builder(6);
    l1.stamp_pattern(builder);
    l2.stamp_pattern(builder);
    auto pattern = builder.build();
    l1.assign_offsets(pattern);
    std::vector<double> s0(2, 0.0), s1(2, 0.0), s2(2, 0.0), s3(2, 0.0);
    l1.set_state_ptrs(s0.data(), s1.data(), s2.data(), s3.data(), 0);
    IntegratorCtx ctx;
    ctx.mode = mode;
    ctx.order = 1;
    ctx.ag[0] = 1e4;
    ctx.ag[1] = -1e4;
    const IntegratorCtx* previous = tls_integrator_ctx;
    tls_integrator_ctx = &ctx;
    NumericMatrix mat(pattern);
    std::vector<double> rhs(6, 0.0);
    l1.evaluate(voltages, mat, rhs);
    tls_integrator_ctx = previous;
    return s0[0];
}

} // namespace

TEST(CoupledInductorTransient, FluxIncludesPartnerCurrent) {
    Inductor l1("L1", 0, 1, 1e-3);
    l1.set_branch_index(4);
    Inductor l2("L2", 2, 3, 4e-3);
    l2.set_branch_index(5);
    CoupledInductor k("K1", &l1, &l2, 0.5);
    std::vector<double> voltages(6, 0.0);
    voltages[4] = 0.1;
    voltages[5] = 0.05;
    const double M = 0.5 * std::sqrt(1e-3 * 4e-3);
    EXPECT_DOUBLE_EQ(inductor_flux(l1, l2, MODETRAN_BIT, voltages),
                     1e-3 * 0.1 + M * 0.05);
}

TEST(CoupledInductorTransient, UicFluxUsesPartnerInitialCurrent) {
    // Under UIC on the first time point the flux takes the IC= values; an
    // inductor without IC= contributes 0.
    Inductor l1("L1", 0, 1, 1e-3);
    l1.set_branch_index(4);
    l1.set_ic(2e-3);
    Inductor l2("L2", 2, 3, 4e-3);
    l2.set_branch_index(5);
    l2.set_ic(-3e-3);
    CoupledInductor k("K1", &l1, &l2, 0.5);
    std::vector<double> voltages(6, 0.0);
    voltages[4] = 0.1;
    voltages[5] = 0.05;
    const double M = 0.5 * std::sqrt(1e-3 * 4e-3);
    const int uic = MODETRAN_BIT | MODEUIC_BIT | MODEINITTRAN_BIT;
    EXPECT_DOUBLE_EQ(inductor_flux(l1, l2, uic, voltages), 1e-3 * 2e-3 + M * -3e-3);

    Inductor l3("L3", 0, 1, 1e-3);
    l3.set_branch_index(4);
    Inductor l4("L4", 2, 3, 4e-3);
    l4.set_branch_index(5);
    l4.set_ic(-3e-3);
    CoupledInductor k2("K2", &l3, &l4, 0.5);
    EXPECT_DOUBLE_EQ(inductor_flux(l3, l4, uic, voltages), M * -3e-3);
}

// ---------------------------------------------------------------------------
// ngspice comparison tests for CoupledInductor (K element)
// ---------------------------------------------------------------------------

class CoupledInductorNgspiceTest : public ::testing::Test {
protected:
    void SetUp() override {
        ngspice_ = std::make_unique<NgspiceRunner>();
    }
    std::unique_ptr<NgspiceRunner> ngspice_;
    Simulator sim_;
};

// AC transformer: L1=1mH, L2=4mH, K=0.999, R_src=1, R_load=1k
// Voltage ratio at high frequency should be approximately sqrt(L2/L1)=2.
TEST_F(CoupledInductorNgspiceTest, ACTransformer) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/coupled_inductor_ac.cir";
    auto ng_result = ngspice_->run_ac(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<ACResult>(cs_result.analysis));
    auto cmp = compare_ac(ng_result, std::get<ACResult>(cs_result.analysis), {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// DC operating point: inductors are short-circuits at DC, K element is transparent.
// V1=5V, R_load=100Ω → v(out)=5V, i(v1)=-50mA.
TEST_F(CoupledInductorNgspiceTest, DCShortCircuit) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/coupled_inductor_dc.cir";
    auto ng_result = ngspice_->run_dc(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run_dc(ckt);
    auto cmp = compare_dc(ng_result, cs_result, {1e-3, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// Transient: pulse through transformer primary, compare secondary response.
// The mutual flux is integrated and truncated with the inductors' flux, as in
// ngspice 47, so the time points and the waveforms match.
TEST_F(CoupledInductorNgspiceTest, CoupledInductorTransient) {
    std::string path = std::string(TEST_CIRCUITS_DIR) + "/coupled_inductor_transient.cir";
    auto ng_result = ngspice_->run_transient(path);
    auto ckt = sim_.load(path);
    auto cs_result = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(cs_result.analysis));
    auto cmp = compare_transient(ng_result, std::get<TransientResult>(cs_result.analysis), {1e-6, 1e-9});
    EXPECT_TRUE(cmp.passed)
        << "Worst: " << cmp.worst_signal << " error: " << cmp.worst_error;
}

// ---------------------------------------------------------------------------
// ngspice 47 mutual-inductor lifecycle (muttemp.c, indload.c, indtrunc.c)
// ---------------------------------------------------------------------------

namespace {

std::string write_coupled_deck(const std::string& stem, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("neospice_" + stem + "_" + std::to_string(::getpid()) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

} // namespace

// MUTtemp computes M = k*sqrt(fabs(L1*L2)) from the inductances INDtemp has
// processed (TC1/TC2 at the circuit temperature and SCALE, but not M), and
// accepts |k| > 1. MUTacLoad stamps omega*M.
TEST_F(CoupledInductorNgspiceTest, ACMutualFollowsInductorTemperatureScaleAndMultiplier) {
    for (const int temperature : {0, 60}) {
        SCOPED_TRACE(temperature);
        const auto path = write_coupled_deck(
            "k_ac_temp_" + std::to_string(temperature),
            "mutual inductance after temperature processing\n"
            "V1 in 0 DC 0 AC 1\n"
            "R1 in a 1\n"
            "L1 a 0 1m m=2 tc1=0.01\n"
            "L2 b 0 4m scale=2 tc2=1e-4\n"
            "K1 L1 L2 0.9\n"
            "R2 b 0 1k\n"
            "R3 in c 1\n"
            "L3 c 0 1m\n"
            "L4 d 0 1m\n"
            "K2 L3 L4 1.5\n"
            "R4 d 0 1k\n"
            "R5 in e 1\n"
            "L5 e 0 1m\n"
            "L6 f 0 -2m\n"
            "K3 L5 L6 0.5\n"
            "R6 f 0 1k\n"
            ".temp " + std::to_string(temperature) + "\n"
            ".ac dec 5 1k 1meg\n"
            ".end\n");
        const auto expected = ngspice_->run_ac(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
        auto ckt = sim_.load(path);
        const auto run = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<ACResult>(run.analysis));
        const auto cmp = compare_ac(expected, std::get<ACResult>(run.analysis), {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
        std::filesystem::remove(path);
    }
}

// indload.c adds MUTfactor times the partner's current to each inductor's
// flux, and under UIC on the first time point MUTfactor times the partner's
// IC. INDtrunc then runs CKTterr on that flux. Repeated analyses on the same
// circuit start from the same state.
TEST_F(CoupledInductorNgspiceTest, TransientUicMutualFluxAndInitialCurrents) {
    for (const std::string method : {"trap", "gear"}) {
        SCOPED_TRACE(method);
        const auto path = write_coupled_deck(
            "k_tran_uic_" + method,
            "coupled LC tanks with initial currents\n"
            "L1 a 0 1m ic=1m tc1=5m\n"
            "L2 b 0 2m ic=-2m\n"
            "C1 a 0 1u\n"
            "C2 b 0 0.5u\n"
            "R1 a 0 1k\n"
            "R2 b 0 2k\n"
            "K1 L1 L2 0.6\n"
            ".options method=" + method + "\n"
            ".temp 60\n"
            ".tran 1u 200u uic\n"
            ".end\n");
        const auto expected = ngspice_->run_transient(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
        auto ckt = sim_.load(path);
        for (int run = 0; run < 2; ++run) {
            SCOPED_TRACE(run);
            const auto result = sim_.run(ckt);
            ASSERT_TRUE(std::holds_alternative<TransientResult>(result.analysis));
            const auto& actual = std::get<TransientResult>(result.analysis);
            ASSERT_TRUE(actual.status.converged);
            ASSERT_EQ(actual.time.size(), expected.time.size());
            const auto cmp = compare_transient(expected, actual, {1e-6, 1e-9});
            EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        }
        std::filesystem::remove(path);
    }
}

// A driven transformer from its DC operating point, under both integrators.
TEST_F(CoupledInductorNgspiceTest, TransientDrivenTransformerFollowsMutualFlux) {
    for (const std::string method : {"trap", "gear"}) {
        SCOPED_TRACE(method);
        const auto path = write_coupled_deck(
            "k_tran_drive_" + method,
            "driven transformer\n"
            "V1 in 0 PULSE(0 5 0 1u 1u 50u 200u)\n"
            "R1 in a 10\n"
            "L1 a 0 10mH\n"
            "L2 b 0 10mH\n"
            "K1 L1 L2 0.5\n"
            "R2 b 0 100\n"
            ".options method=" + method + "\n"
            ".tran 1u 400u\n"
            ".end\n");
        const auto expected = ngspice_->run_transient(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_->diagnostics();
        auto ckt = sim_.load(path);
        const auto result = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<TransientResult>(result.analysis));
        const auto& actual = std::get<TransientResult>(result.analysis);
        ASSERT_EQ(actual.time.size(), expected.time.size());
        const auto cmp = compare_transient(expected, actual, {1e-6, 1e-9});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
        std::filesystem::remove(path);
    }
}
