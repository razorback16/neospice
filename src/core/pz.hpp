#pragma once
#include "core/sim_status.hpp"
#include <complex>
#include <memory>
#include <string>
#include <vector>

namespace neospice {

struct Circuit;
struct DCResult;

enum class PZType { POLES, ZEROS, BOTH };
enum class PZTransferType { VOLTAGE, CURRENT };

struct PZResult {
    std::vector<std::complex<double>> poles;
    std::vector<std::complex<double>> zeros;
    PZType type;
    PZTransferType transfer_type;
    std::string input_pos, input_neg;
    std::string output_pos, output_neg;
    bool save_given = false;  // the deck has a .save card (see NoiseResult)
    SimStatus status;
    // .options keepopinfo: the "Distortion Operating Point" plot ngspice 47
    // writes before the pole-zero plot (pzan.c:53-65;
    // keepopinfo_operating_point in core/ac.hpp). A pointer: circuit.hpp
    // includes this header, so DCResult is incomplete here.
    std::shared_ptr<const DCResult> keepopinfo_plot;
};

PZResult solve_pz(Circuit& ckt,
                  const std::string& in_pos, const std::string& in_neg,
                  const std::string& out_pos, const std::string& out_neg,
                  PZTransferType transfer, PZType type);

} // namespace neospice
