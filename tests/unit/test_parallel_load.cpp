// A simulation with several threads gives the bits of one with a single thread.
#include "api/neospice.hpp"
#include "core/thread_team.hpp"
#include <gtest/gtest.h>
#include <thread>
#include <chrono>

#include <atomic>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;

namespace {

// `rows` chains of a nonlinear load. The devices of each family follow each
// other, and resistors between them stay on the calling thread.
std::string deck(const std::string& models, const std::vector<std::string>& cell, int rows,
                 const std::string& analysis) {
    std::ostringstream out;
    out << "parallel load\nVdd vdd 0 1.8\nVin in 0 DC 0.9 AC 1 PULSE(0 1.8 1n 0.2n 0.2n 4n 10n)\n"
        << models << '\n';
    for (int i = 0; i < rows; ++i) {
        for (std::string line : cell) {
            for (std::size_t at; (at = line.find('#')) != std::string::npos;)
                line.replace(at, 1, std::to_string(i));
            for (std::size_t at; (at = line.find('@')) != std::string::npos;)
                line.replace(at, 1, i == 0 ? "in" : "o" + std::to_string(i - 1));
            out << line << '\n';
        }
    }
    out << analysis << "\n.end\n";
    return out.str();
}

std::vector<double> waveforms(const std::string& netlist, int threads) {
    Simulator sim;
    auto circuit = sim.parse(netlist);
    circuit.options.threads = threads;
    const auto result = sim.run(circuit);
    std::vector<double> values;
    const auto append = [&](const auto& signals) {
        for (const auto& [name, data] : signals)
            values.insert(values.end(), data.begin(), data.end());
    };
    if (const auto* tran = std::get_if<TransientResult>(&result.analysis)) {
        values = tran->time;
        append(tran->voltages);
        append(tran->currents);
    } else {
        const auto& dc = std::get<DCResult>(result.analysis);
        for (const auto& [name, value] : dc.node_voltages) values.push_back(value);
        for (const auto& [name, value] : dc.branch_currents) values.push_back(value);
    }
    return values;
}

void expect_same_bits(const std::string& netlist) {
    const auto one = waveforms(netlist, 1);
    ASSERT_FALSE(one.empty());
    for (int threads : {2, 3, 8}) {
        const auto many = waveforms(netlist, threads);
        ASSERT_EQ(one.size(), many.size()) << threads << " threads";
        EXPECT_EQ(0, std::memcmp(one.data(), many.data(), one.size() * sizeof(double)))
            << threads << " threads";
    }
}

const char* kMosCell[] = {"Mn# o# @ 0 0 n W=1u L=0.2u", "Mp# o# @ vdd vdd p W=2u L=0.2u",
                          "R# o# 0 1meg", "C# o# 0 2f"};
std::vector<std::string> mos_cell() { return {std::begin(kMosCell), std::end(kMosCell)}; }

}  // namespace

class ParallelLoadMos : public ::testing::TestWithParam<const char*> {};

TEST_P(ParallelLoadMos, TransientHasTheBitsOfOneThread) {
    const std::string card = GetParam();
    expect_same_bits(deck(".model n nmos " + card + "\n.model p pmos " + card, mos_cell(), 300,
                          ".tran 0.1n 3n"));
}

INSTANTIATE_TEST_SUITE_P(Families, ParallelLoadMos,
                         ::testing::Values("level=1 vto=0", "level=3", "level=8 version=3.3.0",
                                           "level=8 version=3.2.4", "level=14 version=4.8.2",
                                           "level=14 version=4.7", "level=14 version=4.6.5",
                                           "level=14 version=4.5"));

TEST(ParallelLoad, BipolarDiodeJfetAndVdmosHaveTheBitsOfOneThread) {
    expect_same_bits(deck(".model d d is=1e-14 rs=1 cjo=1p tt=1n\n.model q npn bf=100 rb=10 cje=1p tf=0.1n\n"
                          ".model j njf vto=-1 cgs=1p\n.model v vdmos nchan vto=1 kp=1 rd=0.1 cgs=1p cjo=1p",
                          {"D# @ a# d", "Q# o# a# e# q", "Re# e# 0 1k", "Rc# vdd o# 2k",
                           "J# o# e# 0 j", "M# o# a# e# v", "Ra# a# 0 10k"},
                          300, ".tran 0.1n 3n"));
}

// A chain of floating-body stages has a difficult operating point, so every
// stage has the input of the first.
TEST(ParallelLoad, SoiHasTheBitsOfOneThread) {
    expect_same_bits(deck(".model n nmos level=10\n.model p pmos level=10",
                          {"Mn# o# in 0 0 n W=1u L=0.2u", "Mp# o# in vdd vdd p W=2u L=0.2u",
                           "R# o# 0 1meg", "C# o# 0 2f"},
                          60, ".tran 0.1n 3n"));
}

TEST(ParallelLoad, OperatingPointHasTheBitsOfOneThread) {
    expect_same_bits(deck(".model n nmos level=14\n.model p pmos level=14", mos_cell(), 300, ".op"));
}

TEST(ParallelLoad, ATemperatureChangeBetweenRunsHasTheBitsOfOneThread) {
    const std::string netlist =
        deck(".model n nmos level=14\n.model p pmos level=14", mos_cell(), 300, ".op");
    std::vector<double> results[2];
    for (int k = 0; k < 2; ++k) {
        Simulator sim;
        auto circuit = sim.parse(netlist);
        circuit.options.threads = k == 0 ? 1 : 4;
        (void)sim.run(circuit);
        circuit.options.temp += 60;
        const auto hot = sim.run(circuit);
        for (const auto& [name, value] : std::get<DCResult>(hot.analysis).node_voltages)
            results[k].push_back(value);
    }
    ASSERT_EQ(results[0].size(), results[1].size());
    EXPECT_EQ(0, std::memcmp(results[0].data(), results[1].data(),
                             results[0].size() * sizeof(double)));
}

TEST(ThreadTeam, EachJobEndsWithItsWorkDone) {
    struct Work {
        std::atomic<int> next{0};
        std::atomic<int> sum{0};
        void run() {
            for (int k; (k = next.fetch_add(1)) < 100;) sum += k;
        }
    };
    auto& team = ThreadTeam::of_this_thread(3);
    for (int job = 0; job < 20000; ++job) {
        Work work;
        {
            ThreadTeam::Job running(team, 3, [](void* w) { static_cast<Work*>(w)->run(); }, &work);
            work.run();
        }
        ASSERT_EQ(4950, work.sum.load());
    }
}

TEST(ThreadTeam, IsWarmOnlyShortlyAfterWork) {
    // The thread may lose its core between two lines, so each has a few tries.
    const auto soon = [](auto&& work) {
        for (int k = 0; k < 100; ++k) {
            work();
            if (ThreadTeam::is_warm()) return true;
        }
        return false;
    };
    std::thread([&] {
        EXPECT_FALSE(ThreadTeam::is_warm());
        EXPECT_TRUE(soon([] { ThreadTeam::had_work(); }));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        EXPECT_FALSE(ThreadTeam::is_warm());
        auto& team = ThreadTeam::of_this_thread(1);
        EXPECT_TRUE(soon([&] { ThreadTeam::Job job(team, 1, [](void*) {}, nullptr); }));
    }).join();
}
