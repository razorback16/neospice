// Translated from ngspice 47 src/xspice/icm/digital/adc_bridge/cfunc.mod
// (cm_adc_bridge) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Hybrid: analog input `in`, digital output `out`. The model has no analog
// state and no analog output. Its ANALOG call compares the would-be output
// with the stored output and queues an EVENT call at TIME on a change
// (cfunc.mod:231-244); during the operating point TIME is 0, so the first
// ANALOG call after INIT queues the time-0 wake-up. The EVENT branch reads
// no analog state.
#include "event/model.hpp"
#include "event/models/digital/common.hpp"

#include <cstdio>
#include <cstring>
#include <memory>

namespace neospice::event::models::digital {

namespace {

// ifspec.ifs: connection and parameter positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kInLow = 0;
constexpr int kInHigh = 1;
constexpr int kRiseDelay = 2;
constexpr int kFallDelay = 3;

constexpr int kZero = 0;
constexpr int kOne = 1;
constexpr int kUnknown = 2;

// The event state block is a Digital_State_t array; read and written by
// value so the byte storage is never accessed through another type.
int get_out(const void* base, int i) {
    int v;
    std::memcpy(&v, static_cast<const char*>(base) + static_cast<std::size_t>(i) * sizeof(int), sizeof v);
    return v;
}
void set_out(void* base, int i, int v) {
    std::memcpy(static_cast<char*>(base) + static_cast<std::size_t>(i) * sizeof(int), &v, sizeof v);
}

// get_out_value (cfunc.mod:97-115)
int get_out_value(double in, double low, double high) {
    if (low <= high) {
        /* Normal operation. */
        if (in >= high)
            return kOne;
        else if (in <= low)
            return kZero;
    } else {
        /* (low > high)! Schmitt triger. */
        if (in >= low)
            return kOne;
        else if (in <= high)
            return kZero;
    }
    return kUnknown;
}

std::string printf_text(const char* fmt, int a, int b) {
    char buf[256];
    std::snprintf(buf, sizeof buf, fmt, a, b);
    return buf;
}

class AdcBridge final : public EventModel {
public:
    // No analog state (no cm_analog_alloc in cfunc.mod).
    static constexpr bool kEventReadsAnalogState = false;
    bool event_reads_analog_state(const MifInstance&) const override {
        return kEventReadsAnalogState;
    }

    // cm_adc_bridge (cfunc.mod:117-289)
    void call(CallContext& ctx) const override {
        double in_low, in_high;
        int i, size_in, size_out;
        void* out;
        int test;

        in_high = ctx.param_real(kInHigh);
        in_low = ctx.param_real(kInLow);

        size_in = ctx.port_size(kIn);
        size_out = ctx.port_size(kOut);

        if (ctx.init()) {  // cfunc.mod:139-162
            if (size_in != size_out) {
                if (size_in != 1) {
                    ctx.message_send(printf_text("Error: %d input ports with %d outputs",
                                                 size_in, size_out));
                } else if (in_low >= in_high) {
                    ctx.message_send("Error: bad threshold values (low > high)");
                }
            }

            ctx.event_alloc(0, size_out * static_cast<int>(sizeof(int)));
            out = ctx.event_get_ptr(0, 0);

            /* Ensure output on first call. */
            for (i = 0; i < size_out; i++) set_out(out, i, kUnknown + 1);
            return;
        }

        out = ctx.event_get_ptr(0, 0);  // cfunc.mod:167

        if (size_in != size_out) {  // cfunc.mod:169-227
            if (size_in != 1) {
                if (size_in < size_out)
                    size_out = size_in;
                else
                    size_in = size_out;
            } else {
                double in;

                /* Single-input, multi-bit output option. */
                in = (ctx.input(kIn, 0) - in_low) / (in_high - in_low);
                switch (ctx.call_type()) {
                case CallType::Analog:
                    for (i = 0; i < size_out; i++) {
                        test = (in >= 0.5);
                        if (test != get_out(out, i)) {
                            ctx.event_queue(ctx.time());
                            break;
                        }
                        if (test) in -= 0.5;
                        in *= 2.0;
                    }
                    break;
                case CallType::EventDriven:
                    for (i = 0; i < size_out; i++) {
                        test = (in >= 0.5);
                        if (test != get_out(out, i)) {
                            switch (test) {
                            case kZero:
                                ctx.output_delay(kOut, i) = ctx.param_real(kFallDelay);
                                break;
                            case kOne:
                                ctx.output_delay(kOut, i) = ctx.param_real(kRiseDelay);
                                break;
                            default:
                                break;
                            }
                            set_out(out, i, test);
                            ctx.output_state(kOut, i) = state_from_int(test);
                            ctx.output_strength(kOut, i) = DigitalStrength::Strong;
                        } else {
                            ctx.output_changed(kOut, i) = false;
                        }
                        if (test) in -= 0.5;
                        in *= 2.0;
                    }
                    break;
                default:
                    break;
                }
                return;
            }
        }

        /* Normal, multiple single-bit conversion output option. */
        switch (ctx.call_type()) {  // cfunc.mod:231-288
        case CallType::Analog:
            for (i = 0; i < size_out; i++) {
                test = get_out_value(ctx.input(kIn, i), in_low, in_high);
                if (test != get_out(out, i)) {
                    /* call for event breakpoint... */
                    ctx.event_queue(ctx.time());
                    break;
                }
            }
            break;

        case CallType::EventDriven:
            for (i = 0; i < size_out; i++) {
                test = get_out_value(ctx.input(kIn, i), in_low, in_high);
                if (test != get_out(out, i)) {
                    /* Post changed value. */
                    ctx.output_state(kOut, i) = state_from_int(test);
                    switch (test) {
                    case kZero:
                        ctx.output_delay(kOut, i) = ctx.param_real(kFallDelay);
                        break;
                    case kOne:
                        ctx.output_delay(kOut, i) = ctx.param_real(kRiseDelay);
                        break;
                    default:
                        if (in_low > in_high) {
                            /* Input is in hysteresis band. */
                            ctx.output_changed(kOut, i) = false;
                            continue;
                        }
                        if (get_out(out, i) == kZero)
                            ctx.output_delay(kOut, i) = ctx.param_real(kRiseDelay);
                        else
                            ctx.output_delay(kOut, i) = ctx.param_real(kFallDelay);
                        break;
                    }
                    set_out(out, i, test);
                    /* Regardless, output the strength */
                    ctx.output_strength(kOut, i) = DigitalStrength::Strong;
                } else {
                    /* no change since last time */
                    ctx.output_changed(kOut, i) = false;
                }
            }
            break;
        default:
            break;
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_adc_bridge() { return std::make_unique<AdcBridge>(); }

}  // namespace neospice::event::models::digital
