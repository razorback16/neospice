// Translated from ngspice 47 src/xspice/icm/digital/bidi_bridge/cfunc.mod
// (cm_bidi_bridge) and ifspec.ifs.
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Hybrid: inout conductance port `a`, inout digital port `d`, optional
// digital direction input `dir`. Analog state: struct a_data per port
// (cm_analog_alloc(0, size * 24), cfunc.mod:50), whose first member is a
// Digital_t: those doubles hold non-numeric data. Event state: struct d_data
// per port. The ANALOG branch probes the digital node with an assumed
// high-impedance contribution of this port (cfunc.mod:156-165, cm.c:887-927).
// The EVENT branch (cfunc.mod:378-444) reads no analog state; the INIT call,
// which may be an EVENT call, writes state 1 (cfunc.mod:50-70).
#include "event/model.hpp"
#include "event/models/digital/common.hpp"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>
#include <string>

namespace neospice::event::models::digital {

namespace {

// cfunc.mod:15-16
constexpr double OFF_LOW = 0.7;
constexpr double OFF_HIGH = 0.3;

// ifspec.ifs positions.
constexpr int kA = 0;
constexpr int kD = 1;
constexpr int kDir = 2;
constexpr int kDirection = 0;
constexpr int kInputLoad = 1;
constexpr int kStrength = 2;
constexpr int kSmooth = 3;
constexpr int kInLow = 4;
constexpr int kInHigh = 5;
constexpr int kOutLow = 6;
constexpr int kOutHigh = 7;
constexpr int kDriveLow = 8;
constexpr int kDriveHigh = 9;
constexpr int kRStl = 10;
constexpr int kRSth = 11;
constexpr int kRLow = 12;
constexpr int kRHigh = 13;
constexpr int kTRise = 14;
constexpr int kTFall = 15;
constexpr int kRiseDelay = 16;
constexpr int kFallDelay = 17;

constexpr int kZero = 0;
constexpr int kOne = 1;
constexpr int kUnknown = 2;

// struct a_data (cfunc.mod:20-24) and struct d_data (cfunc.mod:28-31).
struct AData {
    Digital i;
    double svoc;
    double o;
};
static_assert(sizeof(AData) == 24 && offsetof(AData, svoc) == 8 && offsetof(AData, o) == 16);
struct DData {
    Digital i, n, o;
    double i_changed;
};
static_assert(sizeof(DData) == 32 && offsetof(DData, i_changed) == 24);

// Field access to an array of C structs in byte storage, by value.
template <class S>
class Fields {
public:
    explicit Fields(void* base) : base_(static_cast<char*>(base)) {}
    template <class T>
    T get(int k, std::size_t off) const {
        T v;
        std::memcpy(&v, base_ + static_cast<std::size_t>(k) * sizeof(S) + off, sizeof v);
        return v;
    }
    template <class T>
    void set(int k, std::size_t off, const T& v) {
        std::memcpy(base_ + static_cast<std::size_t>(k) * sizeof(S) + off, &v, sizeof v);
    }

private:
    char* base_;
};

constexpr std::size_t kAI = offsetof(AData, i);
constexpr std::size_t kASvoc = offsetof(AData, svoc);
constexpr std::size_t kAO = offsetof(AData, o);
constexpr std::size_t kDI = offsetof(DData, i);
constexpr std::size_t kDN = offsetof(DData, n);
constexpr std::size_t kDO = offsetof(DData, o);
constexpr std::size_t kDIChanged = offsetof(DData, i_changed);

int st(const Digital& d) { return to_int(d.state); }

class BidiBridge final : public EventModel {
public:
    // The EVENT branch (cfunc.mod:378-444) reads event state and inputs;
    // cm_analog_get_ptr is called only in the ANALOG branch (cfunc.mod:89-90)
    // and in INIT (cfunc.mod:50-51), which writes state 1 but reads none.
    static constexpr bool kEventReadsAnalogState = false;
    bool event_reads_analog_state(const MifInstance&) const override {
        return kEventReadsAnalogState;
    }

    std::vector<AnalogStateBlock> analog_state_layout(const MifInstance& inst) const override {
        int size = inst.conn[kA].size;
        AnalogStateBlock b{0, size * static_cast<int>(sizeof(AData)), {}};
        // a_data.i (a Digital_t) is double 0 of each 3-double struct.
        for (int i = 0; i < size; ++i) b.non_numeric_doubles.push_back(3 * i);
        return {b};
    }

    // cm_bidi_bridge (cfunc.mod:35-445)
    void call(CallContext& ctx) const override {
        int atod;
        int i, size, dsize, strength, dir_param;
        double delta, rise_delay, fall_delay, t_rise, t_fall;

        size = ctx.port_size(kA);
        dsize = ctx.port_null(kDir) ? 0 : ctx.port_size(kDir);

        if (ctx.init()) {  // cfunc.mod:47-73
            ctx.analog_alloc(0, size * static_cast<int>(sizeof(AData)));
            Fields<AData> a(ctx.analog_get_ptr(0, 1));
            ctx.event_alloc(0, size * static_cast<int>(sizeof(DData)));
            Fields<DData> d(ctx.event_get_ptr(0, 0));

            for (i = 0; i < size; ++i) {
                ctx.load(kD, i) = ctx.param_real(kInputLoad);
                a.set(i, kAO, 0.0);
                a.set(i, kAI, Digital{DigitalState::Unknown, DigitalStrength::HiImpedance});

                Digital di{DigitalState::Unknown, DigitalStrength::Undetermined};
                d.set(i, kDI, di);
                Digital dout = d.get<Digital>(i, kDO);
                dout.state = state_from_int(kUnknown + 1);  // Force update
                d.set(i, kDO, dout);
                Digital dn = d.get<Digital>(i, kDN);
                dn.state = DigitalState::Unknown;
                d.set(i, kDN, dn);
                d.set(i, kDIChanged, -1.0);
                ctx.output_state(kD, i) = DigitalState::Unknown;
                dout = d.get<Digital>(i, kDO);
                dout.strength = DigitalStrength::HiImpedance;
                d.set(i, kDO, dout);
                ctx.output_strength(kD, i) = DigitalStrength::HiImpedance;
            }
            for (i = 0; i < dsize; ++i) ctx.load(kDir, i) = ctx.param_real(kInputLoad);
        }

        if (dsize > size) dsize = size;
        strength = ctx.param_int(kStrength);
        dir_param = ctx.param_int(kDirection);
        t_rise = ctx.param_real(kTRise);
        t_fall = ctx.param_real(kTFall);
        Fields<DData> d(ctx.event_get_ptr(0, 0));

        if (ctx.call_type() == CallType::Analog) {  // cfunc.mod:83-377
            double in_high, in_low;
            double out_high, out_low, drive_high, drive_low, r_high, r_low;
            double r_stl, r_sth;
            int smooth;

            Fields<AData> a(ctx.analog_get_ptr(0, 0));
            Fields<AData> olda(ctx.analog_get_ptr(0, 1));
            in_high = ctx.param_real(kInHigh);
            in_low = ctx.param_real(kInLow);
            out_high = ctx.param_real(kOutHigh);
            out_low = ctx.param_real(kOutLow);
            drive_low = ctx.param_real(kDriveLow);
            r_stl = ctx.param_real(kRStl);
            drive_high = ctx.param_real(kDriveHigh);
            r_sth = ctx.param_real(kRSth);
            r_low = ctx.param_real(kRLow);
            r_high = ctx.param_real(kRHigh);
            smooth = ctx.param_int(kSmooth);

            for (i = 0; i < size; ++i) {
                double svoc, voc;
                double in, out;

                /* Determine direction. */
                in = ctx.input(kA, i);
                atod = dir_param;
                if (atod == kUnknown) atod = (i < dsize) ? to_int(ctx.input_state(kDir, i)) : kUnknown;

                /* Analog to digital. */
                if (atod != kZero) {  // cfunc.mod:116-142
                    int new_state;

                    if (in_high < in_low) {  // Hysteresis
                        if (in > in_low)
                            new_state = kOne;
                        else if (in < in_high)
                            new_state = kZero;
                        else
                            new_state = st(d.get<Digital>(i, kDO));
                    } else {
                        if (in < in_low)
                            new_state = kZero;
                        else if (in > in_high)
                            new_state = kOne;
                        else
                            new_state = kUnknown;
                    }
                    if (new_state != st(d.get<Digital>(i, kDN))) {
                        Digital dn = d.get<Digital>(i, kDN);
                        dn.state = state_from_int(new_state);
                        d.set(i, kDN, dn);
                        ctx.event_queue(ctx.time());
                    }
                }

                /* Digital to analog. */
                if (atod == kOne) {
                    out = 0.0; /* AtoD, no analogue output. */
                    svoc = 0.5;
                } else {  // cfunc.mod:149-374
                    double target, iota, interval[2] = {0.0, 0.0}, range = 0.0, partial = 0.0;
                    int step, step_count;
                    Digital drive;
                    Digital dp;

                    if (atod == kUnknown) {
                        /* What is the external drive on the digital node? */
                        drive.state = DigitalState::Unknown;
                        drive.strength = DigitalStrength::HiImpedance;
                        EventValue probe;
                        probe.digital = drive;
                        if (!ctx.probe_node(1, static_cast<unsigned>(i), probe))
                            ctx.message_send("Can not probe port d[" + std::to_string(i) + "].");
                        drive = probe.digital;
                    } else {
                        drive = ctx.input_digital(kD, i);
                    }
                    a.set(i, kAI, drive);

                    /* Has the input changed during this timestep? */
                    iota = (ctx.t(0) - ctx.t(1)) * 1e-6;
                    const double i_changed = d.get<double>(i, kDIChanged);
                    if (ctx.t(0) - i_changed < iota) {
                        step_count = 1;
                        step = 0;
                        interval[0] = ctx.t(0) - ctx.t(1);
                    } else if (i_changed - ctx.t(1) < iota) {
                        step_count = 2;
                        step = 1;
                        interval[1] = ctx.t(0) - ctx.t(1);
                    } else {
                        step_count = 2;
                        step = 0;
                        interval[0] = i_changed - ctx.t(1);
                        interval[1] = ctx.t(0) - i_changed;
                    }

                    out = olda.get<double>(i, kAO);
                    svoc = olda.get<double>(i, kASvoc);
                    for (; step < step_count; ++step) {
                        double change, tv = 0.0;
                        double max_high, max_low;

                        if (step == 0) {
                            dp = olda.get<Digital>(i, kAI);
                        } else {
                            dp = drive;
                        }

                        /* Calculate new value for open-circuit output voltage. */
                        change = ctx.t(0) - ctx.t(1);
                        switch (st(dp)) {
                        case kZero:
                            svoc -= change / t_fall;
                            if (svoc < 0.0) svoc = 0.0;
                            break;
                        case kOne:
                            svoc += change / t_rise;
                            if (svoc > 1.0) svoc = 1.0;
                            break;
                        default:
                            if (dp.strength == DigitalStrength::HiImpedance) {
                                svoc = 0.5;  // Keeps compiler happy
                            } else {
                                /* Assume both drivers are on.  */
                                if (dp.strength == DigitalStrength::Strong) {
                                    if (drive_high > drive_low)
                                        tv = 1.0;
                                    else if (drive_high > drive_low)
                                        tv = 0.0;
                                    else
                                        tv = 0.5;
                                } else {
                                    tv = r_low / (r_low + r_high);
                                }
                                if (svoc < tv) {
                                    svoc += change / t_rise;
                                    if (svoc > tv) svoc = tv;
                                } else {
                                    svoc -= change / t_fall;
                                    if (svoc < tv) svoc = tv;
                                }
                            }
                        }
                        if (smooth > 0) {
                            CallContext::smooth_discontinuity(svoc, 0.0, 0.0, 1.0, 1.0, &voc, &tv);
                        } else {
                            voc = svoc;
                        }

                        /* Available current depends on svoc (driver cut-off). */
                        max_high = drive_high;
                        max_high *= (voc - OFF_HIGH) / (1 - OFF_HIGH);
                        if (max_high < 0.0) max_high = 0.0;
                        if (smooth > 1) {
                            CallContext::smooth_discontinuity(max_high, 0.0, 0.0, drive_high,
                                                              drive_high, &max_high, &tv);
                        }
                        max_low = drive_low * (OFF_LOW - voc) / OFF_LOW;
                        if (max_low < 0.0) max_low = 0.0;
                        if (smooth > 1) {
                            CallContext::smooth_discontinuity(max_low, 0.0, 0.0, drive_low,
                                                              drive_low, &max_low, &tv);
                        }

                        /* Convert to voltage. */
                        voc = out_low + (out_high - out_low) * voc;
                        target = 0.0;

                        /* Calculate new value for output current. */
                        switch (dp.strength) {
                        case DigitalStrength::Strong:
                            range = drive_high + drive_low;
                            switch (st(dp)) {
                            case kZero:
                                target = (in - voc) / r_stl;
                                partial = 1.0 / r_stl;
                                break;
                            case kOne:
                                target = (in - voc) / r_sth;
                                partial = 1.0 / r_sth;
                                break;
                            case kUnknown:
                                /* Assume both drivers are on.  */
                                target = (in - voc) * ((r_stl + r_sth) / (r_stl * r_sth));
                                partial = (r_stl + r_sth) / (r_stl * r_sth);
                                break;
                            }
                            if (target > max_low) {
                                target = max_low;
                                partial = 0.0;
                            } else if (target < -max_high) {
                                target = -max_high;
                                partial = 0.0;
                            }
                            if (smooth > 2) {
                                CallContext::smooth_discontinuity(target, -max_high, -max_high,
                                                                  max_low, max_low, &target, &tv);
                            }
                            break;
                        case DigitalStrength::Resistive:
                        case DigitalStrength::Undetermined:  // Who knows?
                            range = out_high / r_high + out_low / r_low;
                            switch (st(dp)) {
                            case kZero:
                                if (in < voc) {
                                    target = 0.0;
                                } else {
                                    target = (in - voc) / r_low;
                                    partial = 1.0 / r_low;
                                }
                                break;
                            case kOne:
                                if (in > voc) {
                                    target = 0.0;
                                } else {
                                    target = (in - voc) / r_high;
                                    partial = 1.0 / r_high;
                                }
                                break;
                            case kUnknown:
                                if (in < out_low) {
                                    target = (in - out_high) / r_high;
                                    partial = 1.0 / r_high;
                                } else if (in >= out_high) {
                                    target = (in - out_low) / r_low;
                                    partial = 1.0 / r_low;
                                } else {
                                    /* Both drivers on. */
                                    partial = 1.0 / r_low + 1.0 / r_high;
                                    target = (in - voc) * partial;
                                }
                                break;
                            }
                            break;
                        case DigitalStrength::HiImpedance:
                        default:
                            range = std::fmax(drive_high, drive_low);
                            target = 0.0;
                            break;
                        }

                        /* Can the transition complete in available time? */
                        delta = target - out;  // Current
                        delta *= ((delta > 0) ? t_rise : t_fall) / range;  // Time
                        if (delta < 0) delta = -delta;
                        if (delta > interval[step]) {
                            out += (target - out) * interval[step] / delta;
                        } else {
                            /* Transition complete. */
                            out = target;
                        }
                    }
                    if (partial != 0.0) ctx.partial(kA, i, kA, i) = partial;
                }
                ctx.output(kA, i) = out;
                a.set(i, kAO, out);
                a.set(i, kASvoc, svoc);
            }
        } else {  // cfunc.mod:378-444: Digital.
            rise_delay = ctx.param_real(kRiseDelay);
            fall_delay = ctx.param_real(kFallDelay);

            for (i = 0; i < size; ++i) {
                /* Determine direction. */
                atod = dir_param;
                if (atod == kUnknown) atod = (i < dsize) ? to_int(ctx.input_state(kDir, i)) : kUnknown;

                Digital di = d.get<Digital>(i, kDI);
                if (atod != kOne && (ctx.input_state(kD, i) != di.state ||
                                     ctx.input_strength(kD, i) != di.strength)) {
                    double transition;

                    /* Digital input changed, request break. */
                    d.set(i, kDI, ctx.input_digital(kD, i));
                    ctx.analog_set_temp_bkpt(ctx.time());
                    d.set(i, kDIChanged, ctx.time());

                    di = d.get<Digital>(i, kDI);
                    transition = (st(di) == kZero) ? t_fall
                                 : (st(di) == kOne) ? t_rise
                                                    : std::fmin(t_rise, t_fall);
                    ctx.analog_set_perm_bkpt(ctx.time() + transition * 1.0001);
                }

                /* Check for output change from analogue. */
                Digital dout = d.get<Digital>(i, kDO);
                if (atod == kZero) {
                    if (dout.strength != DigitalStrength::HiImpedance) {
                        dout.state = DigitalState::Unknown;
                        ctx.output_state(kD, i) = dout.state;
                        dout.strength = DigitalStrength::HiImpedance;
                        ctx.output_strength(kD, i) = dout.strength;
                        d.set(i, kDO, dout);
                        ctx.output_delay(kD, i) = std::fmax(rise_delay, fall_delay);
                    } else {
                        ctx.output_changed(kD, i) = false;
                    }
                } else {
                    Digital dn = d.get<Digital>(i, kDN);
                    if (dout.state != dn.state) {
                        double delay;

                        dout.state = dn.state;
                        ctx.output_state(kD, i) = dout.state;
                        dout.strength = static_cast<DigitalStrength>(strength);
                        ctx.output_strength(kD, i) = dout.strength;
                        d.set(i, kDO, dout);
                        switch (st(dout)) {
                        case kZero:
                            delay = fall_delay;
                            break;
                        case kOne:
                            delay = rise_delay;
                            break;
                        default:
                        case kUnknown:
                            delay = std::fmin(rise_delay, fall_delay);
                            break;
                        }
                        ctx.output_delay(kD, i) = delay;
                    } else {
                        ctx.output_changed(kD, i) = false;
                    }
                }
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_bidi_bridge() { return std::make_unique<BidiBridge>(); }

}  // namespace neospice::event::models::digital
