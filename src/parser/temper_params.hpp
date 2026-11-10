#pragma once
// TEMPER-dependent .param handling and the PSpice predefined parameters, read
// as ngspice 47 reads them.
//
// ngspice 47 order (inpcompat.c, inpcom.c):
//   1. In PSpice compatibility mode (newcompat.ps), pspice_compat() puts
//        .param temp = 'temper'
//        .param vt = '(temper + 273.15) * 8.6173303e-5'
//        .param gmin = 1e-12
//      at the start of the deck, and the temp and vt lines again directly
//      after every .subckt line (inpcompat.c:687-693, 720-726).
//   2. inp_fix_temper_in_param (inpcom.c:8018) turns every .param whose
//      value names TEMPER into a zero-argument .func, then replaces each use
//      xxx with xxx() on the lines of the same subcircuit body (same nesting
//      depth and subcircuit count). A .param that receives such a call
//      becomes a .func in turn. Replacement starts after the first '=' or
//      '{' of the line, after its first token. inp_expand_macros_in_deck
//      later writes each xxx() as (body).
//   3. The expressions then carry TEMPER itself, which B sources, model
//      cards and the behavioral R/C/L lowering evaluate at the simulation
//      temperature. numparam never sees a temperature value.
//
// neospice performs steps 1 and 2 on the flat token lines before subcircuit
// extraction, writing (body) in place of xxx() directly.

#include "parser/tokenizer.hpp"
#include <vector>

namespace neospice {

/// Insert the PSpice predefined TEMP, VT and GMIN parameters (step 1).
void add_pspice_predefined_params(std::vector<TokenizedLine>& lines);

/// Functionalise every TEMPER-dependent .param (step 2) in every mode, as
/// ngspice 47 does.
void fix_temper_in_param(std::vector<TokenizedLine>& lines);

} // namespace neospice
