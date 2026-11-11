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
