// Translated from ngspice 47 src/xspice/mif/mifsetup.c (MIFsetup),
// src/xspice/mif/mifload.c (MIFload, MIFauto_partial),
// src/xspice/mif/mifutil.c (MIFget_cntl_src_type), src/xspice/cm/cm.c
// (cm_analog_alloc, cm_analog_get_ptr, cm_analog_integrate,
// cm_static_integrate, cm_analog_converge), src/xspice/mif/miftrunc.c and
// src/xspice/mif/mifconvt.c.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
#include "event/mif_analog_load.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace neospice::event {

namespace {

bool is_event(MifPortType t) { return is_event_port_type(t); }

// The CKTmode bits MIFload reads (include/ngspice/cktdefs.h).
constexpr long kModeInitFloat = ckt_mode::kInitFloat;
constexpr long kModeInitJct = ckt_mode::kInitJct;
constexpr long kModeInitTran = ckt_mode::kInitTran;
constexpr long kModeInitPred = ckt_mode::kInitPred;

// Matrix values at re[k * stride] and im[k * stride] for pattern offset k.
struct Values {
    double* re;
    double* im;
    std::size_t stride;
};
void add(const Values& mat, MatrixOffset off, double val) {
    if (off >= 0) mat.re[static_cast<std::size_t>(off) * mat.stride] += val;
}
void add_im(const Values& mat, MatrixOffset off, double val) {
    if (mat.im && off >= 0) mat.im[static_cast<std::size_t>(off) * mat.stride] += val;
}
void add_rhs(std::span<double> rhs, int32_t eq, double val) {
    if (eq >= 0) rhs[static_cast<std::size_t>(eq)] += val;
}
double rhs_at(std::span<const double> rhs_old, int32_t eq) {
    return eq >= 0 ? rhs_old[static_cast<std::size_t>(eq)] : 0.0;
}

}  // namespace

// MIFget_cntl_src_type (mifutil.c)
MifCntlSrcType mif_cntl_src_type(MifPortType in_port_type, MifPortType out_port_type) {
    using T = MifPortType;
    switch (in_port_type) {
    case T::Voltage:
    case T::DiffVoltage:
    case T::Conductance:
    case T::DiffConductance:
        switch (out_port_type) {
        case T::Voltage:
        case T::DiffVoltage:
        case T::Resistance:
        case T::DiffResistance:
            return MifCntlSrcType::Vcvs;
        case T::Current:
        case T::DiffCurrent:
        case T::Conductance:
        case T::DiffConductance:
            return MifCntlSrcType::Vcis;
        default:
            break;
        }
        break;
    case T::Current:
    case T::DiffCurrent:
    case T::VsourceCurrent:
    case T::Resistance:
    case T::DiffResistance:
        switch (out_port_type) {
        case T::Voltage:
        case T::DiffVoltage:
        case T::Resistance:
        case T::DiffResistance:
            return MifCntlSrcType::Icvs;
        case T::Current:
        case T::DiffCurrent:
        case T::Conductance:
        case T::DiffConductance:
            return MifCntlSrcType::Icis;
        default:
            break;
        }
        break;
    default:
        break;
    }
    return MifCntlSrcType::MinusOne;
}

// MIFsetup, the per-instance allocations (mifsetup.c:244-284).
MifAnalogLoad::MifAnalogLoad(EventKernel& kernel, MifInstance& inst,
                             std::vector<std::vector<MifAnalogPort>> ports,
                             const EnhConvLimit* conv_limit)
    : kernel_(kernel), inst_(inst), conv_limit_(conv_limit) {
    const int num_conn = inst_.num_conn();
    smp_.resize(static_cast<std::size_t>(num_conn));
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        smp_[static_cast<std::size_t>(i)].resize(conn.port.size());
        for (std::size_t j = 0; j < conn.port.size(); j++) {
            PortSmp& s = smp_[static_cast<std::size_t>(i)][j];
            if (static_cast<std::size_t>(i) < ports.size() && j < ports[static_cast<std::size_t>(i)].size()) {
                MifAnalogPort& p = ports[static_cast<std::size_t>(i)][j];
                s.pos_node = p.pos_node;
                s.neg_node = p.neg_node;
                s.vsource_branch = std::move(p.vsource_branch);
            }
        }
    }

    // mifsetup.c:249-273: partials, AC gains and matrix pointers for every
    // port of every output connection, one array per input connection.
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null || !conn.is_output) continue;
        for (int j = 0; j < conn.size; j++) {
            MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            PortSmp& s = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            port.partial.assign(static_cast<std::size_t>(num_conn), {});
            port.ac_gain.assign(static_cast<std::size_t>(num_conn), {});
            s.input.assign(static_cast<std::size_t>(num_conn), {});
            for (int k = 0; k < num_conn; k++) {
                const MifConnData& ck = inst_.conn[static_cast<std::size_t>(k)];
                if (ck.is_null || !ck.is_input) continue;
                port.partial[static_cast<std::size_t>(k)].assign(static_cast<std::size_t>(ck.size), 0.0);
                port.ac_gain[static_cast<std::size_t>(k)].assign(static_cast<std::size_t>(ck.size), {});
                s.input[static_cast<std::size_t>(k)].assign(static_cast<std::size_t>(ck.size), {});
            }
        }
    }

    // mifsetup.c:275-284: one state for every port of every input
    // connection, null and event ports included.
    int32_t states = 0;
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null || !conn.is_input) continue;
        for (int j = 0; j < conn.size; j++) {
            conn.port[static_cast<std::size_t>(j)].old_input = states;
            smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)].old_input = states;
            states++;
        }
    }
    num_old_inputs_ = states;

    // cm_analog_alloc (cm.c:117): doubles_needed = bytes / sizeof(double) + 1,
    // reserved here for each block the model declares.
    if (inst_.model) {
        for (AnalogStateBlock& decl : inst_.model->analog_state_layout(inst_)) {
            Block b;
            b.doubles = decl.bytes / static_cast<int>(sizeof(double)) + 1;
            b.local = states;
            b.decl = std::move(decl);
            states += b.doubles;
            blocks_.push_back(std::move(b));
        }
    }
    num_states_ = states;
    inst_.analog_state = this;
}

MifAnalogLoad::~MifAnalogLoad() {
    if (inst_.callback) inst_.callback(inst_, kMifCbDestroy);
    if (inst_.analog_state == this) inst_.analog_state = nullptr;
}

int32_t MifAnalogLoad::old_input_slot(int conn, int port) const {
    return smp_[static_cast<std::size_t>(conn)][static_cast<std::size_t>(port)].old_input;
}

int32_t MifAnalogLoad::num_branches() const {
    int32_t n = 0;
    for (int i = 0; i < inst_.num_conn(); i++) {
        const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        for (int j = 0; j < conn.size; j++) {
            const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            MifPortType type = port.type;
            if ((conn.is_output && (type == MifPortType::Voltage || type == MifPortType::DiffVoltage)) ||
                (type == MifPortType::Resistance || type == MifPortType::DiffResistance))
                n++;
            if (conn.is_input && (type == MifPortType::Current || type == MifPortType::DiffCurrent))
                n++;
        }
    }
    return n;
}

// mifsetup.c:301-380: current equations, in connection/port order.
void MifAnalogLoad::assign_branches(int32_t& next) {
    branch_list_.clear();
    for (int i = 0; i < inst_.num_conn(); i++) {
        const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        bool is_input = conn.is_input;
        bool is_output = conn.is_output;
        for (int j = 0; j < conn.size; j++) {
            const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            MifPortType type = port.type;
            PortSmp& s = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            if ((is_output && (type == MifPortType::Voltage || type == MifPortType::DiffVoltage)) ||
                (type == MifPortType::Resistance || type == MifPortType::DiffResistance)) {
                s.branch = next++;
                s.ibranch = s.branch;
                branch_list_.push_back(s.branch);
            }
            if (is_input && (type == MifPortType::Current || type == MifPortType::DiffCurrent)) {
                s.ibranch = next++;
                branch_list_.push_back(s.ibranch);
            }
            if (is_input && type == MifPortType::VsourceCurrent) {
                s.ibranch = s.vsource_branch ? s.vsource_branch() : -1;
                if (s.ibranch < 0)
                    throw std::runtime_error(inst_.name + ": unknown controlling source " +
                                             port.vsource_str);
            }
        }
    }
}

std::vector<int32_t> MifAnalogLoad::analog_nodes() const {
    std::vector<int32_t> nodes;
    for (int i = 0; i < inst_.num_conn(); i++) {
        const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        for (int j = 0; j < conn.size; j++) {
            const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null || is_event(port.type)) continue;
            const PortSmp& s = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            nodes.push_back(s.pos_node);
            nodes.push_back(s.neg_node);
        }
    }
    return nodes;
}

// TSTALLOC / CTSTALLOC order of MIFsetup (mifsetup.c:301-457). A ground
// row or column has no element.
void MifAnalogLoad::stamp_pattern(SparsityBuilder& builder) const {
    auto mk = [&](int32_t r, int32_t c) {
        if (r >= 0 && c >= 0) builder.add(r, c);
    };
    const int num_conn = inst_.num_conn();
    for (int i = 0; i < num_conn; i++) {
        const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        for (int j = 0; j < conn.size; j++) {
            const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            MifPortType type = port.type;
            const PortSmp& s = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            if ((conn.is_output && (type == MifPortType::Voltage || type == MifPortType::DiffVoltage)) ||
                (type == MifPortType::Resistance || type == MifPortType::DiffResistance)) {
                mk(s.pos_node, s.branch);
                mk(s.neg_node, s.branch);
                mk(s.branch, s.pos_node);
                mk(s.branch, s.neg_node);
            }
            if (conn.is_input && (type == MifPortType::Current || type == MifPortType::DiffCurrent)) {
                mk(s.pos_node, s.ibranch);
                mk(s.neg_node, s.ibranch);
                mk(s.ibranch, s.pos_node);
                mk(s.ibranch, s.neg_node);
            }
        }
    }
    for (int i = 0; i < num_conn; i++) {
        const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null || !conn.is_output) continue;
        for (int j = 0; j < conn.size; j++) {
            const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            const PortSmp& out = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            for (int k = 0; k < num_conn; k++) {
                const MifConnData& ck = inst_.conn[static_cast<std::size_t>(k)];
                if (ck.is_null || !ck.is_input) continue;
                for (int l = 0; l < ck.size; l++) {
                    const MifPortData& in = ck.port[static_cast<std::size_t>(l)];
                    if (in.is_null) continue;
                    const PortSmp& cntl = smp_[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)];
                    switch (mif_cntl_src_type(in.type, port.type)) {
                    case MifCntlSrcType::Vcvs:
                        mk(out.branch, cntl.pos_node);
                        mk(out.branch, cntl.neg_node);
                        break;
                    case MifCntlSrcType::Icis:
                        mk(out.pos_node, cntl.ibranch);
                        mk(out.neg_node, cntl.ibranch);
                        break;
                    case MifCntlSrcType::Vcis:
                        mk(out.pos_node, cntl.pos_node);
                        mk(out.pos_node, cntl.neg_node);
                        mk(out.neg_node, cntl.pos_node);
                        mk(out.neg_node, cntl.neg_node);
                        break;
                    case MifCntlSrcType::Icvs:
                        mk(out.branch, cntl.ibranch);
                        break;
                    case MifCntlSrcType::MinusOne:
                        break;
                    }
                }
            }
        }
    }
}

void MifAnalogLoad::assign_offsets(const SparsityPattern& pattern) {
    auto off = [&](int32_t r, int32_t c) -> MatrixOffset {
        return (r >= 0 && c >= 0) ? pattern.offset(r, c) : -1;
    };
    const int num_conn = inst_.num_conn();
    for (int i = 0; i < num_conn; i++) {
        const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        for (int j = 0; j < conn.size; j++) {
            const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            MifPortType type = port.type;
            PortSmp& s = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            if ((conn.is_output && (type == MifPortType::Voltage || type == MifPortType::DiffVoltage)) ||
                (type == MifPortType::Resistance || type == MifPortType::DiffResistance)) {
                s.pos_branch = off(s.pos_node, s.branch);
                s.neg_branch = off(s.neg_node, s.branch);
                s.branch_pos = off(s.branch, s.pos_node);
                s.branch_neg = off(s.branch, s.neg_node);
            }
            if (conn.is_input && (type == MifPortType::Current || type == MifPortType::DiffCurrent)) {
                s.pos_ibranch = off(s.pos_node, s.ibranch);
                s.neg_ibranch = off(s.neg_node, s.ibranch);
                s.ibranch_pos = off(s.ibranch, s.pos_node);
                s.ibranch_neg = off(s.ibranch, s.neg_node);
            }
        }
    }
    for (int i = 0; i < num_conn; i++) {
        const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null || !conn.is_output) continue;
        for (int j = 0; j < conn.size; j++) {
            const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            PortSmp& out = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            for (int k = 0; k < num_conn; k++) {
                const MifConnData& ck = inst_.conn[static_cast<std::size_t>(k)];
                if (ck.is_null || !ck.is_input) continue;
                for (int l = 0; l < ck.size; l++) {
                    const MifPortData& in = ck.port[static_cast<std::size_t>(l)];
                    if (in.is_null) continue;
                    const PortSmp& cntl = smp_[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)];
                    PortSmp::Cntl& c = out.input[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)];
                    switch (mif_cntl_src_type(in.type, port.type)) {
                    case MifCntlSrcType::Vcvs:
                        c.o[0] = off(out.branch, cntl.pos_node);
                        c.o[1] = off(out.branch, cntl.neg_node);
                        break;
                    case MifCntlSrcType::Icis:
                        c.o[0] = off(out.pos_node, cntl.ibranch);
                        c.o[1] = off(out.neg_node, cntl.ibranch);
                        break;
                    case MifCntlSrcType::Vcis:
                        c.o[0] = off(out.pos_node, cntl.pos_node);
                        c.o[1] = off(out.pos_node, cntl.neg_node);
                        c.o[2] = off(out.neg_node, cntl.pos_node);
                        c.o[3] = off(out.neg_node, cntl.neg_node);
                        break;
                    case MifCntlSrcType::Icvs:
                        c.o[0] = off(out.branch, cntl.ibranch);
                        break;
                    case MifCntlSrcType::MinusOne:
                        break;
                    }
                }
            }
        }
    }
    build_load_plan();
}

void MifAnalogLoad::build_load_plan() {
    plan_ = {};
    const int num_conn = inst_.num_conn();
    for (int i = 0; i < num_conn; i++) {
        const auto ui = static_cast<std::size_t>(i);
        MifConnData& conn = inst_.conn[ui];
        if (conn.is_null) continue;
        for (int j = 0; j < conn.size; j++) {
            const auto uj = static_cast<std::size_t>(j);
            MifPortData& port = conn.port[uj];
            if (port.is_null) continue;
            const PortSmp& s = smp_[ui][uj];
            const MifPortType type = port.type;
            if (is_event(type)) {
                if (conn.is_input) plan_.event_inputs.push_back({&port, &s});
                continue;
            }
            if (conn.is_input) plan_.analog_inputs.push_back({&port, &s});
            const LoadPlan::Stamp stamp{
                &port, &s,
                conn.is_input && (type == MifPortType::Current || type == MifPortType::DiffCurrent),
                (conn.is_output &&
                 (type == MifPortType::Voltage || type == MifPortType::DiffVoltage)) ||
                    type == MifPortType::Resistance || type == MifPortType::DiffResistance,
                (conn.is_output &&
                 (type == MifPortType::Current || type == MifPortType::DiffCurrent)) ||
                    type == MifPortType::Conductance || type == MifPortType::DiffConductance};
            if (stamp.input_current || stamp.output_voltage || stamp.output_current)
                plan_.stamps.push_back(stamp);
            if (!conn.is_output) continue;
            plan_.analog_outputs.push_back(&port);
            for (int k = 0; k < num_conn; k++) {
                const auto uk = static_cast<std::size_t>(k);
                const MifConnData& ck = inst_.conn[uk];
                if (ck.is_null || !ck.is_input) continue;
                for (int l = 0; l < ck.size; l++) {
                    const auto ul = static_cast<std::size_t>(l);
                    const MifPortData& in = ck.port[ul];
                    if (in.is_null || is_event(in.type)) continue;
                    plan_.pairs.push_back({&s, &s.input[uk][ul], &in, &port.partial[uk][ul],
                                           &port.ac_gain[uk][ul],
                                           mif_cntl_src_type(in.type, type)});
                }
            }
        }
    }
}

void MifAnalogLoad::bind_states(double* state0, double* state1, double* state2, double* state3,
                                int32_t base) {
    states_[0] = state0;
    states_[1] = state1;
    states_[2] = state2;
    states_[3] = state3;
    base_ = base;
}

void MifAnalogLoad::non_numeric_states(std::vector<int32_t>& out, int32_t base) const {
    for (const Block& b : blocks_)
        for (int d : b.decl.non_numeric_doubles) out.push_back(base + b.local + d);
}

// cm_analog_alloc (cm.c:89-141). The space was reserved at setup; the call
// claims the declared block with the same tag.
const char* MifAnalogLoad::alloc(int tag, int bytes) {
    for (int idx : allocated_)
        if (blocks_[static_cast<std::size_t>(idx)].decl.tag == tag)
            return "ERROR - cm_analog_alloc() - Tag already used in previous call\n";
    for (std::size_t i = 0; i < blocks_.size(); i++) {
        Block& b = blocks_[i];
        if (b.decl.tag != tag || b.allocated) continue;
        if (b.decl.bytes != bytes)
            throw std::logic_error(inst_.name + ": cm_analog_alloc size differs from the declared layout");
        b.allocated = true;
        allocated_.push_back(static_cast<int>(i));
        return nullptr;
    }
    throw std::logic_error(inst_.name + ": cm_analog_alloc of an undeclared state block");
}

// cm_analog_get_ptr (cm.c:155-193)
void* MifAnalogLoad::get_ptr(int tag, int timepoint, const char*& errmsg) {
    const Block* state = nullptr;
    for (int idx : allocated_) {
        if (blocks_[static_cast<std::size_t>(idx)].decl.tag == tag) {
            state = &blocks_[static_cast<std::size_t>(idx)];
            break;
        }
    }
    if (!state) {
        errmsg = "ERROR - cm_analog_get_ptr() - Bad tag\n";
        return nullptr;
    }
    if ((timepoint < 0) || (timepoint > 1)) {
        errmsg = "ERROR - cm_analog_get_ptr() - Bad timepoint\n";
        return nullptr;
    }
    return slot(timepoint, state->local);
}

std::ptrdiff_t MifAnalogLoad::state0_byte_index(const double* p) const {
    const double* first = slot(0, 0);
    if (first == nullptr) return -1;
    const auto at = reinterpret_cast<std::uintptr_t>(p);
    const auto base = reinterpret_cast<std::uintptr_t>(first);
    const auto bytes = static_cast<std::uintptr_t>(num_states_) * sizeof(double);
    if (at < base || at - base + sizeof(double) > bytes) return -1;
    return static_cast<std::ptrdiff_t>(at - base);
}

double MifAnalogLoad::state_at(int timepoint, std::ptrdiff_t byte_index) const {
    double v;
    std::memcpy(&v, reinterpret_cast<const char*>(slot(timepoint, 0)) + byte_index, sizeof v);
    return v;
}

// cm_analog_integrate (cm.c:244-320) with cm_static_integrate (cm.c:620-730).
// ngspice accepts any address in state vector 0; here it must be one of the
// instance's own states.
const char* MifAnalogLoad::integrate(double integrand, double* integral, double* partial,
                                     bool new_allowed) {
    const std::ptrdiff_t byte_index = state0_byte_index(integral);
    if (byte_index < 0)
        return "ERROR - cm_analog_integrate() - Argument must be in state vector 0\n";
    if (std::find(intgr_.begin(), intgr_.end(), byte_index) == intgr_.end()) {
        if (!new_allowed)
            return "ERROR - cm_analog_integrate() - New integral and not initialization pass\n";
        intgr_.push_back(byte_index);
        if (converge(integral) != nullptr)
            return "ERROR - cm_analog_integrate() - Failure in cm_analog_converge() call\n";
    }

    const double* ag = integ_.ag;
    double cur = 0.0;
    double geq = ag[0];
    if (integ_.gear) {
        // cm.c:676-705: the highest order's term first. The state history
        // holds states 0 to 3; CKTorder never exceeds 2.
        for (int i = integ_.order; i >= 1; --i) cur += ag[i] * state_at(i, byte_index);
    } else if (integ_.order == 1) {
        cur = ag[1] * state_at(1, byte_index);
    } else {
        // cm.c:663-669: the trapezoidal rule from the last integral only.
        cur = -0.5 * ag[0] * state_at(1, byte_index);
        geq *= 0.5;
    }
    *integral = (integrand - cur) / geq;
    *partial = 1.0 / geq;
    return nullptr;
}

// cm_analog_converge (cm.c:333-397)
const char* MifAnalogLoad::converge(double* state) {
    const std::ptrdiff_t byte_index = state0_byte_index(state);
    if (byte_index < 0)
        return "ERROR - cm_analog_converge() - Argument must be in state vector 0\n";
    for (const Conv& c : conv_)
        if (c.byte_index == byte_index) return nullptr;
    conv_.push_back({byte_index, 1.0e30});
    return nullptr;
}

// MIFterr (miftrunc.c:113-243) for each integral of the instance.
double MifAnalogLoad::trunc(const TruncInputs& in) const {
    static constexpr double kGearCoeff[] = {.5,           .2222222222,   .1363636364,
                                            .096,         .07299270073,  .05830903790};
    static constexpr double kTrapCoeff[] = {.5, .08333333333};
    double time_step = HUGE_VAL;
    const int order = in.order;
    for (std::ptrdiff_t byte_index : intgr_) {
        const double s0 = state_at(0, byte_index);
        const double s1 = state_at(1, byte_index);
        const double volttol = in.abstol + in.reltol * std::fabs(s0 - s1) / in.delta;
        double chargetol = std::max(std::fabs(s0), std::fabs(s1));
        chargetol = in.reltol * std::max(chargetol, in.chgtol) / in.delta;
        const double tol = std::max(volttol, chargetol);
        double diff[8];
        double deltmp[8];
        for (int i = order + 1; i >= 0; i--) diff[i] = state_at(i, byte_index);
        for (int i = 0; i <= order; i++) deltmp[i] = in.delta_old[i];
        int j = order;
        for (;;) {
            for (int i = 0; i <= j; i++) diff[i] = (diff[i] - diff[i + 1]) / deltmp[i];
            if (--j < 0) break;
            for (int i = 0; i <= j; i++) deltmp[i] = deltmp[i + 1] + in.delta_old[i];
        }
        const double factor = in.gear ? kGearCoeff[order - 1] : kTrapCoeff[order - 1];
        double del = in.trtol * tol / std::max(in.abstol, factor * std::fabs(diff[0]));
        if (order == 2)
            del = std::sqrt(del);
        else if (order > 2)
            del = std::exp(std::log(del) / order);
        time_step = std::min(time_step, del);
    }
    return time_step;
}

// MIFconvTest (mifconvt.c:86-131)
bool MifAnalogLoad::conv_test(double reltol, double abstol, bool test) {
    bool ok = true;
    for (Conv& c : conv_) {
        const double value = state_at(0, c.byte_index);
        if (test && ok) {
            const double tol =
                reltol * std::max(std::fabs(value), std::fabs(c.last_value)) + abstol;
            if (std::fabs(value - c.last_value) > tol) ok = false;
        }
        c.last_value = value;
    }
    return ok;
}

void MifAnalogLoad::restart() {
    for (Block& b : blocks_) b.allocated = false;
    allocated_.clear();
    intgr_.clear();
    conv_.clear();
    for (int t = 0; t < 4; ++t)
        if (double* s = slot(t, 0)) std::fill_n(s, num_states_, 0.0);
    if (inst_.callback) inst_.callback(inst_, kMifCbDestroy);
    inst_.initialized = false;
}

void MifAnalogLoad::trace(CallContext& ctx, long mode, int pert) {
    if (EventTraceSink* sink = kernel_.trace_sink())
        sink->analog_call(kernel_, inst_, ctx.circuit(), mode, pert);
}

// MIFload for one instance (mifload.c:176-684).
void MifAnalogLoad::load(const LoadInputs& in, std::span<const double> rhs_old, NumericMatrix& mat,
                         std::span<double> rhs, NumericMatrix* imag) {
    load_values(in, rhs_old, mat.data(), imag ? imag->data() : nullptr, 1, rhs);
}

void MifAnalogLoad::load_ac(const LoadInputs& in, std::vector<double>& ax) {
    load_values(in, {}, ax.data(), ax.data() + 1, 2, {});
}

void MifAnalogLoad::load_values(const LoadInputs& in, std::span<const double> rhs_old, double* re,
                                double* im, std::size_t stride, std::span<double> rhs) {
    const Values mat{re, im, stride};
    MifInfo& mif = kernel_.mif();
    noncon_ = 0;
    const long mode = in.mode;

    // mifload.c:176-180, once per code-model type.
    if (in.type_leader && !(mode & kModeInitFloat)) mif.circuit.anal_init = true;

    MifCircuitData circuit;
    circuit.anal_init = mif.circuit.anal_init;

    // mifload.c:182-224
    const Analysis anal_type = mif.circuit.anal_type;
    circuit.anal_type = anal_type;
    if (anal_type == Analysis::Ac)
        circuit.frequency = in.omega;
    else
        circuit.frequency = 0.0;
    if (anal_type == Analysis::Tran) {
        circuit.time = in.time;
        circuit.t[0] = in.time;
        for (int i = 1; i < 8; i++) {
            circuit.t[i] = circuit.t[i - 1] - in.delta_old[i - 1];
            if (circuit.t[i] < 0.0) circuit.t[i] = 0.0;
        }
    } else {
        circuit.time = 0.0;
        for (int i = 0; i < 8; i++) circuit.t[i] = 0.0;
    }
    if (anal_type == Analysis::Tran || anal_type == Analysis::Dc) {
        circuit.tstep = in.step;
        circuit.tstop = in.final_time;
    } else {
        circuit.tstep = 0.0;
        circuit.tstop = 0.0;
    }
    circuit.call_type = CallType::Analog;
    circuit.temperature = in.temp - 273.15;
    // cm_analog_ramp_factor (cm.c:577-607)
    if (in.ramptime != 0.0 && (mode & (ckt_mode::kTranOp | ckt_mode::kTran)) &&
        in.time < in.ramptime)
        circuit.ramp_factor = in.time / in.ramptime;
    mif.circuit.call_type = CallType::Analog;

    // mifload.c:247-256
    mif.instance = &inst_;
    if (inst_.initialized) {
        circuit.init = false;
        mif.circuit.init = false;
    } else {
        circuit.init = true;
        mif.circuit.init = true;
    }

    // mifload.c:264-273: on the first iteration of a time point, copy the
    // model's bytes of each allocated block from state 1 to state 0.
    if ((anal_type == Analysis::Tran) && mif.circuit.anal_init) {
        for (int idx : allocated_) {
            const Block& b = blocks_[static_cast<std::size_t>(idx)];
            double* s0 = slot(0, b.local);
            double* s1 = slot(1, b.local);
            if (s0 && s1) std::memcpy(s0, s1, static_cast<std::size_t>(b.decl.bytes));
        }
    }

    // mifload.c:280-385: input values.
    if (anal_type != Analysis::Ac) {
        for (const LoadPlan::Input& in_port : plan_.event_inputs) {
            MifPortData& fast = *in_port.port;
            fast.total_load =
                kernel_.node_data().total_load[static_cast<std::size_t>(fast.evt_data.node_index)];
        }
        for (const LoadPlan::Input& in_port : plan_.analog_inputs) {
            MifPortData& fast = *in_port.port;
            const PortSmp& s = *in_port.smp;
            if (mode & kModeInitJct) {
                fast.input_rvalue = 0.0;
            } else if ((mode & kModeInitTran) || (mode & kModeInitPred)) {
                const double* s1 = slot(1, s.old_input);
                fast.input_rvalue = s1 ? *s1 : 0.0;
            } else {
                double last_input = fast.input_rvalue;
                switch (fast.type) {
                case MifPortType::Voltage:
                case MifPortType::DiffVoltage:
                case MifPortType::Conductance:
                case MifPortType::DiffConductance:
                    fast.input_rvalue = rhs_at(rhs_old, s.pos_node) - rhs_at(rhs_old, s.neg_node);
                    break;
                case MifPortType::Current:
                case MifPortType::DiffCurrent:
                case MifPortType::VsourceCurrent:
                case MifPortType::Resistance:
                case MifPortType::DiffResistance:
                    fast.input_rvalue = rhs_at(rhs_old, s.ibranch);
                    break;
                case MifPortType::Digital:
                case MifPortType::UserDefined:
                    break;
                }
                // mifload.c:357-376
                const EnhConvLimit defaults;
                const EnhConvLimit& cl = conv_limit_ ? *conv_limit_ : defaults;
                if (cl.enabled) {
                    double conv_limit = std::fabs(last_input) * cl.step;
                    if (conv_limit < cl.abs_step) conv_limit = cl.abs_step;
                    if (std::fabs(fast.input_rvalue - last_input) > conv_limit) {
                        if ((fast.input_rvalue - last_input) > 0.0)
                            fast.input_rvalue = last_input + conv_limit;
                        else
                            fast.input_rvalue = last_input - conv_limit;
                        noncon_++;
                    }
                }
            }
            // mifload.c:380-381
            if (double* s0 = slot(0, s.old_input)) *s0 = fast.input_rvalue;
        }
    }

    // mifload.c:391-435: zero outputs, partials and AC gains. The partials
    // with respect to event inputs have no matrix entry and stay zero.
    for (MifPortData* port : plan_.analog_outputs) port->output_rvalue = 0.0;
    for (const LoadPlan::Pair& p : plan_.pairs) {
        *p.partial = 0.0;
        *p.ac_gain = {0.0, 0.0};
    }

    // mifload.c:450-461: call the code model, then the auto partials.
    mif.auto_partial.local = false;
    CallContext ctx(kernel_, inst_, circuit);
    inst_.model->call(ctx);
    trace(ctx, mode, -1);
    if ((anal_type != Analysis::Ac) && (mif.auto_partial.global || mif.auto_partial.local))
        auto_partial(ctx, mode);

    // mifload.c:463-468
    if (mif.errmsg && mif.errmsg[0] && kernel_.options().noisy_xspice) {
        kernel_.add_diagnostic(true, "XSPICE instance " + inst_.name + ": " + mif.errmsg);
        mif.errmsg = nullptr;
    }

    // mifload.c:478-543: branch equations and source outputs.
    for (const LoadPlan::Stamp& st : plan_.stamps) {
        const PortSmp& s = *st.smp;
        if (st.input_current) {
            add(mat, s.pos_ibranch, 1.0);
            add(mat, s.neg_ibranch, -1.0);
            add(mat, s.ibranch_pos, 1.0);
            add(mat, s.ibranch_neg, -1.0);
        }
        if (st.output_voltage) {
            add(mat, s.pos_branch, 1.0);
            add(mat, s.neg_branch, -1.0);
            add(mat, s.branch_pos, 1.0);
            add(mat, s.branch_neg, -1.0);
            if (anal_type != Analysis::Ac) add_rhs(rhs, s.branch, st.port->output_rvalue);
        }
        if (st.output_current && anal_type != Analysis::Ac) {
            add_rhs(rhs, s.pos_node, -st.port->output_rvalue);
            add_rhs(rhs, s.neg_node, st.port->output_rvalue);
        }
    }

    // mifload.c:550-682: partials (or AC gains) as controlled sources.
    for (const LoadPlan::Pair& p : plan_.pairs) {
        const PortSmp& out = *p.out;
        const PortSmp::Cntl& c = *p.cntl;
        const double partial = *p.partial;
        const std::complex<double> ac_gain = *p.ac_gain;
        const double cntl_input = p.input->input_rvalue;
        double temp;
        switch (p.src) {
        case MifCntlSrcType::Vcvs:
            if (anal_type == Analysis::Ac) {
                add(mat, c.o[0], -ac_gain.real());
                add(mat, c.o[1], ac_gain.real());
                add_im(mat, c.o[0], -ac_gain.imag());
                add_im(mat, c.o[1], ac_gain.imag());
            } else {
                add(mat, c.o[0], -partial);
                add(mat, c.o[1], partial);
                add_rhs(rhs, out.branch, -(partial * cntl_input));
            }
            break;
        case MifCntlSrcType::Icis:
            if (anal_type == Analysis::Ac) {
                add(mat, c.o[0], ac_gain.real());
                add(mat, c.o[1], -ac_gain.real());
                add_im(mat, c.o[0], ac_gain.imag());
                add_im(mat, c.o[1], -ac_gain.imag());
            } else {
                add(mat, c.o[0], partial);
                add(mat, c.o[1], -partial);
                temp = partial * cntl_input;
                add_rhs(rhs, out.pos_node, temp);
                add_rhs(rhs, out.neg_node, -temp);
            }
            break;
        case MifCntlSrcType::Vcis:
            if (anal_type == Analysis::Ac) {
                add(mat, c.o[0], ac_gain.real());
                add(mat, c.o[1], -ac_gain.real());
                add(mat, c.o[2], -ac_gain.real());
                add(mat, c.o[3], ac_gain.real());
                add_im(mat, c.o[0], ac_gain.imag());
                add_im(mat, c.o[1], -ac_gain.imag());
                add_im(mat, c.o[2], -ac_gain.imag());
                add_im(mat, c.o[3], ac_gain.imag());
            } else {
                add(mat, c.o[0], partial);
                add(mat, c.o[1], -partial);
                add(mat, c.o[2], -partial);
                add(mat, c.o[3], partial);
                temp = partial * cntl_input;
                add_rhs(rhs, out.pos_node, temp);
                add_rhs(rhs, out.neg_node, -temp);
            }
            break;
        case MifCntlSrcType::Icvs:
            if (anal_type == Analysis::Ac) {
                add(mat, c.o[0], -ac_gain.real());
                add_im(mat, c.o[0], -ac_gain.imag());
            } else {
                add(mat, c.o[0], -partial);
                add_rhs(rhs, out.branch, -(partial * cntl_input));
            }
            break;
        case MifCntlSrcType::MinusOne:
            break;
        }
    }

    // mifload.c:684
    inst_.initialized = true;

    // cktload.c:96-102, after the last MIF instance of the load.
    if (in.pass_trailer) {
        mif.circuit.init = false;
        mif.circuit.anal_init = false;
    }
}

// MIFauto_partial (mifload.c:708-910)
void MifAnalogLoad::auto_partial(CallContext& ctx, long mode) {
    MifInfo& mif = kernel_.mif();
    MifCircuitData& cm = ctx.circuit();
    int trace_pert = 0;

    // mifload.c:733-739
    cm.init = false;
    mif.circuit.init = false;
    cm.anal_init = false;
    mif.circuit.anal_init = false;

    // mifload.c:746-777: save the nominal outputs.
    const int num_conn = inst_.num_conn();
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null || !conn.is_output) continue;
        for (int j = 0; j < conn.size; j++) {
            MifPortData& fast = conn.port[static_cast<std::size_t>(j)];
            if (fast.is_null) continue;
            if (is_event(fast.type)) continue;
            fast.nominal_output = fast.output_rvalue;
        }
    }

    // mifload.c:786-897: perturb each analog input and call the model.
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        if (!conn.is_input) continue;
        for (int j = 0; j < conn.size; j++) {
            MifPortData& fast = conn.port[static_cast<std::size_t>(j)];
            if (fast.is_null) continue;
            MifPortType type = fast.type;
            if (is_event(type)) continue;

            double epsilon;
            switch (type) {
            case MifPortType::Voltage:
            case MifPortType::DiffVoltage:
            case MifPortType::Conductance:
            case MifPortType::DiffConductance:
                epsilon = 1.0e-6;
                break;
            case MifPortType::Current:
            case MifPortType::DiffCurrent:
            case MifPortType::VsourceCurrent:
            case MifPortType::Resistance:
            case MifPortType::DiffResistance:
                epsilon = 1.0e-12;
                break;
            default:
                kernel_.add_diagnostic(false, "INTERNAL ERROR - MIFauto_partial.  Invalid port type\n");
                epsilon = 1.0e-30;
                break;
            }

            double nominal_input = fast.input_rvalue;
            fast.input_rvalue += epsilon;

            inst_.model->call(ctx);
            trace(ctx, mode, trace_pert);
            trace_pert++;

            for (int k = 0; k < num_conn; k++) {
                MifConnData& ck = inst_.conn[static_cast<std::size_t>(k)];
                if (ck.is_null || !ck.is_output) continue;
                for (int l = 0; l < ck.size; l++) {
                    MifPortData& out_fast = ck.port[static_cast<std::size_t>(l)];
                    if (out_fast.is_null) continue;
                    if (is_event(out_fast.type)) continue;
                    out_fast.partial[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                        (out_fast.output_rvalue - out_fast.nominal_output) / epsilon;
                    out_fast.output_rvalue = 0.0;
                }
            }

            fast.input_rvalue = nominal_input;
        }
    }

    // mifload.c:908: the final nominal call.
    inst_.model->call(ctx);
    trace(ctx, mode, -2);
}

}  // namespace neospice::event
