#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace neospice {

/// The order in which several threads may repeat a left-looking factorization.
/// Column k needs the columns in U(:,k). In the elimination tree they are all
/// below k, so separate subtrees are independent: each is part of one task.
/// The columns above the subtrees are tasks of one column, and wait for the
/// columns that they need. Threads take the tasks in order, so a column only
/// waits for columns that a thread already has.
class ReplaySchedule {
public:
    /// The pattern of L and U by column, with the diagonal of U last and that
    /// of L first in its column.
    ReplaySchedule(const std::vector<int32_t>& Lp, const std::vector<int32_t>& Up,
                   const std::vector<int32_t>& Ui);

    /// The threads worth using of `threads`. When the helpers are asleep
    /// (`warm` is false), a short factorization is for one thread: to wake them,
    /// and to get the factors back from their caches, takes longer than it saves.
    int useful_threads(int threads, bool warm) const;

    struct Task {
        int32_t begin, end;  // in columns()
        bool subtree;        // needs no column of another task
    };
    const std::vector<Task>& tasks() const { return tasks_; }
    const std::vector<int32_t>& columns() const { return columns_; }

    // The state of one pass.
    void start();
    void finish(int32_t column) {
        finished_[column].store(pass_, std::memory_order_release);
    }
    bool finished(int32_t column) const {
        return finished_[column].load(std::memory_order_acquire) == pass_;
    }
    int32_t next_task() { return next_.fetch_add(1, std::memory_order_relaxed); }

private:
    int64_t work_ = 0;
    std::vector<Task> tasks_;
    std::vector<int32_t> columns_;
    std::unique_ptr<std::atomic<uint32_t>[]> finished_;
    uint32_t pass_ = 0;
    alignas(64) std::atomic<int32_t> next_{0};
};

}  // namespace neospice
