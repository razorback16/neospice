// Translated from ngspice 47 src/xspice/icm/analog/xfer/cfunc.mod (cm_xfer)
// and the analog port handling of src/xspice/mif/mifload.c.
// Public Domain - Georgia Tech Research Corporation (XSPICE).

#include "devices/xspice_xfer.hpp"
#include "devices/xspice_input_limiter.hpp"
#include <cmath>
#include <stdexcept>

namespace neospice {

namespace {
constexpr double PI = 3.141592653589793238462643383279502884197;
}

XspiceXfer::XspiceXfer(std::string name,
                       int32_t in_pos, int32_t in_neg,
                       int32_t out_pos, int32_t out_neg, bool voltage_output,
                       std::vector<double> table, bool ri, bool db, bool rad)
    : Device(std::move(name))
    , in_pos_(in_pos)
    , in_neg_(in_neg)
    , out_pos_(out_pos)
    , out_neg_(out_neg)
    , voltage_output_(voltage_output)
{
    // cm_xfer INIT with span 3 and offset 1: the table is rows of
    // frequency, a, b, and must be non-empty, whole rows, with
    // non-negative non-decreasing frequencies.
    constexpr std::size_t span = 3;
    const std::size_t size = table.size();
    bool bad = size % span != 0 || size == 0;
    if (!bad) {
        for (std::size_t i = 0; i + span < size; i += span) {
            if (table[i] < 0 || table[i + span] < table[i]) {
                bad = true;
                break;
            }
        }
    }
    if (bad) return;  // "Error: badly formed table." - no table, no output
    table_ok_ = true;

    const std::size_t rows = size / span;
    f_.resize(rows);
    s_.resize(rows);
    for (std::size_t i = 0, j = 0; i < rows; ++i, j += span) {
        double a = table[j + 1];
        double b = table[j + 2];
        f_[i] = table[j] * 2.0 * PI;
        if (ri) {
            s_[i] = {a, b};
        } else {
            if (db) a = std::pow(10, a / 20);
            if (!rad) b *= 2 * PI / 360;
            s_[i] = {a * std::cos(b), a * std::sin(b)};
        }
    }
}

std::complex<double> XspiceXfer::ac_gain(double rv) const {
    if (!table_ok_) return {0.0, 0.0};
    const std::size_t size = f_.size();
    if (rv <= f_[0]) return s_[0];
    if (rv >= f_[size - 1]) return s_[size - 1];
    std::size_t i = 0;
    for (; i < size; i++)
        if (f_[i] > rv) break;
    const double factor = (rv - f_[i - 1]) / (f_[i] - f_[i - 1]);
    return {s_[i - 1].real() + factor * (s_[i].real() - s_[i - 1].real()),
            s_[i - 1].imag() + factor * (s_[i].imag() - s_[i - 1].imag())};
}

void XspiceXfer::stamp_pattern(SparsityBuilder& builder) const {
    if (voltage_output_) {
        if (branch_idx_ < 0)
            throw std::logic_error("XspiceXfer::stamp_pattern called before branch assignment");
        // MIFsetup TSTALLOC order for a voltage output, then the VCVS
        // control entries of the input port.
        stamp_if_not_ground(builder, out_pos_, branch_idx_);
        stamp_if_not_ground(builder, out_neg_, branch_idx_);
        stamp_if_not_ground(builder, branch_idx_, out_pos_);
        stamp_if_not_ground(builder, branch_idx_, out_neg_);
        stamp_if_not_ground(builder, branch_idx_, in_pos_);
        stamp_if_not_ground(builder, branch_idx_, in_neg_);
    } else {
        // VCIS control entries: pos/neg output nodes by pos/neg input nodes.
        stamp_if_not_ground(builder, out_pos_, in_pos_);
        stamp_if_not_ground(builder, out_pos_, in_neg_);
        stamp_if_not_ground(builder, out_neg_, in_pos_);
        stamp_if_not_ground(builder, out_neg_, in_neg_);
    }
}

void XspiceXfer::assign_offsets(const SparsityPattern& pattern) {
    if (voltage_output_) {
        off_pos_branch_ = offset_if_not_ground(pattern, out_pos_, branch_idx_);
        off_neg_branch_ = offset_if_not_ground(pattern, out_neg_, branch_idx_);
        off_branch_pos_ = offset_if_not_ground(pattern, branch_idx_, out_pos_);
        off_branch_neg_ = offset_if_not_ground(pattern, branch_idx_, out_neg_);
        off_branch_poscntl_ = offset_if_not_ground(pattern, branch_idx_, in_pos_);
        off_branch_negcntl_ = offset_if_not_ground(pattern, branch_idx_, in_neg_);
    } else {
        off_out_pos_in_pos_ = offset_if_not_ground(pattern, out_pos_, in_pos_);
        off_out_pos_in_neg_ = offset_if_not_ground(pattern, out_pos_, in_neg_);
        off_out_neg_in_pos_ = offset_if_not_ground(pattern, out_neg_, in_pos_);
        off_out_neg_in_neg_ = offset_if_not_ground(pattern, out_neg_, in_neg_);
    }
}

void XspiceXfer::evaluate(const std::vector<double>& voltages,
                          NumericMatrix& mat, std::span<double> rhs) {
    not_converged_ = false;

    // MIFload: fetch the input for this iteration (mode-dependent source,
    // conv_limit clipping) and save it to state 0 as old_input.
    const double vp = (in_pos_ >= 0) ? voltages[in_pos_] : 0.0;
    const double vn = (in_neg_ >= 0) ? voltages[in_neg_] : 0.0;
    std::vector<double> inputs{vp - vn};
    if (xspice_limit_analog_inputs(inputs, last_inputs_, input_state0_,
                                   input_state1_))
        not_converged_ = true;

    // cm_xfer, DC and transient: OUTPUT(out) = table->s[0].real * INPUT(in).
    // A table INIT rejected leaves the output at MIFload's zero. The model
    // sets no partial.
    const double out = table_ok_ ? s_[0].real() * inputs[0] : 0.0;

    if (voltage_output_) {
        add_if_valid(mat, off_pos_branch_, 1.0);
        add_if_valid(mat, off_neg_branch_, -1.0);
        add_if_valid(mat, off_branch_pos_, 1.0);
        add_if_valid(mat, off_branch_neg_, -1.0);
        add_rhs_if_valid(rhs, branch_idx_, out);
    } else {
        add_rhs_if_valid(rhs, out_pos_, -out);
        add_rhs_if_valid(rhs, out_neg_, out);
    }
}

void XspiceXfer::ac_stamp(const std::vector<double>& /*voltages*/,
                          NumericMatrix& G, NumericMatrix& /*C*/) {
    // In AC MIFload loads only the +-1 entries of a voltage output; the
    // complex gain is stamped per frequency by ac_stamp_freq.
    if (!voltage_output_) return;
    add_if_valid(G, off_pos_branch_, 1.0);
    add_if_valid(G, off_neg_branch_, -1.0);
    add_if_valid(G, off_branch_pos_, 1.0);
    add_if_valid(G, off_branch_neg_, -1.0);
}

bool XspiceXfer::ac_stamp_freq(double omega, std::vector<double>& ax,
                               int32_t /*nnz*/,
                               std::vector<std::complex<double>>& /*ac_rhs*/) {
    const std::complex<double> g = ac_gain(omega);
    const auto stamp = [&](MatrixOffset offset, std::complex<double> value) {
        if (offset >= 0) {
            ax[2 * offset] += value.real();
            ax[2 * offset + 1] += value.imag();
        }
    };
    if (voltage_output_) {
        // MIF_VCVS: branch_poscntl -= gain, branch_negcntl += gain.
        stamp(off_branch_poscntl_, -g);
        stamp(off_branch_negcntl_, g);
    } else {
        // MIF_VCIS: pos_poscntl += gain, pos_negcntl -= gain, and the
        // negative output row the opposite.
        stamp(off_out_pos_in_pos_, g);
        stamp(off_out_pos_in_neg_, -g);
        stamp(off_out_neg_in_pos_, -g);
        stamp(off_out_neg_in_neg_, g);
    }
    return true;
}

} // namespace neospice
