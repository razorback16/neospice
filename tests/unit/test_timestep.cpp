#include <gtest/gtest.h>
#include "core/timestep.hpp"
#include <cmath>
#include <limits>
#include <vector>

using namespace neospice;

namespace {

double ulps_after(double x, int n) {
    for (int i = 0; i < n; ++i) x = std::nextafter(x, std::numeric_limits<double>::infinity());
    return x;
}

}  // namespace

// ngspice 47 equality.c compares the two's-complement ordered bit patterns.
TEST(AlmostEqualUlps, CountsRepresentableDoublesLikeNgspice47) {
    EXPECT_TRUE(almost_equal_ulps(1e-6, 1e-6, 1));
    EXPECT_TRUE(almost_equal_ulps(1e-6, ulps_after(1e-6, 100), 100));
    EXPECT_FALSE(almost_equal_ulps(1e-6, ulps_after(1e-6, 101), 100));
    EXPECT_TRUE(almost_equal_ulps(0.0, -0.0, 1));
    EXPECT_TRUE(almost_equal_ulps(std::numeric_limits<double>::denorm_min(),
                                  -std::numeric_limits<double>::denorm_min(), 2));
    EXPECT_FALSE(almost_equal_ulps(std::numeric_limits<double>::denorm_min(),
                                   -std::numeric_limits<double>::denorm_min(), 1));
}

// dctran.c:146-153 starts the table as {0, final time}.
TEST(BreakpointTable, StartsWithZeroAndFinalTime) {
    BreakpointTable breaks;
    breaks.init(1e-3, 1e-15);
    ASSERT_EQ(breaks.size(), 2u);
    EXPECT_EQ(breaks[0], 0.0);
    EXPECT_EQ(breaks[1], 1e-3);
}

// cktsetbk.c inserts in time order.
TEST(BreakpointTable, InsertsInOrder) {
    BreakpointTable breaks;
    breaks.init(10.0, 1e-3);
    breaks.set_break(5.0, 0.0);
    breaks.set_break(2.0, 0.0);
    breaks.set_break(7.0, 0.0);
    EXPECT_EQ(breaks.entries(), (std::vector<double>{0.0, 2.0, 5.0, 7.0, 10.0}));
}

// cktsetbk.c:43-52: a request within CKTminBreak before an existing entry
// replaces it with the earlier time; :53-60: one within CKTminBreak after an
// entry is skipped. Both insertion orders keep the earlier corner.
TEST(BreakpointTable, KeepsTheEarlierOfTwoCloseBreakpointsInEitherOrder) {
    for (bool later_first : {false, true}) {
        SCOPED_TRACE(later_first);
        BreakpointTable breaks;
        breaks.init(10.0, 1e-3);
        if (later_first) {
            breaks.set_break(5.0005, 0.0);
            breaks.set_break(5.0, 0.0);
        } else {
            breaks.set_break(5.0, 0.0);
            breaks.set_break(5.0005, 0.0);
        }
        EXPECT_EQ(breaks.entries(), (std::vector<double>{0.0, 5.0, 10.0}));
    }
}

// The final time is an ordinary entry: an earlier request within CKTminBreak
// replaces it (cktsetbk.c:45-52), and one past the end within CKTminBreak of
// the last entry is dropped (cktsetbk.c:76-83).
TEST(BreakpointTable, FinalTimeIsAnOrdinaryEntry) {
    BreakpointTable breaks;
    breaks.init(10.0, 1e-3);
    breaks.set_break(9.9995, 0.0);
    EXPECT_EQ(breaks.entries(), (std::vector<double>{0.0, 9.9995}));
    breaks.set_break(10.0, 0.0);
    EXPECT_EQ(breaks.entries(), (std::vector<double>{0.0, 9.9995}));
    breaks.set_break(12.0, 0.0);
    EXPECT_EQ(breaks.entries(), (std::vector<double>{0.0, 9.9995, 12.0}));
}

// cktsetbk.c:31-37 ignores a request within 3 ULPs of the current time.
TEST(BreakpointTable, IgnoresRequestWithinThreeUlpsOfCurrentTime) {
    BreakpointTable breaks;
    breaks.init(20e-9, 0.0);
    const double now = 1.3000000000000001e-08;
    breaks.set_break(ulps_after(now, 3), now);
    EXPECT_EQ(breaks.size(), 2u);
    breaks.set_break(ulps_after(now, 4), now);
    EXPECT_EQ(breaks.size(), 3u);
}

// cktclrbk.c: drop the first entry; with two left, the table becomes
// {breaks[1], final time}.
TEST(BreakpointTable, ClearKeepsTwoEntries) {
    BreakpointTable breaks;
    breaks.init(10.0, 1e-3);
    breaks.set_break(4.0, 0.0);
    breaks.clr_break();
    EXPECT_EQ(breaks.entries(), (std::vector<double>{4.0, 10.0}));
    breaks.clr_break();
    EXPECT_EQ(breaks.entries(), (std::vector<double>{10.0, 10.0}));
}
