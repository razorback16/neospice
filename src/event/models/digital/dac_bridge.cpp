// Translated from ngspice 47 src/xspice/icm/digital/dac_bridge/cfunc.mod
// (cm_dac_bridge, get_out_val) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Hybrid: digital input `in`, analog output `out`. Analog state: one
// double per output (cm_analog_alloc(0, size_out * 8), cfunc.mod:227).
// Event state: struct d_data per input. The EVENT branch (cfunc.mod:288-306)
// records input changes and sets a permanent breakpoint at TIME; it reads
// no analog state, although cm_analog_get_ptr runs before the switch
// (cfunc.mod:276-277). The ANALOG branch sets a breakpoint at the end of
// the output ramp (cfunc.mod:407-408, 555-556).
#include "event/model.hpp"
#include "event/models/digital/common.hpp"

#include <cstdio>
#include <cstring>
#include <memory>

namespace neospice::event::models::digital {

namespace {

// ifspec.ifs positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kOutLow = 0;
constexpr int kOutHigh = 1;
constexpr int kOutUndef = 2;
constexpr int kInputLoad = 3;
constexpr int kTRise = 4;
constexpr int kTFall = 5;

constexpr int kZero = 0;
constexpr int kOne = 1;
constexpr int kUnknown = 2;

// struct d_data (cfunc.mod:117-120): Digital_State_t i at offset 0,
// double i_changed at offset 8; 16 bytes.
struct DData {
    int i;
    double i_changed;
};
static_assert(sizeof(DData) == 16 && offsetof(DData, i_changed) == 8);

class DDataArray {
public:
    explicit DDataArray(void* base) : base_(static_cast<char*>(base)) {}
    int i(int k) const {
        int v;
        std::memcpy(&v, base_ + k * sizeof(DData) + offsetof(DData, i), sizeof v);
        return v;
    }
    void set_i(int k, int v) {
        std::memcpy(base_ + k * sizeof(DData) + offsetof(DData, i), &v, sizeof v);
    }
    double i_changed(int k) const {
        double v;
        std::memcpy(&v, base_ + k * sizeof(DData) + offsetof(DData, i_changed), sizeof v);
        return v;
    }
    void set_i_changed(int k, double v) {
        std::memcpy(base_ + k * sizeof(DData) + offsetof(DData, i_changed), &v, sizeof v);
    }

private:
    char* base_;
};

// get_out_val (cfunc.mod:124-143)
double get_out_val(const DDataArray& dp, int size) {
    double v;
    int i;

    for (i = size - 1, v = 0.0; i >= 0; --i) {
        v /= 2.0;
        switch (dp.i(i)) {
        case kOne:
            v += 0.5;
            break;
        case kUnknown:
            v += 0.25;
            break;
        default:
            break;
        }
    }
    return v;
}

// The adjusted widths of cfunc.mod:204-212.
void widths(const MifInstance& inst, int& size_in, int& size_out, int& multi) {
    size_in = inst.conn[kIn].size;
    size_out = inst.conn[kOut].size;
    multi = (size_in != size_out && size_out == 1);
    if (!multi) {
        if (size_in < size_out)
            size_out = size_in;
        else
            size_in = size_out;
    }
}

std::string printf_text(const char* fmt, int a, int b) {
    char buf[256];
    std::snprintf(buf, sizeof buf, fmt, a, b);
    return buf;
}

class DacBridge final : public EventModel {
public:
    // The EVENT branch (cfunc.mod:288-306) reads input states and sets a
    // permanent breakpoint; the cm_analog_get_ptr calls before the switch
    // (cfunc.mod:276-277) only take addresses.
    static constexpr bool kEventReadsAnalogState = false;
    bool event_reads_analog_state(const MifInstance&) const override {
        return kEventReadsAnalogState;
    }

    std::vector<AnalogStateBlock> analog_state_layout(const MifInstance& inst) const override {
        int size_in, size_out, multi;
        widths(inst, size_in, size_out, multi);
        return {{0, size_out * static_cast<int>(sizeof(double)), {}}};
    }

    // cm_dac_bridge (cfunc.mod:155-565)
    void call(CallContext& ctx) const override {
        double out_low, out_high, out_undef, t_rise, t_fall, *out, *out_old, level_inc, rise_slope,
            fall_slope, time_inc;
        int i, multi, size_in, size_out;

        out_low = ctx.param_real(kOutLow);
        out_high = ctx.param_real(kOutHigh);
        t_rise = ctx.param_real(kTRise);
        t_fall = ctx.param_real(kTFall);

        // cfunc.mod:195-200
        if (!ctx.param_null(kOutLow) && !ctx.param_null(kOutHigh) && ctx.param_null(kOutUndef)) {
            out_undef = out_low + (out_high - out_low) / 2.0;
        } else {
            out_undef = ctx.param_real(kOutUndef);
        }

        widths(ctx.instance(), size_in, size_out, multi);

        if (ctx.init()) {  // cfunc.mod:215-264
            if (size_in != size_out && size_out != 1) {
                ctx.message_send(printf_text("Error: %d input ports with %d outputs", size_in,
                                             size_out));
            }

            ctx.event_alloc(0, size_in * static_cast<int>(sizeof(DData)));
            ctx.analog_alloc(0, size_out * static_cast<int>(sizeof(double)));

            DDataArray in(ctx.event_get_ptr(0, 0));
            out = static_cast<double*>(ctx.analog_get_ptr(0, 0));

            for (i = 0; i < size_in; i++) in.set_i(i, to_int(ctx.input_state(kIn, i)));

            if (multi) {
                ctx.output(kOut, 0) = *out = get_out_val(in, size_in) * (out_high - out_low) + out_low;
            } else {
                for (i = 0; i < size_in; i++) {
                    switch (in.i(i)) {
                    case kZero:
                        out[i] = out_low;
                        break;
                    case kUnknown:
                        out[i] = out_undef;
                        break;
                    case kOne:
                        out[i] = out_high;
                        break;
                    }
                    ctx.output(kOut, i) = out[i];
                }
            }
            for (i = 0; i < size_in; i++) ctx.load(kIn, i) = ctx.param_real(kInputLoad);
            return;
        }

        // cfunc.mod:272-282
        DDataArray in(ctx.event_get_ptr(0, 0));
        DDataArray in_old(ctx.event_get_ptr(0, 1));

        out = static_cast<double*>(ctx.analog_get_ptr(0, 0));
        out_old = static_cast<double*>(ctx.analog_get_ptr(0, 1));

        for (i = 0; i < size_in; i++) in.set_i(i, to_int(ctx.input_state(kIn, i)));

        switch (ctx.call_type()) {
        case CallType::EventDriven:  // cfunc.mod:288-306
            for (i = 0; i < size_in; i++) {
                if (in.i(i) != in_old.i(i)) {
                    ctx.analog_set_perm_bkpt(ctx.time());
                    if (multi) {
                        in.set_i_changed(0, ctx.time());
                        break;
                    } else {
                        in.set_i_changed(i, ctx.time());
                    }
                }
            }
            break;

        case CallType::Analog: {  // cfunc.mod:308-560
            double when, iota, vout = 0.0, interval[2] = {0.0, 0.0};
            int step, step_count;

            level_inc = out_high - out_low;
            rise_slope = level_inc / t_rise;
            fall_slope = level_inc / t_fall;

            time_inc = ctx.t(0) - ctx.t(1);

            if (multi) {  // cfunc.mod:315-413
                double v, target;
                int changed;

                v = get_out_val(in, size_in);
                if (ctx.time() == 0.0) {
                    ctx.output(kOut, 0) = *out = v * level_inc + out_low;
                    return;
                }
                vout = (out_old[0] - out_low) / level_inc;

                for (i = 0, changed = 0; i < size_in; i++) {
                    if (in_old.i(i) != in.i(i)) {
                        changed = 1;
                        break;
                    }
                }

                if (!changed) {
                    if (vout < v) {
                        vout += time_inc / t_rise;
                        if (vout > v) vout = v;
                    } else {
                        vout -= time_inc / t_fall;
                        if (vout < v) vout = v;
                    }
                } else {
                    iota = time_inc * 1e-7;
                    if (ctx.t(0) - in.i_changed(0) < iota) {
                        step_count = 1;
                        step = 0;
                        interval[0] = time_inc;
                    } else if (in.i_changed(0) - ctx.t(1) < iota) {
                        step_count = 2;
                        step = 1;
                        interval[1] = time_inc;
                    } else {
                        step_count = 2;
                        step = 0;
                        interval[0] = in.i_changed(0) - ctx.t(1);
                        interval[1] = ctx.t(0) - in.i_changed(0);
                    }

                    when = -1.0;
                    for (; step < step_count; ++step) {
                        int last_step = (step == step_count - 1);

                        if (step == 0)
                            target = get_out_val(in_old, size_in);
                        else
                            target = v;

                        if (target > vout) {
                            vout += interval[step] / t_rise;
                            if (vout > v)
                                vout = v;
                            else if (last_step)
                                when = (v - vout) * t_rise;
                        } else if (target < vout) {
                            vout -= interval[step] / t_fall;
                            if (vout < v)
                                vout = v;
                            else if (last_step)
                                when = (vout - v) * t_fall;
                        }
                    }
                    if (when > 0.0) ctx.analog_set_perm_bkpt(when + ctx.time());
                }
                out[0] = vout * level_inc + out_low;
                ctx.output(kOut, 0) = out[0];
                return;
            }

            /* Multiple single-bit conversions. */
            for (i = 0; i < size_in; i++) {  // cfunc.mod:417-559
                if (0.0 == ctx.time()) {
                    switch (in.i(i)) {
                    case kOne:
                        vout = out_high;
                        break;
                    case kZero:
                        vout = out_low;
                        break;
                    case kUnknown:
                        vout = out_undef;
                        break;
                    }
                } else if (in_old.i(i) == in.i(i)) {
                    switch (in.i(i)) {
                    case kZero:
                        if (out_old[i] > out_low) {
                            vout = out_old[i] - fall_slope * time_inc;
                            if (out_low > vout) vout = out_low;
                        } else {
                            vout = out_low;
                        }
                        break;
                    case kOne:
                        if (out_old[i] < out_high) {
                            vout = out_old[i] + rise_slope * time_inc;
                            if (out_high < vout) vout = out_high;
                        } else {
                            vout = out_high;
                        }
                        break;
                    case kUnknown:
                        if (out_old[i] < out_undef) {
                            vout = out_old[i] + rise_slope * time_inc;
                            if (out_undef < vout) vout = out_undef;
                        } else {
                            if (out_old[i] > out_undef) {
                                vout = out_old[i] - fall_slope * time_inc;
                                if (out_undef > vout) vout = out_undef;
                            } else {
                                vout = out_undef;
                            }
                        }
                        break;
                    }
                } else {
                    iota = (ctx.t(0) - ctx.t(1)) * 1e-7;
                    if (ctx.t(0) - in.i_changed(i) < iota) {
                        step_count = 1;
                        step = 0;
                        interval[0] = ctx.t(0) - ctx.t(1);
                    } else if (in.i_changed(i) - ctx.t(1) < iota) {
                        step_count = 2;
                        step = 1;
                        interval[1] = ctx.t(0) - ctx.t(1);
                    } else {
                        step_count = 2;
                        step = 0;
                        interval[0] = in.i_changed(i) - ctx.t(1);
                        interval[1] = ctx.t(0) - in.i_changed(i);
                    }

                    when = -1.0;
                    vout = out_old[i];
                    for (; step < step_count; ++step) {
                        int drive;
                        int last_step = (step == step_count - 1);

                        if (step == 0)
                            drive = in_old.i(i);
                        else
                            drive = in.i(i);

                        switch (drive) {
                        case kZero:
                            if (vout <= out_low) break;
                            vout -= fall_slope * interval[step];
                            if (vout < out_low)
                                vout = out_low;
                            else if (last_step)
                                when = (vout - out_low) / fall_slope;
                            break;
                        case kOne:
                            if (vout >= out_high) break;
                            vout += rise_slope * interval[step];
                            if (vout > out_high)
                                vout = out_high;
                            else if (last_step)
                                when = (out_high - vout) / rise_slope;
                            break;
                        case kUnknown:
                            if (vout > out_undef) {
                                vout -= fall_slope * interval[step];
                                if (vout < out_undef)
                                    vout = out_undef;
                                else if (last_step)
                                    when = (vout - out_undef) / fall_slope;
                            } else {
                                vout += rise_slope * interval[step];
                                if (vout > out_undef)
                                    vout = out_undef;
                                else if (last_step)
                                    when = (out_undef - vout) / rise_slope;
                            }
                            break;
                        }
                    }
                    if (when > 0.0) ctx.analog_set_perm_bkpt(when + ctx.time());
                }
                ctx.output(kOut, i) = out[i] = vout;
            }
            break;
        }

        default:
            break;
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_dac_bridge() { return std::make_unique<DacBridge>(); }

}  // namespace neospice::event::models::digital
