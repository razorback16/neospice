// W/L and area/perimeter "given" semantics of the BSIM3, BSIM3v32, BSIM4v7,
// BSIMSOI, HiSIM2 and HiSIM_HV instances against ngspice 47.
//
// ngspice 47 leaves an absent W/L ungiven, and each family's *set.c then
// applies its own default (5u/5u; HiSIM_HV l=2u w=5u). MOS1-3 and MOS9 take
// the .options defw/defl defaults instead.

#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "framework/ngspice_runner.hpp"
#include "framework/comparator.hpp"

#include <cstdio>
#include <fstream>
#include <string>

using namespace neospice;

namespace {

struct Family {
    const char* name;
    const char* terminals;  // drain gate source bulk [...]
    const char* model;      // .model line
    const char* vdd;
    const char* vg;
    const char* w;          // explicit W/L values valid for the model
    const char* l;
};

const Family kFamilies[] = {
    {"bsim3", "0 0", ".model NMOD NMOS LEVEL=49 VERSION=3.3 TOX=9E-9 VTH0=0.5 NCH=2.3E17", "1.8", "1.5", "2u", "0.5u"},
    {"bsim3v32", "0 0", ".model NMOD NMOS LEVEL=49 VERSION=3.24 TOX=9E-9 VTH0=0.5 NCH=2.3E17", "1.8", "1.5", "2u", "0.5u"},
    {"bsim4v7", "0 0", ".model NMOD NMOS LEVEL=14 VERSION=4.7", "1.8", "1.5", "2u", "0.5u"},
    {"bsimsoi", "0 0 0 0", ".model NMOD NMOS LEVEL=10", "1.8", "0.9", "20u", "1u"},
    {"hisim2", "0 0", ".model NMOD NMOS LEVEL=68 TOX=3.0e-9 NSUBC=5.0e17 VFBC=-1.0", "1.8", "0.9", "20u", "1u"},
    {"hisimhv", "0 0", ".model NMOD NMOS LEVEL=73", "3.3", "1.5", "8u", "4u"},
};

// @W@ and @L@ are replaced by the family's explicit values.
const char* kInstanceVariants[] = {
    "",                        // neither W nor L
    "W=@W@",                   // only W
    "L=@L@",                   // only L
    "W=@W@ L=@L@",             // both
    "AD=0 AS=0 PD=0 PS=0",     // explicit zero area/perimeter, W/L absent
    "W=@W@ L=@L@ AD=0 AS=0 PD=0 PS=0 NRD=0 NRS=0",
};

std::string expand(std::string s, const Family& f) {
    for (auto [key, val] : {std::pair<std::string, std::string>{"@W@", f.w}, {"@L@", f.l}}) {
        for (size_t p; (p = s.find(key)) != std::string::npos;) s.replace(p, 3, val);
    }
    return s;
}

std::string write_deck(const Family& f, const std::string& inst, const std::string& tag) {
    std::string path = std::string(::testing::TempDir()) + "wl_" + f.name + "_" + tag + ".cir";
    std::ofstream o(path);
    o << "default W/L " << f.name << "\n"
      << "Vdd vdd 0 " << f.vdd << "\n"
      << "Vgs gate 0 " << f.vg << "\n"
      << "Rd vdd drain 1k\n"
      << "M1 drain gate " << f.terminals << " NMOD " << inst << "\n"
      << f.model << "\n"
      << ".op\n.end\n";
    return path;
}

} // namespace

class MosDefaultWL : public ::testing::TestWithParam<int> {
protected:
    NgspiceRunner ngspice_;
    Simulator sim_;
};

TEST_P(MosDefaultWL, OperatingPointMatchesNgspice47) {
    const Family& f = kFamilies[GetParam()];
    int idx = 0;
    for (const char* variant : kInstanceVariants) {
        const std::string inst = expand(variant, f);
        SCOPED_TRACE(std::string(f.name) + " M1 ... " + inst);
        std::string path = write_deck(f, inst, std::to_string(idx++));
        DCResult ng;
        try {
            ng = ngspice_.run_dc(path);
        } catch (const std::exception& e) {
            FAIL() << "required ngspice failed: " << e.what();
        }
        ASSERT_FALSE(ng.node_voltages.empty());
        auto ckt = sim_.load(path);
        DCResult cs = sim_.run_dc(ckt);
        auto cmp = compare_dc(ng, cs, {1e-9, 1e-12});
        EXPECT_TRUE(cmp.passed) << "worst " << cmp.worst_signal << " error " << cmp.worst_error;
        std::remove(path.c_str());
    }
}

INSTANTIATE_TEST_SUITE_P(Families, MosDefaultWL, ::testing::Range(0, 6),
    [](const ::testing::TestParamInfo<int>& i) { return std::string(kFamilies[i.param].name); });

// MOS1 still takes .options defw/defl for an absent W/L.
TEST(MosDefaultWLOptions, Mos1HonoursDefwDefl) {
    std::string path = std::string(::testing::TempDir()) + "wl_mos1_defw.cir";
    {
        std::ofstream o(path);
        o << "mos1 defw\nVdd vdd 0 3\nVgs gate 0 2\nRd vdd drain 1k\n"
             "M1 drain gate 0 0 NMOD\n.model NMOD NMOS LEVEL=1 KP=1e-4 VTO=0.7\n"
             ".options defw=20u defl=2u\n.op\n.end\n";
    }
    NgspiceRunner ngspice;
    Simulator sim;
    DCResult ng = ngspice.run_dc(path);
    auto ckt = sim.load(path);
    DCResult cs = sim.run_dc(ckt);
    auto cmp = compare_dc(ng, cs, {1e-9, 1e-12});
    EXPECT_TRUE(cmp.passed) << "worst " << cmp.worst_signal << " error " << cmp.worst_error;
    std::remove(path.c_str());
}
