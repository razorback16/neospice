// EventResult (see event_result.hpp).
#include "event/event_result.hpp"

#include "event/kernel.hpp"

#include <algorithm>
#include <cstdio>

namespace neospice::event {

const EventNodeResult* EventResult::find(std::string_view name) const {
    for (const EventNodeResult& n : nodes)
        if (n.name == name) return &n;
    return nullptr;
}

// The node data lists of the current job, head to end, as eprint walks them
// (evtprint.c:155-175) and EVTop_save appends to them (evtop.c:236-275); the
// job's statistics (evtprint.c:286-301) and per-port message lists
// (evtprint.c:251-281).
EventResult make_event_result(const EventKernel& kernel, std::string analysis) {
    EventResult result;
    result.analysis = std::move(analysis);
    const int num_nodes = kernel.counts().num_nodes;
    result.nodes.reserve(static_cast<std::size_t>(num_nodes));
    for (int i = 0; i < num_nodes; ++i) {
        const EventKernel::NodeInfo& info = kernel.node_info(i);
        const NodeType& type = kernel.node_type(i);
        EventNodeResult node;
        node.name = info.name;
        node.type = std::string(type.name());
        node.index = i;
        if (kernel.num_jobs() > 0) {
            for (const EventKernel::HistoryEntry& e : kernel.node_history(i)) {
                EventPoint p;
                p.time = e.step;
                p.op = e.op;
                p.value = e.value;
                p.text = type.print_value(e.value, "");
                p.state = type.print_value(e.value, "state");
                p.strength = type.print_value(e.value, "strength");
                for (const EventValue& d : e.drivers) p.drivers.push_back(type.print_value(d, ""));
                p.driver_values = e.drivers;
                node.points.push_back(std::move(p));
            }
        }
        result.nodes.push_back(std::move(node));
    }
    const EventKernel::Statistics& st = kernel.statistics();
    result.statistics.op_alternations = st.op_alternations;
    result.statistics.op_load_calls = st.op_load_calls;
    result.statistics.op_event_passes = st.op_event_passes;
    result.statistics.tran_load_calls = st.tran_load_calls;
    result.statistics.tran_time_backups = st.tran_time_backups;
    if (kernel.num_jobs() > 0) {
        const EventKernel::MsgData& md = kernel.msg_data();
        const int num_ports = kernel.counts().num_ports;
        for (int i = 0; i < num_ports && static_cast<std::size_t>(i) < md.head.size(); ++i) {
            const EventKernel::PortInfo& port = kernel.port_info(i);
            for (int m = md.head[static_cast<std::size_t>(i)]; m >= 0;
                 m = md.arena[static_cast<std::size_t>(m)].next) {
                const EventKernel::MsgRec& rec = md.arena[static_cast<std::size_t>(m)];
                EventMessage msg;
                msg.port_index = i;
                msg.node = port.node_name;
                msg.instance = port.inst_name;
                msg.connection = port.conn_name;
                msg.port = port.port_num;
                msg.step = rec.step;
                msg.op = rec.op;
                msg.text = rec.text;
                result.messages.push_back(std::move(msg));
            }
        }
    }
    return result;
}

const char* digital_state_name(DigitalState s) {
    switch (s) {
    case DigitalState::Zero: return "ZERO";
    case DigitalState::One: return "ONE";
    case DigitalState::Unknown: return "UNKNOWN";
    }
    return "?";
}

const char* digital_strength_name(DigitalStrength s) {
    switch (s) {
    case DigitalStrength::Strong: return "STRONG";
    case DigitalStrength::Resistive: return "RESISTIVE";
    case DigitalStrength::HiImpedance: return "HI_IMPEDANCE";
    case DigitalStrength::Undetermined: return "UNDETERMINED";
    }
    return "?";
}

namespace {

// tr_str_raw of the trace patch.
void put_string(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 0x20) {
            char esc[8];
            std::snprintf(esc, sizeof esc, "\\u%04x", c);
            out += esc;
        } else {
            out += static_cast<char>(c);
        }
    }
    out += '"';
}

// tr_dbl_raw of the trace patch.
void put_double(std::string& out, double v) {
    char tmp[64];
    std::snprintf(tmp, sizeof tmp, "\"%a\"", v);
    out += tmp;
}

// tr_value_raw of the trace patch for one value of a node of type `type`:
// "d" as the two-character string, "real" as tr_dbl_raw, "int" as
// tr_long_raw ((long) *(int *) value), any other type as {"udn":<type>}.
// A digital value is taken from its printed text (print_value "", the same
// two characters), so a hand-built result needs only the text.
void put_value(std::string& out, const std::string& type, const std::string& text,
               const EventValue& value) {
    if (type == "d") {
        put_string(out, text);
    } else if (type == "real") {
        put_double(out, value.real);
    } else if (type == "int") {
        out += std::to_string(static_cast<long>(value.integer));
    } else {
        out += "{\"udn\":";
        put_string(out, type);
        out += '}';
    }
}

}  // namespace

std::string event_result_json(const EventResult& result) {
    const std::string empty_text;
    const EventValue empty_value{};
    std::string out = "{\"r\":\"history\",\"analysis\":";
    put_string(out, result.analysis);
    out += ",\"rc\":" + std::to_string(result.rc) + ",\"nodes\":[";
    for (std::size_t i = 0; i < result.nodes.size(); ++i) {
        const EventNodeResult& n = result.nodes[i];
        if (i > 0) out += ',';
        out += "{\"node\":" + std::to_string(n.index) + ",\"name\":";
        put_string(out, n.name);
        out += ",\"type\":";
        put_string(out, n.type);
        out += ",\"entries\":[";
        for (std::size_t k = 0; k < n.points.size(); ++k) {
            const EventPoint& p = n.points[k];
            if (k > 0) out += ',';
            out += "{\"step\":";
            put_double(out, p.time);
            out += ",\"op\":";
            out += p.op ? "true" : "false";
            out += ",\"val\":";
            put_value(out, n.type, p.text, p.value);
            // The patch writes "drv" for a node with more than one output
            // (num_outputs > 1 && output_value).
            const std::size_t num_drv = std::max(p.drivers.size(), p.driver_values.size());
            if (num_drv > 0) {
                out += ",\"drv\":[";
                for (std::size_t d = 0; d < num_drv; ++d) {
                    if (d > 0) out += ',';
                    const std::string& text = d < p.drivers.size() ? p.drivers[d] : empty_text;
                    const EventValue& value =
                        d < p.driver_values.size() ? p.driver_values[d] : empty_value;
                    put_value(out, n.type, text, value);
                }
                out += ']';
            }
            out += '}';
        }
        out += "]}";
    }
    out += "]}\n";
    return out;
}

}  // namespace neospice::event
