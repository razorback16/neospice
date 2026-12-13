// d_pulldown: translation of ngspice 47
// src/xspice/icm/digital/d_pulldown/cfunc.mod (cm_d_pulldown). Citations are
// cfunc.mod line numbers. Indices are the positions in ifspec.ifs.
#include "event/model.hpp"
#include "event/models/digital/common.hpp"
#include "event/models/digital/factory.hpp"

#include <memory>

namespace neospice::event::models::digital {
namespace {

// Connections.
constexpr int kOut = 0;  // out: d
// Parameters.
constexpr int kLoad = 0;

class DPulldown final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        // cfunc.mod:126-128
        ctx.load(kOut) = ctx.param_real(kLoad);
        ctx.output_state(kOut) = DigitalState::Zero;
        ctx.output_strength(kOut) = DigitalStrength::Resistive;
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_pulldown() { return std::make_unique<DPulldown>(); }

}  // namespace neospice::event::models::digital
