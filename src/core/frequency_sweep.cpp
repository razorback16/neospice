#include "core/frequency_sweep.hpp"

#include "core/circuit.hpp"
#include "core/thread_team.hpp"

#include <algorithm>
#include <chrono>

namespace neospice {

namespace {
constexpr std::size_t kMostSerialSteps = 64;
// The first steps are slow, because nothing is in the cache. In a long sweep that
// makes no difference; a short one takes more steps before it is timed.
constexpr double kShortSweep = 3e-3;
constexpr std::size_t kTimedSteps = 8;
}  // namespace

FrequencySweep::FrequencySweep(ISolver& solver, int threads, Step step)
    : solver_(solver), threads_(std::max(threads, 1)), step_(std::move(step)) {
    solver_.set_threads(threads_);
}

void FrequencySweep::run(std::size_t begin, std::size_t end) {
    while (begin < end) {
        const std::size_t count = end - begin;
        const double seconds = step_seconds_ * static_cast<double>(count);
        const bool timed = serial_steps_ == 0 && (begin >= kTimedSteps || seconds > kShortSweep);
        const int threads = timed ? ThreadTeam::worthwhile(seconds, threads_) : 1;
        // With fewer frequencies than threads, threads inside one factorization
        // are the better use.
        if (threads > 1 && count >= static_cast<std::size_t>(threads)) {
            begin = run_parallel(begin, end, threads);
        } else {
            run_serial(begin++);
        }
    }
}

void FrequencySweep::run_serial(std::size_t k) {
    if (threads_ == 1) {
        step_(k, solver_, false, 0);
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    step_(k, solver_, false, 0);
    step_seconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (serial_steps_ > 0) --serial_steps_;
}

// Returns the first frequency that is not computed.
std::size_t FrequencySweep::run_parallel(std::size_t begin, std::size_t end, int threads) {
    if (!source_) {
        source_ = solver_.copy_factors();
        if (!source_) {  // this solver has no copies
            threads_ = 1;
            return begin;
        }
        copies_ = std::make_unique<std::unique_ptr<ISolver>[]>(static_cast<std::size_t>(threads_));
    }
    solver_.set_threads(1);
    context_ = tls_integrator_ctx;
    last_ = end - 1;
    helpers_ = 0;
    next_ = begin;
    rejected_ = end;
    {
        ThreadTeam::Job job(ThreadTeam::of_this_thread(threads - 1), threads - 1,
                            [](void* sweep) { static_cast<FrequencySweep*>(sweep)->help(); }, this);
        // The calling thread ends with the last frequency, whose factors stay in
        // the solver.
        std::size_t k;
        while ((k = next_.fetch_add(1)) < last_ && try_step(k, solver_, 0)) {}
        if (rejected_.load() == end) try_step(last_, solver_, 0);
    }
    solver_.set_threads(threads_);
    const std::size_t rejected = rejected_.load();
    if (rejected == end) return end;

    // Every frequency before the rejected one was taken before it, and is done.
    // A sweep that pivots often is better off with one thread.
    source_.reset();
    copies_.reset();
    run_serial(rejected);
    serial_steps_ = next_serial_steps_;
    next_serial_steps_ = std::min(2 * next_serial_steps_, kMostSerialSteps);
    return rejected + 1;
}

void FrequencySweep::help() {
    const int thread = helpers_.fetch_add(1) + 1;
    auto& solver = copies_[static_cast<std::size_t>(thread)];
    const IntegratorCtx* before = tls_integrator_ctx;
    tls_integrator_ctx = context_;
    try {
        if (!solver) solver = source_->copy_factors();
        std::size_t k;
        while ((k = next_.fetch_add(1)) < last_ && try_step(k, *solver, thread)) {}
    } catch (...) {
        // No memory for a copy. No frequency was taken, so the others do them all.
    }
    tls_integrator_ctx = before;
}

// False when the pass must end.
bool FrequencySweep::try_step(std::size_t k, ISolver& solver, int thread) {
    if (k > rejected_.load(std::memory_order_relaxed)) return false;
    bool kept = false;
    try {
        kept = step_(k, solver, true, thread);
    } catch (...) {
        // The calling thread repeats this frequency and gets the same error.
    }
    if (kept) return true;
    std::size_t first = rejected_.load();
    while (k < first && !rejected_.compare_exchange_weak(first, k)) {}
    return false;
}

}  // namespace neospice
