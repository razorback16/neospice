// Event node value types: the ngspice 47 XSPICE user-defined node (UDN)
// interface (include/ngspice/evtudn.h) and its digital implementation
// (xspice/idn/idndig.c). Real and int node types are reserved: their names are
// known to the registry, which refuses them until phase 6.
//
// A value of any node type is an EventValue. The C code passes void pointers
// to malloc'ed type-specific structs; here every node value, driver value,
// inverted copy and queued output value is an EventValue, and the node type's
// functions read and write only the member of their type, as the C functions
// touch only their struct.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace neospice::event {

// Digital_State_t (include/ngspice/cmtypes.h:51-55).
enum class DigitalState : int { Zero = 0, One = 1, Unknown = 2 };

// Digital_Strength_t (include/ngspice/cmtypes.h:57-62).
enum class DigitalStrength : int {
    Strong = 0, Resistive = 1, HiImpedance = 2, Undetermined = 3
};

// Digital_t (include/ngspice/cmtypes.h:64-67).
struct Digital {
    DigitalState state = DigitalState::Zero;
    DigitalStrength strength = DigitalStrength::Strong;
};

inline bool operator==(const Digital& a, const Digital& b) {
    return a.state == b.state && a.strength == b.strength;
}
inline bool operator!=(const Digital& a, const Digital& b) { return !(a == b); }

// Two-character spelling of a digital value, "0s" .. "Uu"
// (idndig.c:265-268 map; "??" outside the 12 values as idndig.c:323-324).
std::string digital_to_string(const Digital& d);
// Parses "0s".."Uu". Returns false on anything else.
bool digital_from_string(std::string_view text, Digital& out);

// The 12x12 digital resolution table, map[e(v1,s1)][e(v2,s2)] with
// e(v, s) = s * 3 + v (idndig.c:126-149).
extern const std::array<std::array<int, 12>, 12> kDigitalResolutionMap;

// A node value of any type. Each node type uses only its own member. Created
// values are zero-filled, as tmalloc (calloc) creates them in ngspice
// (misc/alloc.c:54-70): a fresh digital value is 0s until initialized.
struct EventValue {
    Digital digital{};
    double real = 0.0;
    int integer = 0;
};

// One UDN type: the function table of Evt_Udn_Info_t (evtudn.h:104-117).
// `create` and `dismantle` have no counterpart: values are EventValue objects
// owned by the kernel.
class NodeType {
public:
    virtual ~NodeType() = default;

    virtual std::string_view name() const = 0;
    virtual std::string_view description() const = 0;
    // False when the C table has a NULL invert function (evttermi.c:284-289).
    virtual bool has_invert() const = 0;

    virtual void initialize(EventValue& v) const = 0;
    virtual void invert(EventValue& v) const = 0;
    virtual void copy(const EventValue& from, EventValue& to) const = 0;
    // `drivers` holds num_struct pointers, in driver (output subindex) order.
    virtual void resolve(int num_struct, const EventValue* const* drivers,
                         EventValue& out) const = 0;
    // The C compare writes *equal; this returns it.
    virtual bool compare(const EventValue& a, const EventValue& b) const = 0;
    virtual double plot_value(const EventValue& v, std::string_view member) const = 0;
    virtual std::string print_value(const EventValue& v, std::string_view member) const = 0;
};

// The "d" type (idndig.c:344-360).
class DigitalNodeType final : public NodeType {
public:
    std::string_view name() const override { return "d"; }
    std::string_view description() const override { return "12 state digital data"; }
    bool has_invert() const override { return true; }

    void initialize(EventValue& v) const override;
    void invert(EventValue& v) const override;
    void copy(const EventValue& from, EventValue& to) const override;
    void resolve(int num_struct, const EventValue* const* drivers,
                 EventValue& out) const override;
    bool compare(const EventValue& a, const EventValue& b) const override;
    double plot_value(const EventValue& v, std::string_view member) const override;
    std::string print_value(const EventValue& v, std::string_view member) const override;

    // The digital operations on Digital directly, used by the virtual ones.
    static void initialize(Digital& d);           // idndig.c:69-77
    static void invert(Digital& d);               // idndig.c:82-102
    static bool compare(const Digital& a, const Digital& b);  // idndig.c:189-202
    static void resolve(int num_struct, const Digital* const* drivers,
                        Digital& out);            // idndig.c:120-184
};

// The "real" type (xspice/icm/xtraevt/real/udnfunc.c).
class RealNodeType final : public NodeType {
public:
    std::string_view name() const override { return "real"; }
    std::string_view description() const override { return "real valued data"; }
    bool has_invert() const override { return true; }

    void initialize(EventValue& v) const override;
    void invert(EventValue& v) const override;
    void copy(const EventValue& from, EventValue& to) const override;
    void resolve(int num_struct, const EventValue* const* drivers,
                 EventValue& out) const override;
    bool compare(const EventValue& a, const EventValue& b) const override;
    double plot_value(const EventValue& v, std::string_view member) const override;
    std::string print_value(const EventValue& v, std::string_view member) const override;
};

// The "int" type (xspice/icm/xtraevt/int/udnfunc.c). No ngspice 47 model
// allows an int port, so no deck reaches it; it exists for completeness.
class IntNodeType final : public NodeType {
public:
    std::string_view name() const override { return "int"; }
    std::string_view description() const override { return "integer valued data"; }
    bool has_invert() const override { return true; }

    void initialize(EventValue& v) const override;
    void invert(EventValue& v) const override;
    void copy(const EventValue& from, EventValue& to) const override;
    void resolve(int num_struct, const EventValue* const* drivers,
                 EventValue& out) const override;
    bool compare(const EventValue& a, const EventValue& b) const override;
    double plot_value(const EventValue& v, std::string_view member) const override;
    std::string print_value(const EventValue& v, std::string_view member) const override;
};

// The node types of one run, in the order ngspice 47 registers them in
// g_evt_udn_info: "d" first (spicelib/devices/dev.c:254), then the xtraevt
// library types in udnpath.lst order, "int" and "real"
// (xspice/icm/xtraevt/udnpath.lst, loaded by spinit.in:26). Index =
// udn_index.
class NodeTypeRegistry {
public:
    NodeTypeRegistry();

    int size() const { return static_cast<int>(types_.size()); }
    const NodeType& type(int udn_index) const { return *types_[static_cast<std::size_t>(udn_index)]; }

    struct Lookup {
        int udn_index = -1;    // -1 when not a known type
    };
    // Exact (case-sensitive) name match, as EVTnode_insert's strcmp
    // (evttermi.c:268-275).
    Lookup lookup(std::string_view type_name) const;

private:
    std::vector<std::unique_ptr<NodeType>> types_;
};

}  // namespace neospice::event
