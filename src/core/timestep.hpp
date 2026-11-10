#pragma once
#include <cstddef>
#include <vector>

namespace neospice {

/// ngspice 47 AlmostEqualUlps (maths/misc/equality.c): true when A and B are
/// equal or at most `max_ulps` representable doubles apart.
bool almost_equal_ulps(double a, double b, int max_ulps);

/// The transient breakpoint table, ngspice 47 CKTbreaks. It is sorted, always
/// holds at least two entries, and starts as {0, final time} (dctran.c:149).
/// `set_break` is CKTsetBreak (cktsetbk.c) and `clr_break` is CKTclrBreak
/// (cktclrbk.c).
class BreakpointTable {
public:
    /// `min_break` is CKTminBreak.
    void init(double final_time, double min_break);

    /// CKTsetBreak at current time `now`. A time within 3 ULPs of `now` is
    /// ignored. A time within CKTminBreak before an existing entry replaces
    /// it; one within CKTminBreak after an entry is dropped. ngspice 47
    /// reports a time before `now` as an internal error; no neospice caller
    /// requests one, and it is ignored.
    void set_break(double time, double now);

    /// CKTclrBreak: drop the first entry. With two entries left the table
    /// becomes {breaks[1], final time}.
    void clr_break();

    double operator[](std::size_t i) const { return breaks_[i]; }
    std::size_t size() const { return breaks_.size(); }
    const std::vector<double>& entries() const { return breaks_; }

private:
    std::vector<double> breaks_;
    double final_time_ = 0.0;
    double min_break_ = 0.0;
};

} // namespace neospice
