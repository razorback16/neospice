#include "core/replay_schedule.hpp"
#include <algorithm>

namespace neospice {

namespace {
// In updates of one entry, each about a nanosecond.
constexpr int64_t kWorkPerThread = 30'000;
constexpr int64_t kColdWork = 400'000;  // the least for helpers that are asleep
constexpr int64_t kColumnWork = 20;  // the work of a column besides its updates
constexpr int64_t kTasks = 64;
}  // namespace

ReplaySchedule::ReplaySchedule(const std::vector<int32_t>& Lp, const std::vector<int32_t>& Up,
                               const std::vector<int32_t>& Ui) {
    const int32_t n = static_cast<int32_t>(Up.size()) - 1;
    std::vector<int64_t> column_work(n), tree_work(n);
    std::vector<int32_t> parent(n, -1), root(n);
    for (int32_t k = 0; k < n; ++k) {
        root[k] = k;
        int64_t work = kColumnWork + 2 * (Lp[k + 1] - Lp[k]);
        for (int32_t p = Up[k]; p < Up[k + 1] - 1; ++p) {
            int32_t j = Ui[p];
            work += 3 + Lp[j + 1] - Lp[j];
            while (root[j] != j) {  // find the root and shorten the path
                root[j] = root[root[j]];
                j = root[j];
            }
            if (j != k) parent[j] = root[j] = k;
        }
        column_work[k] = work;
        work_ += work;
    }
    for (int32_t k = 0; k < n; ++k) {
        tree_work[k] += column_work[k];
        if (parent[k] >= 0) tree_work[parent[k]] += tree_work[k];
    }

    // The subtree of each column, or -1 above the subtrees.
    const int64_t limit = std::max<int64_t>(work_ / kTasks, 1);
    std::vector<int32_t> subtree(n, -1);
    std::vector<std::vector<int32_t>> members;
    std::vector<int32_t> task_of_root(n, -1);
    int64_t gathered = 0;
    for (int32_t k = 0; k < n; ++k) {
        if (tree_work[k] > limit || (parent[k] >= 0 && tree_work[parent[k]] <= limit)) continue;
        // k is the top of a subtree. Small ones share a task.
        if (members.empty() || gathered + tree_work[k] > limit) {
            members.emplace_back();
            gathered = 0;
        }
        gathered += tree_work[k];
        task_of_root[k] = static_cast<int32_t>(members.size()) - 1;
    }
    for (int32_t k = n - 1; k >= 0; --k) {
        if (tree_work[k] > limit) continue;
        subtree[k] = task_of_root[k] >= 0 ? task_of_root[k] : subtree[parent[k]];
    }
    for (int32_t k = 0; k < n; ++k)
        if (subtree[k] >= 0) members[subtree[k]].push_back(k);

    const auto add = [&](const std::vector<int32_t>& columns, bool is_subtree) {
        const auto begin = static_cast<int32_t>(columns_.size());
        columns_.insert(columns_.end(), columns.begin(), columns.end());
        tasks_.push_back({begin, static_cast<int32_t>(columns_.size()), is_subtree});
    };
    for (const auto& columns : members) add(columns, true);
    for (int32_t k = 0; k < n; ++k)
        if (subtree[k] < 0) add({k}, false);

    finished_ = std::make_unique<std::atomic<uint32_t>[]>(n);
    for (int32_t k = 0; k < n; ++k) finished_[k].store(0, std::memory_order_relaxed);
}

int ReplaySchedule::useful_threads(int threads, bool warm) const {
    if (!warm && work_ < kColdWork) return 1;
    return static_cast<int>(std::clamp<int64_t>(work_ / kWorkPerThread, 1, threads));
}

void ReplaySchedule::start() {
    if (++pass_ == 0) pass_ = 1;
    next_.store(0, std::memory_order_relaxed);
}

}  // namespace neospice
