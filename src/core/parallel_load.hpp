#pragma once
#include "core/matrix.hpp"
#include "core/stamp_log.hpp"
#include "core/types.hpp"
#include "devices/device.hpp"
#include <atomic>
#include <cstdint>
#include <exception>
#include <memory>
#include <span>
#include <vector>

namespace neospice {

/// One pass of the Newton loop over the devices, with several threads. Devices
/// that allow it (Device::parallel_load_cost) are evaluated in groups, and each
/// group records its additions. The calling thread applies the records and
/// evaluates the other devices in load order, so the matrix and the right-hand
/// side have the same bits as with one thread. The records are few and used
/// again, so that they stay in the cache.
class ParallelLoad {
public:
    /// False when the devices are too few to gain from threads; then nothing
    /// was done. Otherwise the tls_* contexts of the calling thread must be set
    /// as for a serial load.
    bool run(const std::vector<Device*>& order, int threads,
             const std::vector<double>& solution, NumericMatrix& mat,
             OneBasedEvalArrays& arrays);

private:
    struct Group {
        std::size_t begin = 0, end = 0;
        bool parallel = false;
        StampLog* log = nullptr;
        std::exception_ptr error;
        std::atomic<bool> done{false};
    };
    bool plan(const std::vector<Device*>& order);
    bool claim(std::size_t k);
    bool record_next(NumericMatrix& recorder, OneBasedEvalArrays& arrays);
    void help();

    std::vector<std::unique_ptr<Group>> groups_;
    std::size_t group_count_ = 0;
    std::vector<std::size_t> parallel_groups_;
    int64_t parallel_cost_ = 0;
    // The list that was last found too small, so that it is not planned again at
    // every load. One thread is always correct, also if the list changed since.
    Device* const* small_order_ = nullptr;
    std::size_t small_size_ = 0;
    std::vector<StampLog> logs_;

    // The current pass.
    const std::vector<Device*>* order_ = nullptr;
    const std::vector<double>* solution_ = nullptr;
    const OneBasedEvalArrays* arrays_ = nullptr;
    const IntegratorCtx* context_ = nullptr;
    alignas(64) std::atomic<std::size_t> next_{0};     // the next parallel group to evaluate
    alignas(64) std::atomic<std::size_t> applied_{0};  // parallel groups in the matrix
};

}  // namespace neospice
