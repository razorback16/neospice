#pragma once
// numparam conditionals: .if(expr) / .elseif(expr) / .else / .endif, read as
// ngspice 47 reads them.
//
// ngspice 47 order (inpcom.c, numparam, inp.c):
//   1. inp_dot_if turns the text between the first '(' and the last ')' of a
//      .if or .elseif line into a brace expression. A line without both is
//      fatal ("Bad sytax in netlist line").
//   2. numparam substitutes that expression with a number while it expands
//      subcircuits, so a condition inside a subcircuit uses the parameters
//      of each instance. Every line is substituted, in active and inactive
//      branches alike, so an undefined parameter is fatal in either branch.
//      .param lines are numparam's own and are never conditional.
//   3. dotifeval/recifeval (inp.c) then walk the flattened deck and comment
//      out the lines of the branches not taken. A condition is true when
//      atoi() of the substituted number is nonzero, which is true for every
//      finite nonzero value. A nested .if is evaluated where it stands.
//
// neospice keeps the control lines through subcircuit expansion with their
// condition already evaluated per instance (step 2) and then filters the
// flattened lines (step 3).

#include "parser/tokenizer.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace neospice {

enum class DotIfKind { None, If, ElseIf, Else, EndIf };

/// Classify a line by its first token as ngspice's recifeval does.
DotIfKind dot_if_kind(const std::vector<std::string>& tokens);

/// The condition text of a .if or .elseif line: everything between the first
/// '(' and the last ')' of the line. Throws ParseError when either is absent.
std::string dot_if_condition(const TokenizedLine& line);

/// Evaluate a .if/.elseif condition in `params` and return the control line
/// with the number in place of the expression, as numparam leaves it.
TokenizedLine substitute_dot_if(const TokenizedLine& line,
                                const std::unordered_map<std::string, double>& params);

/// ngspice's syntax check counts lines starting with ".if" against lines
/// starting with ".endif" before expansion (inpcom.c) and prints a non-fatal
/// "Mismatch of .if ... .endif statements!" when they differ. Returns the
/// count of .if minus .endif in `lines`.
int dot_if_balance(const std::vector<TokenizedLine>& lines);

/// Remove the control lines and the lines of every branch not taken, as
/// ngspice's dotifeval does. Conditions not yet substituted (top level) are
/// evaluated in `params`. .param, .func and .global lines are kept in every
/// branch: ngspice consumes them before the conditional pass.
std::vector<TokenizedLine> apply_dot_if(std::vector<TokenizedLine> lines,
                                        const std::unordered_map<std::string, double>& params);

} // namespace neospice
