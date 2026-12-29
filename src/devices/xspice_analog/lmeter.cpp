// Translated from ngspice 47 src/xspice/icm/xtradev/lmeter/cfunc.mod
// (cm_lmeter) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Output only: gain times the inductance that cm_netlist_get_l finds at the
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
constexpr int kL = 0;

class Lmeter final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        double leq;

        if (ctx.init()) {
            leq = ctx.netlist_get_l();
            ctx.static_var(kL).rvalue = leq;
        } else {
            leq = ctx.static_var(kL).rvalue;
        }

        ctx.output(kOut) = ctx.param_real(kGain) * leq;
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_lmeter() { return std::make_unique<Lmeter>(); }

}  // namespace neospice::xspice_analog
