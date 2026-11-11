#pragma once
#include "devices/device.hpp"
#include <span>
#include <array>
#include <vector>

namespace neospice {

/// Lossless transmission line (T element), translated from ngspice 47 TRA
/// (spicelib/devices/tra: trasetup.c, tratemp.c, traload.c, traacld.c,
/// traacct.c, tratrunc.c, traparam.c).
///
/// SPICE syntax: T<name> p1+ p1- p2+ p2- Z0=val [TD=val | F=val [NL=val]]
///                       [V1= I1= V2= I2= | IC=v1,i1,v2,i2] [REL= ABS=]
///
/// TRAsetup creates four voltage-type unknowns with CKTmkVolt, in this order:
/// the port currents i1 and i2 and the internal nodes int1 and int2. Each port
/// is a conductance 1/Z0 from pos to int and a voltage source from int to neg
/// whose branch current is i1 (i2).
///
/// DC (MODEDC): V(int1)-V(neg1) = V2 + (1-CKTgmin)*Z0*I2 and the symmetric
/// equation, so V1-V2 = CKTgmin*Z0*I1.
/// Transient: the source values are TRAinput1/2, the waves V2+Z0*I2 and
/// V1+Z0*I1 delayed by TD and interpolated from the TRAdelays table.
/// AC: the delayed terms are multiplied by exp(-j*w*TD).
class TransmissionLine : public Device {
public:
    NgspiceDeviceType ngspice_device_type() const override {
        return NgspiceDeviceType::tra;
    }
    TransmissionLine(std::string name,
                     int32_t p1_pos, int32_t p1_neg,
                     int32_t p2_pos, int32_t p2_neg,
                     double z0, double td);

    // Device interface
    void declare_internal_nodes(Circuit& ckt) override;
    int32_t branch_index() const override { return br1_; }
    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages,
                  NumericMatrix& mat, std::span<double> rhs) override;
    void ac_stamp(const std::vector<double>& voltages,
                  NumericMatrix& G, NumericMatrix& C) override;
    bool ac_stamp_freq(double omega,
                       std::vector<double>& ax, int32_t nnz,
                       std::vector<std::complex<double>>& ac_rhs) override;

    // TRAaccept, called by the transient solver after each accepted
    // timepoint. Returns the breakpoint TRAaccept sets with CKTsetBreak.
    std::optional<double> accept_step(double time, const std::vector<double>& solution,
                                     const IntegratorCtx& ctx, double min_break);

    // TRAtrunc: needs the converged solution (CKTrhsOld after NIiter).
    double trunc_timestep(const IntegratorCtx& ctx,
                          const std::vector<double>& solution) const;

    // Enable or disable the transient load. When false the DC stamp is used.
    void set_transient(bool enable);

    // Seed the delay table from an operating point, or from the instance
    // initial conditions under UIC (the TRAload MODEINITTRAN block).
    void init_dc_state(const std::vector<double>& sol, bool uic = false);

    // traparam.c: V1, I1, V2, I2 (and IC, which sets the same values).
    void set_init_volt1(double v) { init_volt1_ = v; }
    void set_init_cur1(double i) { init_cur1_ = i; }
    void set_init_volt2(double v) { init_volt2_ = v; }
    void set_init_cur2(double i) { init_cur2_ = i; }
    void set_ic(double v1, double i1, double v2, double i2) {
        init_volt1_ = v1; init_cur1_ = i1; init_volt2_ = v2; init_cur2_ = i2;
    }
    // traparam.c TRA_RELTOL / TRA_ABSTOL (REL= and ABS=); TRAsetup defaults
    // both to 1.
    void set_reltol(double v) { reltol_ = v; }
    void set_abstol(double v) { abstol_ = v; }

    double z0() const { return z0_; }
    double td() const { return td_; }

    int32_t p1_pos() const { return p1p_; }
    int32_t p1_neg() const { return p1n_; }
    int32_t p2_pos() const { return p2p_; }
    int32_t p2_neg() const { return p2n_; }
    int32_t br1() const { return br1_; }
    int32_t br2() const { return br2_; }
    int32_t int1() const { return int1_; }
    int32_t int2() const { return int2_; }

    std::vector<int32_t> external_nodes() const override { return {p1p_, p1n_, p2p_, p2n_}; }

private:
    int32_t p1p_, p1n_, p2p_, p2n_;
    double z0_, td_;
    double conduct_;   // TRAtemp: 1/Z0
    int32_t br1_ = -1, br2_ = -1, int1_ = -1, int2_ = -1;

    double reltol_ = 1.0, abstol_ = 1.0;
    double init_volt1_ = 0.0, init_cur1_ = 0.0;
    double init_volt2_ = 0.0, init_cur2_ = 0.0;

    bool transient_ = false;

    // TRAinput1/2: accumulated excitation for ports 1 and 2.
    double input1_ = 0.0, input2_ = 0.0;

    // TRAdelays: triples {time, V2+Z0*I2, V1+Z0*I1}; size_delay_ is the
    // index of the last valid triple (TRAsizeDelay).
    std::vector<double> delays_;
    int size_delay_ = 0;

    double wave1(const std::vector<double>& x) const;  // V2 + Z0*I2
    double wave2(const std::vector<double>& x) const;  // V1 + Z0*I1
    void init_delays(double input1, double input2);

    // Matrix entries reserved by TRAsetup (TSTALLOC order).
    MatrixOffset ibr1_ibr2_ = -1, ibr1_int1_ = -1, ibr1_neg1_ = -1, ibr1_neg2_ = -1,
                 ibr1_pos2_ = -1, ibr2_ibr1_ = -1, ibr2_int2_ = -1, ibr2_neg1_ = -1,
                 ibr2_neg2_ = -1, ibr2_pos1_ = -1, int1_ibr1_ = -1, int1_int1_ = -1,
                 int1_pos1_ = -1, int2_ibr2_ = -1, int2_int2_ = -1, int2_pos2_ = -1,
                 neg1_ibr1_ = -1, neg2_ibr2_ = -1, pos1_int1_ = -1, pos1_pos1_ = -1,
                 pos2_int2_ = -1, pos2_pos2_ = -1;
    struct Entry { MatrixOffset TransmissionLine::* offset; int32_t TransmissionLine::* row;
                   int32_t TransmissionLine::* col; };
    static const std::array<Entry, 22> kEntries;
    void stamp_static(NumericMatrix& mat) const;
};

} // namespace neospice
