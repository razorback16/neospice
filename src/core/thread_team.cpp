#include "core/thread_team.hpp"

#include <algorithm>

#if !defined(_WIN32)
#include <unistd.h>
#endif
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace neospice {

namespace {
long process_id() {
#if defined(_WIN32)
    return 0;
#else
    return static_cast<long>(getpid());
#endif
}

using Clock = std::chrono::steady_clock;
constexpr auto kAwake = std::chrono::microseconds(200);
thread_local Clock::time_point last_work{};
}  // namespace

bool ThreadTeam::is_warm() { return Clock::now() - last_work < kAwake; }
void ThreadTeam::had_work() { last_work = Clock::now(); }

int ThreadTeam::worthwhile(double seconds, int threads) {
    constexpr double kSecondsPerThread = 150e-6;
    const double useful = seconds / kSecondsPerThread;
    return useful < threads ? std::max(static_cast<int>(useful), 1) : std::max(threads, 1);
}

void ThreadTeam::pause(int& spins) {
    if (++spins < 4096) {
#if defined(__x86_64__) || defined(_M_X64)
        _mm_pause();
#elif defined(__aarch64__)
        __asm__ __volatile__("isb");
#endif
    } else {
        std::this_thread::yield();
    }
}

#ifdef __EMSCRIPTEN__

// The browser build has one thread, which does the whole work itself.
ThreadTeam& ThreadTeam::of_this_thread(int) {
    static ThreadTeam team(0);
    return team;
}
ThreadTeam::ThreadTeam(int) {}
ThreadTeam::~ThreadTeam() = default;
ThreadTeam::Job::Job(ThreadTeam& team, int, void (*)(void*), void*) : team_(team) {}
ThreadTeam::Job::~Job() = default;

#else

ThreadTeam& ThreadTeam::of_this_thread(int helpers) {
    static thread_local std::unique_ptr<ThreadTeam> team;
    // The threads of the parent do not exist in a forked process, and their
    // objects cannot be joined or destroyed there.
    if (team && team->process_ != process_id()) (void)team.release();
    if (!team) team.reset(new ThreadTeam(helpers));
    team->grow(helpers);
    return *team;
}

ThreadTeam::ThreadTeam(int helpers) : process_(process_id()) { grow(helpers); }

void ThreadTeam::grow(int helpers) {
    while (static_cast<int>(threads_.size()) < helpers)
        threads_.emplace_back(&ThreadTeam::helper, this, static_cast<int>(threads_.size()),
                              generation_.load());
}

ThreadTeam::~ThreadTeam() {
    stop_ = true;
    ++generation_;
    generation_.notify_all();
    for (auto& thread : threads_) thread.join();
}

void ThreadTeam::helper(int index, uint64_t seen) {
    for (;;) {
        const auto idle_since = Clock::now();
        for (int spins = 0; generation_.load() == seen;) {
            if (Clock::now() - idle_since < kAwake) {
                pause(spins);
            } else {
                ++sleepers_;
                generation_.wait(seen);
                --sleepers_;
            }
        }
        seen = generation_.load();
        if (stop_.load()) return;
        ++inside_;
        if (open_.load() && index < wanted_) work_(context_);
        --inside_;
    }
}

ThreadTeam::Job::Job(ThreadTeam& team, int helpers, void (*work)(void*), void* context)
    : team_(team) {
    team.work_ = work;
    team.context_ = context;
    team.wanted_ = helpers;
    team.open_ = true;
    ++team.generation_;
    if (team.sleepers_.load() > 0) team.generation_.notify_all();
}

ThreadTeam::Job::~Job() {
    team_.open_ = false;
    for (int spins = 0; team_.inside_.load() != 0;) pause(spins);
    had_work();
}

#endif

}  // namespace neospice
