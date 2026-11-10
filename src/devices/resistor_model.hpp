#pragma once

namespace neospice {

// The ngspice 47 resistor model parameters (res/resmpar.c, RESmPTable), with
// the defaults RESsetup (ressetup.c) gives the ones not on the card. The
// *_given flags are 47's RES*Given flags; RESupdate_conduct (restemp.c) reads
// them, so a parameter given as its default value still counts as given.
struct ResistorModel {
    double tnom = 0.0;          // K; RESsetup: CKTnomTemp when not given
    bool tnom_given = false;
    double tc1 = 0.0;
    bool tc1_given = false;
    double tc2 = 0.0;
    bool tc2_given = false;
    double tce = 0.0;
    bool tce_given = false;
    double rsh = 0.0;           // sheet resistance
    double narrow = 0.0;        // also DW
    double short_length = 0.0;  // SHORT, also DLR
    double defw = 10e-6;        // also W
    double defl = 10e-6;        // L
    double kf = 0.0;            // flicker noise coefficient
    double af = 1.0;            // flicker noise exponent
    double r = 0.0;             // model R (RES): given only when > 0
    bool r_given = false;
    double bv_max = 1e99;
    double lf = 1.0;
    double wf = 1.0;
    double ef = 1.0;
};

} // namespace neospice
