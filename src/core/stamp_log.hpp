#pragma once
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace neospice {

/// The additions of a group of devices to the matrix and to the right-hand
/// side, in the order in which the devices made them. Repeating them in that
/// order gives the bits of a direct load.
struct StampLog {
    struct Entry {
        double value;
        int32_t index;
    };
    std::vector<Entry> matrix;
    std::vector<Entry> rhs;  // one-based, as CKTrhs

    // Not inlined: a model adds at a hundred places, and a load without a log
    // must not carry this code at each of them.
    [[gnu::noinline]] void add_matrix(int32_t index, double value) {
        matrix.push_back({value, index});
    }
    [[gnu::noinline]] void add_rhs(int32_t index, double value) {
        rhs.push_back({value, index});
    }

    void clear() {
        matrix.clear();
        rhs.clear();
    }
};

/// The CKTrhs pointer of a translated device load. `*(rhs + node) += x`
/// changes the array, or is recorded when there is a log.
class RhsPointer {
public:
    class Reference {
    public:
        Reference(double* base, StampLog* log, int32_t index)
            : base_(base), log_(log), index_(index) {}
        operator double() const {
            assert(base_);
            return base_[index_];
        }
        void operator+=(double value) const {
            if (base_) [[likely]] base_[index_] += value;
            else log_->add_rhs(index_, value);
        }
        void operator-=(double value) const { *this += -value; }
        // Not recorded: a device that assigns is not for a helper thread.
        void operator=(double value) const {
            assert(base_);
            base_[index_] = value;
        }

    private:
        double* base_;
        StampLog* log_;
        int32_t index_;
    };

    RhsPointer() = default;
    RhsPointer(double* base, StampLog* log = nullptr)
        : base_(log ? nullptr : base), log_(log) {}
    RhsPointer operator+(int32_t index) const { return {base_, log_, index_ + index}; }
    bool operator==(std::nullptr_t) const { return !base_ && !log_; }
    Reference operator*() const { return {base_, log_, index_}; }

private:
    RhsPointer(double* base, StampLog* log, int32_t index)
        : base_(base), log_(log), index_(index) {}

    double* base_ = nullptr;  // null when there is a log
    StampLog* log_ = nullptr;
    int32_t index_ = 0;
};

}  // namespace neospice
