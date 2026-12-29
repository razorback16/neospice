// ngspice 47 comparisons for the B3SOIPD device (src/spicelib/devices/
// bsim3soi_pd, BSIMPD 2.2.3), which INPdomodel selects for LEVEL 57.
#include "devices/b3soi/b3soi_cases.hpp"

INSTANTIATE_TEST_SUITE_P(Devices, B3soiCompare,
    ::testing::Values(Dev{"pd", 57, NgspiceDeviceType::b3soipd}),
    [](const auto& info) { return std::string(info.param.tag); });
