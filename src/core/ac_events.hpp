#pragma once

#include "core/circuit.hpp"
#include "core/sim_status.hpp"

#include <vector>

namespace neospice {

class ISolver;

// Event operating point shared by solve_ac and solve_noise (plan D5).
// `job` is "ac" or "noise".
void event_small_signal_op(Circuit& ckt, ISolver& solver, std::vector<double>& solution,
                           const char* job, SimStatus& status);

}  // namespace neospice
