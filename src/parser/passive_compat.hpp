#pragma once
// Behavioral resistors and capacitors, lowered as ngspice 47 lowers them.
//
// ngspice 47 inp_compat (frontend/inpcom.c:6822-6995, run from inp_readall
// at inpcom.c:1205 outside spice3 mode) rewrites two kinds of R and C cards
// into behavioral networks before any subcircuit is expanded:
//
//   Rxxx n1 n2 {eq} [tc1= tc2= m= noisy=]   when the text after the nodes
//   names v(, i(, temper, hertz or time (b_transformation_wanted):
//     bRxxx n1 n2 i = v(n1, n2)/({eq}) tc1= tc2= m= reciproctc=1 reciprocm=0
//   and, with noisy=1 (or noise=1), the white-noise lines
//     bRxxx_1 n1 n2 i = i(vRxxx_3)/sqrt({eq})
//     rRxxx_2 Rxxx_3 0 1.0 tc1= tc2=
//     vRxxx_3 Rxxx_3 0 0
//
//   Cxxx n1 n2 Q={eq}   (any card containing "q="), charge form:
//     gCxxx n1 n2 Cxxx_int1 0 m
//     lCxxx Cxxx_int1 0 1
//     bCxxx 0 Cxxx_int1 i = ({eq}) tc1= tc2= reciproctc=1
//
//   Cxxx n1 n2 {eq}   naming v(, i(, temper, hertz or time, capacitance form:
//     gCxxx Cxxx_int1 0 n2 n1 m*1e9
//     rCxxx Cxxx_int1 0 1e-9
//     cCxxx Cxxx_int1 Cxxx_int2 1e-6
//     vcurrmeasCxxx Cxxx_int2 0 0
//     rCxxxpar n2 n1 1e15
//     bCxxx n1 n2 i = 1e6 * i(vcurrmeasCxxx) * ({eq}) tc1= tc2= reciproctc=1
//
// The equation is the first {...} group after the nodes (gettok_char, nested
// braces). A card selected for lowering without one stops the run ("mal
// formed resistor/capacitor instance"). tc1, tc2 and m are copied by eval_tc,
// eval_m and eval_mvalue: a number is printed with %15.8e, a {...} group is
// copied, anything else is dropped with a warning.
//
// One deliberate difference: for the capacitance form 47 prints the G gain
// as "%se9" of the m text, so with m given the gain becomes m instead of
// m*1e9 and the capacitor all but vanishes. neospice uses m*1e9; without m
// both give 1e9.
//
// neospice runs this on the token lines after meas_current, before the
// subcircuits are extracted, as 47 orders inp_meas_current and inp_compat.
// A malformed card becomes an input error card, so it fails the run at top
// level or when its subcircuit is instantiated; 47 comments out unused
// subcircuits before inp_compat.

#include "parser/tokenizer.hpp"
#include <vector>

namespace neospice {

/// ngspice 47 pspice_compat (PSpice modes): in an R, L or C card, "TC=a,b"
/// becomes "tc1=a tc2=b" and the text after the TC values is dropped.
void pspice_tc_compat(std::vector<TokenizedLine>& lines);

/// Apply the ngspice 47 inp_compat R and C rewrites to the deck lines.
void behavioral_passive_compat(std::vector<TokenizedLine>& lines);

/// ngspice 47 inpcom.c inp_remove_ws on the text of one card: the white
/// space before and after '=' is dropped, and inside {...} also the white
/// space around an arithmetic character or ','.
std::string inp_remove_ws(const std::string& text);

/// ngspice 47 inpcom.c inp_fix_param_values on the text of a .ic or .nodeset
/// card: the value of each assignment that does not read as a number, a
/// brace expression, a string or a boolean is braced up to the next white
/// space outside parentheses, for numparam to evaluate. "v(a)=vinit" becomes
/// "v(a)={vinit}" and "v(a)=v(b)=1" becomes "v(a)={v(b)=1}".
std::string inp_fix_param_values_text(const std::string& text);

} // namespace neospice
