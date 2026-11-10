#pragma once
// Target of a translated ngspice 47 DEVacLoad routine.
//
// ngspice stamps a complex matrix element through one pointer: the real part
// at *(ptr) and the imaginary part at *(ptr + 1). The migrator translates the
// two forms to mat.add(ptr, v) and mat.add_imag(ptr, v), where mat is the
// UcbAcMatrix that ckt->acmat points to.
//
// The AC drivers build G + jwC from Device::ac_stamp() and then call
// Device::ac_stamp_freq() at each frequency. A device that runs its acLoad
// routine for both does this:
//
//   ac_stamp(G, C):         acLoad with CKTomega = 1 into the split target.
//                           Real parts go to G and imaginary parts to C, so
//                           G + jwC is the 47 matrix when the admittance is
//                           linear in omega.
//   ac_stamp_freq(omega):   only when the admittance is not linear in omega
//                           (frequency-dependent conductances, NQS). acLoad
//                           with CKTomega = omega is added to the complex
//                           array, and the omega = 1 split values that
//                           ac_stamp() put in the base (G + jwC) are taken
//                           out. The result is the 47 matrix at omega.
#include "core/matrix.hpp"

#include <vector>

namespace neospice {

class UcbAcMatrix {
public:
    /// Split form: real parts into G, imaginary parts into C.
    UcbAcMatrix(NumericMatrix& g, NumericMatrix& c) : g_(&g), c_(&c) {}

    /// Complex form: ax[2k] is the real part and ax[2k+1] the imaginary part
    /// of element k. Each part is multiplied by its scale before it is added.
    UcbAcMatrix(std::vector<double>& ax, double re_scale, double im_scale)
        : ax_(&ax), re_scale_(re_scale), im_scale_(im_scale) {}

    void add(MatrixOffset off, double v) {
        if (off < 0) return;
        if (ax_) (*ax_)[2 * static_cast<std::size_t>(off)] += re_scale_ * v;
        else     g_->add(off, v);
    }

    void add_imag(MatrixOffset off, double v) {
        if (off < 0) return;
        if (ax_) (*ax_)[2 * static_cast<std::size_t>(off) + 1] += im_scale_ * v;
        else     c_->add(off, v);
    }

private:
    NumericMatrix* g_ = nullptr;
    NumericMatrix* c_ = nullptr;
    std::vector<double>* ax_ = nullptr;
    double re_scale_ = 1.0;
    double im_scale_ = 1.0;
};

/// ac_stamp(): run the acLoad routine at omega = 1 into G and C.
/// `run(UcbAcMatrix&, double omega)` calls the translated routine.
template <class Run>
inline void ucb_ac_stamp_split(NumericMatrix& G, NumericMatrix& C, Run&& run) {
    UcbAcMatrix target(G, C);
    run(target, 1.0);
}

/// ac_stamp_freq(): replace the device's omega = 1 split contribution in the
/// base G + jwC by the acLoad matrix at omega.
template <class Run>
inline void ucb_ac_stamp_exact(double omega, std::vector<double>& ax, Run&& run) {
    UcbAcMatrix exact(ax, 1.0, 1.0);
    run(exact, omega);
    UcbAcMatrix base(ax, -1.0, -omega);
    run(base, 1.0);
}

} // namespace neospice
