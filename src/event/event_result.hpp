// EventResult: the event-node results of one analysis (design section 4.8).
//
// After an analysis, ngspice 47 keeps every event node's retained values in
// the job's node data: one Evt_Node_t per retained value, with the typed
// value, the step (time) and the `op` flag (include/ngspice/evt.h:199-207).
// For `.op`, EVTop_save appends the operating-point value of every node with
// op = TRUE and step = 0 (xspice/evt/evtop.c:211-278, called from dcop.c).
// The `eprint` and `edisplay` commands and the shared-library dump read the
// same lists (xspice/evt/evtprint.c, evtdump.c).
//
// make_event_result() copies those lists, in EVT node order (the order of
// EVTtermInsert, evttermi.c), into an EventResult. It is a pure function of
// the kernel state, so a programmatic kernel can be checked without an
// analysis driver.
//
// Values keep their node type. Digital values use ngspice's spelling:
// state 0 / 1 / U and strength s (strong) / r (resistive) / z (hi-impedance)
// / u (undetermined), printed together as "0s" .. "Uu" by the type's print
// function (xspice/idn/idndig.c:265-327); the enum names are those of
// include/ngspice/cmtypes.h:51-62 (ZERO, ONE, UNKNOWN; STRONG, RESISTIVE,
// HI_IMPEDANCE, UNDETERMINED).
#pragma once

#include "event/types.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace neospice::event {

class EventKernel;

// One retained value of an event node (Evt_Node_t without the per-driver
// values).
struct EventPoint {
    double time = 0.0;   // Evt_Node_t.step
    bool op = false;     // Evt_Node_t.op: saved by an operating point
    EventValue value{};  // the resolved node value, typed by the node
    // The node type's print_value(value, "") / ("state") / ("strength"),
    // as eprint prints them: "0s", "0", "s" for a digital value.
    std::string text;
    std::string state;
    std::string strength;
    // The per-driver values (Evt_Node_t.output_value), printed, in output
    // subindex order; only for a node with more than one output.
    std::vector<std::string> drivers;
    // The same per-driver values, typed (EventValue), for event_result_json:
    // the trace patch writes a real or int driver as a number, not as its
    // printed text. Empty when the node has one output.
    std::vector<EventValue> driver_values;
    // For a .dc result: the index of the sweep point whose op_save appended
    // this entry (nested sweeps repeat step labels); -1 elsewhere. A
    // neospice field: event_result_json does not write it.
    int sweep_point = -1;
};

// One event node.
struct EventNodeResult {
    std::string name;     // the EVT node name (ngspice's spelling)
    std::string type;     // the UDN type name: "d" for digital
    int index = 0;        // EVT node index (registration order)
    std::vector<EventPoint> points;  // retained values, oldest first

    // The last retained value; nullptr when the node has none.
    const EventPoint* final_point() const { return points.empty() ? nullptr : &points.back(); }
    bool is_digital() const { return type == "d"; }
};

// The five counters of EventKernel::Statistics at the end of an analysis.
struct EventStatistics {
    int op_alternations = 0;
    int op_load_calls = 0;
    int op_event_passes = 0;
    int tran_load_calls = 0;
    int tran_time_backups = 0;
};

// One retained message of Evt_Msg_Data (evt.h:256-273), with the port it
// was written on resolved through the port table (Evt_Port_Info_t,
// evt.h:65-73), as eprint prints it (evtprint.c:251-281).
struct EventMessage {
    int port_index = 0;      // Evt_Msg_t.port_index: the port table index
    std::string node;        // Evt_Port_Info_t.node_name
    std::string instance;    // Evt_Port_Info_t.inst_name
    std::string connection;  // Evt_Port_Info_t.conn_name
    int port = 0;            // Evt_Port_Info_t.port_num
    double step = 0.0;       // Evt_Msg_t.step
    bool op = false;         // Evt_Msg_t.op
    std::string text;        // Evt_Msg_t.text
};

struct EventResult {
    // The analysis whose job holds the values: "dcop" (.op), "dc" (.dc),
    // "ac", "noise" or "tran".
    std::string analysis;
    // The analysis return code (EVTop's), 0 on success.
    int rc = 0;
    std::vector<EventNodeResult> nodes;  // EVT node order
    // Inputs of eprint; event_result_json does not write them.
    // ckt->evt->data.statistics of the job (evt.h:263-269).
    EventStatistics statistics;
    // Every port's messages of the job, in port table order, each port's
    // list oldest first (ckt->evt->data.msg->head[i], evtprint.c:256-279).
    std::vector<EventMessage> messages;

    // Exact name match, or nullptr.
    const EventNodeResult* find(std::string_view name) const;
};

// The retained values of every event node of the kernel's current job (the
// job EVTsetup created last), with the job's statistics and messages; nodes
// have no points and there are no messages before the first job.
EventResult make_event_result(const EventKernel& kernel, std::string analysis);

// cmtypes.h enum names: "ZERO", "ONE", "UNKNOWN" and "STRONG", "RESISTIVE",
// "HI_IMPEDANCE", "UNDETERMINED".
const char* digital_state_name(DigitalState s);
const char* digital_strength_name(DigitalStrength s);

// One JSON line in the layout of the ngspice 47 event-trace patch's history
// record (scripts/ngspice47-evt-trace.patch, the `.history.jsonl.gz`
// goldens, evt_trace_history): {"r":"history","analysis":...,"rc":0,
// "nodes":[{"node":i,"name":...,"type":"d","entries":[{"step":"<%a>",
// "op":true,"val":"0s"[,"drv":[...]]},...]},...]}. Steps are C99 hex floats
// (printf %a) so they round-trip exactly; strings are escaped as the patch's
// tr_str_raw does. Values are written as the patch's tr_value_raw writes
// them: a digital value as its two-character string ("0s"), a real value as
// a hex-float string ("0x1.8p+0"), an int value as a JSON integer, any other
// type as {"udn":"<type>"}.
std::string event_result_json(const EventResult& result);

}  // namespace neospice::event
