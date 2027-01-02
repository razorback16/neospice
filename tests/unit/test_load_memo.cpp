// A BSIM load keeps its results with the exact inputs they came from and takes them
// back when the same bits return. These tests run a device that may do so next to one
// whose kept results are cleared before every load, and compare every bit.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <ostream>
#include <string>
#include <typeinfo>
#include <vector>

#include "core/circuit.hpp"
#include "core/matrix.hpp"
#include "devices/load_memo.hpp"
#include "parser/netlist_parser.hpp"

using namespace neospice;

namespace {

constexpr int kTran = 0x1, kDcOp = 0x10, kDcSweep = 0x40, kInitFloat = 0x100, kInitJct = 0x200,
              kInitTran = 0x1000;

struct Model {
    const char* name;
    const char* device;  // part of the C++ class name
    const char* card;
    const char* instance;
};

void PrintTo(const Model& model, std::ostream* out) { *out << model.name; }

// One transistor with its own matrix, right-hand side and states.
struct Bench {
    std::unique_ptr<Circuit> ckt;
    NumericMatrix mat;
    std::vector<double> rhs;
    std::vector<int> nodes;

    explicit Bench(const Model& model) {
        NetlistParser parser;
        ckt = std::make_unique<Circuit>(parser.parse(
            std::string("load memo\nM1 d g s b m1 ") + model.instance + "\n.model m1 " +
            model.card + "\nRd d 0 1k\nRg g 0 1k\nRs s 0 1k\nRb b 0 1k\n.op\n.end\n"));
        ckt->finalize();
        // The version selects the model; the test is about the one it names.
        bool found = false;
        for (const auto& item : ckt->devices()) {
            const Device& device = *item;
            found |= std::string(typeid(device).name()).find(model.device) != std::string::npos;
        }
        EXPECT_TRUE(found) << model.card;
        mat = NumericMatrix(ckt->pattern());
        rhs.resize(ckt->num_vars());
        for (const char* node : {"d", "g", "s", "b"})
            nodes.push_back(static_cast<int>(ckt->node(node)));
    }

    void load(const std::vector<double>& volts, int mode, double temperature, bool forget) {
        // Internal nodes follow the drain, so that they carry a voltage too.
        std::vector<double> x(static_cast<std::size_t>(ckt->num_vars()), volts[0]);
        for (int k = 0; k < 4; ++k) x[nodes[k]] = volts[k];
        load_at(x, mode, temperature, forget);
    }

    void load_at(const std::vector<double>& x, int mode, double temperature, bool forget) {
        ckt->options.temp = temperature;
        auto& ic = ckt->integrator_ctx;
        ic.mode = mode;
        ic.order = 1;
        ic.delta = 1e-11;
        for (double& step : ic.delta_old) step = 1e-11;
        ic.ag[0] = 1e11;
        ic.ag[1] = -1e11;
        ic.options = &ckt->options;
        mat.clear();
        std::fill(rhs.begin(), rhs.end(), 0.0);
        const auto* before = tls_integrator_ctx;
        tls_integrator_ctx = &ic;
        for (auto& device : ckt->devices()) {
            if (forget) device->reset_temp();
            device->evaluate(x, mat, rhs);
        }
        tls_integrator_ctx = before;
    }
};

template <class T>
bool same_bits(const T& a, const T& b, std::size_t n) {
    return std::memcmp(&a[0], &b[0], n * sizeof(double)) == 0;
}

void expect_same_load(Bench& a, Bench& b, const std::string& where) {
    const auto nnz = static_cast<std::size_t>(a.mat.nnz());
    ASSERT_EQ(nnz, static_cast<std::size_t>(b.mat.nnz()));
    EXPECT_TRUE(same_bits(a.mat.data(), b.mat.data(), nnz)) << "matrix, " << where;
    EXPECT_TRUE(same_bits(a.rhs, b.rhs, a.rhs.size())) << "right-hand side, " << where;
    EXPECT_TRUE(same_bits(a.ckt->state0(), b.ckt->state0(),
                          static_cast<std::size_t>(a.ckt->num_states()))) << "states, " << where;
    for (std::size_t k = 0; k < a.ckt->devices().size(); ++k)
        EXPECT_EQ(a.ckt->devices()[k]->device_converged(), b.ckt->devices()[k]->device_converged());
}

const std::vector<std::vector<double>> kPoints = {
    {1.0, 0.8, 0.0, 0.0},  {1.0, 0.8, 0.0, 0.0},    // all inputs return
    {1.0, 0.9, 0.0, 0.0},  {0.7, 0.9, 0.0, 0.0},    // only the bulk voltage stays
    {0.7, 0.9, 0.0, -0.3}, {0.7, 0.9, 0.0, -0.3},
    {0.0, 0.9, 0.7, 0.0},  {0.0, 0.9, 0.7, 0.0},    // drain and source change places
    {0.0, 0.0, 0.0, 0.0},  {-0.0, 0.0, 0.0, -0.0},  // zeros of both signs
    {0.0, 0.0, 0.0, 0.0},  {1.0, 0.8, 0.0, 0.0},
    {0.2, 0.3, 0.0, 0.4},  {0.2, 0.3, 0.0, 0.4},    // forward-biased junctions
};
const int kModes[] = {kDcOp | kInitJct,   kDcOp | kInitFloat, kDcSweep | kInitFloat,
                      kTran | kInitFloat, kTran | kInitTran,  kDcOp | kInitFloat,
                      kTran | kInitFloat};

class LoadMemoDevices : public ::testing::TestWithParam<Model> {};

TEST_P(LoadMemoDevices, KeptResultsHaveTheBitsOfANewEvaluation) {
    Bench kept(GetParam()), fresh(GetParam());
    bool nonzero = false;
    for (double temperature : {300.15, 300.15, 398.15, 300.15}) {
        // ngspice runs the temperature routine when the temperature changes.
        for (auto* bench : {&kept, &fresh})
            for (auto& device : bench->ckt->devices()) device->reset_temp();
        for (int mode : kModes) {
            for (const auto& volts : kPoints) {
                // Limiting moves a large step over several loads, as in Newton's method.
                for (int pass = 0; pass < 3; ++pass) {
                    kept.load(volts, mode, temperature, false);
                    fresh.load(volts, mode, temperature, true);
                    expect_same_load(kept, fresh, "mode " + std::to_string(mode) + " pass " +
                                                      std::to_string(pass));
                    if (HasFailure()) return;
                    for (double value : kept.rhs) nonzero |= value != 0.0;
                }
            }
            kept.ckt->rotate_state();
            fresh.ckt->rotate_state();
        }
    }
    EXPECT_TRUE(nonzero);
}

TEST_P(LoadMemoDevices, ChangedWidthAndGminAreSeen) {
    Bench kept(GetParam()), fresh(GetParam());
    const auto& volts = kPoints[0];
    auto both = [&](const char* where) {
        for (int pass = 0; pass < 3; ++pass) {
            kept.load(volts, kTran | kInitFloat, 300.15, false);
            fresh.load(volts, kTran | kInitFloat, 300.15, true);
            expect_same_load(kept, fresh, where);
        }
    };
    both("first");
    const auto matrix = [&] { return std::vector<double>(kept.mat.data(), kept.mat.data() + kept.mat.nnz()); };
    const auto first = matrix();
    for (auto* bench : {&kept, &fresh}) bench->ckt->options.gmin = 1e-6;
    both("gmin");
    EXPECT_FALSE(same_bits(first, matrix(), first.size()));
    const auto second = matrix();
    for (auto* bench : {&kept, &fresh}) {
        for (auto& device : bench->ckt->devices())
            if (device->set_instance_param("w", 3e-6)) device->reset_temp();
    }
    both("width");
    EXPECT_FALSE(same_bits(second, matrix(), second.size()));

    // Both benches depend on the temperature routine to forget; this one has nothing
    // to forget.
    Bench wide(GetParam());
    wide.ckt->options.gmin = 1e-6;
    for (auto& device : wide.ckt->devices()) (void)device->set_instance_param("w", 3e-6);
    for (int pass = 0; pass < 100; ++pass) {  // until limiting no longer moves a voltage
        wide.load(volts, kTran | kInitFloat, 300.15, false);
        kept.load(volts, kTran | kInitFloat, 300.15, false);
    }
    EXPECT_TRUE(same_bits(wide.mat.data(), kept.mat.data(), second.size()));
    EXPECT_TRUE(same_bits(wide.rhs, kept.rhs, kept.rhs.size()));
}

const char* const kSize = "W=2u L=100n AS=1p AD=1p PS=5u PD=5u";
const char* const kOldSize = "W=2u L=500n AS=1p AD=1p PS=5u PD=5u";

INSTANTIATE_TEST_SUITE_P(
    Bsim, LoadMemoDevices,
    ::testing::Values(
        Model{"bsim4v8", "BSIM4Device", "nmos level=14 version=4.8.3 dvt0w=0.5 dvt1w=1e6", kSize},
        Model{"bsim4v7", "BSIM4v7Device", "nmos level=14 version=4.7 dvt0w=0.5 dvt1w=1e6", kSize},
        Model{"bsim4v6", "BSIM4v6Device", "nmos level=14 version=4.6.5 dvt0w=0.5 dvt1w=1e6", kSize},
        Model{"bsim4v5", "BSIM4v5Device", "nmos level=14 version=4.5 dvt0w=0.5 dvt1w=1e6", kSize},
        Model{"bsim3v33", "BSIM3Device", "nmos level=8 version=3.3.0 dvt0w=0.5 dvt1w=1e6", kOldSize},
        Model{"bsim3v32", "BSIM3v32Device", "nmos level=8 version=3.2.4 dvt0w=0.5 dvt1w=1e6", kOldSize},
        Model{"pmos4v7", "BSIM4v7Device", "pmos level=14 version=4.7", kSize},
        Model{"pmos3v33", "BSIM3Device", "pmos level=8 version=3.3.0", kOldSize},
        // Trap-assisted junction currents, for which the exponentials are needed.
        Model{"trap4v8", "BSIM4Device",
              "nmos level=14 version=4.8.3 jtss=1e-4 jtssws=1e-10 jtsswgs=1e-10", kSize},
        Model{"trap4v7", "BSIM4v7Device", "nmos level=14 version=4.7 jtsd=1e-4 jtss=0 jtsswd=1e-10", kSize},
        Model{"trap4v5", "BSIM4v5Device", "nmos level=14 version=4.5 jtsswgd=1e-10 vtss=0", kSize},
        Model{"network4v7", "BSIM4v7Device",
              "nmos level=14 version=4.7 rbodymod=1 rgatemod=3 rdsmod=1 igcmod=1 igbmod=1", kSize},
        Model{"nqs4v7", "BSIM4v7Device", "nmos level=14 version=4.7 trnqsmod=1", kSize},
        Model{"acnqs4v8", "BSIM4Device", "nmos level=14 version=4.8.3 acnqsmod=1", kSize},
        Model{"nqs3v33", "BSIM3Device", "nmos level=8 version=3.3.0 nqsmod=1", kOldSize},
        Model{"capmod4v7", "BSIM4v7Device", "nmos level=14 version=4.7 capmod=0 xpart=1", kSize},
        Model{"nocharge3v33", "BSIM3Device", "nmos level=8 version=3.3.0 xpart=-1", kOldSize}),
    [](const auto& info) { return std::string(info.param.name); });

// One voltage changes at a time, and one point is loaded in all modes in turn.
TEST_P(LoadMemoDevices, EachInputIsSeen) {
    Bench kept(GetParam()), fresh(GetParam());
    std::vector<double> x(static_cast<std::size_t>(kept.ckt->num_vars()), 0.0);
    for (std::size_t k = 0; k < x.size(); ++k) x[k] = 0.3 + 0.01 * static_cast<double>(k);
    auto both = [&](int mode, const std::string& where) {
        for (int pass = 0; pass < 2; ++pass) {
            kept.load_at(x, mode, 300.15, false);
            fresh.load_at(x, mode, 300.15, true);
            expect_same_load(kept, fresh, where);
        }
    };
    for (std::size_t k = 0; k < x.size(); ++k) {
        both(kTran | kInitFloat, "base");
        x[k] += 0.005;
        both(kTran | kInitFloat, "variable " + std::to_string(k));
    }
    for (int mode : kModes) both(mode, "mode " + std::to_string(mode));
}

// A coefficient too small to change a sum makes the load compute the trap-assisted
// currents that it leaves out when all coefficients are zero.
TEST(LoadWithoutTrapCurrents, HasTheBitsOfTheWholeSum) {
    const std::vector<std::string> names = {"jtss",    "jtsd",    "jtssws",
                                            "jtsswd",  "jtsswgs", "jtsswgd"};
    for (const char* version : {"4.8.3", "4.7", "4.6.5", "4.5"}) {
        // No coefficient, then each of them alone.
        for (std::size_t given = 0; given <= names.size(); ++given) {
            std::string some = std::string("nmos level=14 version=") + version, all = some;
            for (std::size_t k = 0; k < names.size(); ++k) {
                const bool large = k + 1 == given;
                some += " " + names[k] + (large ? "=1e-3" : "=0");
                all += " " + names[k] + (large ? "=1e-3" : "=1e-250");
            }
            Bench skipped(Model{"some", "BSIM4", some.c_str(), kSize});
            Bench whole(Model{"all", "BSIM4", all.c_str(), kSize});
            for (const auto& volts : kPoints) {
                for (int pass = 0; pass < 3; ++pass) {
                    skipped.load(volts, kTran | kInitFloat, 300.15, true);
                    whole.load(volts, kTran | kInitFloat, 300.15, true);
                    expect_same_load(skipped, whole, some);
                }
            }
        }
    }
}

TEST(LoadMemo, MatchesOnlyTheSameBits) {
    LoadMemo<2, 1> memo;
    EXPECT_FALSE(memo.matches({0.0, 0.0}));  // nothing kept yet
    memo.keep({0.0, 1.0}, {5.0});
    EXPECT_TRUE(memo.matches({0.0, 1.0}));
    EXPECT_FALSE(memo.matches({-0.0, 1.0}));
    EXPECT_FALSE(memo.matches({0.0, std::nextafter(1.0, 2.0)}));
    memo.valid = false;
    EXPECT_FALSE(memo.matches({0.0, 1.0}));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    memo.keep({nan, 1.0}, {5.0});
    EXPECT_FALSE(memo.matches({nan, 1.0}));
}

}  // namespace
