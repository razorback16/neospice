// ngspice 47 comparisons for the parameters of the native R, C, L, V, I, S
// and W cards (root cause device_model-recon-16 of the November 2026
// provenance audit). Each fixture uses parameters that neospice used to drop
// or replace with a fixed value: resistor sheet resistance, model R, TNOM and
// TCE, the AC resistance, capacitor and inductor model values and geometry,
// a bare AC keyword, the current source multiplier, the switch ON/OFF flags
// and the default switch off conductance (CKTgmin).
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <string>
#include <variant>

using namespace neospice;

namespace {

std::string circuit(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

class NativePassive47Test : public ::testing::Test {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;

    // Every node voltage and branch current of the operating point.
    void expect_op(const std::string& name) {
        const auto path = circuit(name);
        const auto expected = ngspice_.run_dc(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
        auto ckt = sim_.load(path);
        const auto actual = sim_.run_dc(ckt);
        ASSERT_TRUE(actual.status.converged);
        const auto cmp = compare_dc(expected, actual, {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_EQ(expected.node_voltages.size() + expected.branch_currents.size(),
                  cmp.signals.size());
    }

    void expect_ac(const std::string& name) {
        const auto path = circuit(name);
        const auto expected = ngspice_.run_ac(path);
        ASSERT_TRUE(expected.status.converged) << ngspice_.diagnostics();
        auto ckt = sim_.load(path);
        const auto actual = sim_.run(ckt);
        ASSERT_TRUE(std::holds_alternative<ACResult>(actual.analysis));
        const auto cmp = compare_ac(expected, std::get<ACResult>(actual.analysis), {1e-9, 1e-15});
        EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
        EXPECT_FALSE(cmp.signals.empty());
    }
};

}  // namespace

// restemp.c RESupdate_conduct: a card without a value takes
// (L - 2*SHORT) / (W - 2*NARROW) * RSH, else the model R, else 1 mOhm; W and L
// default to the model DEFW and DEFL (10u). TCE on the instance or the model
// selects the 1.01^(TCE*dT) law. dT uses the model TNOM. resparam.c keeps a
// TEMP at or below -273.15 C as given, clamped to 0 K.
TEST_F(NativePassive47Test, ResistorGeometryModelValueTnomAndTce) {
    expect_op("native47_res_model.cir");
}

// RESacConduct = m / (AC * factor * scale): the AC resistance follows the
// temperature factor, SCALE and M. A model has no AC resistance (resmpar.c),
// so RAC on a .model card is ignored.
TEST_F(NativePassive47Test, ResistorAcResistanceFollowsTemperatureScaleAndM) {
    expect_ac("native47_res_ac.cir");
}

// The fixture of the former neospice-only RAC= extension, written with the
// 47 instance parameter AC=.
TEST_F(NativePassive47Test, ResistorAcResistanceDivider) {
    expect_ac("resistor_rac.cir");
}

// capsetup.c and captemp.c: model CAP, or CJ*(W-NARROW)*(L-SHORT) +
// CJSW*2*((L-SHORT)+(W-NARROW)), with CJ from THICK and DI, NARROW and SHORT
// from DEL, the default width DEFW and the model TNOM.
TEST_F(NativePassive47Test, CapacitorModelGeometryAndTnom) {
    expect_ac("native47_cap_model.cir");
}

// indsetup.c and indtemp.c: model IND, or the specific inductance
// MU*mu0*CSECT/LENGTH times Lundin's factor, times NT^2 of the instance or
// the model; DIA gives CSECT. The model TNOM sets dT.
TEST_F(NativePassive47Test, InductorModelTurnsGeometryAndTnom) {
    expect_ac("native47_ind_model.cir");
}

// vsrctemp.c and isrctemp.c: AC without a magnitude is magnitude 1, phase 0.
// isrcacld.c multiplies the AC excitation by M.
TEST_F(NativePassive47Test, BareAcKeywordAndCurrentSourceMultiplierInAc) {
    expect_ac("native47_src_ac.cir");
}

// isrcload.c: the source current is M times the value.
TEST_F(NativePassive47Test, CurrentSourceMultiplierAtOperatingPoint) {
    expect_op("native47_isrc_m_op.cir");
}

TEST_F(NativePassive47Test, CurrentSourceMultiplierInTransient) {
    const auto path = circuit("native47_isrc_m_tran.cir");
    const auto expected = ngspice_.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice_.diagnostics();
    auto ckt = sim_.load(path);
    const auto actual = sim_.run(ckt);
    ASSERT_TRUE(std::holds_alternative<TransientResult>(actual.analysis));
    const auto cmp = compare_transient(expected, std::get<TransientResult>(actual.analysis),
                                       {1e-6, 1e-12});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

// swparam.c and cswparam.c: ON starts the switch in REALLY_ON or HYST_ON, the
// last of ON and OFF wins. swsetup.c and cswsetup.c: without ROFF the off
// conductance is CKTgmin.
TEST_F(NativePassive47Test, SwitchOnOffFlagsAndDefaultOffConductance) {
    expect_op("native47_switch_on.cir");
}
