#pragma once
#include "devices/device.hpp"
#include "parser/model_cards.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace neospice {

class Circuit;

/// The URC model parameters (ngspice 47 urc/urcmpar.c), with the defaults
/// URCsetup gives the ones not on the card.
struct UrcModel {
    double k = 1.5;           // K, propagation constant
    double fmax = 1e9;        // FMAX
    double r_per_l = 1000.0;  // RPERL
    double c_per_l = 1e-12;   // CPERL
    double is_per_l = 0.0;    // ISPERL
    double rs_per_l = 0.0;    // RSPERL
    bool is_per_l_given = false;
};

/// Converts a .model card of type URC. Throws UnsupportedInputError for a
/// model with TEMPER expressions.
UrcModel to_urc_model(const ModelCard& card);

/// Uniform distributed RC line (U element with a URC model): the instance of
/// ngspice 47 spicelib/devices/urc. It loads nothing. URCsetup builds the
/// line from resistors and capacitors or diodes, which expand_urc() adds.
class UrcLine : public Device {
public:
    /// `lumps` is N, or 0 when the card does not give it.
    UrcLine(std::string name, int32_t pos, int32_t neg, int32_t gnd, double length, int lumps,
            bool lumps_given, std::string model_name, const UrcModel& model);

    NgspiceDeviceType ngspice_device_type() const override { return NgspiceDeviceType::urc; }
    std::string device_type() const override { return "U"; }
    bool has_trunc() const override { return false; }
    std::vector<int32_t> external_nodes() const override { return {pos_, neg_, gnd_}; }
    void stamp_pattern(SparsityBuilder&) const override {}
    void assign_offsets(const SparsityPattern&) override {}
    void evaluate(const std::vector<double>&, NumericMatrix&, std::span<double>) override {}

    double length() const { return length_; }
    int lumps() const { return lumps_; }
    const std::string& model_name() const { return model_name_; }

    /// URCsetup (urcsetup.c) for this instance: the nodes <name>#hi<i> and
    /// <name>#lo<i> and the elements <name>#rlo<i>, #rhi<i>, #clo<i> (#dlo<i>)
    /// and #chi<i> (#dhi<i>). `added` is called with each new element and the
    /// key of the model it belongs to.
    void expand(Circuit& ckt, const std::function<void(Device&, const std::string&)>& added) const;

private:
    int32_t pos_, neg_, gnd_;
    double length_;
    int lumps_;
    std::string model_name_;
    UrcModel model_;
};

} // namespace neospice
