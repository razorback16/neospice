#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace neospice {

/// Helper threads of one simulation. They wait between two jobs without
/// sleeping at once, because a Newton loop starts a job every few microseconds
/// to milliseconds.
class ThreadTeam {
public:
    /// The team of the calling thread with at least `helpers` helpers. It
    /// lives until the calling thread ends.
    static ThreadTeam& of_this_thread(int helpers);

    ~ThreadTeam();
    ThreadTeam(const ThreadTeam&) = delete;
    ThreadTeam& operator=(const ThreadTeam&) = delete;

    /// While a Job exists, up to `helpers` threads run `work(context)`. A
    /// helper that wakes up late does not join a finished job. `work` must not
    /// throw, and must return when nothing is left to do. The destructor waits
    /// for the helpers that did join.
    class Job {
    public:
        Job(ThreadTeam& team, int helpers, void (*work)(void*), void* context);
        ~Job();
        Job(const Job&) = delete;
        Job& operator=(const Job&) = delete;

    private:
        ThreadTeam& team_;
    };

    /// The threads, up to `threads`, worth using for work that takes one thread
    /// `seconds`. Starting one costs up to about 50 microseconds.
    static int worthwhile(double seconds, int threads);

    /// A pause in a loop that waits for another thread.
    static void pause(int& spins);

private:
    explicit ThreadTeam(int helpers);
    void grow(int helpers);
    void helper(int index, uint64_t seen);

    std::vector<std::thread> threads_;
    void (*work_)(void*) = nullptr;
    void* context_ = nullptr;
    int wanted_ = 0;
    alignas(64) std::atomic<uint64_t> generation_{0};
    std::atomic<bool> open_{false};
    std::atomic<bool> stop_{false};
    std::atomic<int> sleepers_{0};
    alignas(64) std::atomic<int> inside_{0};
    long process_ = 0;
};

}  // namespace neospice
