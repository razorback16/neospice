#pragma once
// The random source waveforms of ngspice 47, TRNOISE and TRRANDOM, and the
// random number generators they draw from.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace neospice {

/// The random number state of one simulated ngspice 47 process, owned by a
/// Circuit and shared by its random sources: the combined Tausworthe / LCG
/// generators of maths/misc/randnumb.c and the pool of normal variates of
/// frontend/trannoise/wallace.c (the reference build defines WaGauss).
///
/// ngspice 47 takes every start value from srand() and rand() of the C
/// library. The sequence of the GNU C library is computed here, on every
/// platform, and the rand() of the process is neither used nor changed.
class RandomGenerator {
public:
    /// The state a fresh ngspice 47 has when it reads its first deck. initw()
    /// seeds the generators with the process id, `process`, and fills the
    /// pool from them.
    explicit RandomGenerator(std::uint32_t process);

    /// com_sseed, as `.options seed=` calls it: srand(seed) and TausSeed. The
    /// pool keeps its content.
    void seed(std::uint32_t value);

    double uniform();            ///< CombLCGTaus: [0, 1)
    std::uint32_t integer();     ///< CombLCGTausInt: 32 bits
    double symmetric_uniform();  ///< drand: [-1, 1)
    double gauss();              ///< gauss0: two values per pass
    double exponential(double mean);
    int poisson(double lambda);
    double pool_gauss();         ///< GaussWa, from the Wallace pool

    /// The front-end variable `notrnoise` (1-f-code.c): TRNOISE is silent.
    bool notrnoise = false;

    /// Record the present state, and go back to it.
    void mark();
    void rewind();

private:
    static constexpr unsigned kPoolSize = 4096;

    struct State {
        std::array<std::uint32_t, 4> real{};     // CombState1..4
        std::array<std::uint32_t, 4> integer{};  // CombState5..8
        bool gauss_empty = true;                 // gliset
        double gauss_kept = 0.0;                 // glgset
        std::vector<double> pool;                // pool1
        unsigned variate_used = 0;
        unsigned new_pools = 0;
        double scale = 1.0;                      // ScaleGauss
    };

    static std::uint32_t step(std::array<std::uint32_t, 4>& s);
    double new_pool();  // NewWa

    State now_;
    State marked_;
    std::vector<double> scratch_;  // pool2
    double chi1_ = 0.0;
    double chi2_ = 0.0;
};

/// One TRNOISE or TRRANDOM waveform with its trnoise_state / trrandom_state
/// (frontend/trannoise/1-f-code.c, include/ngspice/1-f-code.h).
class RandomWaveform {
public:
    /// CKTsetBreak; a non-zero return is its error.
    using SetBreak = std::function<int(double)>;

    /// The coefficients of the card, as copy_coeffs keeps them. A missing
    /// coefficient reads as 0 or as its ngspice 47 default. The constructor
    /// makes the draws that VSRCparam and ISRCparam make.
    static std::unique_ptr<RandomWaveform> trnoise(const std::vector<double>& coeffs,
                                                   std::shared_ptr<RandomGenerator> generator);
    static std::unique_ptr<RandomWaveform> trrandom(const std::vector<double>& coeffs,
                                                    std::shared_ptr<RandomGenerator> generator);

    /// The waveform without the DC value of the source (vsrcload.c,
    /// isrcload.c). `time` is 0 in every DC solve; `final_time` is
    /// CKTfinalTime. A new time may draw new values, so sources must be
    /// evaluated in load order.
    double value_at(double time, double final_time);

    /// VSRCaccept and ISRCaccept: the breakpoints and draws at an accepted
    /// point. `at_break` is CKTbreak, which only the current source reads.
    /// Returns the first CKTsetBreak error, else 0.
    int accept_vsrc(double time, double min_break, const SetBreak& set_break);
    int accept_isrc(double time, bool at_break, const SetBreak& set_break);

    /// VSRCsetup.
    void setup() { break_time_ = -1.0; }

    /// Back to the state after the constructor. The generator is rewound
    /// separately.
    void restart();

private:
    enum class Kind { Trnoise, Trrandom };

    struct State {
        // trnoise_state
        std::array<double, 4> points{};
        std::size_t top = 0;
        double na = 0, namp = 0, nalpha = 0;
        double rtsam = 0, rtscapt = 0, rtsemt = 0;
        double capture_time = 0, emission_time = 0;
        bool timezero = false;
        // trrandom_state
        double value = 0;
        int type = 1;
        double td = 0, param1 = 1, param2 = 0;
        // both
        double ts = 0;
    };

    RandomWaveform(Kind kind, std::shared_ptr<RandomGenerator> generator)
        : kind_(kind), generator_(std::move(generator)) {}

    void push(double value) { s_.points[s_.top++ % s_.points.size()] = value; }
    void generate(double final_time);                       // trnoise_state_gen
    double noise_point(std::size_t index, double final_time);  // trnoise_state_get
    double draw();                                          // trrandom_state_get
    void make_one_over_f(double final_time);                // f_alpha

    Kind kind_;
    std::shared_ptr<RandomGenerator> generator_;
    State s_;
    State initial_;
    std::vector<double> one_over_f_;
    double break_time_ = -1.0;  // VSRCbreak_time
};

}  // namespace neospice
