// eprint (see eprint.hpp): EVTprint and print_data of xspice/evt/evtprint.c.
#include "event/eprint.hpp"

#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

namespace neospice::event {

namespace {

// printf-style append (out_printf / printf / fprintf of the C code).
void appendf(std::string& out, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    const int n = std::vsnprintf(nullptr, 0, fmt, ap);
    va_end(ap);
    if (n > 0) {
        std::vector<char> buf(static_cast<std::size_t>(n) + 1);
        std::vsnprintf(buf.data(), buf.size(), fmt, ap2);
        out.append(buf.data(), static_cast<std::size_t>(n));
    }
    va_end(ap2);
}

// get_index (evtprint.c:321-357): the first node of the node list (EVT node
// order) whose name equals `name` exactly (strcmp), or -1.
int get_index(const EventResult& result, const std::string& name) {
    for (std::size_t i = 0; i < result.nodes.size(); ++i)
        if (result.nodes[i].name == name) return static_cast<int>(i);
    return -1;
}

// print_data (evtprint.c:365-394).
void print_data(std::string& out, bool dcop, double step,
                const std::vector<const std::string*>& node_value, int numdgt) {
    const int preci = eprint_precision(numdgt);
    if (dcop)
        out += "DCOP            ";
    else
        appendf(out, "%.*e", preci, step);
    for (const std::string* v : node_value) appendf(out, "    %s", v->c_str());
    out += '\n';
}

}  // namespace

// EVTprint (evtprint.c:101-302).
EprintText format_eprint(const EventResult& result, const std::vector<std::string>& nodes,
                         int numdgt, bool has_data) {
    EprintText text;
    const int nargs = static_cast<int>(nodes.size());

    // evtprint.c:141-150
    if (nargs < 1) {
        text.out = "Usage: eprint <node1> <node2> ...\n";
        text.rc = 1;
        return text;
    }
    if (nargs > kEprintMaxArgs) {
        appendf(text.err, "ERROR - eprint currently limited to %d arguments\n", kEprintMaxArgs);
        text.rc = 1;
        return text;
    }

    // Get data for each argument (evtprint.c:160-178). A cursor per argument
    // stands for node_data[i]: the next entry of the node's list.
    const std::string empty;
    std::vector<const EventNodeResult*> node(static_cast<std::size_t>(nargs));
    std::vector<std::size_t> cursor(static_cast<std::size_t>(nargs), 0);
    std::vector<const std::string*> node_value(static_cast<std::size_t>(nargs), &empty);
    for (int i = 0; i < nargs; i++) {
        const int index = get_index(result, nodes[static_cast<std::size_t>(i)]);
        if (index < 0) {
            appendf(text.err, "ERROR - Node %s is not an event node.\n",
                    nodes[static_cast<std::size_t>(i)].c_str());
            text.rc = 1;
            return text;
        }
        if (!has_data) {
            text.err += "ERROR - No node data: simulation not yet run?\n";
            text.rc = 1;
            return text;
        }
        node[static_cast<std::size_t>(i)] = &result.nodes[static_cast<std::size_t>(index)];
    }
    auto at = [&](int i) -> const EventPoint* {
        const auto ui = static_cast<std::size_t>(i);
        const std::vector<EventPoint>& pts = node[ui]->points;
        return cursor[ui] < pts.size() ? &pts[cursor[ui]] : nullptr;
    };

    std::string& out = text.out;

    // Print results data (evtprint.c:181-189)
    out += "\n**** Results Data ****\n\n";
    out += "Time or Step\n";
    for (int i = 0; i < nargs; i++) appendf(out, "%s\n", nodes[static_cast<std::size_t>(i)].c_str());
    out += "\n\n";

    // The first vector: a DCOP row when any argument's first entry is an
    // operating-point entry, else the step of the first entries
    // (evtprint.c:191-216). ngspice reads node_data[i] unchecked; every node
    // has a first entry once an analysis saved its operating point
    // (EVTop_save, evtop.c:236-249), so a node without entries prints "".
    bool more = false;
    bool dcop = false;
    double step = 0.0;
    double next_step = 1e30;
    for (int i = 0; i < nargs; i++) {
        const EventPoint* p = at(i);
        if (!p) continue;
        if (p->op)
            dcop = true;
        else
            step = p->time;
        node_value[static_cast<std::size_t>(i)] = &p->text;
        ++cursor[static_cast<std::size_t>(i)];
        if (const EventPoint* q = at(i)) {
            more = true;
            if (q->time < next_step) next_step = q->time;
        }
    }

    print_data(out, dcop, step, node_value, numdgt);

    // While there is more data, get the next values and print
    // (evtprint.c:221-245).
    while (more) {
        more = false;
        const double this_step = next_step;
        next_step = 1e30;
        for (int i = 0; i < nargs; i++) {
            if (const EventPoint* p = at(i)) {
                if (p->time == this_step) {
                    node_value[static_cast<std::size_t>(i)] = &p->text;
                    ++cursor[static_cast<std::size_t>(i)];
                }
                if (const EventPoint* q = at(i)) {
                    more = true;
                    if (q->time < next_step) next_step = q->time;
                }
            }
        }
        print_data(out, false, this_step, node_value, numdgt);
    }
    out += "\n\n";

    // Print messages for all ports (evtprint.c:249-282): every port with
    // messages, in port table order, its messages oldest first.
    out += "\n**** Messages ****\n\n";
    for (std::size_t m = 0; m < result.messages.size();) {
        const EventMessage& first = result.messages[m];
        appendf(out, "Node: %s   Inst: %s   Conn: %s   Port: %d\n\n", first.node.c_str(),
                first.instance.c_str(), first.connection.c_str(), first.port);
        for (; m < result.messages.size() && result.messages[m].port_index == first.port_index;
             ++m) {
            const EventMessage& msg = result.messages[m];
            if (msg.op)
                out += "DCOP            ";
            else
                appendf(out, "%-16.9e", msg.step);
            appendf(out, "%s\n", msg.text.c_str());
        }
        out += "\n\n";
    }

    // Print statistics (evtprint.c:285-301)
    out += "\n**** Statistics ****\n\n";
    const EventStatistics& st = result.statistics;
    appendf(out, "Operating point analog/event alternations:  %d\n", st.op_alternations);
    appendf(out, "Operating point load calls:                 %d\n", st.op_load_calls);
    appendf(out, "Operating point event passes:               %d\n", st.op_event_passes);
    appendf(out, "Transient analysis load calls:              %d\n", st.tran_load_calls);
    appendf(out, "Transient analysis timestep backups:        %d\n", st.tran_time_backups);
    out += "\n\n";
    return text;
}

}  // namespace neospice::event
