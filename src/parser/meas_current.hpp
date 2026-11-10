#pragma once
// Current probes of devices without a branch, read as ngspice 47 reads them.
//
// ngspice 47 inp_meas_current (inpcom.c:8790-9023, called from inp_readall
// at inpcom.c:1203 outside spice3 mode) runs on the deck text before any
// subcircuit is expanded:
//   1. Every i(xyz) on a device card (not a dot card, not inside .control)
//      whose name does not start with 'v' is rewritten to i(v_xyz). The
//      'i' must follow an arithmetic character, '{', '=' or white space; a
//      %i( on an XSPICE A card is a port type and stays. The card text is
//      the one stripWhiteSpacesInsideParens returns.
//   2. For each such probe, the device xyz is looked up on the same level:
//      the top level, or the body of the subcircuit holding the probe
//      (nested definitions are skipped; other hierarchy levels are not
//      searched). Its first node n1 becomes n1_vmeas_<k>, and the card
//        v_xyz n1 n1_vmeas_<k> 0
//      follows it, so i(v_xyz) is the current into the device's first
//      terminal. A linear E or H card (no '=' and no POLY) has its own
//      branch: there the rewrite is undone and i(xyz) stays.
// A probe whose device is not found keeps the i(v_xyz) name, and the
// circuit binding later reports the unknown source.
//
// neospice runs this on the flat token lines before subcircuit extraction,
// after the inp_poly_2g6_compat step and before the inp_compat steps, as 47
// orders it. A rewritten card is split into tokens again.

#include "parser/tokenizer.hpp"
#include <vector>

namespace neospice {

/// Apply ngspice 47 inp_meas_current to the deck lines.
void meas_current(std::vector<TokenizedLine>& lines);

} // namespace neospice
