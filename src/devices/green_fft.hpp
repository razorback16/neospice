#pragma once
// The real FFT that ngspice 47 uses for the 1/f noise of TRNOISE sources when
// it is built without FFTW, as the reference build is (frontend/trannoise,
// maths/fft).
#include <vector>

namespace neospice {

class GreenFft {
public:
    /// Tables for transforms of 2^m points, m >= 1.
    explicit GreenFft(int m);

    /// rffts: in place, to Re(0), Re(N/2), Re(1), Im(1), Re(2), Im(2), ...
    void forward(double* data);
    /// riffts: the inverse of forward(), in place.
    void inverse(double* data);
    /// rspectprod: the product of two such spectra.
    void spectrum_product(double* a, double* b, double* out) const;

private:
    int m_;
    std::vector<double> cos_table_;
    std::vector<short> bit_reversed_;
};

}  // namespace neospice
