// BSIM3v1 device checks that need no ngspice run: the VERSION choice of
// inpdomod.c, the fatal parameter check of b3v1check.c and the queries of
// b3v1ask.c.
#include <gtest/gtest.h>
#include "api/neospice.hpp"
#include "devices/bsim3/bsim3_device.hpp"
#include "devices/bsim3v1/bsim3v1_device.hpp"
#include "devices/bsim3v32/bsim3v32_device.hpp"
#include <string>

using namespace neospice;

namespace {

std::string circuit(const std::string& name) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + name;
}

void expect_all_bsim3v1(Circuit& ckt) {
    int count = 0;
    for (const auto& d : ckt.devices()) {
        if (dynamic_cast<const BSIM3Device*>(d.get()) ||
            dynamic_cast<const BSIM3v32Device*>(d.get()))
            ADD_FAILURE() << d->name() << " is not a BSIM3v1 device";
        if (const auto* m = dynamic_cast<const BSIM3v1Device*>(d.get())) {
            EXPECT_EQ(m->ngspice_device_type(), NgspiceDeviceType::bsim3v1);
            ++count;
        }
    }
    EXPECT_GT(count, 0);
}

// Tests that need no reference run.
class Bsim3v1Device : public ::testing::Test {
protected:
    Simulator sim_;
    Circuit load(const std::string& path) {
        auto ckt = sim_.load(path);
        expect_all_bsim3v1(ckt);
        return ckt;
    }
};

}  // namespace

TEST_F(Bsim3v1Device, EveryVersion31TextSelectsBsim3v1) {
    for (const std::string version : {"3.1", "3.1.0", "3.10", "3.1a", "\"3.1\""}) {
        SCOPED_TRACE(version);
        auto ckt = sim_.parse("versions\nvd d 0 1\nvg g 0 1\nm1 d g 0 0 nch w=1u l=1u\n"
                              ".model nch nmos level=49 version=" + version +
                              " tox=9e-9\n.op\n.end\n");
        expect_all_bsim3v1(ckt);
    }
    auto ckt = sim_.parse("l8\nvd d 0 1\nvg g 0 1\nm1 d g 0 0 nch w=1u l=1u\n"
                          ".model nch nmos level=8 version=3.1\n.op\n.end\n");
    expect_all_bsim3v1(ckt);
}

// inpdomod.c tests the prefixes in turn and the last match wins, so "default"
// anywhere in the text selects BSIM3 (3.3).
TEST_F(Bsim3v1Device, DefaultInTheVersionTextSelectsBsim3) {
    auto ckt = sim_.parse("d\nvd d 0 1\nvg g 0 1\nm1 d g 0 0 nch w=1u l=1u\n"
                          ".model nch nmos level=49 version=3.1default tox=9e-9\n.op\n.end\n");
    int count = 0;
    for (const auto& d : ckt.devices()) {
        EXPECT_EQ(dynamic_cast<const BSIM3v1Device*>(d.get()), nullptr);
        if (dynamic_cast<const BSIM3Device*>(d.get())) ++count;
    }
    EXPECT_EQ(count, 1);
}

// b3v1check.c: Nlx < -Leff is fatal, and the retries of the operating point
// do not skip the check.
TEST_F(Bsim3v1Device, FatalParameterCheckStopsTheRun) {
    const auto path = circuit("bsim3v1_param_check_fatal.cir");
    auto ckt = load(path);
    testing::internal::CaptureStderr();
    EXPECT_ANY_THROW(sim_.run_dc(ckt));
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_NE(err.find("Fatal: Nlx = -1e-06 is less than -Leff."), std::string::npos) << err;
    EXPECT_NE(err.find("BSIM3V3.1 parameter checking for nmod in model m1"), std::string::npos)
        << err;
}

// b3v1ask.c: currents and conductances are reported times m, and the length is
// the instance length (no lmlt in this version). The b3v1.c instance table has
// no charge or capacitance outputs.
TEST_F(Bsim3v1Device, QueriesScaleWithTheMultiplier) {
    auto ckt = sim_.parse(R"(query
vd d 0 1.0
vg g 0 0.9
m1 d g 0 0 nch w=1u l=0.5u m=3
m2 d g 0 0 nch w=1u l=0.5u
.model nch nmos level=49 version=3.1 vth0=0.4 u0=300 tox=9e-9
.tran 1p 5p
.end
)");
    sim_.run(ckt);
    const BSIM3v1Device* m1 = nullptr;
    const BSIM3v1Device* m2 = nullptr;
    for (const auto& d : ckt.devices()) {
        if (d->name() == "m1") m1 = dynamic_cast<const BSIM3v1Device*>(d.get());
        if (d->name() == "m2") m2 = dynamic_cast<const BSIM3v1Device*>(d.get());
    }
    ASSERT_NE(m1, nullptr);
    ASSERT_NE(m2, nullptr);
    for (const char* key : {"gm", "gds", "gmbs"}) {
        ASSERT_NE(*m2->query_param(key), 0.0) << key;
        EXPECT_NEAR(*m1->query_param(key) / *m2->query_param(key), 3.0, 1e-12) << key;
    }
    EXPECT_EQ(*m1->query_param("l"), 0.5e-6);
    EXPECT_EQ(*m1->query_param("w"), 1e-6);
    EXPECT_FALSE(m1->query_param("qg").has_value());
    EXPECT_FALSE(m1->query_param("mult_i").has_value());
}
