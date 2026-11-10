// .tf against ngspice 47.
//
// tfanal.c:140-156 calls SMPsolve on the factorization CKTop left behind:
// the matrix of the last Newton iteration with only CKTdiagGmin (gshunt,
// default 0) added on the diagonal. No gmin is stamped on the node
// equations, so a high-impedance node keeps its exact resistance.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

using namespace neospice;

namespace {

std::string write_deck(const std::string& text) {
    static std::atomic<int> counter{0};
    const auto dir = std::filesystem::temp_directory_path() /
                     ("neospice_tf_" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    const auto path = dir / ("d" + std::to_string(counter++) + ".cir");
    std::ofstream(path) << text;
    return path.string();
}

double find(const std::map<std::string, double>& v, const char* key) {
    for (const auto& [k, x] : v)
        if (k.find(key) != std::string::npos) return x;
    ADD_FAILURE() << "missing reference vector " << key;
    return 0.0;
}

void check(const std::string& body, const std::string& out, const std::string& src) {
    SCOPED_TRACE(body);
    const auto path = write_deck(body + ".tf " + out + " " + src + "\n.end\n");
    NgspiceRunner ng;
    ng.load(path);
    ng.command("run");
    const auto ref = ng.read_last_values("tf");
    const double tf = find(ref, "transfer_function");
    const double zin = find(ref, "input_impedance");
    const double zout = find(ref, "output_impedance");

    Simulator sim;
    auto ckt = sim.load(path);
    const auto r = sim.run_tf(ckt, out, src);
    auto rel = [](double a, double b) {
        return std::abs(a - b) / std::max(std::abs(b), 1e-300);
    };
    EXPECT_LE(rel(r.transfer_function, tf), 1e-9) << r.transfer_function << " vs " << tf;
    EXPECT_LE(rel(r.input_impedance, zin), 1e-9) << r.input_impedance << " vs " << zin;
    EXPECT_LE(rel(r.output_impedance, zout), 1e-9) << r.output_impedance << " vs " << zout;
}

} // namespace

TEST(TfCompare, HighImpedanceNodeHasNoGminShunt) {
    for (const char* r : {"1k", "1meg", "1e9", "1e12"}) {
        check(std::string("tf r\nI1 0 a 0\nR1 a 0 ") + r + "\n", "v(a)", "i1");
    }
}

TEST(TfCompare, GshuntIsTheOnlyDiagonalAddition) {
    check("tf gshunt\nI1 0 a 0\nR1 a 0 1e12\n.options gshunt=1e-9\n", "v(a)", "i1");
    check("tf gshunt div\nV1 in 0 1\nR1 in a 1k\nR2 a 0 2k\n.options gshunt=1e-6\n",
          "v(a)", "v1");
}

TEST(TfCompare, NonlinearBias) {
    check("tf bjt\nV1 in 0 dc 5\nVB b 0 dc 0.7\nRC in c 1k\nQ1 c b 0 qm\n"
          ".model qm npn bf=100 is=1e-15 vaf=50\n", "v(c)", "vb");
    check("tf mos\nVDD d 0 dc 5\nVG g 0 dc 2\nRD d o 1k\nM1 o g 0 0 nm w=10u l=1u\n"
          ".model nm nmos level=1 kp=50u vto=1 lambda=0.02\n", "v(o)", "vg");
}
