// Translated from ngspice 47 src/xspice/icm/xtradev/cmeter/cfunc.mod
// (cm_cmeter) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Output only: gain times the capacitance that cm_netlist_get_c finds at the
// input node in the INIT call (XspiceAnalogModelDevice, xspice_analog.cpp).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::CallContext;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kOut = 1;
constexpr int kGain = 0;
constexpr int kC = 0;

class Cmeter final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double ceq;

        if (ctx.init()) {
            ceq = ctx.netlist_get_c();
            ctx.static_var(kC).rvalue = ceq;
        } else {
            ceq = ctx.static_var(kC).rvalue;
        }

        ctx.output(kOut) = ctx.param_real(kGain) * ceq;
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_cmeter() { return std::make_unique<Cmeter>(); }

}  // namespace neospice::xspice_analog
