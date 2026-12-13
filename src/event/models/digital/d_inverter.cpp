// d_inverter: translation of ngspice 47 src/xspice/icm/digital/d_inverter/cfunc.mod
// (cm_d_inverter). Citations are cfunc.mod line numbers. Port, parameter and
// static-variable indices are the positions in the model's ifspec.ifs
// (event/models/ifspec_tables.cpp).
#include "event/model.hpp"
#include "event/models/digital/common.hpp"
#include "event/models/digital/factory.hpp"

#include <memory>

namespace neospice::event::models::digital {
namespace {

// Connections.
constexpr int kIn = 0;   // in: d
constexpr int kOut = 1;  // out: d
// Parameters.
constexpr int kRiseDelay = 0;
constexpr int kFallDelay = 1;
constexpr int kInertialDelay = 2;
constexpr int kFamily = 3;
constexpr int kInputLoad = 4;
// Static variables.
constexpr int kIsInertial = 0;  // boolean

class DInverter final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        // cfunc.mod:108-109
        DigitalState val, *out;

        // cfunc.mod:113
        if (ctx.init()) {
            // cfunc.mod:116
            ctx.event_alloc(0, sizeof(DigitalState));

            // cfunc.mod:120-122
            ctx.static_var(kIsInertial).bvalue = ctx.is_inertial(
                ctx.param_null(kInertialDelay)
                    ? InertialParam::NotSet
                    : static_cast<InertialParam>(ctx.param_bool(kInertialDelay) ? 1 : 0));
            // cfunc.mod:123-128
            if (ctx.static_var(kIsInertial).bvalue) {
                /* Allocate storage for event time. */
                ctx.event_alloc(1, sizeof(IData));
                static_cast<IData*>(ctx.event_get_ptr(1, 0))->when = -1.0;
            }

            /* Prepare initial output. */
            // cfunc.mod:132-133
            out = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            *out = state_from_int(to_int(DigitalState::Unknown) + 1);  // Force initial output.

            // cfunc.mod:136
            ctx.load(kIn) = ctx.param_real(kInputLoad);
        } else {
            /* Retrieve previous values */
            // cfunc.mod:137-139
            out = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
        }

        // cfunc.mod:142-144
        val = ctx.input_state(kIn);
        if (val != DigitalState::Unknown) val = state_from_int(!to_int(val));

        /*** Check for change and output appropriate values ***/
        // cfunc.mod:148-149
        if (val == *out) { /* output value is not changing */
            ctx.output_changed(kOut) = false;
        } else {
            // cfunc.mod:151-172
            switch (to_int(val)) {

            /* fall to zero value */
            case 0:
                ctx.output_delay(kOut) = ctx.param_real(kFallDelay);
                break;

            /* rise to one value */
            case 1:
                ctx.output_delay(kOut) = ctx.param_real(kRiseDelay);
                break;

            /* unknown output */
            default:
                /* based on old value, add rise or fall delay */
                if (0 == to_int(*out)) /* add rising delay */
                    ctx.output_delay(kOut) = ctx.param_real(kRiseDelay);
                else /* add falling delay */
                    ctx.output_delay(kOut) = ctx.param_real(kFallDelay);
                break;
            }

            // cfunc.mod:174-204
            if (ctx.static_var(kIsInertial).bvalue && ctx.analysis() == Analysis::Tran) {
                IData* idp;

                idp = static_cast<IData*>(ctx.event_get_ptr(1, 0));
                if (idp->when <= ctx.time()) {
                    /* Normal transition. */

                    idp->prev = *out;
                    idp->when = ctx.time() + ctx.output_delay(kOut);  // Actual output time
                } else if (val != idp->prev) {
                    // cfunc.mod:184
                    Digital ov = {idp->prev, DigitalStrength::Strong};

                    /* Third value: cancel earlier change and output as usual. */

                    // cfunc.mod:188
                    ctx.schedule_output(1, 0, (idp->when - ctx.time()) / 2.0, ov);
                    if (val == DigitalState::Unknown) {
                        /* Delay based in idp->prev, not *out. */

                        if (idp->prev == DigitalState::Zero)
                            ctx.output_delay(kOut) = ctx.param_real(kRiseDelay);
                        else
                            ctx.output_delay(kOut) = ctx.param_real(kFallDelay);
                    }
                    idp->when = ctx.time() + ctx.output_delay(kOut);  // Actual output time
                } else {
                    /* Changing back: override pending change. */

                    ctx.output_delay(kOut) = (idp->when - ctx.time()) / 2.0;  // Override
                    idp->when = -1.0;
                }
            }
            // cfunc.mod:205-207
            *out = val;
            ctx.output_state(kOut) = val;
            ctx.output_strength(kOut) = DigitalStrength::Strong;
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_inverter() { return std::make_unique<DInverter>(); }

}  // namespace neospice::event::models::digital
