#pragma once
#include "core/newton.hpp"
#include <vector>

namespace neospice {

class Circuit;
class ISolver;

NewtonResult gmin_stepping(Circuit& ckt, ISolver& solver,
                           std::vector<double>& solution,
                           const SimOptions& opts,
                           int firstmode, int continuemode);

NewtonResult source_stepping(Circuit& ckt, ISolver& solver,
                             std::vector<double>& solution,
                             const SimOptions& opts);

NewtonResult gain_stepping(Circuit& ckt, ISolver& solver,
                           std::vector<double>& solution,
                           const SimOptions& opts);

// [3B] Variable-gain homotopy: ramp ckt.options.device_gain_fact (0->1) to
// scale semiconductor device nonlinearity from ~0 (passive network) to full.
NewtonResult variable_gain_homotopy(Circuit& ckt, ISolver& solver,
                                    std::vector<double>& solution,
                                    const SimOptions& opts);

NewtonResult pseudo_transient(Circuit& ckt, ISolver& solver,
                              std::vector<double>& solution,
                              const SimOptions& opts);

// OPtran (ngspice 47 optran.c). For a circuit with event instances it makes
// the XSPICE event calls of optran.c; `old_converged` is CKTop's result
// before OPtran, which only the event trace records.
NewtonResult transient_operating_point(Circuit& ckt, ISolver& solver,
                                        std::vector<double>& solution,
                                        const SimOptions& opts, int old_converged = 1);

NewtonResult true_gmin_stepping(Circuit& ckt, ISolver& solver,
                                std::vector<double>& solution,
                                const SimOptions& opts,
                                int firstmode, int continuemode);

// ngspice 47 cktop.c spice3_gmin (.options gminsteps > 1).
NewtonResult spice3_gmin_stepping(Circuit& ckt, ISolver& solver,
                                  std::vector<double>& solution,
                                  const SimOptions& opts,
                                  int firstmode, int continuemode);

// ngspice 47 cktop.c spice3_src (.options srcsteps > 1).
NewtonResult spice3_source_stepping(Circuit& ckt, ISolver& solver,
                                    std::vector<double>& solution,
                                    const SimOptions& opts,
                                    int firstmode, int continuemode);

} // namespace neospice
