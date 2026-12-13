#pragma once

#include "core/circuit.hpp"
#include "core/sim_status.hpp"

#include <vector>

namespace neospice {

class ISolver;

// Event operating point shared by solve_ac and solve_noise (plan D5).
// `job` is "ac" or "noise". Returns the EVTop code (0 on success); on a
// failure it throws SimulationError ("AC operating point failed -" /
// "NOISE operating point failed -", plan U3) unless options.no_throw, when
// `status` reports it.
int event_small_signal_op(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                           const char* job, SimStatus& status);

}  // namespace neospice
