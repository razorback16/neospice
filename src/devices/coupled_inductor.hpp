#pragma once
#include "devices/device.hpp"
#include <span>
#include "devices/inductor.hpp"

namespace neospice {

/// Coupled inductor (K element): mutual inductance between two inductors,
/// ngspice 47's MUT device (ind/mut*.c).
///
/// SPICE syntax: Kname L1 L2 coupling_coefficient
///
/// MUTtemp (muttemp.c) sets M = k * sqrt(fabs(L1 * L2)) from the inductances
/// INDtemp has processed (INDinduct: temperature factor and SCALE, not M).
/// The mutual flux M * i(partner) is part of each inductor's flux state
/// (indload.c), so integration, UIC and truncation (INDtrunc) follow the
/// inductors. The K device itself stamps only the branch cross terms:
///   transient: mat[br1, br2] -= M * ag[0],  mat[br2, br1] -= M * ag[0]
///   AC (mutacld.c): -j * omega * M at the same positions.
class CoupledInductor : public Device {
public:
    bool restart() override { return true; }
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::mut;
    }
    CoupledInductor(std::string name, Inductor* l1, Inductor* l2, double coupling);

    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;

    /// MUTtemp. Runs after the inductors' INDtemp: K devices follow L devices
    /// in the load order and are created after the inductors they name.
    void process_temperature(double sim_temp, double sim_tnom) override;

    /// MUT has no truncation routine; the mutual flux is in the inductors'.
    bool has_trunc() const override { return false; }

    double coupling() const { return coupling_; }
    double mutual_inductance() const { return mutual_; }
    Inductor* inductor1() const { return l1_; }
    Inductor* inductor2() const { return l2_; }

private:
    void compute_mutual();

    Inductor* l1_;
    Inductor* l2_;
    double coupling_;      // MUTcoupling (k)
    double mutual_ = 0.0;  // MUTfactor (M = k * sqrt(|L1 * L2|))

    MatrixOffset off_br1_br2_ = -1;  // (branch_L1, branch_L2)
    MatrixOffset off_br2_br1_ = -1;  // (branch_L2, branch_L1)
};

} // namespace neospice
