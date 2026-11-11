#pragma once

#include <cstring>

namespace neospice::frontend_vars {

// The "scale" front-end variable (ngspice 47 .options scale=value). thread_local
// state set around parsing and device setup; unset reads as scale = 1.
struct FrontendScale {
    bool set = false;
    double value = 1.0;
};
inline FrontendScale& frontend_scale() {
    thread_local FrontendScale s;
    return s;
}
// Scoped installation of the variable (restores the previous one on exit).
class ScopedFrontendScale {
public:
    ScopedFrontendScale(bool set, double value) : prev_(frontend_scale()) {
        frontend_scale() = FrontendScale{set, value};
    }
    ~ScopedFrontendScale() { frontend_scale() = prev_; }
    ScopedFrontendScale(const ScopedFrontendScale&) = delete;
    ScopedFrontendScale& operator=(const ScopedFrontendScale&) = delete;
private:
    FrontendScale prev_;
};
// cp_getvar("scale", CP_REAL, &x, 0): true when the variable is set.
inline int cp_getvar_scale(const char* name, void* ptr) {
    const FrontendScale& s = frontend_scale();
    if (!s.set || std::strcmp(name, "scale") != 0) return 0;
    if (ptr) *static_cast<double*>(ptr) = s.value;
    return 1;
}
// The factor the width and length parameters of res/cap are multiplied by.
inline double scale_or_one() {
    const FrontendScale& s = frontend_scale();
    return s.set ? s.value : 1.0;
}

} // namespace neospice::frontend_vars
