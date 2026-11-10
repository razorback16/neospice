// Lossless transmission line, translated from ngspice 47 TRA
// (third_party/ngspice47-reference/source/src/spicelib/devices/tra).
#include "devices/tline.hpp"
#include <span>
#include "core/circuit.hpp"   // tls_integrator_ctx
#include "core/ckt_mode.hpp"
#include <algorithm>
#include <cmath>
#include <complex>

namespace neospice {

TransmissionLine::TransmissionLine(std::string name,
                                   int32_t p1_pos, int32_t p1_neg,
                                   int32_t p2_pos, int32_t p2_neg,
                                   double z0, double td)
    : Device(std::move(name)),
      p1p_(p1_pos), p1n_(p1_neg),
      p2p_(p2_pos), p2n_(p2_neg),
      z0_(z0), td_(td),
      conduct_(1.0 / z0)   // tratemp.c: TRAconduct = 1/TRAimped
{
}

// ---------------------------------------------------------------------------
// TRAsetup: four CKTmkVolt unknowns and the 22 TSTALLOC entries
// ---------------------------------------------------------------------------

void TransmissionLine::declare_internal_nodes(Circuit& ckt) {
    const auto make = [&](const char* suffix) {
        const auto index = static_cast<int32_t>(ckt.node("__" + name() + "_" + suffix));
        ckt.mark_internal_node(index);
        return index;
    };
    br1_ = make("i1");
    br2_ = make("i2");
    int1_ = make("int1");
    int2_ = make("int2");
}

const std::array<TransmissionLine::Entry, 22> TransmissionLine::kEntries = {{
    {&TransmissionLine::ibr1_ibr2_, &TransmissionLine::br1_, &TransmissionLine::br2_},
    {&TransmissionLine::ibr1_int1_, &TransmissionLine::br1_, &TransmissionLine::int1_},
    {&TransmissionLine::ibr1_neg1_, &TransmissionLine::br1_, &TransmissionLine::p1n_},
    {&TransmissionLine::ibr1_neg2_, &TransmissionLine::br1_, &TransmissionLine::p2n_},
    {&TransmissionLine::ibr1_pos2_, &TransmissionLine::br1_, &TransmissionLine::p2p_},
    {&TransmissionLine::ibr2_ibr1_, &TransmissionLine::br2_, &TransmissionLine::br1_},
    {&TransmissionLine::ibr2_int2_, &TransmissionLine::br2_, &TransmissionLine::int2_},
    {&TransmissionLine::ibr2_neg1_, &TransmissionLine::br2_, &TransmissionLine::p1n_},
    {&TransmissionLine::ibr2_neg2_, &TransmissionLine::br2_, &TransmissionLine::p2n_},
    {&TransmissionLine::ibr2_pos1_, &TransmissionLine::br2_, &TransmissionLine::p1p_},
    {&TransmissionLine::int1_ibr1_, &TransmissionLine::int1_, &TransmissionLine::br1_},
    {&TransmissionLine::int1_int1_, &TransmissionLine::int1_, &TransmissionLine::int1_},
    {&TransmissionLine::int1_pos1_, &TransmissionLine::int1_, &TransmissionLine::p1p_},
    {&TransmissionLine::int2_ibr2_, &TransmissionLine::int2_, &TransmissionLine::br2_},
    {&TransmissionLine::int2_int2_, &TransmissionLine::int2_, &TransmissionLine::int2_},
    {&TransmissionLine::int2_pos2_, &TransmissionLine::int2_, &TransmissionLine::p2p_},
    {&TransmissionLine::neg1_ibr1_, &TransmissionLine::p1n_, &TransmissionLine::br1_},
    {&TransmissionLine::neg2_ibr2_, &TransmissionLine::p2n_, &TransmissionLine::br2_},
    {&TransmissionLine::pos1_int1_, &TransmissionLine::p1p_, &TransmissionLine::int1_},
    {&TransmissionLine::pos1_pos1_, &TransmissionLine::p1p_, &TransmissionLine::p1p_},
    {&TransmissionLine::pos2_int2_, &TransmissionLine::p2p_, &TransmissionLine::int2_},
    {&TransmissionLine::pos2_pos2_, &TransmissionLine::p2p_, &TransmissionLine::p2p_},
}};

void TransmissionLine::stamp_pattern(SparsityBuilder& builder) const {
    for (const auto& e : kEntries)
        stamp_if_not_ground(builder, this->*e.row, this->*e.col);
}

void TransmissionLine::assign_offsets(const SparsityPattern& pattern) {
    for (const auto& e : kEntries)
        this->*e.offset = offset_if_not_ground(pattern, this->*e.row, this->*e.col);
}

// The part of TRAload and TRAacLoad that does not depend on the mode.
void TransmissionLine::stamp_static(NumericMatrix& mat) const {
    add_if_valid(mat, pos1_pos1_, conduct_);
    add_if_valid(mat, pos1_int1_, -conduct_);
    add_if_valid(mat, neg1_ibr1_, -1.0);
    add_if_valid(mat, pos2_pos2_, conduct_);
    add_if_valid(mat, neg2_ibr2_, -1.0);
    add_if_valid(mat, int1_pos1_, -conduct_);
    add_if_valid(mat, int1_int1_, conduct_);
    add_if_valid(mat, int1_ibr1_, 1.0);
    add_if_valid(mat, int2_int2_, conduct_);
    add_if_valid(mat, int2_ibr2_, 1.0);
    add_if_valid(mat, ibr1_neg1_, -1.0);
    add_if_valid(mat, ibr1_int1_, 1.0);
    add_if_valid(mat, ibr2_neg2_, -1.0);
    add_if_valid(mat, ibr2_int2_, 1.0);
    add_if_valid(mat, pos2_int2_, -conduct_);
    add_if_valid(mat, int2_pos2_, -conduct_);
}

double TransmissionLine::wave1(const std::vector<double>& x) const {
    const auto v = [&](int32_t i) { return i >= 0 ? x[i] : 0.0; };
    return (v(p2p_) - v(p2n_)) + v(br2_) * z0_;
}

double TransmissionLine::wave2(const std::vector<double>& x) const {
    const auto v = [&](int32_t i) { return i >= 0 ? x[i] : 0.0; };
    return (v(p1p_) - v(p1n_)) + v(br1_) * z0_;
}

// TRAload MODEINITTRAN: three delay points at -2*TD, -TD and 0.
void TransmissionLine::init_delays(double input1, double input2) {
    input1_ = input1;
    input2_ = input2;
    delays_.assign(15, 0.0);   // trasetup.c allocates 15 doubles
    delays_[0] = -2 * td_;
    delays_[3] = -td_;
    delays_[6] = 0;
    delays_[1] = delays_[4] = delays_[7] = input1;
    delays_[2] = delays_[5] = delays_[8] = input2;
    size_delay_ = 2;
}

// ---------------------------------------------------------------------------
// TRAload
// ---------------------------------------------------------------------------

void TransmissionLine::evaluate(const std::vector<double>& x,
                                NumericMatrix& mat, std::span<double> rhs) {
    stamp_static(mat);
    const IntegratorCtx* ctx = tls_integrator_ctx;
    const int mode = ctx ? ctx->mode : MODEDCOP_BIT;
    if (!transient_ || (mode & MODEDC_BIT)) {
        const double gmin = (ctx && ctx->options) ? ctx->options->gmin : 1e-12;
        add_if_valid(mat, ibr1_pos2_, -1.0);
        add_if_valid(mat, ibr1_neg2_, 1.0);
        add_if_valid(mat, ibr1_ibr2_, -(1 - gmin) * z0_);
        add_if_valid(mat, ibr2_pos1_, -1.0);
        add_if_valid(mat, ibr2_neg1_, 1.0);
        add_if_valid(mat, ibr2_ibr1_, -(1 - gmin) * z0_);
        return;
    }
    if (mode & MODEINITTRAN_BIT) {
        if (mode & MODEUIC_BIT)
            init_delays(init_volt2_ + init_cur2_ * z0_, init_volt1_ + init_cur1_ * z0_);
        else
            init_delays(wave1(x), wave2(x));
    } else if ((mode & MODEINITPRED_BIT) && !delays_.empty()) {
        const double t = ctx->current_time - td_;
        int i;
        for (i = 2; i < size_delay_ && delays_[3 * i] <= t; i++) {}
        const double t1 = delays_[3 * (i - 2)];
        const double t2 = delays_[3 * (i - 1)];
        const double t3 = delays_[3 * i];
        // traload.c `continue`: this load leaves the RHS without the inputs.
        if ((t2 - t1) == 0 || (t3 - t2) == 0) return;
        double f1 = (t - t2) * (t - t3);
        double f2 = (t - t1) * (t - t3);
        double f3 = (t - t1) * (t - t2);
        f1 /= (t1 - t2);
        f2 /= (t2 - t1);
        f2 /= (t2 - t3);
        f3 /= (t2 - t3);
        if ((t3 - t1) == 0) {
            f1 = 0;
            f2 = 0;
        } else {
            f1 /= (t1 - t3);
            f3 /= (t1 - t3);
        }
        input1_ = f1 * delays_[3 * (i - 2) + 1] + f2 * delays_[3 * (i - 1) + 1] +
                  f3 * delays_[3 * i + 1];
        input2_ = f1 * delays_[3 * (i - 2) + 2] + f2 * delays_[3 * (i - 1) + 2] +
                  f3 * delays_[3 * i + 2];
    }
    add_rhs_if_valid(rhs, br1_, input1_);
    add_rhs_if_valid(rhs, br2_, input2_);
}

// ---------------------------------------------------------------------------
// TRAacLoad
// ---------------------------------------------------------------------------

void TransmissionLine::ac_stamp(const std::vector<double>& /*voltages*/,
                                NumericMatrix& G, NumericMatrix& /*C*/) {
    stamp_static(G);
}

bool TransmissionLine::ac_stamp_freq(double omega,
                                      std::vector<double>& ax, int32_t /*nnz*/,
                                      std::vector<std::complex<double>>& /*ac_rhs*/) {
    const double real = std::cos(-omega * td_);
    const double imag = std::sin(-omega * td_);
    const auto add = [&](MatrixOffset off, double re, double im) {
        if (off >= 0) {
            ax[2 * off] += re;
            ax[2 * off + 1] += im;
        }
    };
    add(ibr1_pos2_, -real, -imag);
    add(ibr1_neg2_, real, imag);
    add(ibr1_ibr2_, -real * z0_, -imag * z0_);
    add(ibr2_pos1_, -real, -imag);
    add(ibr2_neg1_, real, imag);
    add(ibr2_ibr1_, -real * z0_, -imag * z0_);
    return true;
}

// ---------------------------------------------------------------------------
// TRAaccept
// ---------------------------------------------------------------------------

std::optional<double> TransmissionLine::accept_step(double time,
        const std::vector<double>& solution, const IntegratorCtx& ctx,
        double min_break) {
    if (delays_.empty()) return std::nullopt;
    if ((time - td_) > delays_[6]) {
        // shift!
        int i;
        for (i = 2; i < size_delay_ && (time - td_ > delays_[3 * i]); i++) {}
        i -= 2;
        for (int j = i; j <= size_delay_; j++) {
            delays_[3 * (j - i)] = delays_[3 * j];
            delays_[3 * (j - i) + 1] = delays_[3 * j + 1];
            delays_[3 * (j - i) + 2] = delays_[3 * j + 2];
        }
        size_delay_ -= i;
    }
    std::optional<double> breakpoint;
    if (time - delays_[3 * size_delay_] > min_break) {
        size_delay_++;
        if (delays_.size() < static_cast<size_t>(3 * (size_delay_ + 1)))
            delays_.resize(3 * (size_delay_ + 1) + 15, 0.0);
        delays_[3 * size_delay_] = time;
        delays_[3 * size_delay_ + 1] = wave1(solution);
        delays_[3 * size_delay_ + 2] = wave2(solution);
        const double v1 = delays_[1 + 3 * size_delay_];
        const double v2 = delays_[1 + 3 * (size_delay_ - 1)];
        const double v3 = delays_[1 + 3 * (size_delay_ - 2)];
        const double v4 = delays_[2 + 3 * size_delay_];
        const double v5 = delays_[2 + 3 * (size_delay_ - 1)];
        const double v6 = delays_[2 + 3 * (size_delay_ - 2)];
        const double d1 = (v1 - v2) / ctx.delta_old[0];
        const double d2 = (v2 - v3) / ctx.delta_old[1];
        const double d3 = (v4 - v5) / ctx.delta_old[0];
        const double d4 = (v5 - v6) / ctx.delta_old[1];
        if ((std::fabs(d1 - d2) >= reltol_ * std::max(std::fabs(d1), std::fabs(d2)) + abstol_) ||
            (std::fabs(d3 - d4) >= reltol_ * std::max(std::fabs(d3), std::fabs(d4)) + abstol_)) {
            // Derivative changed - need to schedule after delay
            const double when = delays_[3 * size_delay_ - 3] + td_;
            if (when > time) breakpoint = when;
        }
    }
    return breakpoint;
}

// ---------------------------------------------------------------------------
// TRAtrunc
// ---------------------------------------------------------------------------

double TransmissionLine::trunc_timestep(const IntegratorCtx& ctx,
        const std::vector<double>& solution) const {
    double time_step = 1e30;
    if (!transient_ || delays_.empty()) return time_step;
    const double v1 = wave1(solution);
    const double v2 = delays_[1 + 3 * size_delay_];
    const double v3 = delays_[1 + 3 * (size_delay_ - 1)];
    const double v4 = wave2(solution);
    const double v5 = delays_[2 + 3 * size_delay_];
    const double v6 = delays_[2 + 3 * (size_delay_ - 1)];
    const double d1 = (v1 - v2) / ctx.delta_old[1];
    const double d2 = (v2 - v3) / ctx.delta_old[2];
    const double d3 = (v4 - v5) / ctx.delta_old[1];
    const double d4 = (v5 - v6) / ctx.delta_old[2];
    if ((std::fabs(d1 - d2) >= reltol_ * std::max(std::fabs(d1), std::fabs(d2)) + abstol_) ||
        (std::fabs(d3 - d4) >= reltol_ * std::max(std::fabs(d3), std::fabs(d4)) + abstol_)) {
        // the previous timepoint plus the delay, minus current time
        const double tmp = delays_[3 * size_delay_] + td_ - ctx.current_time;
        time_step = std::min(time_step, tmp);
    }
    return time_step;
}

// ---------------------------------------------------------------------------
// init_dc_state / set_transient
// ---------------------------------------------------------------------------

void TransmissionLine::init_dc_state(const std::vector<double>& sol, bool uic) {
    if (uic)
        init_delays(init_volt2_ + init_cur2_ * z0_, init_volt1_ + init_cur1_ * z0_);
    else
        init_delays(wave1(sol), wave2(sol));
}

void TransmissionLine::set_transient(bool enable) {
    transient_ = enable;
    if (!enable) {
        delays_.clear();
        size_delay_ = 0;
        input1_ = input2_ = 0.0;
    }
}

} // namespace neospice
