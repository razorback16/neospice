#pragma once
#include "core/transient.hpp"
#include "core/dc.hpp"
#include "core/ac.hpp"
#include "core/noise.hpp"
#include "core/tf.hpp"
#include "core/pz.hpp"
#include "core/sens.hpp"
#include <string>

namespace neospice {
struct SimulationResult;

// How ngspice 47 lists one vector in a batch-mode raw file
// (frontend/outitf.c fileInit_pass2 and guess_type, :953-1041): a name that
// contains "#branch" is a current, written i(<name up to "#branch">) unless
// `keep#branch` is set, so auto_dac3#branch_1_0 and auto_dac3#branch_1_1
// are both written i(auto_dac3); "time" and "frequency" are scales written
// as they are; any other name is a voltage, written v(<name>) (a current
// input of a code model, a1#ibranch_0_0, is therefore v(a1#ibranch_0_0)).
struct RawVariable {
    std::string label;
    const char* type;  // ft_typenames: "voltage", "current", "time", ...
};
RawVariable ngspice_raw_variable(const std::string& vector_name);

void write_raw(const std::string& filepath, const TransientResult& result,
               const std::string& title = "");
void write_raw(const std::string& filepath, const DCResult& result,
               const std::string& title = "");
void write_raw(const std::string& filepath, const ACResult& result,
               const std::string& title = "");
void write_raw(const std::string& filepath, const DCSweepResult& result,
               const std::string& title = "");
// Noise writes its spectrum plot and, for a sweep, the integrated plot. These
// throw UnsupportedInputError for what neospice cannot write as ngspice 47
// does: integrated noise of devices other than resistors, .pz zeros, .sens.
void write_raw(const std::string& filepath, const NoiseResult& result,
               const std::string& title = "");
void write_raw(const std::string& filepath, const TFResult& result,
               const std::string& title = "");
void write_raw(const std::string& filepath, const PZResult& result,
               const std::string& title = "");
void write_raw(const std::string& filepath, const SensResult& result,
               const std::string& title = "");
void write_raw(const std::string& filepath, const SimulationResult& result,
               const std::string& title = "");
} // namespace neospice
