/**********
Translated from ngspice 47 maths/misc/randnumb.c, frontend/trannoise/wallace.c,
frontend/trannoise/1-f-code.c, include/ngspice/1-f-code.h and the TRNOISE and
TRRANDOM branches of vsrcload.c, vsrcacct.c, vsrcpar.c, isrcload.c, isrcacct.c
and isrcpar.c.
Copyright 2008 Holger Vogt
Copyright 1990 Regents of the University of California. All rights reserved.
See NOTICE and CREDITS.md for full attribution.
**********/
#include "devices/random_waveform.hpp"

#include "core/timestep.hpp"
#include "devices/green_fft.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <stdexcept>

namespace neospice {
namespace {

// srand() and rand() of the GNU C library (stdlib/random_r.c, TYPE_3): an
// additive feedback generator with 31 words of state.
class GlibcRand {
public:
    explicit GlibcRand(std::uint32_t seed) {
        std::int32_t word = static_cast<std::int32_t>(seed == 0 ? 1 : seed);
        r_[0] = static_cast<std::uint32_t>(word);
        for (int i = 1; i < 31; ++i) {
            // word = (16807 * word) % 2147483647 without overflow.
            const std::int32_t hi = word / 127773;
            const std::int32_t lo = word % 127773;
            word = 16807 * lo - 2836 * hi;
            if (word < 0) word += 2147483647;
            r_[i] = static_cast<std::uint32_t>(word);
        }
        for (int i = 0; i < 310; ++i) next();
    }

    std::int32_t next() {
        r_[front_] += r_[rear_];
        const auto result = static_cast<std::int32_t>(r_[front_] >> 1);
        front_ = (front_ + 1) % 31;
        rear_ = (rear_ + 1) % 31;
        return result;
    }

private:
    std::uint32_t r_[31];
    int front_ = 3;
    int rear_ = 0;
};

constexpr double kGlibcRandMax = 2147483647.0;

std::uint32_t tausworthe(std::uint32_t& state, int c1, int c2, int c3, std::uint32_t m) {
    const std::uint32_t b = ((state << c1) ^ state) >> c2;
    return state = ((state & m) << c3) ^ b;
}

// n + 1 in the wrapping arithmetic of the same build.
int next_int(int n) { return static_cast<int>(static_cast<unsigned>(n) + 1u); }

// The C conversion to int as the x86-64 reference build performs it: a NaN or
// a value outside the range of int gives INT_MIN.
int to_int(double x) {
    if (x > -2147483649.0 && x < 2147483648.0) return static_cast<int>(x);
    return INT_MIN;
}

}  // namespace

// ---------------------------------------------------------------------------
// RandomGenerator
// ---------------------------------------------------------------------------

// initw (wallace.c)
RandomGenerator::RandomGenerator(std::uint32_t process) : scratch_(kPoolSize) {
    constexpr unsigned n = kPoolSize;
    seed(process);
    now_.scale = 1.0;
    now_.new_pools = 1;
    now_.pool.resize(n);
    std::vector<double>& pool = now_.pool;
    for (unsigned i = 0; i < n; i += 2) {  // PolarGauss
        double x1, x2, w;
        do {
            x1 = symmetric_uniform();
            x2 = symmetric_uniform();
            w = x1 * x1 + x2 * x2;
        } while (w > 1.0 || w < 0.25);
        w = std::sqrt((-2.0 * std::log(w)) / w);
        pool[i] = x1 * w;
        pool[i + 1] = x2 * w;
    }
    double totsqr = 0.0;
    for (unsigned i = 0; i < n; ++i) totsqr += pool[i] * pool[i];
    const double nomsqr = std::sqrt(n / totsqr);
    for (unsigned i = 0; i < n; ++i) pool[i] *= nomsqr;

    chi1_ = std::sqrt(std::sqrt(1.0 - 1.0 / n));
    chi2_ = std::sqrt(1.0 - chi1_ * chi1_);
    now_.scale = chi1_ + chi2_ * now_.scale * pool[n - 2];
    now_.variate_used = n - 2;
    // The two address tables, n + NOTRANS words each, are never read, but
    // their draws move the integer generator.
    for (unsigned i = 0; i < 2 * (n + 3); ++i) integer();
}

// srand(value); TausSeed(). The order of the eight rand() calls is that of the
// statements in TausSeed.
void RandomGenerator::seed(std::uint32_t value) {
    GlibcRand rand(value);
    const auto start = [&] {
        return static_cast<std::uint32_t>(static_cast<double>(rand.next()) / kGlibcRandMax *
                                          32638.) + 129;
    };
    for (auto& word : now_.real) word = start();
    for (auto& word : now_.integer) word = start();
}

std::uint32_t RandomGenerator::step(std::array<std::uint32_t, 4>& s) {
    const std::uint32_t a = tausworthe(s[0], 13, 19, 12, 4294967294U);
    const std::uint32_t b = tausworthe(s[1], 2, 25, 4, 4294967288U);
    const std::uint32_t c = tausworthe(s[2], 3, 11, 17, 4294967280U);
    s[3] = 1664525U * s[3] + 1013904223U;
    return a ^ b ^ c ^ s[3];
}

double RandomGenerator::uniform() { return 2.3283064365387e-10 * step(now_.real); }

std::uint32_t RandomGenerator::integer() { return step(now_.integer); }

double RandomGenerator::symmetric_uniform() { return 2.0 * uniform() - 1.0; }

double RandomGenerator::gauss() {
    if (!now_.gauss_empty) {
        now_.gauss_empty = true;
        return now_.gauss_kept;
    }
    double v1, v2, r;
    do {
        v1 = 2.0 * uniform() - 1.0;
        v2 = 2.0 * uniform() - 1.0;
        r = v1 * v1 + v2 * v2;
    } while (r >= 1.0);
    const double fac = std::sqrt(-2.0 * std::log(r) / r);
    now_.gauss_kept = v1 * fac;
    now_.gauss_empty = false;
    return v2 * fac;
}

double RandomGenerator::exponential(double mean) { return -std::log(uniform()) * mean; }

int RandomGenerator::poisson(double lambda) {
    constexpr int max_k = 1000;
    const double p = uniform();
    double P = std::exp(-lambda);
    double sum = P;
    if (sum >= p) return 0;
    int k = 1;
    for (; k < max_k; ++k) {
        P *= lambda / static_cast<double>(k);
        sum += P;
        if (sum >= p) break;
    }
    return k;
}

double RandomGenerator::pool_gauss() {
    if (--now_.variate_used) return now_.pool[now_.variate_used] * now_.scale;
    return new_pool();
}

// NewWa (wallace.c): three passes of two orthogonal 4 x 4 transformations.
double RandomGenerator::new_pool() {
    constexpr unsigned n = kPoolSize;
    constexpr unsigned m = n >> 2;
    constexpr unsigned mm = m << 1;
    constexpr unsigned mmm = mm + m;
    double* const pool1 = now_.pool.data();
    double* const pool2 = scratch_.data();
    const double nulval = now_.scale * pool1[0];
    const double endval = pool1[n - 1];
    for (int pass = 0; pass < 3; ++pass) {
        for (unsigned j = 0; j < m; ++j) {
            const double bl1 = pool1[j];
            const double bl2 = pool1[j + m];
            const double bl3 = pool1[j + mm];
            const double bl4 = pool1[j + mmm];
            const double bsum = (bl1 + bl2 + bl3 + bl4) * 0.5;
            const unsigned jj = j << 2;
            pool2[jj] = bl1 - bsum;
            pool2[jj + 1] = bl2 - bsum;
            pool2[jj + 2] = bsum - bl3;
            pool2[jj + 3] = bsum - bl4;
        }
        // The random address serves the first group only: the loop overwrites
        // jj, as in the original.
        unsigned jj = (integer() >> (31 - 12)) & (n - 1);
        for (unsigned j = 0; j < m; ++j) {
            const double bl1 = pool2[j ^ jj];
            const double bl2 = pool2[(j + m) ^ jj];
            const double bl3 = pool2[(j + mm) ^ jj];
            const double bl4 = pool2[(j + mmm) ^ jj];
            const double bsum = (bl1 + bl2 + bl3 + bl4) * 0.5;
            jj = j << 2;
            pool1[jj] = bl1 - bsum;
            pool1[jj + 1] = bl2 - bsum;
            pool1[jj + 2] = bsum - bl3;
            pool1[jj + 3] = bsum - bl4;
        }
    }
    if (!(now_.new_pools & 0xFFFF)) {
        double totsqr = 0.0;
        for (unsigned i = 0; i < n; ++i) totsqr += pool1[i] * pool1[i];
        const double nomsqr = std::sqrt(n / totsqr);
        for (unsigned i = 0; i < n; ++i) pool1[i] *= nomsqr;
    }
    now_.variate_used = n - 1;
    ++now_.new_pools;
    now_.scale = chi1_ + chi2_ * now_.scale * endval;
    return nulval;
}

void RandomGenerator::mark() { marked_ = now_; }

void RandomGenerator::rewind() {
    if (!marked_.pool.empty()) now_ = marked_;
}

// ---------------------------------------------------------------------------
// RandomWaveform
// ---------------------------------------------------------------------------

std::unique_ptr<RandomWaveform> RandomWaveform::trnoise(
        const std::vector<double>& coeffs, std::shared_ptr<RandomGenerator> generator) {
    std::unique_ptr<RandomWaveform> w(new RandomWaveform(Kind::Trnoise, std::move(generator)));
    const auto at = [&](std::size_t i) { return i < coeffs.size() ? coeffs[i] : 0.0; };
    State& s = w->s_;
    s.na = at(0);
    s.ts = at(1);
    s.nalpha = at(2);
    s.namp = s.nalpha != 0.0 ? at(3) : 0.0;
    s.rtsam = at(4);
    s.rtscapt = s.rtsam != 0.0 ? at(5) : 0.0;
    s.rtsemt = s.rtsam != 0.0 ? at(6) : 0.0;
    if (s.rtsam > 0) {
        s.capture_time = w->generator_->exponential(s.rtscapt);
        s.emission_time = s.capture_time + w->generator_->exponential(s.rtsemt);
    }
    w->initial_ = s;
    return w;
}

std::unique_ptr<RandomWaveform> RandomWaveform::trrandom(
        const std::vector<double>& coeffs, std::shared_ptr<RandomGenerator> generator) {
    std::unique_ptr<RandomWaveform> w(new RandomWaveform(Kind::Trrandom, std::move(generator)));
    State& s = w->s_;
    if (!coeffs.empty()) s.type = to_int(coeffs[0]);
    if (coeffs.size() > 1) s.ts = coeffs[1];
    if (coeffs.size() > 2) s.td = coeffs[2];
    if (coeffs.size() > 3) s.param1 = coeffs[3];
    if (coeffs.size() > 4) s.param2 = coeffs[4];
    s.value = s.param2;
    w->initial_ = s;
    return w;
}

void RandomWaveform::restart() {
    s_ = initial_;
    one_over_f_.clear();
    break_time_ = -1.0;
}

double RandomWaveform::draw() {
    switch (s_.type) {
        case 1: return s_.param1 * generator_->symmetric_uniform() + s_.param2;
        case 2: return s_.param1 * generator_->gauss() + s_.param2;
        case 3: return generator_->exponential(s_.param1) + s_.param2;
        case 4: return static_cast<double>(generator_->poisson(s_.param1)) + s_.param2;
        default: return 0.0;
    }
}

// f_alpha (1-f-code.c) with Green's FFT: the reference build has no FFTW.
void RandomWaveform::make_one_over_f(double final_time) {
    // 10 steps more for the start-up sequence, then the next power of 2.
    const double steps = final_time / s_.ts;
    if (!(steps < 1073741824.0 - 10.0))
        throw std::runtime_error("TRNOISE: too many time steps for a 1/f noise sequence");
    const auto nosteps = static_cast<std::size_t>(steps) + 10;
    std::size_t n = 1;
    int exponent = 0;
    while (n < nosteps) {
        n <<= 1;
        ++exponent;
    }
    const double ha = s_.nalpha / 2.0;
    std::vector<double> hfa(n), wfa(n);
    hfa[0] = 1.0;
    wfa[0] = s_.namp * generator_->pool_gauss();
    for (std::size_t i = 1; i < n; ++i) {
        hfa[i] = hfa[i - 1] * (ha + static_cast<double>(i - 1)) / static_cast<double>(i);
        wfa[i] = s_.namp * generator_->pool_gauss();
    }
    GreenFft fft(exponent);
    fft.forward(hfa.data());
    fft.forward(wfa.data());
    one_over_f_.assign(n, 0.0);
    fft.spectrum_product(hfa.data(), wfa.data(), one_over_f_.data());
    fft.inverse(one_over_f_.data());
}

void RandomWaveform::generate(double final_time) {
    if (s_.top == 0) {
        if (generator_->notrnoise)
            s_.na = s_.ts = s_.nalpha = s_.namp = s_.rtsam = s_.rtscapt = s_.rtsemt = 0.0;
        if (s_.nalpha > 0.0 && s_.namp > 0.0) make_one_over_f(final_time);
        push(0.0);  // the first point is deterministic
        return;
    }
    double ra1 = 0.0, ra2 = 0.0;
    if (s_.na != 0.0) {
        ra1 = s_.na * generator_->pool_gauss();
        ra2 = s_.na * generator_->pool_gauss();
    }
    if (!one_over_f_.empty()) {
        if (s_.top + 1 >= one_over_f_.size())
            throw std::runtime_error("TRNOISE: noise data exhausted");
        ra1 += one_over_f_[s_.top] - one_over_f_[0];
        ra2 += one_over_f_[s_.top + 1] - one_over_f_[0];
    }
    push(ra1);
    push(ra2);
}

double RandomWaveform::noise_point(std::size_t index, double final_time) {
    while (index >= s_.top) generate(final_time);
    if (index + s_.points.size() < s_.top)
        throw std::runtime_error("TRNOISE: the time went back by more than the kept noise points");
    return s_.points[index % s_.points.size()];
}

double RandomWaveform::value_at(double time, double final_time) {
    if (kind_ == Kind::Trrandom) return s_.value;

    const double ts = s_.ts;
    const double rtsam = s_.rtsam;
    // A new sequence starts at the first load after time 0.
    if (time == 0.0) {
        s_.timezero = true;
    } else if (s_.timezero) {
        s_.top = 0;
        s_.timezero = false;
    }
    double value = 0.0;
    if (ts != 0.0 && time != 0.0) {
        const auto n1 = static_cast<std::size_t>(std::floor(time / ts));
        const double v1 = noise_point(n1, final_time);
        const double v2 = noise_point(n1 + 1, final_time);
        value = v1 + (v2 - v1) * (time / ts - static_cast<double>(n1));
    }
    if (rtsam > 0 && time >= s_.capture_time) value += rtsam;
    return value;
}

int RandomWaveform::accept_vsrc(double time, double min_break, const SetBreak& set_break) {
    if (kind_ == Kind::Trrandom) {
        if (time == 0 && s_.td > 0) {
            break_time_ = s_.td;
            return set_break(s_.td);
        }
        if (time >= break_time_) {
            break_time_ = break_time_ < 0.0 ? s_.ts : break_time_ + s_.ts;
            if (const int rc = set_break(break_time_)) return rc;
            break_time_ -= min_break;
            s_.value = draw();
        }
        return 0;
    }

    if (s_.ts == 0.0 && s_.rtsam == 0.0) return 0;
    if (s_.ts > 0 && time >= break_time_) {
        break_time_ = break_time_ < 0.0 ? s_.ts : break_time_ + s_.ts;
        if (const int rc = set_break(break_time_)) return rc;
        break_time_ -= min_break;
    }
    if (s_.rtsam <= 0) return 0;
    if (time == 0) {
        s_.capture_time = generator_->exponential(s_.rtscapt);
        s_.emission_time = s_.capture_time + generator_->exponential(s_.rtsemt);
        return set_break(s_.capture_time);
    }
    if (time >= s_.capture_time - min_break && time <= s_.capture_time + min_break)
        if (const int rc = set_break(s_.emission_time)) return rc;
    if (time >= s_.emission_time - min_break) {
        s_.capture_time = time + generator_->exponential(s_.rtscapt);
        s_.emission_time = s_.capture_time + generator_->exponential(s_.rtsemt);
        return set_break(s_.capture_time);
    }
    return 0;
}

int RandomWaveform::accept_isrc(double time, bool at_break, const SetBreak& set_break) {
    const double ts = s_.ts;
    if (kind_ == Kind::Trrandom) {
        const double local = time - s_.td;
        if (local < 0 || !at_break) return 0;
        const int n = to_int(std::floor(local / ts + 0.5));
        if (almost_equal_ulps(n * ts, local, 3)) {
            if (const int rc = set_break(next_int(n) * ts + s_.td)) return rc;
            s_.value = draw();
        }
        return 0;
    }

    if (ts == 0.0 && s_.rtsam == 0.0) return 0;
    if (at_break) {
        const int n = to_int(std::floor(time / ts + 0.5));
        if (almost_equal_ulps(n * ts, time, 3))
            if (const int rc = set_break(next_int(n) * ts)) return rc;
    }
    if (!(s_.rtsam > 0)) return 0;
    if (time == 0) {
        s_.capture_time = generator_->exponential(s_.rtscapt);
        s_.emission_time = s_.capture_time + generator_->exponential(s_.rtsemt);
        if (at_break)
            if (const int rc = set_break(s_.capture_time)) return rc;
    }
    if (almost_equal_ulps(s_.capture_time, time, 3) && at_break)
        if (const int rc = set_break(s_.emission_time)) return rc;
    if (almost_equal_ulps(s_.emission_time, time, 3)) {
        s_.capture_time = time + generator_->exponential(s_.rtscapt);
        s_.emission_time = s_.capture_time + generator_->exponential(s_.rtsemt);
        if (at_break) return set_break(s_.capture_time);
    }
    return 0;
}

}  // namespace neospice
