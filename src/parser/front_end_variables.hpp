#pragma once

// Typed front-end variables: neospice's model of the ngspice 47 `set`
// variables that the front end reads with cp_getvar (frontend/variable.c).
//
// ngspice gives a variable a type when it is set:
//  - `set name=value` in spinit or .spiceinit, or as a command, types the
//    value as cp_setparse does (frontend/variable.c:387-555): a quoted value
//    is a string; otherwise ft_numparse (frontend/parser/numparse.c:40-160)
//    decides: an integral number is CP_NUM, another number CP_REAL, anything
//    else CP_STRING. `set name` alone is CP_BOOL true.
//  - `-D name=value` on the command line is always CP_STRING, and `-D name`
//    is CP_BOOL true (main.c:984-999).
// A consumer that reads a number (cp_getvar(name, CP_NUM, ...)) therefore
// ignores `-D ps_global_tmodels=1` but honours `set ps_global_tmodels=1`
// (udevices::get_numeric_variable). neospice keeps the type, so the same
// distinction holds: the CLI's `--set` is the `set` form, its `-D` the
// command-line form, and Simulator::set_variable takes a typed value.

#include "parser/udevices/context.hpp"

#include <string>

namespace neospice {

using FrontEndVariable = udevices::Variable;
using FrontEndVariables = udevices::VariableTable;

// ft_numparse(&s, whole = FALSE, &val) (numparse.c:40-160): +1 integral
// number, 0 other number, -1 no number.
int set_value_numparse(const std::string& text, double& value);

// The value of `set name=value` as cp_setparse types it (no list values).
FrontEndVariable set_command_value(const std::string& value);

// Apply one `set` assignment, `name=value` or `name`, to `vars`.
// Returns the variable name.
std::string apply_set_assignment(FrontEndVariables& vars, const std::string& assignment);

// Apply one command-line `-D name=value` or `-D name` to `vars`.
// Returns the variable name.
std::string apply_define_option(FrontEndVariables& vars, const std::string& assignment);

}  // namespace neospice
