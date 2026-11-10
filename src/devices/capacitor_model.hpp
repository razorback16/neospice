#pragma once

namespace neospice {

// The ngspice 47 capacitor model parameters (cap/capmpar.c, CAPmPTable). The
// conversion (to_capacitor_model) applies the CAPsetup defaults and
// derivations (cap/capsetup.c): CJ from THICK and DI, and NARROW and SHORT
// from DEL.
struct CapacitorModel {
    double tnom = 0.0;          // K; CAPsetup: CKTnomTemp when not given
    bool tnom_given = false;
    double tc1 = 0.0;
    double tc2 = 0.0;
    double cap = 0.0;           // model CAP (CAPmCap)
    bool cap_given = false;
    double cj = 0.0;            // also COX
    double cjsw = 0.0;          // also CAPSW
    double defw = 10e-6;        // also W
    double defl = 0.0;          // also L
    double narrow = 0.0;
    double short_length = 0.0;  // SHORT
    double del = 0.0;
    double di = 0.0;
    double thick = 0.0;
    double bv_max = 1e99;
};

} // namespace neospice
