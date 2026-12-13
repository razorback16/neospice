// EventResult (see event_result.hpp).
#include "event/event_result.hpp"

#include "event/kernel.hpp"

#include <cstdio>

namespace neospice::event {

const EventNodeResult* EventResult::find(std::string_view name) const {
    for (const EventNodeResult& n : nodes)
        if (n.name == name) return &n;
    return nullptr;
}

// The node data lists of the current job, head to end, as eprint walks them
// (evtprint.c) and EVTop_save appends to them (evtop.c:236-275).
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
                node.points.push_back(std::move(p));
            }
        }
        result.nodes.push_back(std::move(node));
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

}  // namespace

std::string event_result_json(const EventResult& result) {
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
            put_string(out, p.text);
            if (!p.drivers.empty()) {
                out += ",\"drv\":[";
                for (std::size_t d = 0; d < p.drivers.size(); ++d) {
                    if (d > 0) out += ',';
                    put_string(out, p.drivers[d]);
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
