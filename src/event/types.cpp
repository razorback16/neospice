// Node types, translated from ngspice 47 xspice/idn/idndig.c (digital) and
// xspice/icm/xtraevt/{real,int}/udnfunc.c.
#include "event/types.hpp"

#include <cstdio>

namespace neospice::event {

namespace {

constexpr int e(int v, int s) { return s * 3 + v; }  // idndig.c:126
constexpr int L = 0, H = 1, U = 2;                    // idndig.c:127-129
constexpr int s = 0, r = 1, z = 2, u = 3;             // idndig.c:130-133

// Value spellings of idn_digital_print_val's map (idndig.c:265-268).
constexpr const char* kPrintMap[12] = {"0s", "1s", "Us", "0r", "1r", "Ur",
                                       "0z", "1z", "Uz", "0u", "1u", "Uu"};

}  // namespace

// idndig.c:135-149, rows and columns in the order e(L,s) .. e(U,u).
const std::array<std::array<int, 12>, 12> kDigitalResolutionMap = {{
    /* e(L,s) */ {e(L,s), e(U,s), e(U,s), e(L,s), e(L,s), e(L,s), e(L,s), e(L,s), e(L,s), e(L,s), e(U,s), e(U,s)},
    /* e(H,s) */ {e(U,s), e(H,s), e(U,s), e(H,s), e(H,s), e(H,s), e(H,s), e(H,s), e(H,s), e(U,s), e(H,s), e(U,s)},
    /* e(U,s) */ {e(U,s), e(U,s), e(U,s), e(U,s), e(U,s), e(U,s), e(U,s), e(U,s), e(U,s), e(U,s), e(U,s), e(U,s)},
    /* e(L,r) */ {e(L,s), e(H,s), e(U,s), e(L,r), e(U,r), e(U,r), e(L,r), e(L,r), e(L,r), e(L,u), e(U,u), e(U,u)},
    /* e(H,r) */ {e(L,s), e(H,s), e(U,s), e(U,r), e(H,r), e(U,r), e(H,r), e(H,r), e(H,r), e(U,u), e(H,u), e(U,u)},
    /* e(U,r) */ {e(L,s), e(H,s), e(U,s), e(U,r), e(U,r), e(U,r), e(U,r), e(U,r), e(U,r), e(U,u), e(U,u), e(U,u)},
    /* e(L,z) */ {e(L,s), e(H,s), e(U,s), e(L,r), e(H,r), e(U,r), e(L,z), e(U,z), e(U,z), e(L,u), e(U,u), e(U,u)},
    /* e(H,z) */ {e(L,s), e(H,s), e(U,s), e(L,r), e(H,r), e(U,r), e(U,z), e(H,z), e(U,z), e(U,u), e(H,u), e(U,u)},
    /* e(U,z) */ {e(L,s), e(H,s), e(U,s), e(L,r), e(H,r), e(U,r), e(U,z), e(U,z), e(U,z), e(U,u), e(U,u), e(U,u)},
    /* e(L,u) */ {e(L,s), e(U,s), e(U,s), e(L,u), e(U,u), e(U,u), e(L,u), e(U,u), e(U,u), e(L,u), e(U,u), e(U,u)},
    /* e(H,u) */ {e(U,s), e(H,s), e(U,s), e(U,u), e(H,u), e(U,u), e(U,u), e(H,u), e(U,u), e(U,u), e(H,u), e(U,u)},
    /* e(U,u) */ {e(U,s), e(U,s), e(U,s), e(U,u), e(U,u), e(U,u), e(U,u), e(U,u), e(U,u), e(U,u), e(U,u), e(U,u)},
}};

std::string digital_to_string(const Digital& d) {
    // idndig.c:322-327
    int index = static_cast<int>(d.state) + static_cast<int>(d.strength) * 3;
    if (index < 0 || index > 11) return "??";
    return kPrintMap[index];
}

bool digital_from_string(std::string_view text, Digital& out) {
    for (int i = 0; i < 12; ++i) {
        if (text == kPrintMap[i]) {
            out.state = static_cast<DigitalState>(i % 3);
            out.strength = static_cast<DigitalStrength>(i / 3);
            return true;
        }
    }
    return false;
}

// idndig.c:69-77. The source comment says "unknown state" but the
// assignments set ZERO with UNDETERMINED strength (0u).
void DigitalNodeType::initialize(Digital& d) {
    d.state = DigitalState::Zero;
    d.strength = DigitalStrength::Undetermined;
}

// idndig.c:82-102
void DigitalNodeType::invert(Digital& d) {
    switch (d.state) {
    case DigitalState::Zero:
        d.state = DigitalState::One;
        return;
    case DigitalState::One:
        d.state = DigitalState::Zero;
        return;
    default:
        return;
    }
}

// idndig.c:189-202
bool DigitalNodeType::compare(const Digital& a, const Digital& b) {
    if (a.state != b.state)
        return false;
    else if (a.strength != b.strength)
        return false;
    else
        return true;
}

// idndig.c:120-184
void DigitalNodeType::resolve(int num_struct, const Digital* const* drivers, Digital& out) {
    if (num_struct < 2) {
        // idndig.c:160-165: copy the first member directly to the output.
        out.state = drivers[0]->state;
        out.strength = drivers[0]->strength;
        return;
    }

    // idndig.c:168-169
    int index1 = static_cast<int>(drivers[0]->state) + static_cast<int>(drivers[0]->strength) * 3;

    // idndig.c:172-179: fold the remaining drivers left to right.
    for (int i = 1; i < num_struct; ++i) {
        int index2 = static_cast<int>(drivers[i]->state) + static_cast<int>(drivers[i]->strength) * 3;
        index1 = kDigitalResolutionMap[static_cast<std::size_t>(index1)][static_cast<std::size_t>(index2)];
    }

    // idndig.c:182-183
    out.state = static_cast<DigitalState>(index1 % 3);
    out.strength = static_cast<DigitalStrength>(index1 / 3);
}

void DigitalNodeType::initialize(EventValue& v) const { initialize(v.digital); }
void DigitalNodeType::invert(EventValue& v) const { invert(v.digital); }

// idndig.c:107-115
void DigitalNodeType::copy(const EventValue& from, EventValue& to) const {
    to.digital.state = from.digital.state;
    to.digital.strength = from.digital.strength;
}

void DigitalNodeType::resolve(int num_struct, const EventValue* const* drivers,
                              EventValue& out) const {
    // The digital resolve reads every driver before it writes the output, so
    // `out` may alias a driver (cm.c:916-924 relies on this).
    if (num_struct < 2) {
        Digital d = drivers[0]->digital;
        out.digital = d;
        return;
    }
    int index1 = static_cast<int>(drivers[0]->digital.state) +
                 static_cast<int>(drivers[0]->digital.strength) * 3;
    for (int i = 1; i < num_struct; ++i) {
        int index2 = static_cast<int>(drivers[i]->digital.state) +
                     static_cast<int>(drivers[i]->digital.strength) * 3;
        index1 = kDigitalResolutionMap[static_cast<std::size_t>(index1)][static_cast<std::size_t>(index2)];
    }
    out.digital.state = static_cast<DigitalState>(index1 % 3);
    out.digital.strength = static_cast<DigitalStrength>(index1 / 3);
}

bool DigitalNodeType::compare(const EventValue& a, const EventValue& b) const {
    return compare(a.digital, b.digital);
}

// idndig.c:207-254
double DigitalNodeType::plot_value(const EventValue& v, std::string_view member) const {
    const Digital& d = v.digital;
    if (member == "strength") {
        switch (d.strength) {
        case DigitalStrength::Strong: return 0.1;
        case DigitalStrength::Resistive: return 0.6;
        case DigitalStrength::HiImpedance: return 1.1;
        case DigitalStrength::Undetermined: return -0.4;
        }
        // The C function leaves *val unset for an out-of-range strength.
        return 0.0;
    }
    switch (d.state) {
    case DigitalState::Zero: return 0.0;
    case DigitalState::One: return 1.0;
    case DigitalState::Unknown: return 0.5;
    }
    return 0.0;
}

// idndig.c:259-329
std::string DigitalNodeType::print_value(const EventValue& v, std::string_view member) const {
    const Digital& d = v.digital;
    if (member == "state") {
        switch (d.state) {
        case DigitalState::Zero: return "0";
        case DigitalState::One: return "1";
        case DigitalState::Unknown: return "U";
        default: return "?";
        }
    } else if (member == "strength") {
        switch (d.strength) {
        case DigitalStrength::Strong: return "s";
        case DigitalStrength::Resistive: return "r";
        case DigitalStrength::HiImpedance: return "z";
        case DigitalStrength::Undetermined: return "u";
        default: return "?";
        }
    }
    return digital_to_string(d);
}

// ---------------------------------------------------------------- real
// xspice/icm/xtraevt/real/udnfunc.c. The C create (udnfunc.c:54-60) mallocs a
// zeroed double; EventValue is zero-filled.

// real/udnfunc.c:73-82
void RealNodeType::initialize(EventValue& v) const { v.real = 0.0; }

// real/udnfunc.c:85-94
void RealNodeType::invert(EventValue& v) const { v.real = -(v.real); }

// real/udnfunc.c:97-113: sum the values in driver order.
void RealNodeType::resolve(int num_struct, const EventValue* const* drivers,
                           EventValue& out) const {
    double sum;
    int i;
    for (i = 0, sum = 0.0; i < num_struct; i++) sum += drivers[i]->real;
    out.real = sum;
}

// real/udnfunc.c:116-125
void RealNodeType::copy(const EventValue& from, EventValue& to) const { to.real = from.real; }

// real/udnfunc.c:128-140
bool RealNodeType::compare(const EventValue& a, const EventValue& b) const {
    return a.real == b.real;
}

// real/udnfunc.c:143-153
double RealNodeType::plot_value(const EventValue& v, std::string_view) const { return v.real; }

// real/udnfunc.c:156-167: sprintf(PRINT_VAL, "%15.6e", *real_struct).
std::string RealNodeType::print_value(const EventValue& v, std::string_view) const {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%15.6e", v.real);
    return buf;
}

// ----------------------------------------------------------------- int
// xspice/icm/xtraevt/int/udnfunc.c (functions at lines 54-170; copy
// comes before resolve here, after it in the real type).

void IntNodeType::initialize(EventValue& v) const { v.integer = 0; }

void IntNodeType::invert(EventValue& v) const { v.integer = -(v.integer); }

void IntNodeType::resolve(int num_struct, const EventValue* const* drivers,
                          EventValue& out) const {
    int sum;
    int i;
    for (i = 0, sum = 0; i < num_struct; i++) sum += drivers[i]->integer;
    out.integer = sum;
}

void IntNodeType::copy(const EventValue& from, EventValue& to) const { to.integer = from.integer; }

bool IntNodeType::compare(const EventValue& a, const EventValue& b) const {
    return a.integer == b.integer;
}

double IntNodeType::plot_value(const EventValue& v, std::string_view) const { return v.integer; }

// sprintf(PRINT_VAL, "%8d", *int_struct)
std::string IntNodeType::print_value(const EventValue& v, std::string_view) const {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%8d", v.integer);
    return buf;
}

NodeTypeRegistry::NodeTypeRegistry() {
    types_.push_back(std::make_unique<DigitalNodeType>());
    types_.push_back(std::make_unique<IntNodeType>());
    types_.push_back(std::make_unique<RealNodeType>());
}

NodeTypeRegistry::Lookup NodeTypeRegistry::lookup(std::string_view type_name) const {
    Lookup result;
    for (int i = 0; i < size(); ++i) {
        if (type(i).name() == type_name) {
            result.udn_index = i;
            return result;
        }
    }
    return result;
}

}  // namespace neospice::event
