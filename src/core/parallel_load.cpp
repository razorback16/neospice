#include "core/parallel_load.hpp"
#include "core/circuit.hpp"
#include "core/newton.hpp"
#include "core/thread_team.hpp"
#include <algorithm>

namespace neospice {

namespace {
// In the unit of Device::parallel_load_cost, about a nanosecond.
constexpr int64_t kGroupCost = 20'000;   // a group is long compared with a handover
constexpr int64_t kMinimumCost = 60'000;  // below this, one thread is as fast
}  // namespace

// False when the devices are too few.
bool ParallelLoad::plan(const std::vector<Device*>& order) {
    if (order.data() == small_order_ && order.size() == small_size_) return false;
    group_count_ = 0;
    parallel_groups_.clear();
    parallel_cost_ = 0;
    int64_t group_cost = 0;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const int cost = order[i]->parallel_load_cost();
        if (cost < 0) return false;  // not ready yet
        const bool parallel = cost > 0;
        if (group_count_ == 0 || groups_[group_count_ - 1]->parallel != parallel ||
            (parallel && group_cost >= kGroupCost)) {
            if (group_count_ == groups_.size()) groups_.push_back(std::make_unique<Group>());
            Group& group = *groups_[group_count_];
            group.begin = i;
            group.parallel = parallel;
            if (parallel) parallel_groups_.push_back(group_count_);
            ++group_count_;
            group_cost = 0;
        }
        groups_[group_count_ - 1]->end = i + 1;
        group_cost += cost;
        parallel_cost_ += cost;
    }
    if (parallel_cost_ >= kMinimumCost && parallel_groups_.size() >= 2) return true;
    small_order_ = order.data();
    small_size_ = order.size();
    return false;
}

// Take parallel group k, if it is the next one.
bool ParallelLoad::claim(std::size_t k) {
    return next_.compare_exchange_strong(k, k + 1, std::memory_order_relaxed);
}

// Evaluate the next group into a free record. False when there is none now.
bool ParallelLoad::record_next(NumericMatrix& recorder, OneBasedEvalArrays& arrays) {
    const std::size_t k = next_.load(std::memory_order_relaxed);
    if (k >= parallel_groups_.size() ||
        k >= applied_.load(std::memory_order_acquire) + logs_.size() || !claim(k))
        return false;
    Group& group = *groups_[parallel_groups_[k]];
    group.log = &logs_[k % logs_.size()];
    group.log->clear();
    recorder.record_into(group.log);
    arrays.log = group.log;
    try {
        const std::span<double> rhs(arrays.rhs + 1, static_cast<std::size_t>(arrays.size - 1));
        for (std::size_t i = group.begin; i < group.end; ++i)
            (*order_)[i]->evaluate(*solution_, recorder, rhs);
    } catch (...) {
        group.error = std::current_exception();
    }
    arrays.log = nullptr;
    group.done.store(true, std::memory_order_release);
    return true;
}

void ParallelLoad::help() {
    OneBasedEvalArrays arrays = *arrays_;
    arrays.load_id = next_load_id();
    NumericMatrix recorder;
    tls_integrator_ctx = context_;
    tls_one_based_eval_arrays = &arrays;
    for (int spins = 0; next_.load(std::memory_order_relaxed) < parallel_groups_.size();) {
        if (record_next(recorder, arrays)) spins = 0;
        else ThreadTeam::pause(spins);
    }
    tls_one_based_eval_arrays = nullptr;
    tls_integrator_ctx = nullptr;
}

bool ParallelLoad::run(const std::vector<Device*>& order, int threads,
                       const std::vector<double>& solution, NumericMatrix& mat,
                       OneBasedEvalArrays& arrays) {
    if (!plan(order)) return false;

    order_ = &order;
    solution_ = &solution;
    context_ = tls_integrator_ctx;
    const OneBasedEvalArrays shared = arrays;  // without the log of this thread
    arrays_ = &shared;
    for (std::size_t k : parallel_groups_) {
        groups_[k]->error = nullptr;
        groups_[k]->done.store(false, std::memory_order_relaxed);
    }
    next_.store(0, std::memory_order_relaxed);
    applied_.store(0, std::memory_order_relaxed);
    const int helpers = std::min<int>(
        threads - 1, static_cast<int>(std::min<int64_t>(parallel_groups_.size() - 1,
                                                        parallel_cost_ / (kMinimumCost / 2))));
    logs_.resize(static_cast<std::size_t>(3 * helpers + 1));

    NumericMatrix recorder;
    double* values = mat.data();
    const std::span<double> rhs(arrays.rhs + 1, static_cast<std::size_t>(arrays.size - 1));
    const auto evaluate = [&](const Group& group) {
        for (std::size_t i = group.begin; i < group.end; ++i)
            order[i]->evaluate(solution, mat, rhs);
    };
    ThreadTeam::Job job(ThreadTeam::of_this_thread(helpers), helpers,
                        [](void* self) { static_cast<ParallelLoad*>(self)->help(); }, this);
    try {
        std::size_t k = 0;
        for (std::size_t g = 0; g < group_count_; ++g) {
            Group& group = *groups_[g];
            if (!group.parallel) {
                evaluate(group);
                continue;
            }
            if (claim(k)) {
                evaluate(group);  // everything before it is in the matrix
            } else {
                for (int spins = 0; !group.done.load(std::memory_order_acquire);)
                    if (!record_next(recorder, arrays)) ThreadTeam::pause(spins);
                if (group.error) std::rethrow_exception(group.error);
                for (const auto& entry : group.log->matrix) values[entry.index] += entry.value;
                for (const auto& entry : group.log->rhs) arrays.rhs[entry.index] += entry.value;
            }
            applied_.store(++k, std::memory_order_release);
        }
    } catch (...) {
        next_.store(parallel_groups_.size(), std::memory_order_relaxed);
        throw;
    }
    return true;
}

}  // namespace neospice
