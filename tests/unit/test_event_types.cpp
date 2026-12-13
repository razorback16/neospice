// The digital node type against xspice/idn/idndig.c.
#include <gtest/gtest.h>

#include "event/types.hpp"

#include <array>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice::event;

namespace {

// idndig.c:136-149, transcribed as text: row e(v1,s1), column e(v2,s2),
// e(v,s) = s*3 + v, in the order Ls Hs Us Lr Hr Ur Lz Hz Uz Lu Hu Uu.
const char* const kMapText[12] = {
    "Ls Us Us Ls Ls Ls Ls Ls Ls Ls Us Us",  // e(L,s)
    "Us Hs Us Hs Hs Hs Hs Hs Hs Us Hs Us",  // e(H,s)
    "Us Us Us Us Us Us Us Us Us Us Us Us",  // e(U,s)
    "Ls Hs Us Lr Ur Ur Lr Lr Lr Lu Uu Uu",  // e(L,r)
    "Ls Hs Us Ur Hr Ur Hr Hr Hr Uu Hu Uu",  // e(H,r)
    "Ls Hs Us Ur Ur Ur Ur Ur Ur Uu Uu Uu",  // e(U,r)
    "Ls Hs Us Lr Hr Ur Lz Uz Uz Lu Uu Uu",  // e(L,z)
    "Ls Hs Us Lr Hr Ur Uz Hz Uz Uu Hu Uu",  // e(H,z)
    "Ls Hs Us Lr Hr Ur Uz Uz Uz Uu Uu Uu",  // e(U,z)
    "Ls Us Us Lu Uu Uu Lu Uu Uu Lu Uu Uu",  // e(L,u)
    "Us Hs Us Uu Hu Uu Uu Hu Uu Uu Hu Uu",  // e(H,u)
    "Us Us Us Uu Uu Uu Uu Uu Uu Uu Uu Uu",  // e(U,u)
};

int code(const std::string& t) {
    int v = t[0] == 'L' ? 0 : t[0] == 'H' ? 1 : 2;
    int s = t[1] == 's' ? 0 : t[1] == 'r' ? 1 : t[1] == 'z' ? 2 : 3;
    return s * 3 + v;
}

Digital from_code(int e) {
    return Digital{static_cast<DigitalState>(e % 3), static_cast<DigitalStrength>(e / 3)};
}

EventValue ev(const char* s) {
    EventValue v;
    EXPECT_TRUE(digital_from_string(s, v.digital)) << s;
    return v;
}

std::string str(const EventValue& v) { return digital_to_string(v.digital); }

std::string resolve(const DigitalNodeType& t, std::vector<const char*> drivers) {
    std::vector<EventValue> vals;
    for (const char* d : drivers) vals.push_back(ev(d));
    std::vector<const EventValue*> ptrs;
    for (const EventValue& v : vals) ptrs.push_back(&v);
    EventValue out = ev("Uu");
    t.resolve(static_cast<int>(ptrs.size()), ptrs.data(), out);
    return str(out);
}

}  // namespace

TEST(EventTypes, ResolutionTableAll144Entries) {
    DigitalNodeType t;
    for (int i = 0; i < 12; ++i) {
        std::istringstream row(kMapText[i]);
        for (int j = 0; j < 12; ++j) {
            std::string cell;
            row >> cell;
            ASSERT_EQ(kDigitalResolutionMap[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)], code(cell))
                << "map[" << i << "][" << j << "]";
            // Through the two-driver resolve as well.
            EventValue a, b, out;
            a.digital = from_code(i);
            b.digital = from_code(j);
            const EventValue* drv[2] = {&a, &b};
            t.resolve(2, drv, out);
            EXPECT_EQ(out.digital, from_code(code(cell))) << "resolve(" << i << "," << j << ")";
        }
    }
}

TEST(EventTypes, ResolveSingleDriverCopiesAndManyFoldLeft) {
    DigitalNodeType t;
    // idndig.c:162-167: fewer than two drivers copy the first.
    EXPECT_EQ(resolve(t, {"Uz"}), "Uz");
    // idndig.c:170-180: left fold through the map. 1r with 0r gives Ur,
    // which a 0s then overrides; the other order ends in Ur.
    EXPECT_EQ(resolve(t, {"1r", "0r", "0s"}), "0s");
    EXPECT_EQ(resolve(t, {"0s", "1r", "0r"}), "0s");
    EXPECT_EQ(resolve(t, {"1z", "0z", "1r"}), "1r");
    // The fold depends on driver order: (Lr, Hz) = Lr, then with Lu gives
    // Lu; (Lu, Hz) = Uu, which absorbs Lr.
    EXPECT_EQ(resolve(t, {"0r", "1z", "0u"}), "0u");
    EXPECT_EQ(resolve(t, {"0u", "1z", "0r"}), "Uu");
    EXPECT_EQ(resolve(t, {"1u", "0r"}), "Uu");
}

TEST(EventTypes, InitializeInvertCompareCopy) {
    DigitalNodeType t;
    EventValue v = ev("1s");
    t.initialize(v);
    EXPECT_EQ(str(v), "0u");  // idndig.c:69-77: ZERO, UNDETERMINED
    // A created (zero-filled) value is 0s before initialize.
    EXPECT_EQ(str(EventValue{}), "0s");

    const char* in[] = {"0s", "1s", "Us", "0r", "1r", "Ur", "0z", "1z", "Uz", "0u", "1u", "Uu"};
    const char* inv[] = {"1s", "0s", "Us", "1r", "0r", "Ur", "1z", "0z", "Uz", "1u", "0u", "Uu"};
    for (int i = 0; i < 12; ++i) {
        EventValue x = ev(in[i]);
        t.invert(x);
        EXPECT_EQ(str(x), inv[i]);  // idndig.c:82-102: strength unchanged
    }
    EXPECT_TRUE(t.compare(ev("1r"), ev("1r")));
    EXPECT_FALSE(t.compare(ev("1r"), ev("1s")));
    EXPECT_FALSE(t.compare(ev("1r"), ev("0r")));
    EventValue to = ev("Uu");
    t.copy(ev("1z"), to);
    EXPECT_EQ(str(to), "1z");
}

TEST(EventTypes, PlotAndPrint) {
    DigitalNodeType t;
    EXPECT_EQ(t.plot_value(ev("0s"), "state"), 0.0);
    EXPECT_EQ(t.plot_value(ev("1s"), ""), 1.0);
    EXPECT_EQ(t.plot_value(ev("Uz"), "state"), 0.5);
    EXPECT_EQ(t.plot_value(ev("0s"), "strength"), 0.1);
    EXPECT_EQ(t.plot_value(ev("0r"), "strength"), 0.6);
    EXPECT_EQ(t.plot_value(ev("0z"), "strength"), 1.1);
    EXPECT_EQ(t.plot_value(ev("0u"), "strength"), -0.4);
    EXPECT_EQ(t.print_value(ev("Ur"), "state"), "U");
    EXPECT_EQ(t.print_value(ev("Ur"), "strength"), "r");
    EXPECT_EQ(t.print_value(ev("Ur"), ""), "Ur");
    EXPECT_EQ(t.print_value(ev("1z"), "anything"), "1z");
}

TEST(EventTypes, StringRoundTrip) {
    for (int e = 0; e < 12; ++e) {
        Digital d = from_code(e);
        Digital back;
        ASSERT_TRUE(digital_from_string(digital_to_string(d), back));
        EXPECT_EQ(back, d);
    }
    Digital x;
    EXPECT_FALSE(digital_from_string("2s", x));
    EXPECT_FALSE(digital_from_string("0", x));
}

TEST(EventTypes, RegistryOrderAndReservedTypes) {
    NodeTypeRegistry reg;
    ASSERT_EQ(reg.size(), 1);
    EXPECT_EQ(reg.type(0).name(), "d");
    auto dl = reg.lookup("d");
    EXPECT_EQ(dl.udn_index, 0);
    EXPECT_FALSE(dl.reserved);
    // Case-sensitive strcmp (evttermi.c:268-275).
    EXPECT_EQ(reg.lookup("D").udn_index, -1);
    EXPECT_FALSE(reg.lookup("D").reserved);
    EXPECT_EQ(reg.lookup("real").udn_index, -1);
    EXPECT_TRUE(reg.lookup("real").reserved);
    EXPECT_TRUE(reg.lookup("int").reserved);
    EXPECT_FALSE(reg.lookup("foo").reserved);
}
