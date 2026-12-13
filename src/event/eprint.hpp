// The ngspice 47 `eprint` command (phase 6 plan D10): EVTprint and its
// print_data (xspice/evt/evtprint.c:101-310, 365-394) translated to work on an
// EventResult instead of the circuit's current job data.
//
// ngspice prints the results of the latest simulation only (evtprint.c:84,
// "It works only for the latest simulation"); neospice's callers pass the
// EventResult of the last analysis with event results in run order, which
// holds the same job's node lists, messages and statistics.
//
// Left out: `edisplay`, `eprvcd`, `esave`, member selection other than "all"
// (evtprint.c:80-81) and `numdgt` from `.options`.
#pragma once

#include "event/event_result.hpp"

#include <string>
#include <vector>

namespace neospice::event {

// EPRINT_MAXARGS (evtprint.c:98).
inline constexpr int kEprintMaxArgs = 93;

// What one eprint command prints: `out` is its stdout text (out_printf and
// printf), `err` its stderr text (fprintf(cp_err, ...)); `rc` is 0 when the
// results were printed, 1 when the command stopped with a usage or error
// message (eprint itself has no status; the CLI's exit status does not
// change).
struct EprintText {
    std::string out;
    std::string err;
    int rc = 0;
};

// The precision print_data uses: cp_numdgt when positive, else 9
// (evtprint.c:379-383).
inline int eprint_precision(int numdgt) { return numdgt > 0 ? numdgt : 9; }

// EVTprint(nodes) on `result`. `numdgt` is cp_numdgt (`set numdgt`; -1 when
// unset). `has_data` is false when the circuit has event instances but no
// analysis has set up a job yet (ckt->evt->data.node == NULL,
// evtprint.c:169-175).
EprintText format_eprint(const EventResult& result, const std::vector<std::string>& nodes,
                         int numdgt, bool has_data = true);

}  // namespace neospice::event
