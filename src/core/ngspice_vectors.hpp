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

// Whether the analog results of `ckt` carry the ngspice_vectors list as
// their columns (DCResult, DCSweepResult, ACResult, TransientResult): a
// circuit with event instances, or one with an XSPICE MIF device
// (XspiceHybridDevice, such as gain and summer), whose MIFsetup branches
// (<name>#branch_<c>_<p>, <name>#ibranch_<c>_<p>, mifsetup.c:301-358) only
// that list names and orders as ngspice 47's raw file does. Other analog-only
// circuits keep the named maps alone.
bool uses_ngspice_vectors(const Circuit& ckt);

// The result-map entries of the MIFsetup branches of the XSPICE MIF devices
// of `ckt`, keyed by their raw-file label (outitf.c guess_type and
// fileInit_pass2, :953-1041): i(<name>) for a voltage-output or resistance
// branch (the name cut at "#branch"), v(<name>#ibranch_<c>_<p>) for a
// current input (no "#branch" in the name, so a voltage). A label that
// repeats (two outputs of one instance) keeps its first branch.
struct HybridResultVector {
    std::string key;
    bool voltage = false;
    int32_t equation = 0;
};
std::vector<HybridResultVector> hybrid_result_vectors(const Circuit& ckt);

}  // namespace neospice
