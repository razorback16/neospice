// The analog vectors of an ngspice 47 plot for a circuit with XSPICE event
// instances: the equations of CKTnodes in equation order (the node
// equations, then the current equations in the order CKTsetup made them,
// cktmkcur.c / CKTlinkEq), which is the order and spelling of the raw file
// (outitf.c beginPlot / fileInit_pass2). DCResult::columns (the .op plot)
// and TransientResult::columns (the transient plot) are built from it.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace neospice {

class Circuit;

struct NgspiceVector {
    std::string name;      // ngspice vector name: a node name, va#branch, auto_dac3#branch_1_0
    bool current = false;  // a branch equation
    int32_t equation = 0;  // index into the solution vector
};

// Node equations (device-internal nodes excluded) in order, then the branch
// equations by equation number.
std::vector<NgspiceVector> ngspice_vectors(const Circuit& ckt);

}  // namespace neospice
