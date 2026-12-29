// Translated from ngspice 47 src/xspice/icm/analog/astate/cfunc.mod
// (cm_astate) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Analog only: input `in`, output `out`, the input `astate_no` time points
// ago. The C code keeps the last values in a calloc'ed block that is not part
// of the state vectors; it is changed at every new time that a load sees. The
// model sets no partial derivatives and no AC gain, so its AC output is zero,
// as in 47.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kAstateNo = 0;
constexpr int kLocdata = 0;

// stLocal_Data_t
struct LocalData {
    double state1 = 0.0;
    double state2 = 0.0;
    double state3 = 0.0;
    double outval = 0.0;
    double xval1 = 0.0;
    double xval2 = 0.0;
    double xval3 = 0.0;
};

class Astate final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        if (ctx.analysis() == Analysis::Ac) return;

        if (ctx.init()) ctx.static_var_inst(kLocdata).storage = std::make_shared<LocalData>();
        LocalData* loc = static_cast<LocalData*>(ctx.static_var_inst(kLocdata).storage.get());

        const int state_number = ctx.param_int(kAstateNo);
        const double in = ctx.input(kIn);
        const double time = ctx.time();

        if (state_number == 0) {
            ctx.output(kOut) = in;
            return;
        }

        if (time == loc->xval1) {
            switch (state_number) {
            case 1: loc->outval = loc->state1; break;
            case 2: loc->outval = loc->state2; break;
            case 3: loc->outval = loc->state3; break;
            default: loc->outval = in; break;
            }
        } else if (time > loc->xval1) {
            loc->state3 = loc->state2;
            loc->state2 = loc->state1;
            loc->state1 = in;
            loc->xval3 = loc->xval2;
            loc->xval2 = loc->xval1;
            loc->xval1 = time;
        } else if (time == 0.0) {
            loc->state1 = loc->outval = in;
            loc->xval1 = 0.0;
        } else if (time < loc->xval1) {
            loc->state1 = in;
            loc->xval1 = time;
        }

        ctx.output(kOut) = ctx.analysis() == Analysis::Tran ? loc->outval : in;
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_astate() { return std::make_unique<Astate>(); }

}  // namespace neospice::xspice_analog
