#pragma once

namespace neospice {

// The ngspice 47 inductor model parameters (ind/indmpar.c, INDmPTable). The
// conversion (to_inductor_model) applies the INDsetup defaults and
// derivations (ind/indsetup.c): CSECT from DIA, the specific inductance with
// Lundin's correction, and the model inductance from NT.
struct InductorModel {
    double tnom = 0.0;          // K; INDsetup: CKTnomTemp when not given
    bool tnom_given = false;
    double tc1 = 0.0;
    double tc2 = 0.0;
    double ind = 0.0;           // model inductance (INDmInd)
    double csect = 0.0;
    double dia = 0.0;
    double length = 0.0;
    double nt = 0.0;            // model number of turns (INDmodNt)
    double mu = 1.0;
    double spec_ind = 0.0;      // specific inductance of one turn (INDspecInd)
};

} // namespace neospice
