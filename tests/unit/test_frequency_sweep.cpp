// An AC or noise sweep with several threads gives the bits of one with a single thread.

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstring>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "api/neospice.hpp"
#include "core/amd_lu_solver.hpp"
#include "core/frequency_sweep.hpp"
#include "core/neo_solver.hpp"

using namespace neospice;

namespace {

bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

// Small systems whose entries change with k by many decades, each at its own rate, so
// that pivots that are good at one k are not at another.
struct Systems {
    static constexpr int kSize = 60, kCount = 200;
    SparsityPattern pattern;
    std::vector<double> g, c, start;

    static SparsityPattern make_pattern() {
        SparsityBuilder builder(kSize);
        std::mt19937 random(7);
        for (int i = 0; i < kSize; ++i) {
            builder.add(i, i);
            for (int k = 0; k < 3; ++k) {
                const int j = static_cast<int>(random() % kSize);
                builder.add(i, j);
                builder.add(j, i);
            }
        }
        return builder.build();
    }

    Systems() : pattern(make_pattern()) {
        std::mt19937 random(11);
        const auto real = [&] { return 1.0 + static_cast<double>(random() % 1000) / 500.0; };
        for (int k = 0; k < pattern.nnz(); ++k) {
            g.push_back(real() * (random() % 2 ? 1.0 : -1.0));
            c.push_back(random() % 4 == 0 ? real() : 0.0);
        }
        for (int i = 0; i < 2 * kSize; ++i) start.push_back(real());
    }

    std::vector<double> values(std::size_t k) const {
        const double omega = std::pow(10.0, -4.0 + 10.0 * static_cast<double>(k) / kCount);
        std::vector<double> ax(2 * g.size());
        for (std::size_t p = 0; p < g.size(); ++p) {
            ax[2 * p] = g[p];
            ax[2 * p + 1] = omega * c[p];
        }
        return ax;
    }
};

// What AC analysis does at one frequency.
bool solve_one(const Systems& systems, const std::vector<double>& ax, bool first, ISolver& solver,
               bool keep_pivots, std::vector<double>& x) {
    if (keep_pivots) {
        if (!solver.refactorize_complex_with_pivots(ax)) return false;
    } else if (first || solver.refactorize_complex(ax)) {
        solver.numeric_complex(systems.pattern, ax);
    }
    x = systems.start;
    solver.solve_complex(x);
    return true;
}

template <class Solver>
class FrequencySweepSolver : public ::testing::Test {};
using Solvers = ::testing::Types<NeoSolver, AmdLuSolver>;
TYPED_TEST_SUITE(FrequencySweepSolver, Solvers);

TYPED_TEST(FrequencySweepSolver, HasThePivotsOfOneThread) {
    const Systems systems;
    std::vector<std::vector<double>> one(Systems::kCount);
    TypeParam serial;
    serial.symbolic(systems.pattern);
    for (std::size_t k = 0; k < one.size(); ++k)
        solve_one(systems, systems.values(k), k == 0, serial, false, one[k]);

    for (const int threads : {1, 2, 3, 8}) {
        TypeParam solver;
        solver.symbolic(systems.pattern);
        std::vector<std::vector<double>> many(one.size());
        std::atomic<int> helped{0}, pivoted{0};
        FrequencySweep sweep(solver, threads,
                             [&](std::size_t k, ISolver& s, bool keep_pivots, int thread) {
                                 // Long enough to be worth a thread.
                                 std::this_thread::sleep_for(std::chrono::microseconds(50));
                                 if (thread > 0) ++helped;
                                 const bool kept = solve_one(systems, systems.values(k), k == 0, s,
                                                             keep_pivots, many[k]);
                                 if (!kept) ++pivoted;
                                 return kept;
                             });
        // In two parts, as the noise analysis does.
        sweep.run(0, 70);
        sweep.run(70, many.size());
        for (std::size_t k = 0; k < one.size(); ++k)
            ASSERT_TRUE(same_bits(one[k], many[k])) << threads << " threads, step " << k;
        EXPECT_EQ(threads > 1, helped > 0) << threads << " threads";
        if (std::is_same_v<TypeParam, AmdLuSolver> && threads > 1)
            EXPECT_GT(pivoted, 1) << "the systems must need new pivots";

        // The solver has the factors of the last step, and goes on from there.
        auto last = systems.start;
        solver.solve_complex(last);
        EXPECT_TRUE(same_bits(one.back(), last));
    }
}

// The diagonal is zero at three steps only. The pivots change there, and the later
// steps keep the new ones.
TYPED_TEST(FrequencySweepSolver, PivotsAgainAtAZeroPivot) {
    Systems systems;
    SparsityBuilder builder(3);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) builder.add(i, j);
    systems.pattern = builder.build();
    systems.start = {1.0, 0.0, 2.0, 0.5, -1.0, 0.25};
    const auto small = [&](std::size_t k) {
        const double x = static_cast<double>(k) / 7.0;
        // By column. Every diagonal is large, except where it is zero.
        const double zero = k == 40 || k == 41 || k == 90 ? 0.0 : 1e3;
        return std::vector<double>{zero, 0,       1 + x, 0.5, 2, 0,  //
                                   1,    x,       zero,  0,   3, 1,  //
                                   2,    0.1 * x, 1,     0,   zero, 0};
    };
    constexpr std::size_t kSteps = 120;
    std::vector<std::vector<double>> one(kSteps);
    TypeParam serial;
    serial.symbolic(systems.pattern);
    for (std::size_t k = 0; k < kSteps; ++k)
        solve_one(systems, small(k), k == 0, serial, false, one[k]);
    for (const int threads : {2, 8}) {
        TypeParam solver;
        solver.symbolic(systems.pattern);
        std::vector<std::vector<double>> many(kSteps);
        std::atomic<int> pivoted{0};
        FrequencySweep(solver, threads,
                       [&](std::size_t k, ISolver& s, bool keep_pivots, int) {
                           std::this_thread::sleep_for(std::chrono::microseconds(50));
                           const bool kept =
                               solve_one(systems, small(k), k == 0, s, keep_pivots, many[k]);
                           if (!kept) ++pivoted;
                           return kept;
                       })
            .run(0, kSteps);
        EXPECT_GT(pivoted, 0);
        for (std::size_t k = 0; k < kSteps; ++k)
            ASSERT_TRUE(same_bits(one[k], many[k])) << threads << " threads, step " << k;
    }
}

TEST(FrequencySweep, GivesTheErrorOfTheFirstFrequency) {
    const Systems systems;
    for (const int threads : {1, 2, 8}) {
        NeoSolver solver;
        solver.symbolic(systems.pattern);
        std::vector<double> x;
        FrequencySweep sweep(solver, threads,
                             [&](std::size_t k, ISolver& s, bool keep_pivots, int) {
                                 std::this_thread::sleep_for(std::chrono::microseconds(50));
                                 if (k >= 30) throw std::runtime_error(std::to_string(k));
                                 std::vector<double> own;
                                 return solve_one(systems, systems.values(k), k == 0, s,
                                                  keep_pivots, own);
                             });
        try {
            sweep.run(0, 200);
            FAIL() << "no error";
        } catch (const std::runtime_error& error) {
            EXPECT_STREQ("30", error.what()) << threads << " threads";
        }
    }
}

// ---- Whole analyses ----

void append(std::vector<double>& out, const std::vector<double>& values) {
    out.insert(out.end(), values.begin(), values.end());
}
void append(std::vector<double>& out, const std::vector<std::complex<double>>& values) {
    for (const auto& v : values) {
        out.push_back(v.real());
        out.push_back(v.imag());
    }
}

std::vector<double> numbers(const std::string& netlist, int threads) {
    Simulator sim;
    auto circuit = sim.parse(netlist);
    circuit.options.threads = threads;
    const auto result = sim.run(circuit);
    std::vector<double> out;
    if (const auto* ac = std::get_if<ACResult>(&result.analysis)) {
        append(out, ac->frequency);
        for (const auto& [name, values] : ac->voltages) append(out, values);
        for (const auto& [name, values] : ac->currents) append(out, values);
        for (const auto& values : ac->voltages_dense) append(out, values);
        for (const auto& values : ac->currents_dense) append(out, values);
        for (const auto& column : ac->columns) append(out, column.values);
    } else {
        const auto& noise = std::get<NoiseResult>(result.analysis);
        append(out, noise.frequency);
        append(out, noise.output_noise_density);
        append(out, noise.input_noise_density);
        for (const auto& [name, values] : noise.device_noise) append(out, values);
        for (const auto& generator : noise.generators) {
            append(out, generator.density);
            out.push_back(generator.integrated_output);
            out.push_back(generator.integrated_input);
        }
        out.push_back(noise.integrated_output);
        out.push_back(noise.integrated_input);
        out.push_back(noise.integration_exact);
    }
    return out;
}

// `cells` stages, each driven by the one before.
std::string chain(const std::string& models, const std::vector<std::string>& cell, int cells,
                  const std::string& analysis) {
    std::ostringstream out;
    out << "sweep\nVdd vdd 0 1.8\nVin o0 0 DC 0.9 AC 1\n" << models << '\n';
    for (int i = 1; i <= cells; ++i) {
        for (std::string line : cell) {
            for (std::size_t at; (at = line.find('#')) != std::string::npos;)
                line.replace(at, 1, std::to_string(i));
            for (std::size_t at; (at = line.find('@')) != std::string::npos;)
                line.replace(at, 1, "o" + std::to_string(i - 1));
            out << line << '\n';
        }
    }
    out << analysis << "\n.end\n";
    return out.str();
}

struct Circuit47 {
    const char* name;
    const char* models;
    std::vector<std::string> cell;
};
void PrintTo(const Circuit47& circuit, std::ostream* out) { *out << circuit.name; }

class SweepAnalyses : public ::testing::TestWithParam<Circuit47> {
protected:
    void compare(const std::string& analysis, int cells) {
        const auto& [name, models, cell] = GetParam();
        const std::string netlist = chain(models, cell, cells, analysis);
        const auto one = numbers(netlist, 1);
        ASSERT_GT(one.size(), 100u);
        for (const int threads : {2, 3, 8})
            EXPECT_TRUE(same_bits(one, numbers(netlist, threads))) << threads << " threads";
    }
};

TEST_P(SweepAnalyses, AcHasTheBitsOfOneThread) { compare(".ac dec 30 1 1e10", 20); }
TEST_P(SweepAnalyses, NoiseHasTheBitsOfOneThread) {
    compare(".noise v(o20) Vin dec 30 1 1e10", 20);
}
TEST_P(SweepAnalyses, NoiseSummaryHasTheBitsOfOneThread) {
    compare(".noise v(o20) Vin dec 30 1 1e10 1", 20);
}
TEST_P(SweepAnalyses, FewFrequencies) { compare(".ac lin 9 1e6 1e9", 20); }

const std::vector<std::string> kMosCell = {"Mn# o# @ 0 0 n W=1u L=0.2u",
                                           "Mp# o# @ vdd vdd p W=2u L=0.2u", "R# o# @ 1meg",
                                           "C# o# 0 2f"};

INSTANTIATE_TEST_SUITE_P(
    Circuits, SweepAnalyses,
    ::testing::Values(
        Circuit47{"bsim4", ".model n nmos level=14 version=4.7 fnoimod=1 tnoimod=0\n"
                           ".model p pmos level=14 version=4.7 fnoimod=0",
                  kMosCell},
        // Correlated noise sources.
        Circuit47{"bsim4_tnoimod2", ".model n nmos level=14 version=4.7 tnoimod=2\n"
                                    ".model p pmos level=14 version=4.7 tnoimod=2",
                  kMosCell},
        // The admittance of each transistor depends on the frequency.
        Circuit47{"bsim4_acnqs", ".model n nmos level=14 version=4.8.3 acnqsmod=1 rgatemod=2\n"
                                 ".model p pmos level=14 version=4.8.3 acnqsmod=1 rgatemod=2",
                  kMosCell},
        // HiSIM2 forms a density from the adjoint solution.
        Circuit47{"hisim2", ".model n nmos level=68 coign=1 coflick=1 cothrml=1\n"
                            ".model p pmos level=68 coign=1 coflick=1 cothrml=1",
                  kMosCell},
        Circuit47{"bipolar", ".model q npn bf=100 rb=50 cje=1p cjc=1p tf=0.1n ptf=40 kf=1e-14",
                  {"Q# c# b# 0 q", "Rc# vdd c# 10k", "Rb# vdd b# 1meg", "C# @ b# 1n",
                   "Cl# c# o# 1n", "Ro# o# 0 10k"}},
        Circuit47{"lines", ".model lossy ltra r=1 l=250n c=100p len=0.1 rel=1",
                  {"T# @ 0 a# 0 z0=50 td=0.1n", "O# a# 0 o# 0 lossy", "R# o# 0 60",
                   "L# a# x# 1u", "Rx# x# 0 1k"}}),
    [](const auto& info) { return std::string(info.param.name); });

}  // namespace
