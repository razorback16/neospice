#pragma once

#include "core/circuit.hpp"
#include "parser/model_cards.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace neospice {

// Binned MOS models: ngspice 47 INPgetModBin (spicelib/parser/inpgmod.c). An
// M card may name "nch" when the deck has models "nch.1", "nch.2", ... with
// LMIN, LMAX, WMIN and WMAX; the scaled L and W of the card pick the model.

/// The limits of a model card that can be a bin.
struct MosModelBin {
    double lmin = 0.0, lmax = 0.0, wmin = 0.0, wmax = 0.0;

    /// in_range: both limits belong to the bin, each within 1e-9.
    [[nodiscard]] bool holds(double l, double w) const;
};

/// model_name_match (misc/string.c) with result 2: the length of "nch" in the
/// model name "nch.<digits>", or 0 when the name has no such ending. The
/// name proper starts at `start`; an instance prefix of a subcircuit model
/// precedes it.
std::size_t mos_bin_base_length(std::string_view name, std::size_t start = 0);

/// The bin limits of a card, or nullopt when 47 does not bin its model type
/// (only the BSIM3, BSIM4, HiSIM2 and HiSIM_HV levels are binned) or when it
/// lacks one of the four limits.
std::optional<MosModelBin> mos_model_bin(const ModelCard& card);

/// The bin of a card named "nch.<digits>" for the circuit API, or nullopt.
std::optional<Circuit::ModelCardHolder::MosBin> mos_bin_of_card(const ModelCard& card);

/// L and W of an M card for the bin search, before .options scale.
struct MosBinSize {
    double l = 0.0;
    double w = 0.0;  // W, or W/NF as `wnflag` asks for
};

/// Reads L, W, NF and WNFLAG from the tokens after the model name, or nullopt
/// when the card lacks L or W. W is divided by NF when WNFLAG is not 0 on the
/// card, or when the card has none and the `wnflag` variable is not 0.
std::optional<MosBinSize> mos_bin_size(const std::vector<std::string>& tokens,
                                       std::size_t first, int wnflag);

} // namespace neospice
