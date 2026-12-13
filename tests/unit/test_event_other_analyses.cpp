// .tf, .sens, .pz and the gradient API on circuits with XSPICE instances.
//
// ngspice 47 runs TFan and CKTsens with CKTop only: tfanal.c:44 and
// cktsens.c:174 have no XSPICE block and call no EVTop, while CKTdoJob runs
// EVTsetup before every analysis (cktdojob.c:188-205). The reference values
// below are those of the ngspice 47 CLI (batch, `-r`) on the same decks:
//
//   .tf v(in) v1 on the adc_bridge deck      1, 1000, 0
//   .tf v(out2) v1 on the dac_bridge deck    0, 2000, 0
//
// The dac_bridge output is 0 because no EVTop ran: the hybrid's event output
// has not been produced, so the value is a CKTop of the analog circuit.
//
// .sens of a circuit whose analog instance makes a branch equation ends the
// ngspice 47 process (cktsens.c:493-498); neospice refuses it.
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "core/gradient.hpp"
#include "core/pz.hpp"
#include "core/sens.hpp"
#include "core/tf.hpp"
#include "core/types.hpp"

#include <cmath>
#include <string>

using namespace neospice;

namespace {

const char* kAdcDeck =
    "event tf/sens probe\n"
    "v1 in 0 dc 1\n"
    "r1 in 0 1k\n"
    "a1 [in] [d] adc1\n"
    ".model adc1 adc_bridge(in_low=0.4 in_high=0.6)\n"
    ".end\n";

const char* kDacDeck =
    "event dac probe\n"
    "v1 in 0 dc 1\n"
    "r1 in out 1k\n"
    "r2 out 0 1k\n"
    "a1 [in] [d] adc1\n"
    ".model adc1 adc_bridge(in_low=0.4 in_high=0.6)\n"
    "a2 [d] [out2] dac1\n"
    ".model dac1 dac_bridge(out_low=0 out_high=3)\n"
    "r3 out2 0 1k\n"
    ".end\n";

Circuit load(Simulator& sim, const char* deck) {
    sim.define_variable("ngbehavior=psa");
    return sim.parse(deck);
}

}  // namespace

TEST(EventOtherAnalyses, TfOfAdcDeckMatchesNgspice47) {
    Simulator sim;
    auto ckt = load(sim, kAdcDeck);
    ASSERT_TRUE(ckt.has_event_instances());
    const TFResult tf = sim.run_tf(ckt, "v(in)", "v1");
    EXPECT_EQ(tf.transfer_function, 1.0);
    EXPECT_EQ(tf.input_impedance, 1000.0);
    EXPECT_EQ(tf.output_impedance, 0.0);
}

TEST(EventOtherAnalyses, TfOfDacDeckMatchesNgspice47) {
    Simulator sim;
    auto ckt = load(sim, kDacDeck);
    ASSERT_TRUE(ckt.has_event_instances());
    const TFResult tf = sim.run_tf(ckt, "v(out2)", "v1");
    EXPECT_EQ(tf.transfer_function, 0.0);
    EXPECT_EQ(tf.input_impedance, 2000.0);
    EXPECT_EQ(tf.output_impedance, 0.0);
}

TEST(EventOtherAnalyses, TfThenOpOnTheSameCircuit) {
    Simulator sim;
    auto ckt = load(sim, kDacDeck);
    (void)sim.run_tf(ckt, "v(out2)", "v1");
    const DCResult op = sim.run_dc(ckt);
    EXPECT_TRUE(op.status.converged);
}

TEST(EventOtherAnalyses, SensOfAdcDeckRuns) {
    Simulator sim;
    auto ckt = load(sim, kAdcDeck);
    const SensResult s = sim.run_sens(ckt, "v(in)");
    EXPECT_TRUE(s.status.converged);
    EXPECT_NEAR(s.output_value, 1.0, 1e-9);
    // d v(in) / d v1 = 1, d v(in) / d r1 = 0 (ngspice 47: v(v1) = 1,
    // v(r1) = 0).
    EXPECT_NEAR(s.find("v1").sensitivity, 1.0, 1e-6);
    EXPECT_NEAR(s.find("r1").sensitivity, 0.0, 1e-9);
}

TEST(EventOtherAnalyses, SensOfBranchMakingInstanceIsRefused) {
    Simulator sim;
    auto ckt = load(sim, kDacDeck);
    try {
        (void)sim.run_sens(ckt, "v(out2)");
        FAIL() << "expected UnsupportedInputError";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("cktsens.c"), std::string::npos) << e.what();
        EXPECT_NE(std::string(e.what()).find("a2"), std::string::npos) << e.what();
    }
}

TEST(EventOtherAnalyses, PzIsRefused) {
    Simulator sim;
    auto ckt = load(sim, kAdcDeck);
    ckt.finalize_if_needed();
    EXPECT_THROW(solve_pz(ckt, "in", "0", "in", "0", PZTransferType::VOLTAGE, PZType::POLES),
                 UnsupportedInputError);
}

TEST(EventOtherAnalyses, GradientDoesNotCrash) {
    for (const char* deck : {kAdcDeck, kDacDeck}) {
        Simulator sim;
        auto ckt = load(sim, deck);
        try {
            (void)sim.sensitivity(ckt, {"v(in)"}, {"r1"});
        } catch (const std::exception&) {
            // A clean refusal or error is acceptable; a crash is not.
        }
    }
}
