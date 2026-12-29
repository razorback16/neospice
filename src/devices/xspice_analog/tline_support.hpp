#pragma once
// The code shared by the tlines code models (ngspice 47 src/xspice/tlines/
// tline_common.[ch] and msline_common.[ch]): the microstrip formulas and the
// history of the transient models.
#include <deque>

namespace neospice::xspice_analog::tlines {

// The I of <complex.h>: 0 + 1i (C++ has no GNU imaginary literal here).
inline _Complex double imaginary_unit() {
    _Complex double c;
    __real__ c = 0.0;
    __imag__ c = 1.0;
    return c;
}

// tline_common.h.
constexpr double kC0 = 299792458.0;
constexpr int kPortNum = 4;

// msline_common.h: tranmodel, model (MS line) and disp (dispersion) values.
constexpr int kTranFull = 1;
constexpr int kHammerstad = 0;
constexpr int kKirsching = 1;
constexpr int kWheeler = 2;
constexpr int kSchneider = 3;
constexpr int kDispKirsching = 0;
constexpr int kKobayashi = 1;
constexpr int kYamashita = 2;
constexpr int kDispHammerstad = 3;
constexpr int kGetsinger = 4;
constexpr int kDispSchneider = 5;
constexpr int kPramanick = 6;

void mslineAnalyseQuasiStatic(double W, double h, double t, double er, int Model, double* ZlEff,
                              double* ErEff, double* WEff);
void mslineAnalyseDispersion(double W, double h, double er, double ZlEff, double ErEff,
                             double frequency, int Model, double* ZlEffFreq, double* ErEffFreq);
void analyseLoss(double W, double t, double er, double rho, double D, double tand, double ZlEff1,
                 double ZlEff2, double ErEff, double frequency, int Model, double* ac,
                 double* ad);
void cpmslineAnalyseQuasiStatic(double W, double h, double s, double t, double er, int SModel,
                                double* Zle, double* Zlo, double* ErEffe, double* ErEffo);
void cpmslineAnalyseDispersion(double W, double h, double s, double t, double er, double Zle,
                               double Zlo, double ErEffe, double ErEffo, double frequency,
                               int DModel, double* ZleFreq, double* ZloFreq, double* ErEffeFreq,
                               double* ErEffoFreq);

// tline_state_t of tline_common.c: the voltages and currents at the ports of
// the line at an accepted or tried time point, oldest first.
struct LineState {
    double time = 0.0;
    double I[2] = {0.0, 0.0};  // I1, I2
    double V[2] = {0.0, 0.0};  // V1, V2
};
// cpline_state_t.
struct CoupledState {
    double time = 0.0;
    double Ip[kPortNum] = {};
    double Vp[kPortNum] = {};
};

// append_state, get_state, get_tline_last_state, delete_tline_last_state and
// the cpline_state_t counterparts, over a queue instead of a linked list.
template <typename S>
class History {
public:
    // The newest time, 0 without a state.
    double last_time() const { return states_.empty() ? 0.0 : states_.back().time; }
    void delete_last() {
        if (!states_.empty()) states_.pop_back();
    }
    // Appends `s`; the oldest state goes when it is more than `tmax` before
    // `s`, except for the first state of the list.
    void append(const S& s, double tmax) {
        const bool first = states_.empty();
        states_.push_back(s);
        if (first) return;
        if ((s.time - states_.front().time) > tmax) states_.pop_front();
    }
    // The oldest state not before `time`, null without one.
    const S* find(double time) const {
        for (const S& s : states_)
            if (!(s.time < time)) return &s;
        return nullptr;
    }

private:
    std::deque<S> states_;
};

}  // namespace neospice::xspice_analog::tlines
