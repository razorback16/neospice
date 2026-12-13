// Translated from ngspice 47 src/xspice/mif/mifsetup.c (MIFsetup),
// src/xspice/mif/mifload.c (MIFload, MIFauto_partial),
// src/xspice/mif/mifutil.c (MIFget_cntl_src_type) and src/xspice/cm/cm.c
// (cm_analog_alloc, cm_analog_get_ptr).
// Public Domain - Georgia Tech Research Corporation (XSPICE).
#include "event/mif_analog_load.hpp"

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

void add(NumericMatrix& mat, MatrixOffset off, double val) {
    if (off >= 0) mat.add(off, val);
}
void add_im(NumericMatrix* mat, MatrixOffset off, double val) {
    if (mat && off >= 0) mat->add(off, val);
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

void MifAnalogLoad::trace(CallContext& ctx, long mode, int pert) {
    if (EventTraceSink* sink = kernel_.trace_sink())
        sink->analog_call(kernel_, inst_, ctx.circuit(), mode, pert);
}

// MIFload for one instance (mifload.c:176-684).
void MifAnalogLoad::load(const LoadInputs& in, std::span<const double> rhs_old, NumericMatrix& mat,
                         std::span<double> rhs, NumericMatrix* imag) {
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
    const int num_conn = inst_.num_conn();
    for (int i = 0; i < num_conn; i++) {
        if (anal_type == Analysis::Ac) break;
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        if (!conn.is_input) continue;
        int num_port = conn.size;
        for (int j = 0; j < num_port; j++) {
            MifPortData& fast = conn.port[static_cast<std::size_t>(j)];
            if (fast.is_null) continue;
            MifPortType type = fast.type;
            const PortSmp& s = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            if (is_event(type)) {
                fast.total_load =
                    kernel_.node_data().total_load[static_cast<std::size_t>(fast.evt_data.node_index)];
            } else {
                if (mode & kModeInitJct) {
                    fast.input_rvalue = 0.0;
                } else if ((mode & kModeInitTran) || (mode & kModeInitPred)) {
                    const double* s1 = slot(1, s.old_input);
                    fast.input_rvalue = s1 ? *s1 : 0.0;
                } else {
                    double last_input = fast.input_rvalue;
                    switch (type) {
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
    }

    // mifload.c:391-435: zero outputs, partials and AC gains.
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null || !conn.is_output) continue;
        for (int j = 0; j < conn.size; j++) {
            MifPortData& fast = conn.port[static_cast<std::size_t>(j)];
            if (fast.is_null) continue;
            if (is_event(fast.type)) continue;
            fast.output_rvalue = 0.0;
            for (int k = 0; k < num_conn; k++) {
                const MifConnData& ck = inst_.conn[static_cast<std::size_t>(k)];
                if (ck.is_null || !ck.is_input) continue;
                for (int l = 0; l < ck.size; l++) {
                    if (ck.port[static_cast<std::size_t>(l)].is_null) continue;
                    fast.partial[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)] = 0.0;
                    fast.ac_gain[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)] = {0.0, 0.0};
                }
            }
        }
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
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        bool is_input = conn.is_input;
        bool is_output = conn.is_output;
        for (int j = 0; j < conn.size; j++) {
            MifPortData& fast = conn.port[static_cast<std::size_t>(j)];
            if (fast.is_null) continue;
            MifPortType type = fast.type;
            if (is_event(type)) continue;
            const PortSmp& s = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            if (is_input && (type == MifPortType::Current || type == MifPortType::DiffCurrent)) {
                add(mat, s.pos_ibranch, 1.0);
                add(mat, s.neg_ibranch, -1.0);
                add(mat, s.ibranch_pos, 1.0);
                add(mat, s.ibranch_neg, -1.0);
            }
            if ((is_output && (type == MifPortType::Voltage || type == MifPortType::DiffVoltage)) ||
                (type == MifPortType::Resistance || type == MifPortType::DiffResistance)) {
                add(mat, s.pos_branch, 1.0);
                add(mat, s.neg_branch, -1.0);
                add(mat, s.branch_pos, 1.0);
                add(mat, s.branch_neg, -1.0);
                if (anal_type != Analysis::Ac) add_rhs(rhs, s.branch, fast.output_rvalue);
            }
            if ((is_output && (type == MifPortType::Current || type == MifPortType::DiffCurrent)) ||
                (type == MifPortType::Conductance || type == MifPortType::DiffConductance)) {
                if (anal_type != Analysis::Ac) {
                    add_rhs(rhs, s.pos_node, -fast.output_rvalue);
                    add_rhs(rhs, s.neg_node, fast.output_rvalue);
                }
            }
        }
    }

    // mifload.c:550-682: partials (or AC gains) as controlled sources.
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
        if (conn.is_null || !conn.is_output) continue;
        for (int j = 0; j < conn.size; j++) {
            MifPortData& fast = conn.port[static_cast<std::size_t>(j)];
            if (fast.is_null) continue;
            MifPortType out_type = fast.type;
            if (is_event(out_type)) continue;
            const PortSmp& out = smp_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            for (int k = 0; k < num_conn; k++) {
                const MifConnData& ck = inst_.conn[static_cast<std::size_t>(k)];
                if (ck.is_null || !ck.is_input) continue;
                for (int l = 0; l < ck.size; l++) {
                    const MifPortData& inp = ck.port[static_cast<std::size_t>(l)];
                    if (inp.is_null) continue;
                    MifPortType in_type = inp.type;
                    if (is_event(in_type)) continue;
                    const double partial =
                        fast.partial[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)];
                    const std::complex<double> ac_gain =
                        fast.ac_gain[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)];
                    const PortSmp::Cntl& c =
                        out.input[static_cast<std::size_t>(k)][static_cast<std::size_t>(l)];
                    const double cntl_input = inp.input_rvalue;
                    double temp;
                    switch (mif_cntl_src_type(in_type, out_type)) {
                    case MifCntlSrcType::Vcvs:
                        if (anal_type == Analysis::Ac) {
                            add(mat, c.o[0], -ac_gain.real());
                            add(mat, c.o[1], ac_gain.real());
                            add_im(imag, c.o[0], -ac_gain.imag());
                            add_im(imag, c.o[1], ac_gain.imag());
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
                            add_im(imag, c.o[0], ac_gain.imag());
                            add_im(imag, c.o[1], -ac_gain.imag());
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
                            add_im(imag, c.o[0], ac_gain.imag());
                            add_im(imag, c.o[1], -ac_gain.imag());
                            add_im(imag, c.o[2], -ac_gain.imag());
                            add_im(imag, c.o[3], ac_gain.imag());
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
                            add_im(imag, c.o[0], -ac_gain.imag());
                        } else {
                            add(mat, c.o[0], -partial);
                            add_rhs(rhs, out.branch, -(partial * cntl_input));
                        }
                        break;
                    case MifCntlSrcType::MinusOne:
                        break;
                    }
                }
            }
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
