#pragma once
#include "core/solver_iface.hpp"
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>

namespace neospice {

struct IntegratorCtx;

/// The factorizations of a small-signal sweep, with several threads. One thread
/// factors each frequency with the pivots of the one before, and pivots again
/// where they are not good enough. While the pivots stay, the frequencies are
/// independent: each thread has a copy of the solver and takes the next frequency.
/// At the first one whose pivots do not stay, the results from there on are
/// dropped, the calling thread pivots again, and the sweep goes on from there. So
/// every frequency has the pivots, and the bits, of a sweep with one thread.
class FrequencySweep {
public:
    /// Computes frequency k with `solver`. With `keep_pivots` it must use
    /// refactorize_complex_with_pivots() and return its answer, and another call
    /// for the same k may follow. Otherwise it factors as a sweep with one thread
    /// does, and its return value has no meaning. `thread` is below the number of
    /// threads, and 0 is the calling thread.
    using Step = std::function<bool(std::size_t k, ISolver& solver, bool keep_pivots, int thread)>;

    FrequencySweep(ISolver& solver, int threads, Step step);

    /// Computes the frequencies begin..end-1. The calls of a sweep go upwards.
    /// Afterwards the solver has the factors of the last frequency.
    void run(std::size_t begin, std::size_t end);

private:
    void run_serial(std::size_t k);
    std::size_t run_parallel(std::size_t begin, std::size_t end, int threads);
    void help();
    bool try_step(std::size_t k, ISolver& solver, int thread);

    ISolver& solver_;
    int threads_;
    Step step_;
    std::size_t serial_steps_ = 2;    // the first pivots, and one step to time
    std::size_t next_serial_steps_ = 1;
    double step_seconds_ = 0.0;
    // Copied by the helpers, so that the calling thread can go on with solver_.
    std::unique_ptr<ISolver> source_;
    std::unique_ptr<std::unique_ptr<ISolver>[]> copies_;

    // The current pass.
    const IntegratorCtx* context_ = nullptr;
    std::size_t last_ = 0;
    std::atomic<int> helpers_{0};
    alignas(64) std::atomic<std::size_t> next_{0};
    alignas(64) std::atomic<std::size_t> rejected_{0};
};

}  // namespace neospice
