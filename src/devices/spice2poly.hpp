#pragma once

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace neospice {

// Literal equivalents of the EVTERM/NXTPWR helpers used by ngspice's
// XSPICE spice2poly code model.  Keeping the same operation order matters for
// vendor macromodels whose Newton trajectory is sensitive to the last bit.
inline double spice2poly_evterm(double x, int n) {
    double product = 1.0;
    while (n > 0) {
        product *= x;
        --n;
    }
    return product;
}

inline void spice2poly_nxtpwr(std::vector<int>& pwrseq) {
    const int pdim = static_cast<int>(pwrseq.size());
    if (pdim == 1) {
        ++pwrseq[0];
        return;
    }

    int k = pdim;
    while (pwrseq[static_cast<std::size_t>(k - 1)] == 0) {
        --k;
        if (k == 0) {
            ++pwrseq[0];
            return;
        }
    }

    if (k != pdim) {
        --pwrseq[static_cast<std::size_t>(k - 1)];
        ++pwrseq[static_cast<std::size_t>(k)];
        return;
    }

    const int km1 = k - 1;
    int i = 1;
    while (i <= km1 && pwrseq[static_cast<std::size_t>(i - 1)] == 0)
        ++i;
    if (i > km1) {
        pwrseq[0] = pwrseq[static_cast<std::size_t>(pdim - 1)] + 1;
        pwrseq[static_cast<std::size_t>(pdim - 1)] = 0;
        return;
    }

    int psum = 1;
    k = pdim;
    while (pwrseq[static_cast<std::size_t>(k - 2)] < 1) {
        psum += pwrseq[static_cast<std::size_t>(k - 1)];
        pwrseq[static_cast<std::size_t>(k - 1)] = 0;
        --k;
    }
    pwrseq[static_cast<std::size_t>(k - 1)] += psum;
    --pwrseq[static_cast<std::size_t>(k - 2)];
}

// spice2poly for one source. The exponent sequence depends only on the number
// of inputs and coefficients, so it is generated once instead of per load; the
// arithmetic and its order are those of the code model.
class Spice2Poly {
public:
    Spice2Poly() = default;
    Spice2Poly(std::size_t num_inputs, std::vector<double> coefficients)
        : num_inputs_(num_inputs), coefficients_(std::move(coefficients)) {
        if (num_inputs_ == 0 || coefficients_.size() < 2) return;
        exponents_.reserve((coefficients_.size() - 1) * num_inputs_);
        std::vector<int> sequence(num_inputs_, 0);
        for (std::size_t i = 1; i < coefficients_.size(); ++i) {
            spice2poly_nxtpwr(sequence);
            exponents_.insert(exponents_.end(), sequence.begin(), sequence.end());
        }
    }

    // Value at `inputs` (num_inputs entries); `partials` gets one derivative
    // per input.
    double eval(const std::vector<double>& inputs,
                std::vector<double>& partials) const {
        partials.assign(num_inputs_, 0.0);
        if (coefficients_.empty())
            return 0.0;

        double sum = coefficients_[0];
        const int* exponents = exponents_.data();
        for (std::size_t i = 1; i < coefficients_.size() && num_inputs_ > 0;
             ++i, exponents += num_inputs_) {
            double product = 1.0;
            for (std::size_t j = 0; j < num_inputs_; ++j)
                product *= spice2poly_evterm(inputs[j], exponents[j]);
            sum += coefficients_[i] * product;
        }

        for (std::size_t i = 0; i < num_inputs_; ++i) {
            double partial = 0.0;
            exponents = exponents_.data();
            for (std::size_t j = 1; j < coefficients_.size();
                 ++j, exponents += num_inputs_) {
                if (exponents[i] == 0)
                    continue;

                double product = 1.0;
                for (std::size_t k = 0; k < num_inputs_; ++k) {
                    if (k != i)
                        product *= spice2poly_evterm(inputs[k], exponents[k]);
                    else
                        product *= exponents[k]
                                 * spice2poly_evterm(inputs[k], exponents[k] - 1);
                }
                partial += coefficients_[j] * product;
            }
            partials[i] = partial;
        }
        return sum;
    }

private:
    std::size_t num_inputs_ = 0;
    std::vector<double> coefficients_;
    std::vector<int> exponents_;  // one row of num_inputs_ per term after the constant
};

} // namespace neospice
