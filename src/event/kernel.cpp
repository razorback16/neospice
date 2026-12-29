// The ngspice 47 XSPICE event kernel (xspice/evt/*.c), translated function
// by function. Each function cites its source lines; statement order and
// floating-point expressions follow the C code. See kernel.hpp for the
// representation of the C linked lists.
#include "event/kernel.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace neospice::event {

namespace {

[[noreturn]] void missing_list_entry(const char* where) {
    // The C code dereferences a NULL list entry here and crashes.
    throw std::logic_error(std::string("event kernel: empty node history at ") + where +
                           " (EVTop_save must run before transient event iterations)");
}

}  // namespace

EventKernel::EventKernel(const NodeTypeRegistry& types)
    : types_(types), udn_free_list_(static_cast<std::size_t>(types.size()), -1) {}

const NodeType& EventKernel::node_type(int node_index) const {
    return types_.type(node_list_[static_cast<std::size_t>(node_index)].udn_index);
}

int EventKernel::find_node(std::string_view name) const {
    for (std::size_t i = 0; i < node_list_.size(); ++i)
        if (node_list_[i].name == name) return static_cast<int>(i);
    return -1;
}

const EventValue& EventKernel::node_value(int node_index) const {
    return data_node_->rhsold[static_cast<std::size_t>(node_index)].node_value;
}

// ============================================================ evttermi.c

// EVTtermInsert (evttermi.c:118-162) with EVTinst_insert (175-225),
// EVTnode_insert (237-390), EVTport_insert (402-454) and EVToutput_insert
// (467-516) inlined in call order.
std::string EventKernel::register_terminal(MifInstance& fast, std::string_view node_name,
                                           std::string_view type_name, int conn_num,
                                           int port_num) {
    MifConnData& conn = fast.conn[static_cast<std::size_t>(conn_num)];
    MifPortData& port = conn.port[static_cast<std::size_t>(port_num)];

    // ---- EVTinst_insert (evttermi.c:191-224)
    int inst_index;
    {
        bool found = false;
        int index = 0;
        for (MifInstance* inst : inst_list_) {
            if (inst == &fast) {
                found = true;
                break;
            }
            index++;
        }
        if (!found) {
            inst_list_.push_back(&fast);
            index = counts_.num_insts;
            (counts_.num_insts)++;
        }
        fast.inst_index = index;
        inst_index = index;
    }

    // ---- EVTnode_insert (evttermi.c:263-389)
    int node_index;
    int output_subindex;
    {
        // evttermi.c:268-281
        NodeTypeRegistry::Lookup type = types_.lookup(type_name);
        if (type.udn_index < 0) {
            return "Unrecognized connection type";
        }
        int udn_index = type.udn_index;

        // evttermi.c:284-289
        if (port.invert) {
            if (!types_.type(udn_index).has_invert()) return "Connection type cannot be inverted";
        }

        // evttermi.c:298-313
        bool found = false;
        int index = 0;
        for (const NodeInfo& node : node_list_) {
            if (node.name == node_name) {
                found = true;
                break;
            }
            index++;
        }

        // evttermi.c:317-322
        if (found) {
            if (udn_index != node_list_[static_cast<std::size_t>(index)].udn_index)
                return "Node cannot have two different types";
        }

        // evttermi.c:326-336
        if (!found) {
            NodeInfo node;
            node.name = std::string(node_name);
            node.udn_index = udn_index;
            node.save = true;  // Backward compatible behaviour: save all.
            node_list_.push_back(std::move(node));
            index = counts_.num_nodes;
            (counts_.num_nodes)++;
        }
        NodeInfo& node = node_list_[static_cast<std::size_t>(index)];

        // evttermi.c:345-347
        if (conn.is_input)
            if (!node.invert) node.invert = port.invert;

        // evttermi.c:350-352
        (node.num_ports)++;
        if (conn.is_output) (node.num_outputs)++;

        // evttermi.c:355-379
        if (conn.is_input) {
            bool listed = std::find(node.inst_list.begin(), node.inst_list.end(), inst_index) !=
                          node.inst_list.end();
            if (!listed) {
                (node.num_insts)++;
                node.inst_list.push_back(inst_index);
            }
        }

        // evttermi.c:382-389
        port.evt_data.node_index = index;
        node_index = index;
        if (conn.is_output)
            output_subindex = node.num_outputs - 1;
        else
            output_subindex = 0;
    }

    // ---- EVTport_insert (evttermi.c:421-453)
    int port_index;
    {
        int index = static_cast<int>(port_list_.size());
        (counts_.num_ports)++;
        PortInfo info;
        info.inst_index = inst_index;
        info.node_index = node_index;
        info.node_name = std::string(node_name);
        info.inst_name = fast.name;
        info.conn_name = conn.name;
        info.port_num = port_num;
        port_list_.push_back(std::move(info));
        port.evt_data.port_index = index;
        port_index = index;
    }

    // ---- EVToutput_insert (evttermi.c:485-515), evttermi.c:156-161
    if (conn.is_output) {
        int index = static_cast<int>(output_list_.size());
        (counts_.num_outputs)++;
        OutputInfo info;
        info.inst_index = inst_index;
        info.node_index = node_index;
        info.port_index = port_index;
        info.output_subindex = output_subindex;
        output_list_.push_back(info);
        port.evt_data.output_index = index;
        port.evt_data.output_subindex = output_subindex;
    }
    return {};
}

// ============================================================= evtinit.c

// EVTinit (evtinit.c:82-121)
int EventKernel::init() {
    if (counts_.num_insts == 0) return kOk;
    count_hybrids();
    init_info();
    init_queue();
    init_limits();
    initialized_ = true;
    return kOk;
}

// EVTcount_hybrids (evtinit.c:130-174)
void EventKernel::count_hybrids() {
    int num_hybrids = 0;
    int num_hybrid_outputs = 0;
    for (MifInstance* fast : inst_list_) {
        if (fast->analog && fast->event_driven) {
            num_hybrids++;
            int num_conn = fast->num_conn();
            for (int i = 0; i < num_conn; i++) {
                const MifConnData& c = fast->conn[static_cast<std::size_t>(i)];
                if ((!c.is_null) && (c.is_output)) {
                    int num_port = c.size;
                    for (int j = 0; j < num_port; j++)
                        if (!c.port[static_cast<std::size_t>(j)].is_null) num_hybrid_outputs++;
                }
            }
        }
    }
    counts_.num_hybrids = num_hybrids;
    counts_.num_hybrid_outputs = num_hybrid_outputs;
}

// EVTinit_info (evtinit.c:188-267). The inst, node, port and output tables
// are the registration-order vectors themselves; the hybrids table takes
// every instance with an analog connection (evtinit.c:259-262).
void EventKernel::init_info() {
    hybrids_.clear();
    for (int i = 0; i < counts_.num_insts; i++) {
        if (inst_list_[static_cast<std::size_t>(i)]->analog)
            hybrids_.push_back(inst_list_[static_cast<std::size_t>(i)]);
    }
}

// EVTinit_queue (evtinit.c:278-337)
void EventKernel::init_queue() {
    auto num_insts = static_cast<std::size_t>(counts_.num_insts);
    inst_queue_.head.assign(num_insts, -1);
    inst_queue_.current.assign(num_insts, Link{});
    inst_queue_.last_step.assign(num_insts, Link{});
    inst_queue_.free.assign(num_insts, -1);
    inst_queue_.modified_index.assign(num_insts, 0);
    inst_queue_.modified.assign(num_insts, false);
    inst_queue_.pending_index.assign(num_insts, 0);
    inst_queue_.pending.assign(num_insts, false);
    inst_queue_.to_call_index.assign(num_insts, 0);
    inst_queue_.to_call.assign(num_insts, false);

    auto num_nodes = static_cast<std::size_t>(counts_.num_nodes);
    node_queue_.to_eval_index.assign(num_nodes, 0);
    node_queue_.to_eval.assign(num_nodes, false);
    node_queue_.changed_index.assign(num_nodes, 0);
    node_queue_.changed.assign(num_nodes, false);

    auto num_outputs = static_cast<std::size_t>(counts_.num_outputs);
    output_queue_.head.assign(num_outputs, -1);
    output_queue_.current.assign(num_outputs, Link{});
    output_queue_.last_step.assign(num_outputs, Link{});
    output_queue_.free_list.assign(num_outputs, 0);
    output_queue_.modified_index.assign(num_outputs, 0);
    output_queue_.modified.assign(num_outputs, false);
    output_queue_.pending_index.assign(num_outputs, 0);
    output_queue_.pending.assign(num_outputs, false);
    output_queue_.changed_index.assign(num_outputs, 0);
    output_queue_.changed.assign(num_outputs, false);
}

// EVTinit_limits (evtinit.c:350-370)
void EventKernel::init_limits() {
    limits_.max_event_passes = counts_.num_outputs + 1;
    limits_.max_op_alternations = counts_.num_hybrid_outputs + 1;
}

// ============================================================ evtsetup.c

// EVTsetup (evtsetup.c:96-135)
int EventKernel::setup(std::string_view job_name) {
    if (counts_.num_insts == 0) return kOk;
    release_instances();
    setup_queues();
    setup_data();
    setup_jobs(job_name);
    setup_load_ptrs();
    mif_.circuit.evt_step = 0.0;
    return kOk;
}

// MIFunsetup's callback block (mifsetup.c:562-579) for the instances that no
// analog adapter owns.
void EventKernel::release_instances() {
    for (MifInstance* inst : inst_list_) {
        if (inst->analog || !inst->callback) continue;
        const auto callback = inst->callback;
        inst->callback = nullptr;
        callback(*inst, kMifCbDestroy);
        inst->initialized = false;
    }
}

// EVTunsetup (evtsetup.c:138-158)
int EventKernel::unsetup() {
    if (counts_.num_insts == 0) return kOk;
    setup_queues();
    mif_.circuit.evt_step = 0.0;
    return kOk;
}

// EVTsetup_queues (evtsetup.c:171-297). Events freed in C are dropped from
// every list here; their arena slots are not reused, as freed memory is not
// part of any list in C.
void EventKernel::setup_queues() {
    int num_insts = counts_.num_insts;
    for (int i = 0; i < num_insts; i++) {
        auto ui = static_cast<std::size_t>(i);
        inst_queue_.head[ui] = -1;
        inst_queue_.current[ui] = Link{};
        inst_queue_.last_step[ui] = Link{};
        inst_queue_.free[ui] = -1;
    }
    inst_queue_.next_time = 0.0;
    inst_queue_.last_time = 0.0;
    inst_queue_.num_modified = 0;
    inst_queue_.num_pending = 0;
    inst_queue_.num_to_call = 0;
    for (int i = 0; i < num_insts; i++) {
        auto ui = static_cast<std::size_t>(i);
        inst_queue_.modified[ui] = false;
        inst_queue_.pending[ui] = false;
        inst_queue_.to_call[ui] = false;
    }

    int num_nodes = counts_.num_nodes;
    node_queue_.num_changed = 0;
    node_queue_.num_to_eval = 0;
    for (int i = 0; i < num_nodes; i++) {
        node_queue_.changed[static_cast<std::size_t>(i)] = false;
        node_queue_.to_eval[static_cast<std::size_t>(i)] = false;
    }

    int num_outputs = counts_.num_outputs;
    for (int i = 0; i < num_outputs; i++) {
        auto ui = static_cast<std::size_t>(i);
        output_queue_.head[ui] = -1;
        output_queue_.current[ui] = Link{};
        output_queue_.last_step[ui] = Link{};
    }
    output_queue_.next_time = 0.0;
    output_queue_.last_time = 0.0;
    output_queue_.num_modified = 0;
    output_queue_.num_pending = 0;
    output_queue_.num_changed = 0;

    if (num_outputs > 0) {
        for (int i = 0; i < num_outputs; i++) {
            auto ui = static_cast<std::size_t>(i);
            output_queue_.modified[ui] = false;
            output_queue_.pending[ui] = false;
            output_queue_.changed[ui] = false;
        }
        if (output_free_lists_set_) {
            purge_free_outputs();
        } else {
            // evtsetup.c:287-293: each output uses its node type's list.
            for (int i = 0; i < num_outputs; i++) {
                const OutputInfo& info = output_list_[static_cast<std::size_t>(i)];
                output_queue_.free_list[static_cast<std::size_t>(i)] =
                    node_list_[static_cast<std::size_t>(info.node_index)].udn_index;
            }
            output_free_lists_set_ = true;
        }
    }
}

// Evt_purge_free_outputs (evtsetup.c:299-314)
void EventKernel::purge_free_outputs() {
    for (int& head : udn_free_list_) head = -1;
}

// EVTsetup_data (evtsetup.c:326-470)
void EventKernel::setup_data() {
    Job job;
    job.node = std::make_unique<NodeData>();
    job.state = std::make_unique<StateData>();
    job.msg = std::make_unique<MsgData>();
    job.statistics = std::make_unique<Statistics>();

    auto num_nodes = static_cast<std::size_t>(counts_.num_nodes);
    NodeData& nd = *job.node;
    nd.head.assign(num_nodes, -1);
    nd.tail.assign(num_nodes, Link{});
    nd.last_step.assign(num_nodes, Link{});
    nd.free.assign(num_nodes, -1);
    nd.modified_index.assign(num_nodes, 0);
    nd.modified.assign(num_nodes, false);
    nd.rhs.assign(num_nodes, NodeRec{});
    nd.rhsold.assign(num_nodes, NodeRec{});
    nd.total_load.assign(num_nodes, 0.0);

    // evtsetup.c:389-426
    for (std::size_t i = 0; i < num_nodes; i++) {
        NodeRec& rhs = nd.rhs[i];
        NodeRec& rhsold = nd.rhsold[i];
        const NodeInfo& node_info = node_list_[i];
        const NodeType& type = types_.type(node_info.udn_index);
        int num_outputs = node_info.num_outputs;
        bool invert = node_info.invert;

        rhs.step = 0.0;
        rhsold.step = 0.0;
        if (num_outputs > 1) {
            rhs.output_value.assign(static_cast<std::size_t>(num_outputs), EventValue{});
            rhsold.output_value.assign(static_cast<std::size_t>(num_outputs), EventValue{});
            for (int j = 0; j < num_outputs; j++) {
                type.initialize(rhs.output_value[static_cast<std::size_t>(j)]);
                type.initialize(rhsold.output_value[static_cast<std::size_t>(j)]);
            }
        }
        type.initialize(rhs.node_value);
        type.initialize(rhsold.node_value);
        if (invert) {
            type.initialize(rhs.inverted_value);
            type.initialize(rhsold.inverted_value);
        }
        nd.total_load[i] = 0.0;
    }

    // evtsetup.c:431-446
    auto num_insts = static_cast<std::size_t>(counts_.num_insts);
    StateData& sd = *job.state;
    sd.head.assign(num_insts, -1);
    sd.tail.assign(num_insts, Link{});
    sd.last_step.assign(num_insts, Link{});
    sd.free.assign(num_insts, -1);
    sd.modified_index.assign(num_insts, 0);
    sd.modified.assign(num_insts, false);
    sd.total_size.assign(num_insts, 0);
    sd.desc.assign(num_insts, {});

    // evtsetup.c:451-464
    auto num_ports = static_cast<std::size_t>(counts_.num_ports);
    MsgData& md = *job.msg;
    md.head.assign(num_ports, -1);
    md.tail.assign(num_ports, Link{});
    md.last_step.assign(num_ports, Link{});
    md.free.assign(num_ports, -1);
    md.modified_index.assign(num_ports, 0);
    md.modified.assign(num_ports, false);

    data_node_ = job.node.get();
    data_state_ = job.state.get();
    data_msg_ = job.msg.get();
    data_stats_ = job.statistics.get();
    jobs_.push_back(std::move(job));
}

// EVTsetup_jobs (evtsetup.c:482-517): the job record was appended with its
// data by setup_data; this names it.
void EventKernel::setup_jobs(std::string_view job_name) {
    jobs_.back().name = std::string(job_name);
}

// EVTsetup_load_ptrs (evtsetup.c:529-632)
void EventKernel::setup_load_ptrs() {
    int num_insts = counts_.num_insts;
    for (int i = 0; i < num_insts; i++) {
        MifInstance& fast = *inst_list_[static_cast<std::size_t>(i)];
        fast.initialized = false;
        int num_conn = fast.num_conn();
        for (int j = 0; j < num_conn; j++) {
            MifConnData& conn = fast.conn[static_cast<std::size_t>(j)];
            if (conn.is_null) continue;
            int num_port = conn.size;
            for (int k = 0; k < num_port; k++) {
                MifPortData& port = conn.port[static_cast<std::size_t>(k)];
                if (port.is_null) continue;
                if (!is_event_port_type(port.type)) continue;
                auto node_index = static_cast<std::size_t>(port.evt_data.node_index);
                if (conn.is_input) {
                    if (port.invert)
                        port.input_pvalue = &data_node_->rhsold[node_index].inverted_value;
                    else
                        port.input_pvalue = &data_node_->rhsold[node_index].node_value;
                }
                if (conn.is_output) {
                    int num_outputs = node_list_[node_index].num_outputs;
                    if (num_outputs <= 1) {
                        port.output_pvalue = &data_node_->rhs[node_index].node_value;
                    } else {
                        auto output_subindex = static_cast<std::size_t>(port.evt_data.output_subindex);
                        port.output_pvalue = &data_node_->rhs[node_index].output_value[output_subindex];
                    }
                }
            }
        }
    }
}

// =============================================================== evtop.c

// EVTop first-call marking (evtop.c:103-113)
void EventKernel::op_mark_first_call() {
    int num_insts = counts_.num_insts;
    for (int i = 0; i < num_insts; i++) {
        inst_queue_.to_call[static_cast<std::size_t>(i)] = true;
        inst_queue_.to_call_index[static_cast<std::size_t>(i)] = i;
    }
    inst_queue_.num_to_call = num_insts;
}

// EVTop_save (evtop.c:211-278)
void EventKernel::op_save(bool op, double step) {
    NodeData& nd = *data_node_;
    int num_nodes = counts_.num_nodes;
    for (int i = 0; i < num_nodes; i++) {
        auto ui = static_cast<std::size_t>(i);
        if (nd.head[ui] < 0) {
            // evtop.c:243-250
            node_copy_alloc(i, nd.rhsold[ui], nd.head[ui]);
            nd.arena[static_cast<std::size_t>(nd.head[ui])].op = op;
            nd.arena[static_cast<std::size_t>(nd.head[ui])].step = step;
        } else {
            // evtop.c:255-262: locate the end of the list.
            Link here{};
            for (;;) {
                int item = node_link(i, here);
                if (nd.arena[static_cast<std::size_t>(item)].next >= 0)
                    here = Link{item};
                else
                    break;
            }
            // evtop.c:265: EVTnode_compare (evtop.c:294-319) compares the
            // resolved node values only.
            int last = node_link(i, here);
            bool equal = node_type(i).compare(nd.rhsold[ui].node_value,
                                              nd.arena[static_cast<std::size_t>(last)].node_value);
            // evtop.c:268-274
            if (!equal) {
                here = Link{last};
                node_copy_alloc(i, nd.rhsold[ui], node_link(i, here));
                int added = node_link(i, here);
                nd.arena[static_cast<std::size_t>(added)].op = op;
                nd.arena[static_cast<std::size_t>(added)].step = step;
            }
        }
    }
}

// ========================================================= evtnode_copy.c

// EVTnode_copy into an existing structure (evtnode_copy.c:141-157).
void EventKernel::node_copy(int node_index, const NodeRec& from, NodeRec& here) {
    const NodeInfo& info = node_list_[static_cast<std::size_t>(node_index)];
    const NodeType& type = types_.type(info.udn_index);
    int num_outputs = info.num_outputs;
    bool invert = info.invert;

    here.op = from.op;
    here.step = from.step;
    if (num_outputs > 1) {
        for (int i = 0; i < num_outputs; i++)
            type.copy(from.output_value[static_cast<std::size_t>(i)],
                      here.output_value[static_cast<std::size_t>(i)]);
    }
    type.copy(from.node_value, here.node_value);
    if (invert) type.copy(from.inverted_value, here.inverted_value);
}

// EVTnode_copy (evtnode_copy.c:68-158): `to` is the link to copy into; an
// empty link takes a structure from the node's free list or a new one.
void EventKernel::node_copy_alloc(int node_index, const NodeRec& from, int& to) {
    NodeData& nd = *data_node_;
    const NodeInfo& info = node_list_[static_cast<std::size_t>(node_index)];
    int here = to;
    if (here < 0) {
        // evtnode_copy.c:105-138
        here = nd.free[static_cast<std::size_t>(node_index)];
        if (here >= 0) {
            to = here;
            nd.free[static_cast<std::size_t>(node_index)] = nd.arena[static_cast<std::size_t>(here)].next;
            nd.arena[static_cast<std::size_t>(here)].next = -1;
        } else {
            nd.arena.emplace_back();
            here = static_cast<int>(nd.arena.size()) - 1;
            to = here;
            NodeRec& rec = nd.arena.back();
            if (info.num_outputs > 1)
                rec.output_value.assign(static_cast<std::size_t>(info.num_outputs), EventValue{});
            rec.node_value = EventValue{};
            if (info.invert) rec.inverted_value = EventValue{};
        }
    }
    node_copy(node_index, from, nd.arena[static_cast<std::size_t>(here)]);
}

// ============================================================= evtiter.c

// EVTiter (evtiter.c:84-296)
int EventKernel::iterate() {
    NodeData& nd = *data_node_;
    std::vector<NodeRec>& rhs = nd.rhs;
    std::vector<NodeRec>& rhsold = nd.rhsold;

    if (trace_) trace_->iter_begin(*this);

    int passes;
    for (passes = 0; passes < limits_.max_event_passes; passes++) {
        if (trace_) trace_->iter_pass(*this, passes);

        // evtiter.c:150-168: nodes to evaluate from the changed outputs.
        int num_changed = output_queue_.num_changed;
        for (int i = 0; i < num_changed; i++) {
            int output_index = output_queue_.changed_index[static_cast<std::size_t>(i)];
            int node_index = output_list_[static_cast<std::size_t>(output_index)].node_index;
            if (!node_queue_.to_eval[static_cast<std::size_t>(node_index)]) {
                node_queue_.to_eval[static_cast<std::size_t>(node_index)] = true;
                node_queue_.to_eval_index[static_cast<std::size_t>((node_queue_.num_to_eval)++)] =
                    node_index;
            }
            output_queue_.changed[static_cast<std::size_t>(output_index)] = false;
        }
        output_queue_.num_changed = 0;

        // evtiter.c:176-250
        int num_to_eval = node_queue_.num_to_eval;
        for (int i = 0; i < num_to_eval; i++) {
            int node_index = node_queue_.to_eval_index[static_cast<std::size_t>(i)];
            auto un = static_cast<std::size_t>(node_index);
            const NodeInfo& node_info = node_list_[un];
            const NodeType& type = types_.type(node_info.udn_index);
            int num_outputs = node_info.num_outputs;

            bool equal;
            if (num_outputs > 1) {
                // evtiter.c:186-200
                std::vector<const EventValue*> drivers(static_cast<std::size_t>(num_outputs));
                for (int k = 0; k < num_outputs; k++)
                    drivers[static_cast<std::size_t>(k)] = &rhs[un].output_value[static_cast<std::size_t>(k)];
                type.resolve(num_outputs, drivers.data(), rhs[un].node_value);
                equal = type.compare(rhs[un].node_value, rhsold[un].node_value);
                if (!equal) type.copy(rhs[un].node_value, rhsold[un].node_value);
            } else {
                // evtiter.c:203-204
                equal = false;
            }

            // evtiter.c:209-227
            if (!equal) {
                if (node_info.invert) {
                    type.copy(rhsold[un].node_value, rhsold[un].inverted_value);
                    type.invert(rhsold[un].inverted_value);
                }
                for (int inst_index : node_info.inst_list) {
                    if (!inst_queue_.to_call[static_cast<std::size_t>(inst_index)]) {
                        inst_queue_.to_call[static_cast<std::size_t>(inst_index)] = true;
                        inst_queue_.to_call_index[static_cast<std::size_t>((inst_queue_.num_to_call)++)] =
                            inst_index;
                    }
                }
            }

            if (trace_) trace_->node_eval(*this, node_index, equal);

            // evtiter.c:233-244: every evaluation in transient appends a
            // history entry, even without a value change.
            if (mif_.circuit.anal_type == Analysis::Tran) {
                int node = node_link(node_index, nd.tail[un]);
                if (node < 0) missing_list_entry("EVTiter");
                nd.tail[un] = Link{node};
                node_copy_alloc(node_index, rhsold[un], nd.arena[static_cast<std::size_t>(node)].next);
                int added = nd.arena[static_cast<std::size_t>(node)].next;
                nd.arena[static_cast<std::size_t>(added)].step = mif_.circuit.evt_step;
                if (!nd.modified[un]) {
                    nd.modified[un] = true;
                    nd.modified_index[static_cast<std::size_t>((nd.num_modified)++)] = node_index;
                }
            }

            node_queue_.to_eval[un] = false;
        }
        node_queue_.num_to_eval = 0;

        // evtiter.c:255-261
        int num_to_call = inst_queue_.num_to_call;
        for (int i = 0; i < num_to_call; i++) {
            int inst_index = inst_queue_.to_call_index[static_cast<std::size_t>(i)];
            inst_queue_.to_call[static_cast<std::size_t>(inst_index)] = false;
            load(*inst_list_[static_cast<std::size_t>(inst_index)]);
        }
        inst_queue_.num_to_call = 0;

        // evtiter.c:265-266
        if (mif_.circuit.anal_type == Analysis::Dc) (data_stats_->op_event_passes)++;

        // evtiter.c:270-271
        if (output_queue_.num_changed == 0) {
            if (trace_) trace_->iter_end(*this, passes + 1, 0);
            return 0;
        }
    }

    // evtiter.c:278-294: report the outputs still changing.
    for (int i = 0; i < output_queue_.num_changed; i++) {
        int output_index = output_queue_.changed_index[static_cast<std::size_t>(i)];
        const PortInfo& port =
            port_list_[static_cast<std::size_t>(output_list_[static_cast<std::size_t>(output_index)].port_index)];
        char buf[512];
        std::snprintf(buf, sizeof buf, "\n    Instance: %s\n    Connection: %s\n    Port: %d",
                      port.inst_name.c_str(), port.conn_name.c_str(), port.port_num);
        // ENHreport_conv_prob(ENH_EVENT_NODE, ...) prints to stdout
        // (xspice/enh/enh.c:96-97).
        add_diagnostic(false, "\nWARNING: Convergence problems at node (" + port.node_name +
                                  ").  " + buf + "\n");
    }
    // SPfrontEnd->IFerrorf(ERR_WARNING, ...) (frontend/outitf.c:1474-1493).
    add_diagnostic(true, "Warning: Too many iteration passes in event-driven circuits\n");
    if (trace_) trace_->iter_end(*this, passes, kErrIterLim);
    return kErrIterLim;
}

// ============================================================= evtload.c

// EVTload_with_event (evtload.c:93-324)
int EventKernel::load(MifInstance& inst, CallType type) {
    NodeData& nd = *data_node_;

    // evtload.c:122-156
    MifCircuitData cm;
    cm.init = !inst.initialized;
    cm.anal_init = false;
    cm.anal_type = mif_.circuit.anal_type;
    if (mif_.circuit.anal_type == Analysis::Tran) {
        cm.time = mif_.circuit.evt_step;
        if (type == CallType::StepPending) {
            cm.t[0] = host_.time;
            cm.t[1] = host_.time - host_.delta_old[0];
        } else {
            cm.t[0] = host_.time + host_.delta;
            cm.t[1] = host_.time;
        }
        if (cm.t[1] < 0.0) cm.t[1] = 0.0;
    } else {
        cm.time = 0.0;
        cm.t[0] = cm.t[1] = 0.0;
    }
    if (type == CallType::StepPending && inst.irreversible)
        cm.call_type = CallType::StepPending;
    else
        cm.call_type = CallType::EventDriven;
    cm.temperature = host_.temp - 273.15;

    // evtload.c:160-167
    mif_.instance = &inst;
    mif_.circuit.call_type = CallType::EventDriven;
    mif_.circuit.init = !inst.initialized;

    // evtload.c:174-176
    if ((mif_.circuit.anal_type == Analysis::Tran) && inst.initialized && inst.inst_index >= 0)
        create_state(inst.inst_index);

    // evtload.c:182-232
    int num_conn = inst.num_conn();
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        int num_port = conn.size;
        for (int j = 0; j < num_port; j++) {
            MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            if (is_event_port_type(port.type)) {
                port.has_msg = false;
                port.msg.clear();
                port.load = 0.0;
                port.total_load = nd.total_load[static_cast<std::size_t>(port.evt_data.node_index)];
                if (conn.is_output) {
                    port.changed = true;
                    if (mif_.circuit.anal_type == Analysis::Tran) {
                        if (port.next_event < 0) port.next_event = get_output_event(port);
                        port.output_pvalue = &output_events_[static_cast<std::size_t>(port.next_event)].value;
                    }
                }
            } else {
                // evtload.c:224-228: analog inputs keep the value of the
                // last MIFload, except during INITJCT.
                if (host_.mode & ckt_mode::kInitJct) port.input_rvalue = 0.0;
            }
        }
    }

    // evtload.c:249-257
    if (trace_) trace_->inst_call(*this, inst, type, cm);
    {
        CallContext ctx(*this, inst, cm);
        inst.model->call(ctx);
    }
    if (mif_.errmsg && mif_.errmsg[0] && options_.noisy_xspice) {
        add_diagnostic(true, "XSPICE instance " + inst.name + ": " + mif_.errmsg);
        mif_.errmsg = nullptr;
    }

    // evtload.c:267-311
    num_conn = inst.num_conn();
    for (int i = 0; i < num_conn; i++) {
        MifConnData& conn = inst.conn[static_cast<std::size_t>(i)];
        if (conn.is_null) continue;
        int num_port = conn.size;
        for (int j = 0; j < num_port; j++) {
            MifPortData& port = conn.port[static_cast<std::size_t>(j)];
            if (port.is_null) continue;
            if (port.has_msg) add_msg(port.evt_data.port_index, port.msg);
            if (!inst.initialized)
                nd.total_load[static_cast<std::size_t>(port.evt_data.node_index)] += port.load;
            if (!conn.is_output) continue;
            if (!is_event_port_type(port.type)) continue;
            if (port.changed) load_process_output(port);
            if (mif_.circuit.anal_type == Analysis::Tran) port.output_pvalue = nullptr;
        }
    }

    // evtload.c:315-318
    if (mif_.circuit.anal_type == Analysis::Dc)
        (data_stats_->op_load_calls)++;
    else if (mif_.circuit.anal_type == Analysis::Tran)
        (data_stats_->tran_load_calls)++;

    inst.initialized = true;
    return kOk;
}

// EVTcreate_state (evtload.c:338-390)
void EventKernel::create_state(int inst_index) {
    StateData& sd = *data_state_;
    auto ui = static_cast<std::size_t>(inst_index);
    if (sd.desc[ui].empty()) return;

    auto total_size = static_cast<std::size_t>(sd.total_size[ui]);

    int new_state;
    if (sd.free[ui] >= 0) {
        new_state = sd.free[ui];
        sd.free[ui] = sd.arena[static_cast<std::size_t>(new_state)].next;
        sd.arena[static_cast<std::size_t>(new_state)].next = -1;
    } else {
        sd.arena.emplace_back();
        new_state = static_cast<int>(sd.arena.size()) - 1;
        sd.arena.back().block.assign(total_size, 0);
    }

    // evtload.c:376-379
    int prev_state = state_link(inst_index, sd.tail[ui]);
    StateRec& prev = sd.arena[static_cast<std::size_t>(prev_state)];
    StateRec& next = sd.arena[static_cast<std::size_t>(new_state)];
    prev.next = new_state;
    next.prev = prev_state;
    sd.tail[ui] = Link{prev_state};

    // evtload.c:382-383
    if (next.block.size() < total_size) next.block.resize(total_size, 0);
    std::copy_n(prev.block.begin(), std::min(total_size, prev.block.size()), next.block.begin());
    next.step = mif_.circuit.evt_step;

    if (!sd.modified[ui]) {
        sd.modified[ui] = true;
        sd.modified_index[static_cast<std::size_t>((sd.num_modified)++)] = inst_index;
    }
}

// EVTget_output_event (evtload.c:399-428)
int EventKernel::get_output_event(const MifPortData& port) {
    int udn = output_queue_.free_list[static_cast<std::size_t>(port.evt_data.output_index)];
    int& free_list = udn_free_list_[static_cast<std::size_t>(udn)];
    int event;
    if (free_list >= 0) {
        event = free_list;
        free_list = output_events_[static_cast<std::size_t>(event)].next;
    } else {
        output_events_.emplace_back();
        event = static_cast<int>(output_events_.size()) - 1;
        output_events_.back().next = -1;
    }
    return event;
}

// EVTadd_msg (evtload.c:440-490)
void EventKernel::add_msg(int port_index, const std::string& msg_text) {
    MsgData& md = *data_msg_;
    auto up = static_cast<std::size_t>(port_index);
    Link msg_ptr = md.tail[up];
    if (msg_link(port_index, msg_ptr) >= 0) {
        msg_ptr = Link{msg_link(port_index, msg_ptr)};
        md.tail[up] = msg_ptr;
    }
    if (md.free[up] >= 0) {
        msg_link(port_index, msg_ptr) = md.free[up];
        md.free[up] = md.arena[static_cast<std::size_t>(md.free[up])].next;
        md.arena[static_cast<std::size_t>(msg_link(port_index, msg_ptr))].text.clear();
    } else {
        md.arena.emplace_back();
        msg_link(port_index, msg_ptr) = static_cast<int>(md.arena.size()) - 1;
    }
    MsgRec& msg = md.arena[static_cast<std::size_t>(msg_link(port_index, msg_ptr))];
    msg.next = -1;
    if ((host_.mode & ckt_mode::kDcOp) == ckt_mode::kDcOp)
        msg.op = true;
    else
        msg.step = mif_.circuit.evt_step;
    msg.text = msg_text;
    msg.port_index = port_index;
    if (mif_.circuit.anal_type == Analysis::Tran) {
        if (!md.modified[up]) {
            md.modified[up] = true;
            md.modified_index[static_cast<std::size_t>((md.num_modified)++)] = port_index;
        }
    }
}

// EVTprocess_output of evtload.c (548-658)
void EventKernel::load_process_output(MifPortData& port) {
    NodeData& nd = *data_node_;
    int output_index = port.evt_data.output_index;
    int node_index = output_list_[static_cast<std::size_t>(output_index)].node_index;
    auto un = static_cast<std::size_t>(node_index);
    int udn_index = node_list_[un].udn_index;
    const NodeType& type = types_.type(udn_index);
    bool invert = port.invert;

    if (mif_.circuit.anal_type == Analysis::Tran) {
        // evtload.c:583-605
        double delay = port.delay;
        if (delay < 0.0) {
            char buf[512];
            std::snprintf(buf, sizeof buf, "  Instance: %s\n  Node: %s\n  Time: %f \n",
                          mif_.instance ? mif_.instance->name.c_str() : "",
                          node_list_[un].name.c_str(), host_.time);
            add_diagnostic(false, std::string("\nERROR - Output delay < 0 not allowed - output ignored!\n") + buf);
            return;
        }
        int output_event = port.next_event;
        port.next_event = -1;
        if (invert) type.invert(output_events_[static_cast<std::size_t>(output_event)].value);
        queue_output(output_index, udn_index, output_event, mif_.circuit.evt_step,
                     mif_.circuit.evt_step + delay, delay, "output");
        return;
    }

    // evtload.c:611-655: not transient, process immediately.
    std::vector<NodeRec>& rhs = nd.rhs;
    std::vector<NodeRec>& rhsold = nd.rhsold;
    int num_outputs = node_list_[un].num_outputs;
    bool equal;
    if (num_outputs > 1) {
        auto sub = static_cast<std::size_t>(output_list_[static_cast<std::size_t>(output_index)].output_subindex);
        if (invert) type.invert(rhs[un].output_value[sub]);
        equal = type.compare(rhs[un].output_value[sub], rhsold[un].output_value[sub]);
        if (!equal) type.copy(rhs[un].output_value[sub], rhsold[un].output_value[sub]);
    } else {
        if (invert) type.invert(rhs[un].node_value);
        equal = type.compare(rhs[un].node_value, rhsold[un].node_value);
        if (!equal) type.copy(rhs[un].node_value, rhsold[un].node_value);
    }
    if (!equal) {
        if (!output_queue_.changed[static_cast<std::size_t>(output_index)]) {
            output_queue_.changed[static_cast<std::size_t>(output_index)] = true;
            output_queue_.changed_index[static_cast<std::size_t>((output_queue_.num_changed)++)] =
                output_index;
        }
    }
    if (trace_) trace_->dc_output(*this, output_index, equal);
}

// =========================================================== cm services

// cm_event_alloc (cmevt.c:63-139)
void EventKernel::event_alloc(MifInstance& here, int tag, int bytes) {
    if (here.initialized) {
        mif_.errmsg = "ERROR - cm_event_alloc() - Cannot alloc when not initialization pass\n";
        return;
    }
    StateData& sd = *data_state_;
    auto ui = static_cast<std::size_t>(here.inst_index);

    // cmevt.c:101-113
    std::vector<StateDesc>& desc = sd.desc[ui];
    int num_tags = 1;
    for (const StateDesc& d : desc) {
        if (d.tag == tag) {
            mif_.errmsg = "ERROR - cm_event_alloc() - Duplicate tag\n";
            return;
        }
        num_tags++;
    }

    // cmevt.c:117-122
    StateDesc d;
    d.tag = tag;
    d.size = bytes;
    d.offset = sd.total_size[ui];
    desc.push_back(d);
    sd.total_size[ui] += bytes;

    // cmevt.c:125-129
    int state = sd.head[ui];
    if (state < 0) {
        sd.arena.emplace_back();
        state = static_cast<int>(sd.arena.size()) - 1;
        sd.head[ui] = state;
    }

    // cmevt.c:132-138. trealloc leaves the added bytes undefined in C; they
    // are zero here.
    StateRec& rec = sd.arena[static_cast<std::size_t>(state)];
    if (num_tags == 1)
        rec.block.assign(static_cast<std::size_t>(sd.total_size[ui]), 0);
    else
        rec.block.resize(static_cast<std::size_t>(sd.total_size[ui]), 0);
    rec.step = mif_.circuit.evt_step;
}

// cm_event_get_ptr (cmevt.c:157-218)
void* EventKernel::event_get_ptr(MifInstance& here, int tag, int timepoint) {
    if ((!here.initialized) && (timepoint > 0)) {
        mif_.errmsg =
            "ERROR - cm_event_get_ptr() - Cannot get_ptr(tag,1) during initialization pass\n";
        return nullptr;
    }
    StateData& sd = *data_state_;
    auto ui = static_cast<std::size_t>(here.inst_index);

    const StateDesc* found = nullptr;
    for (const StateDesc& d : sd.desc[ui]) {
        if (d.tag == tag) {
            found = &d;
            break;
        }
    }
    if (found == nullptr) {
        mif_.errmsg = "ERROR - cm_event_get_ptr() - Specified tag not found\n";
        return nullptr;
    }

    // cmevt.c:208-213: block 0 is the newest; older requests clamp to the
    // oldest block still linked through prev.
    int state = state_link(here.inst_index, sd.tail[ui]);
    for (int i = 0; i < timepoint; i++)
        if (sd.arena[static_cast<std::size_t>(state)].prev >= 0)
            state = sd.arena[static_cast<std::size_t>(state)].prev;

    return sd.arena[static_cast<std::size_t>(state)].block.data() + found->offset;
}

// cm_event_queue (cmevt.c:231-258)
int EventKernel::event_queue(MifInstance& here, double time) {
    if (time < mif_.circuit.evt_step ||
        (time == mif_.circuit.evt_step && mif_.circuit.call_type == CallType::EventDriven)) {
        mif_.errmsg = "ERROR - cm_event_queue() - Event time cannot be <= current time\n";
        if (trace_) trace_->post_inst(*this, here.inst_index, mif_.circuit.evt_step, time, "rejected");
        return kMifError;
    }
    queue_inst(here.inst_index, mif_.circuit.evt_step, time);
    return kMifOk;
}

// cm_schedule_output (evtload.c:497-536)
bool EventKernel::schedule_output(unsigned conn_index, unsigned port_index, double delay,
                                  const EventValue& value) {
    if (delay < 0 || mif_.circuit.anal_type != Analysis::Tran) return false;
    MifInstance* instance = mif_.instance;
    if (conn_index >= static_cast<unsigned>(instance->num_conn())) return false;
    MifConnData& conn = instance->conn[conn_index];
    if (port_index >= static_cast<unsigned>(conn.size)) return false;
    MifPortData& port = conn.port[port_index];
    if (!is_event_port_type(port.type)) return false;

    int output_event = get_output_event(port);
    const NodeInfo& node_info = node_list_[static_cast<std::size_t>(port.evt_data.node_index)];
    int udn_index = node_info.udn_index;
    const NodeType& type = types_.type(node_info.udn_index);
    type.copy(value, output_events_[static_cast<std::size_t>(output_event)].value);

    if (port.invert) type.invert(output_events_[static_cast<std::size_t>(output_event)].value);
    queue_output(port.evt_data.output_index, udn_index, output_event, mif_.circuit.evt_step,
                 mif_.circuit.evt_step + delay, delay, "schedule");
    return true;
}

// cm_probe_node (cm.c:887-927)
bool EventKernel::probe_node(unsigned conn_index, unsigned port_index, EventValue& value) {
    MifInstance* instance = mif_.instance;
    if (conn_index >= static_cast<unsigned>(instance->num_conn())) return false;
    MifConnData& conn = instance->conn[conn_index];
    if (port_index >= static_cast<unsigned>(conn.size)) return false;
    MifPortData& port = conn.port[port_index];
    if (!is_event_port_type(port.type)) return false;
    const MifEvtData& edata = port.evt_data;
    const NodeInfo& node_info = node_list_[static_cast<std::size_t>(edata.node_index)];
    int num_outputs = node_info.num_outputs;
    if (num_outputs <= 1) return num_outputs == 1;
    const NodeRec& self = data_node_->rhsold[static_cast<std::size_t>(edata.node_index)];

    // cm.c:916-924: replace this port's driver value by the test value and
    // resolve into it.
    std::vector<const EventValue*> drivers(static_cast<std::size_t>(num_outputs));
    for (int k = 0; k < num_outputs; k++)
        drivers[static_cast<std::size_t>(k)] = &self.output_value[static_cast<std::size_t>(k)];
    drivers[static_cast<std::size_t>(edata.output_subindex)] = &value;
    types_.type(node_info.udn_index).resolve(num_outputs, drivers.data(), value);
    return true;
}

// ============================================================ evtqueue.c

// EVTqueue_output (evtqueue.c:82-157)
void EventKernel::queue_output(int output_index, int udn_index, int new_event,
                               double posted_time, double event_time, double delay,
                               const char* delay_source) {
    (void)udn_index;
    auto uo = static_cast<std::size_t>(output_index);
    OutputEvent& ev = output_events_[static_cast<std::size_t>(new_event)];
    ev.event_time = event_time;
    ev.posted_time = posted_time;
    ev.removed = false;

    // evtqueue.c:108-110
    if ((output_queue_.num_pending <= 0) || (event_time < output_queue_.next_time))
        output_queue_.next_time = event_time;

    // evtqueue.c:113-121
    bool splice = false;
    Link here = output_queue_.current[uo];
    while (output_link(output_index, here) >= 0) {
        int item = output_link(output_index, here);
        if (event_time <= output_events_[static_cast<std::size_t>(item)].event_time) {
            splice = true;
            break;
        }
        here = Link{item};
    }

    if (splice) {
        // evtqueue.c:124-137: splice in and mark every later event removed.
        int next = output_link(output_index, here);
        output_link(output_index, here) = new_event;
        ev.next = next;
        while (next >= 0) {
            OutputEvent& later = output_events_[static_cast<std::size_t>(next)];
            if (!later.removed) {
                later.removed = true;
                later.removed_time = posted_time;
            }
            next = later.next;
        }
    } else {
        // evtqueue.c:139-142
        output_link(output_index, here) = new_event;
        ev.next = -1;
    }

    // evtqueue.c:145-156
    if (!output_queue_.modified[uo]) {
        output_queue_.modified[uo] = true;
        output_queue_.modified_index[static_cast<std::size_t>((output_queue_.num_modified)++)] =
            output_index;
    }
    if (!output_queue_.pending[uo]) {
        output_queue_.pending[uo] = true;
        output_queue_.pending_index[static_cast<std::size_t>((output_queue_.num_pending)++)] =
            output_index;
    }
    if (trace_)
        trace_->post_output(*this, output_index, new_event, posted_time, event_time, splice, delay,
                            delay_source);
}

// EVTqueue_inst (evtqueue.c:176-251)
void EventKernel::queue_inst(int inst_index, double posted_time, double event_time) {
    auto ui = static_cast<std::size_t>(inst_index);

    // evtqueue.c:195-197
    if ((inst_queue_.num_pending <= 0) || (event_time < inst_queue_.next_time))
        inst_queue_.next_time = event_time;

    // evtqueue.c:200-212
    bool splice = false;
    Link here = inst_queue_.current[ui];
    while (inst_link(inst_index, here) >= 0) {
        int item = inst_link(inst_index, here);
        if (event_time == inst_events_[static_cast<std::size_t>(item)].event_time) {
            if (trace_) trace_->post_inst(*this, inst_index, posted_time, event_time, "duplicate");
            return;
        } else if (event_time < inst_events_[static_cast<std::size_t>(item)].event_time) {
            splice = true;
            break;
        }
        here = Link{item};
    }

    // evtqueue.c:215-223
    int new_event;
    if (inst_queue_.free[ui] >= 0) {
        new_event = inst_queue_.free[ui];
        inst_queue_.free[ui] = inst_events_[static_cast<std::size_t>(new_event)].next;
    } else {
        inst_events_.emplace_back();
        new_event = static_cast<int>(inst_events_.size()) - 1;
    }
    InstEvent& ev = inst_events_[static_cast<std::size_t>(new_event)];
    ev.event_time = event_time;
    ev.posted_time = posted_time;

    // evtqueue.c:226-236
    if (splice) {
        int next = inst_link(inst_index, here);
        inst_link(inst_index, here) = new_event;
        ev.next = next;
    } else {
        inst_link(inst_index, here) = new_event;
        ev.next = -1;
    }

    // evtqueue.c:239-250
    if (!inst_queue_.modified[ui]) {
        inst_queue_.modified[ui] = true;
        inst_queue_.modified_index[static_cast<std::size_t>((inst_queue_.num_modified)++)] = inst_index;
    }
    if (!inst_queue_.pending[ui]) {
        inst_queue_.pending[ui] = true;
        inst_queue_.pending_index[static_cast<std::size_t>((inst_queue_.num_pending)++)] = inst_index;
    }
    if (trace_) trace_->post_inst(*this, inst_index, posted_time, event_time, "queued");
}

// ======================================================== evtnext_time.c

// EVTnext_time (evtnext_time.c:60-90)
double EventKernel::next_time() const {
    double next_time = 1e30;
    if (inst_queue_.num_pending)
        if (inst_queue_.next_time < next_time) next_time = inst_queue_.next_time;
    if (output_queue_.num_pending)
        if (output_queue_.next_time < next_time) next_time = output_queue_.next_time;
    return next_time;
}

// ============================================================ evtdeque.c

// EVTdequeue (evtdeque.c:71-84)
void EventKernel::dequeue(double time) {
    if (trace_) trace_->dequeue(*this, time);
    dequeue_output(time);
    dequeue_inst(time);
}

// EVTdequeue_output (evtdeque.c:94-183)
void EventKernel::dequeue_output(double time) {
    if (output_queue_.num_pending == 0) return;
    if (output_queue_.next_time != time) return;

    int num_pending = output_queue_.num_pending;
    for (int i = 0; i < num_pending; i++) {
        int index = output_queue_.pending_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(index);
        int output = output_link(index, output_queue_.current[ui]);
        if (output < 0 || output_events_[static_cast<std::size_t>(output)].event_time != time) continue;

        deque_process_output(index, output_events_[static_cast<std::size_t>(output)].value);

        // evtdeque.c:143-151: advance current past removed events.
        Link output_ptr{output};
        output = output_events_[static_cast<std::size_t>(output)].next;
        while (output >= 0) {
            if (!output_events_[static_cast<std::size_t>(output)].removed) break;
            output_ptr = Link{output};
            output = output_events_[static_cast<std::size_t>(output)].next;
        }
        output_queue_.current[ui] = output_ptr;

        if (!output_queue_.modified[ui]) {
            output_queue_.modified[ui] = true;
            output_queue_.modified_index[static_cast<std::size_t>((output_queue_.num_modified)++)] = index;
        }
    }

    // evtdeque.c:162-180: compact the pending list and update next_time.
    double next_time = 1e30;
    int j = 0;
    for (int i = 0; i < num_pending; i++) {
        int output_index = output_queue_.pending_index[static_cast<std::size_t>(i)];
        int output = output_link(output_index, output_queue_.current[static_cast<std::size_t>(output_index)]);
        if (output < 0) {
            output_queue_.pending[static_cast<std::size_t>(output_index)] = false;
            (output_queue_.num_pending)--;
        } else {
            output_queue_.pending_index[static_cast<std::size_t>(j)] =
                output_queue_.pending_index[static_cast<std::size_t>(i)];
            j++;
            double event_time = output_events_[static_cast<std::size_t>(output)].event_time;
            if (event_time < next_time) next_time = event_time;
        }
    }
    output_queue_.next_time = next_time;
}

// EVTdequeue_inst (evtdeque.c:195-280)
void EventKernel::dequeue_inst(double time) {
    if (inst_queue_.num_pending == 0) return;
    if (inst_queue_.next_time != time) return;

    int num_pending = inst_queue_.num_pending;
    for (int i = 0; i < num_pending; i++) {
        int index = inst_queue_.pending_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(index);
        int inst = inst_link(index, inst_queue_.current[ui]);
        if (inst < 0 || inst_events_[static_cast<std::size_t>(inst)].event_time != time) continue;

        if (!inst_queue_.to_call[ui]) {
            inst_queue_.to_call[ui] = true;
            inst_queue_.to_call_index[static_cast<std::size_t>((inst_queue_.num_to_call)++)] = index;
        }
        if (trace_) trace_->deq_inst(*this, index);

        inst_queue_.current[ui] = Link{inst};

        if (!inst_queue_.modified[ui]) {
            inst_queue_.modified[ui] = true;
            inst_queue_.modified_index[static_cast<std::size_t>((inst_queue_.num_modified)++)] = index;
        }
    }

    // evtdeque.c:258-276
    double next_time = 1e30;
    int j = 0;
    for (int i = 0; i < num_pending; i++) {
        int inst_index = inst_queue_.pending_index[static_cast<std::size_t>(i)];
        int inst = inst_link(inst_index, inst_queue_.current[static_cast<std::size_t>(inst_index)]);
        if (inst < 0) {
            inst_queue_.pending[static_cast<std::size_t>(inst_index)] = false;
            (inst_queue_.num_pending)--;
        } else {
            inst_queue_.pending_index[static_cast<std::size_t>(j)] =
                inst_queue_.pending_index[static_cast<std::size_t>(i)];
            j++;
            double event_time = inst_events_[static_cast<std::size_t>(inst)].event_time;
            if (event_time < next_time) next_time = event_time;
        }
    }
    inst_queue_.next_time = next_time;
}

// EVTprocess_output of evtdeque.c (292-363)
void EventKernel::deque_process_output(int output_index, const EventValue& value) {
    NodeData& nd = *data_node_;
    int node_index = output_list_[static_cast<std::size_t>(output_index)].node_index;
    auto un = static_cast<std::size_t>(node_index);
    int num_outputs = node_list_[un].num_outputs;
    const NodeType& type = types_.type(node_list_[un].udn_index);
    std::vector<NodeRec>& rhs = nd.rhs;
    std::vector<NodeRec>& rhsold = nd.rhsold;

    bool equal;
    if (num_outputs > 1) {
        auto sub = static_cast<std::size_t>(output_list_[static_cast<std::size_t>(output_index)].output_subindex);
        equal = type.compare(value, rhsold[un].output_value[sub]);
        if (!equal) {
            type.copy(value, rhs[un].output_value[sub]);
            type.copy(value, rhsold[un].output_value[sub]);
        }
    } else {
        equal = type.compare(value, rhsold[un].node_value);
        if (!equal) {
            type.copy(value, rhs[un].node_value);
            type.copy(value, rhsold[un].node_value);
        }
    }
    if (!equal) {
        if (!output_queue_.changed[static_cast<std::size_t>(output_index)]) {
            output_queue_.changed[static_cast<std::size_t>(output_index)] = true;
            output_queue_.changed_index[static_cast<std::size_t>((output_queue_.num_changed)++)] =
                output_index;
        }
    }
    if (trace_) trace_->deq_output(*this, output_index, value, equal);
}

// ===================================================== evtcall_hybrids.c

// EVTcall_hybrids (evtcall_hybrids.c:62-86)
//
// The loop stops after a hybrid that leaves g_mif_info.breakpoint.current
// before CKTtime (evtcall_hybrids.c:79-83): an instance that rejected the
// time step. neospice applies the stop only while the job is a transient
// (plan decision D3, a reference defect). Outside transient only DCtran and
// OPtran raise breakpoint.current (dctran.c:279,692; optran.c:400,680), so in
// ngspice 47 the test compares the process's leftover breakpoint with the
// CKTtime a `.dc` sweep left (dctrcurv.c:369-378): every hybrid after the
// first is skipped, depending on what ran earlier in the process
// (docs/evidence/mixed-signal/phase6-defects/README.md). A transient's own
// operating point runs at CKTtime = 0 (dctran.c:193), where the test never
// fires, so the transient keeps ngspice 47's loop exactly.
void EventKernel::call_hybrids() {
    int num_hybrids = counts_.num_hybrids;
    const bool transient = !jobs_.empty() && jobs_.back().name == "tran";
    int i;
    for (i = 0; i < num_hybrids; i++) {
        load(*hybrids_[static_cast<std::size_t>(i)], CallType::StepPending);
        if (transient && mif_.breakpoint.current < host_.time) {
            // An XSPICE instance rejected the time-step.
            break;
        }
    }
    if (trace_)
        trace_->hybrids(*this, (i < num_hybrids) ? i + 1 : num_hybrids, num_hybrids,
                        (i < num_hybrids) ? hybrids_[static_cast<std::size_t>(i)] : nullptr);
}

// cm_irreversible (xspice/cm/cm.c:749-829): sets the instance's place and
// moves it in, or adds it to, the hybrids table, which holds the hybrids
// first and then the irreversible instances by falling place.
//
// Two instances with one place, the default of d_cosim, are a reference
// defect: cm.c:819-821 warns and goes on without moving the entry, so the new
// instance overwrites the first one and the last table entry is never set.
// Here the new instance goes behind the other one.
void EventKernel::irreversible(MifInstance& here, unsigned place) {
    if (!mif_.circuit.init) {
        add_diagnostic(true, here.name + ": Ignoring call to cm_irreversible(): not in INIT\n");
        return;
    }
    if (here.irreversible != 0 || place == 0) {
        if (here.irreversible != place)
            add_diagnostic(true, here.name + ": Ignoring new value " + std::to_string(place) +
                                     " in cm_irreversible()\n");
        return;
    }
    here.irreversible = place;
    // A hybrid goes in front of an instance with the same place.
    const auto old = std::find(hybrids_.begin(), hybrids_.end(), &here);
    const bool hybrid = old != hybrids_.end();
    if (hybrid) hybrids_.erase(old);
    auto at = hybrids_.end();
    while (at != hybrids_.begin()) {
        const unsigned value = (*(at - 1))->irreversible;
        if (value == place)
            add_diagnostic(true, "Warning: Duplicate value " + std::to_string(place) +
                                     " in cm_irreversible() for instance " + here.name + ".\n");
        if (value == 0 || value > place || (value == place && !hybrid)) break;
        --at;
    }
    hybrids_.insert(at, &here);
    counts_.num_hybrids = static_cast<int>(hybrids_.size());
}

// =========================================================== evtbackup.c

// EVTbackup (evtbackup.c:92-116)
void EventKernel::backup(double new_time) {
    if (trace_) trace_->backup(*this, new_time);
    backup_node_data(new_time);
    backup_state_data(new_time);
    backup_msg_data(new_time);
    backup_inst_queue(new_time);
    backup_output_queue(new_time);
    (data_stats_->tran_time_backups)++;
}

// EVTbackup_node_data (evtbackup.c:128-210)
void EventKernel::backup_node_data(double new_time) {
    NodeData& nd = *data_node_;
    int num_modified = nd.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int node_index = nd.modified_index[static_cast<std::size_t>(i)];
        auto un = static_cast<std::size_t>(node_index);

        // evtbackup.c:162-184
        Link node_ptr = nd.last_step[un];
        int node = node_link(node_index, node_ptr);
        if (node < 0) missing_list_entry("EVTbackup_node_data");
        for (;;) {
            int next = nd.arena[static_cast<std::size_t>(node)].next;
            if ((next < 0) || (nd.arena[static_cast<std::size_t>(next)].step > new_time)) {
                int head = next;
                if (head >= 0) {
                    int tail = node_link(node_index, nd.tail[un]);
                    int free_head = nd.free[un];
                    nd.free[un] = head;
                    nd.arena[static_cast<std::size_t>(tail)].next = free_head;
                }
                nd.tail[un] = node_ptr;
                nd.arena[static_cast<std::size_t>(node)].next = -1;
                break;
            }
            node_ptr = Link{node};
            node = next;
        }

        // evtbackup.c:187-191
        int from_node = node_link(node_index, nd.tail[un]);
        const NodeRec& from = nd.arena[static_cast<std::size_t>(from_node)];
        node_copy(node_index, from, nd.rhs[un]);
        node_copy(node_index, from, nd.rhsold[un]);
    }

    // evtbackup.c:196-208
    int j = 0;
    for (int i = 0; i < num_modified; i++) {
        int node_index = nd.modified_index[static_cast<std::size_t>(i)];
        auto un = static_cast<std::size_t>(node_index);
        int at = node_link(node_index, nd.last_step[un]);
        if (nd.arena[static_cast<std::size_t>(at)].next < 0) {
            nd.modified[un] = false;
            (nd.num_modified)--;
        } else {
            nd.modified_index[static_cast<std::size_t>(j)] = nd.modified_index[static_cast<std::size_t>(i)];
            j++;
        }
    }
}

// EVTbackup_state_data (evtbackup.c:221-291)
void EventKernel::backup_state_data(double new_time) {
    StateData& sd = *data_state_;
    int num_modified = sd.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int inst_index = sd.modified_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(inst_index);
        Link state_ptr = sd.last_step[ui];
        int state = state_link(inst_index, state_ptr);
        for (;;) {
            int next = sd.arena[static_cast<std::size_t>(state)].next;
            if ((next < 0) || (sd.arena[static_cast<std::size_t>(next)].step > new_time)) {
                int head = next;
                if (head >= 0) {
                    int tail = state_link(inst_index, sd.tail[ui]);
                    int free_head = sd.free[ui];
                    sd.free[ui] = head;
                    sd.arena[static_cast<std::size_t>(tail)].next = free_head;
                }
                sd.tail[ui] = state_ptr;
                sd.arena[static_cast<std::size_t>(state)].next = -1;
                break;
            }
            state_ptr = Link{state};
            state = next;
        }
    }

    int j = 0;
    for (int i = 0; i < num_modified; i++) {
        int inst_index = sd.modified_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(inst_index);
        int at = state_link(inst_index, sd.last_step[ui]);
        if (sd.arena[static_cast<std::size_t>(at)].next < 0) {
            sd.modified[ui] = false;
            (sd.num_modified)--;
        } else {
            sd.modified_index[static_cast<std::size_t>(j)] = sd.modified_index[static_cast<std::size_t>(i)];
            j++;
        }
    }
}

// EVTbackup_msg_data (evtbackup.c:302-372)
void EventKernel::backup_msg_data(double new_time) {
    MsgData& md = *data_msg_;
    int num_modified = md.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int port_index = md.modified_index[static_cast<std::size_t>(i)];
        auto up = static_cast<std::size_t>(port_index);
        Link msg_ptr = md.last_step[up];
        int msg = msg_link(port_index, msg_ptr);
        for (;;) {
            int next = md.arena[static_cast<std::size_t>(msg)].next;
            if ((next < 0) || (md.arena[static_cast<std::size_t>(next)].step > new_time)) {
                int head = next;
                if (head >= 0) {
                    int tail = msg_link(port_index, md.tail[up]);
                    int free_head = md.free[up];
                    md.free[up] = head;
                    md.arena[static_cast<std::size_t>(tail)].next = free_head;
                }
                md.tail[up] = msg_ptr;
                md.arena[static_cast<std::size_t>(msg)].next = -1;
                break;
            }
            msg_ptr = Link{msg};
            msg = next;
        }
    }

    int j = 0;
    for (int i = 0; i < num_modified; i++) {
        int port_index = md.modified_index[static_cast<std::size_t>(i)];
        auto up = static_cast<std::size_t>(port_index);
        int at = msg_link(port_index, md.last_step[up]);
        if (md.arena[static_cast<std::size_t>(at)].next < 0) {
            md.modified[up] = false;
            (md.num_modified)--;
        } else {
            md.modified_index[static_cast<std::size_t>(j)] = md.modified_index[static_cast<std::size_t>(i)];
            j++;
        }
    }
}

// EVTbackup_inst_queue (evtbackup.c:383-513)
void EventKernel::backup_inst_queue(double new_time) {
    int num_modified = inst_queue_.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int inst_index = inst_queue_.modified_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(inst_index);

        // evtbackup.c:418-432: cut events posted after new_time.
        Link inst_ptr = inst_queue_.last_step[ui];
        int inst = inst_link(inst_index, inst_ptr);
        while (inst >= 0) {
            InstEvent& ev = inst_events_[static_cast<std::size_t>(inst)];
            if (ev.posted_time > new_time) {
                inst_link(inst_index, inst_ptr) = ev.next;
                ev.next = inst_queue_.free[ui];
                inst_queue_.free[ui] = inst;
                inst = inst_link(inst_index, inst_ptr);
            } else {
                inst_ptr = Link{inst};
                inst = inst_link(inst_index, inst_ptr);
            }
        }

        // evtbackup.c:437-446
        inst_ptr = inst_queue_.last_step[ui];
        inst = inst_link(inst_index, inst_ptr);
        while (inst >= 0) {
            if (inst_events_[static_cast<std::size_t>(inst)].event_time > new_time) break;
            inst_ptr = Link{inst_link(inst_index, inst_ptr)};
            inst = inst_link(inst_index, inst_ptr);
        }
        inst_queue_.current[ui] = inst_ptr;
    }

    // evtbackup.c:451-457: append modified indexes missing from pending.
    for (int i = 0; i < num_modified; i++) {
        int j = inst_queue_.modified_index[static_cast<std::size_t>(i)];
        if (!inst_queue_.pending[static_cast<std::size_t>(j)]) {
            inst_queue_.pending[static_cast<std::size_t>(j)] = true;
            inst_queue_.pending_index[static_cast<std::size_t>((inst_queue_.num_pending)++)] = j;
        }
    }

    // evtbackup.c:461-480
    double next_time = 1e30;
    int num_pending = inst_queue_.num_pending;
    int j = 0;
    for (int i = 0; i < num_pending; i++) {
        int inst_index = inst_queue_.pending_index[static_cast<std::size_t>(i)];
        int inst = inst_link(inst_index, inst_queue_.current[static_cast<std::size_t>(inst_index)]);
        if (inst < 0) {
            inst_queue_.pending[static_cast<std::size_t>(inst_index)] = false;
            (inst_queue_.num_pending)--;
        } else {
            inst_queue_.pending_index[static_cast<std::size_t>(j)] =
                inst_queue_.pending_index[static_cast<std::size_t>(i)];
            j++;
            double event_time = inst_events_[static_cast<std::size_t>(inst)].event_time;
            if (event_time < next_time) next_time = event_time;
        }
    }
    inst_queue_.next_time = next_time;

    // evtbackup.c:486-512
    j = 0;
    for (int i = 0; i < num_modified; i++) {
        int inst_index = inst_queue_.modified_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(inst_index);
        int inst = inst_link(inst_index, inst_queue_.last_step[ui]);
        if (inst_queue_.current[ui] == inst_queue_.last_step[ui]) {
            while (inst >= 0) {
                if (inst_events_[static_cast<std::size_t>(inst)].posted_time > inst_queue_.last_time) break;
                inst = inst_events_[static_cast<std::size_t>(inst)].next;
            }
        }
        if (inst < 0) {
            inst_queue_.modified[ui] = false;
            (inst_queue_.num_modified)--;
        } else {
            inst_queue_.modified_index[static_cast<std::size_t>(j)] =
                inst_queue_.modified_index[static_cast<std::size_t>(i)];
            j++;
        }
    }
}

// EVTbackup_output_queue (evtbackup.c:527-662)
void EventKernel::backup_output_queue(double new_time) {
    int num_modified = output_queue_.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int output_index = output_queue_.modified_index[static_cast<std::size_t>(i)];
        auto uo = static_cast<std::size_t>(output_index);

        // evtbackup.c:564-581: cut events posted after new_time onto the
        // free list; restore events removed after new_time.
        Link output_ptr = output_queue_.last_step[uo];
        int output = output_link(output_index, output_ptr);
        int& free_list = udn_free_list_[static_cast<std::size_t>(output_queue_.free_list[uo])];
        while (output >= 0) {
            OutputEvent& ev = output_events_[static_cast<std::size_t>(output)];
            if (ev.posted_time > new_time) {
                output_link(output_index, output_ptr) = ev.next;
                ev.next = free_list;
                free_list = output;
                output = output_link(output_index, output_ptr);
            } else {
                if (ev.removed && (ev.removed_time > new_time)) ev.removed = false;
                output_ptr = Link{output};
                output = output_link(output_index, output_ptr);
            }
        }

        // evtbackup.c:586-595
        output_ptr = output_queue_.last_step[uo];
        output = output_link(output_index, output_ptr);
        while (output >= 0) {
            if (output_events_[static_cast<std::size_t>(output)].event_time > new_time) break;
            output_ptr = Link{output_link(output_index, output_ptr)};
            output = output_link(output_index, output_ptr);
        }
        output_queue_.current[uo] = output_ptr;
    }

    // evtbackup.c:600-606
    for (int i = 0; i < num_modified; i++) {
        int j = output_queue_.modified_index[static_cast<std::size_t>(i)];
        if (!output_queue_.pending[static_cast<std::size_t>(j)]) {
            output_queue_.pending[static_cast<std::size_t>(j)] = true;
            output_queue_.pending_index[static_cast<std::size_t>((output_queue_.num_pending)++)] = j;
        }
    }

    // evtbackup.c:610-629
    double next_time = 1e30;
    int num_pending = output_queue_.num_pending;
    int j = 0;
    for (int i = 0; i < num_pending; i++) {
        int output_index = output_queue_.pending_index[static_cast<std::size_t>(i)];
        int output = output_link(output_index, output_queue_.current[static_cast<std::size_t>(output_index)]);
        if (output < 0) {
            output_queue_.pending[static_cast<std::size_t>(output_index)] = false;
            (output_queue_.num_pending)--;
        } else {
            output_queue_.pending_index[static_cast<std::size_t>(j)] =
                output_queue_.pending_index[static_cast<std::size_t>(i)];
            j++;
            double event_time = output_events_[static_cast<std::size_t>(output)].event_time;
            if (event_time < next_time) next_time = event_time;
        }
    }
    output_queue_.next_time = next_time;

    // evtbackup.c:635-661
    j = 0;
    for (int i = 0; i < num_modified; i++) {
        int output_index = output_queue_.modified_index[static_cast<std::size_t>(i)];
        auto uo = static_cast<std::size_t>(output_index);
        int output = output_link(output_index, output_queue_.last_step[uo]);
        if (output_queue_.current[uo] == output_queue_.last_step[uo]) {
            while (output >= 0) {
                if (output_events_[static_cast<std::size_t>(output)].posted_time > output_queue_.last_time)
                    break;
                output = output_events_[static_cast<std::size_t>(output)].next;
            }
        }
        if (output < 0) {
            output_queue_.modified[uo] = false;
            (output_queue_.num_modified)--;
        } else {
            output_queue_.modified_index[static_cast<std::size_t>(j)] =
                output_queue_.modified_index[static_cast<std::size_t>(i)];
            j++;
        }
    }
}

// =========================================================== evtaccept.c

// EVTaccept (evtaccept.c:63-284). The value-change callbacks of the shared
// library (evtaccept.c:174-211) are not part of the kernel.
void EventKernel::accept(double time) {
    if (counts_.num_insts == 0) return;
    if (trace_) trace_->accept(*this, time);

    NodeData& nd = *data_node_;
    StateData& sd = *data_state_;
    MsgData& md = *data_msg_;

    // evtaccept.c:94-123: move stale inst events to the free list.
    int num_modified = inst_queue_.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int index = inst_queue_.modified_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(index);
        inst_queue_.modified[ui] = false;
        int next = inst_queue_.head[ui];
        while (next >= 0) {
            if (inst_events_[static_cast<std::size_t>(next)].event_time >= time ||
                Link{next} == inst_queue_.current[ui]) {
                break;
            }
            int stale = next;
            next = inst_events_[static_cast<std::size_t>(next)].next;
            inst_events_[static_cast<std::size_t>(stale)].next = inst_queue_.free[ui];
            inst_queue_.free[ui] = stale;
        }
        inst_queue_.head[ui] = next;
        if (next < 0) inst_queue_.current[ui] = Link{};
        inst_queue_.last_step[ui] = inst_queue_.current[ui];
    }
    inst_queue_.last_time = time;
    inst_queue_.num_modified = 0;

    // evtaccept.c:127-157
    num_modified = output_queue_.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int index = output_queue_.modified_index[static_cast<std::size_t>(i)];
        auto uo = static_cast<std::size_t>(index);
        output_queue_.modified[uo] = false;
        int& free_list = udn_free_list_[static_cast<std::size_t>(output_queue_.free_list[uo])];
        int next = output_queue_.head[uo];
        while (next >= 0) {
            if (output_events_[static_cast<std::size_t>(next)].event_time >= time ||
                Link{next} == output_queue_.current[uo]) {
                break;
            }
            int stale = next;
            next = output_events_[static_cast<std::size_t>(next)].next;
            output_events_[static_cast<std::size_t>(stale)].next = free_list;
            free_list = stale;
        }
        output_queue_.head[uo] = next;
        if (next < 0) output_queue_.current[uo] = Link{};
        output_queue_.last_step[uo] = output_queue_.current[uo];
    }
    output_queue_.last_time = time;
    output_queue_.num_modified = 0;

    // evtaccept.c:161-238
    num_modified = nd.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int index = nd.modified_index[static_cast<std::size_t>(i)];
        auto un = static_cast<std::size_t>(index);
        nd.modified[un] = false;
        const NodeInfo& node_info = node_list_[un];
        if (node_info.save && host_.time >= host_.init_time &&
            (host_.time > 0 || !(host_.mode & ckt_mode::kUic))) {
            nd.last_step[un] = nd.tail[un];
        } else {
            // evtaccept.c:226-234: keep only the last item.
            int keep = node_link(index, nd.tail[un]);
            node_link(index, nd.tail[un]) = nd.free[un];
            nd.free[un] = nd.head[un];
            nd.head[un] = keep;
            nd.last_step[un] = nd.tail[un] = Link{};
        }
    }
    nd.num_modified = 0;

    // evtaccept.c:242-267
    num_modified = sd.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int index = sd.modified_index[static_cast<std::size_t>(i)];
        auto ui = static_cast<std::size_t>(index);
        sd.modified[ui] = false;
        int state = state_link(index, sd.tail[ui]);
        if (state < 0) continue;
        int prev = sd.arena[static_cast<std::size_t>(state)].prev;
        if (prev >= 0) {
            sd.arena[static_cast<std::size_t>(prev)].next = sd.free[ui];
            sd.free[ui] = sd.head[ui];
        }
        sd.head[ui] = state;
        sd.last_step[ui] = sd.tail[ui] = Link{};
    }
    sd.num_modified = 0;

    // evtaccept.c:271-282
    num_modified = md.num_modified;
    for (int i = 0; i < num_modified; i++) {
        int index = md.modified_index[static_cast<std::size_t>(i)];
        auto up = static_cast<std::size_t>(index);
        md.last_step[up] = md.tail[up];
        md.modified[up] = false;
    }
    md.num_modified = 0;
}

// =============================================================== results

std::vector<EventKernel::HistoryEntry> EventKernel::node_history(int node_index) const {
    return node_history(num_jobs() - 1, node_index);
}

std::vector<EventKernel::HistoryEntry> EventKernel::node_history(int job, int node_index) const {
    std::vector<HistoryEntry> out;
    const NodeData& nd = *jobs_[static_cast<std::size_t>(job)].node;
    const NodeInfo& info = node_list_[static_cast<std::size_t>(node_index)];
    for (int item = nd.head[static_cast<std::size_t>(node_index)]; item >= 0;
         item = nd.arena[static_cast<std::size_t>(item)].next) {
        const NodeRec& rec = nd.arena[static_cast<std::size_t>(item)];
        HistoryEntry e;
        e.step = rec.step;
        e.op = rec.op;
        e.value = rec.node_value;
        if (info.num_outputs > 1) e.drivers = rec.output_value;
        out.push_back(std::move(e));
    }
    return out;
}

}  // namespace neospice::event
