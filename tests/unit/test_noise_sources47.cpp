// ngspice 47 comparisons for the device noise routines (DEVnoise, N_DENS):
// jfet2noi.c, mesnoise.c, dionoise.c, resnoise.c, swnoise.c, cswnoise.c,
// b3v32noi.c, b4noi.c, b4v7noi.c, b4soinoi.c, hsm2noi.c, hsmhv2noi.c, and the
// current-source noise input of noisean.c / isrcacld.c.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"
#include <cctype>
#include <string>
#include <variant>

using namespace neospice;

namespace {

struct NoiseDeck {
    const char* file;
    Tolerance tol;
};

class Noise47Test : public ::testing::TestWithParam<NoiseDeck> {};

std::string deck_name(const ::testing::TestParamInfo<NoiseDeck>& info) {
    std::string name = info.param.file;
    name = name.substr(std::string("noise47_").size());
    name = name.substr(0, name.size() - 4);
    for (auto& c : name)
        if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    return name;
}

}  // namespace

TEST_P(Noise47Test, MatchesNgspice47) {
    const auto& deck = GetParam();
    const std::string path = std::string(TEST_CIRCUITS_DIR) + "/" + deck.file;
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_noise(path);
    ASSERT_FALSE(expected.frequency.empty());

    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto& actual = std::get<NoiseResult>(run.analysis);
    ASSERT_TRUE(actual.status.converged);

    const auto cmp = compare_noise(expected, actual, deck.tol);
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << " " << cmp.worst_error;
}

INSTANTIATE_TEST_SUITE_P(
    DeviceNoise, Noise47Test,
    ::testing::Values(
        NoiseDeck{"noise47_jfet2_negkf.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_mes_negkf.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_dio_negkf.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_resistor.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_switch.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_isource_input.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsim3v32_v324_triode.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsim4_tnoimod1.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsim4_tnoimod2_ctnoi.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsim4v7_tnoimod1.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsim4v7_tnoimod2_ctnoi.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsim4v7_tnoimod1_snodes.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsimsoi_tnoimod1.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsimsoi_triode_em.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsimsoi_body_tie.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_bsimsoi_selfheat_body_tie.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_hisim2_ign_temp.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_hisimhv_temp_cordrift.cir", {1e-8, 1e-30}},
        NoiseDeck{"noise47_hisimhv_selfheat.cir", {1e-8, 1e-30}}),
    deck_name);
