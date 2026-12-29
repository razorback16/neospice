// Translated from ngspice 47 src/xspice/icm/xtradev/seegenerator/cfunc.mod
// (cm_seegen) and ifspec.ifs.
// Public Domain - University Duisburg-Essen, author Holger Vogt.
//
// Current pulses of single event effects on the ports of `out`, one after
// the other or, with `scaling` and `scdelay`, on all ports. The next pulse
// time, the pulse number and the last control value are static variables, so
// they advance in a Newton iteration, not at an accepted time point, as in 47.
//
// Deviation: the ifspec allows a null `mon`, but 47 then writes through a null
// pointer. Here nothing is written.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static-variable positions.
constexpr int kCtrl = 0;
constexpr int kMon = 1;
constexpr int kOut = 2;
constexpr int kTfall = 0;
constexpr int kTrise = 1;
constexpr int kTdelay = 2;
constexpr int kInull = 3;
constexpr int kTperiod = 4;
constexpr int kCtrlthres = 5;
constexpr int kLet = 6;
constexpr int kCdepth = 7;
constexpr int kAngle = 8;
constexpr int kPerlim = 9;
constexpr int kScaling = 10;
constexpr int kScdelay = 11;
constexpr int kPulses = 0;
constexpr int kLastTValue = 1;
constexpr int kPulseNumber = 2;
constexpr int kLastCtrl = 3;

// pulse_info_t (its next_start_time is never used)
struct PulseInfo {
    double iscaled = 0.0;     // scaled current pulse for this port
    double start_time = 0.0;  // pulse start time for this port
};
using Pulses = std::vector<PulseInfo>;

template <class T>
T& storage(CallContext& ctx, int s) {
    return *static_cast<T*>(ctx.static_var_inst(s).storage.get());
}

// cm_get_node_name and cm_get_neg_node_name (cm.c:830-880) of port `out`; the
// C code prints a null name as "(null)".
std::string node_name(CallContext& ctx, int index, bool neg) {
    if (index < 0 || index >= ctx.port_size(kOut)) return "(null)";
    const event::MifPortData& port = ctx.port(kOut, index);
    return neg ? port.neg_node_str : port.pos_node_str;
}

class Seegen final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        if (ctx.analysis() == Analysis::Ac) return;

        const double tcurr = ctx.time();
        const double tfall = ctx.param_real(kTfall);
        const double trise = ctx.param_real(kTrise);
        const double tdelay = ctx.param_real(kTdelay);
        const double tperiod = ctx.param_real(kTperiod);
        double inull = ctx.param_real(kInull);
        const double let = ctx.param_real(kLet);
        const double cdepth = ctx.param_real(kCdepth);
        const double angle = ctx.param_real(kAngle);
        const double ctrlthres = ctx.param_real(kCtrlthres);
        const bool have_scaled = !ctx.param_null(kScaling) && !ctx.param_null(kScdelay);
        const int ports = ctx.port_size(kOut);
        const double ctrl = ctx.port_null(kCtrl) ? 1 : ctx.input(kCtrl);

        // start + the time from the start of a pulse to its maximum.
        const auto time_at_max = [&](double start) {
            return start + tfall * trise * std::log(trise / tfall) / (trise - tfall);
        };
        // The peak current from the energy transfer.
        const auto calculated_inull = [&] {
            const double let_eff = let / std::cos(angle);
            const double qc = 1.035e-14 * let_eff * cdepth;
            return qc / (tfall - trise);
        };

        if (ctx.init()) {
            double sum = 0;
            if (have_scaled && ctx.param_size(kScaling) != ports) {
                ctx.message_send("Error: Number of Output ports and Scaling don't match\n");
                ctx.cm_cexit(1);
            }
            if (have_scaled && ctx.param_size(kScdelay) != ports) {
                ctx.message_send("Error: Number of Output ports and SCdelay don't match\n");
                ctx.cm_cexit(1);
            }
            if (!have_scaled && 5 * (trise + tfall) > tperiod) {
                ctx.message_send(
                    "\nError: tperiod should be at least 5 times the sum of trise and tfall\n");
                ctx.cm_cexit(1);
            }

            // CALLBACK = cm_seegen_callback: freed with the instance.
            if (have_scaled) {
                ctx.message_send("Use the scaling option\n");
                auto allpulses = std::make_shared<Pulses>(static_cast<std::size_t>(ports));
                ctx.static_var_inst(kPulses).storage = allpulses;
                if (inull == 0) inull = calculated_inull();
                for (int i = 0; i < ports; i++) sum += ctx.param_real(kScaling, i);
                if (sum == 0.) {
                    ctx.message_send("Error: Scaling parameters are zero\n");
                    ctx.cm_cexit(1);
                }
                for (int i = 0; i < ports; i++) {
                    PulseInfo& p = (*allpulses)[static_cast<std::size_t>(i)];
                    p.iscaled = ctx.param_real(kScaling, i) / sum * inull;
                    p.start_time = tdelay + ctx.param_real(kScdelay, i);
                    const double tatmax = time_at_max(p.start_time);
                    ctx.analog_set_perm_bkpt(p.start_time);
                    ctx.analog_set_perm_bkpt(tatmax);
                }
            } else {
                // No start while a control input is connected.
                const double first = ctx.port_null(kCtrl) ? tdelay : 1e12;
                ctx.static_var_inst(kLastTValue).storage = std::make_shared<double>(first);
                ctx.static_var_inst(kLastCtrl).storage = std::make_shared<double>(ctrl);
                ctx.static_var_inst(kPulseNumber).storage = std::make_shared<int>(1);
                // Breakpoints at the first pulse's start and maximum.
                const double tatmax = time_at_max(first);
                ctx.analog_set_perm_bkpt(first);
                ctx.analog_set_perm_bkpt(tatmax);
            }
            return;
        }

        double out;
        if (have_scaled) {
            const Pulses& allpulses = storage<Pulses>(ctx, kPulses);
            for (int i = 0; i < ports; i++) {
                const PulseInfo& p = allpulses[static_cast<std::size_t>(i)];
                const double tst = p.start_time;
                if (tcurr < tst)
                    out = 0;
                else
                    out = p.iscaled *
                          (std::exp(-(tcurr - tst) / tfall) - std::exp(-(tcurr - tst) / trise));
                ctx.output(kOut, i) = out;
                if (!ctx.port_null(kMon)) ctx.output(kMon) = out;
            }
            return;
        }

        double& last_t_value = storage<double>(ctx, kLastTValue);
        int& pulse_number = storage<int>(ctx, kPulseNumber);
        double& last_ctrl = storage<double>(ctx, kLastCtrl);

        // A rising control input starts the pulse sequence anew.
        if (last_ctrl < ctrlthres && ctrl >= ctrlthres) {
            last_t_value = tcurr + tdelay;
            pulse_number = 1;
        }
        last_ctrl = ctrl;

        // The double exponential current pulse.
        if (tcurr < last_t_value) {
            out = 0;
        } else {
            if (inull == 0) inull = calculated_inull();
            out = inull * (std::exp(-(tcurr - last_t_value) / tfall) -
                           std::exp(-(tcurr - last_t_value) / trise));
        }
        if (tcurr > last_t_value + tperiod * 0.9) {
            char when[32];
            std::snprintf(when, sizeof when, "%e", last_t_value);
            ctx.message_send("port name: out, node pair no.: " + std::to_string(pulse_number) +
                             ", \nnode names: " + node_name(ctx, pulse_number - 1, false) + ", " +
                             node_name(ctx, pulse_number - 1, true) + ", pulse time: " + when);
            // The next pulse, with breakpoints at its start and maximum.
            last_t_value = last_t_value + tperiod;
            const double tatmax = time_at_max(last_t_value);
            ctx.analog_set_perm_bkpt(last_t_value);
            ctx.analog_set_perm_bkpt(tatmax);
            pulse_number++;
            if (pulse_number > ports) {
                if (!ctx.param_bool(kPerlim))
                    pulse_number = 1;
                else
                    last_t_value = 1e12;  // stop any output
            }
        }
        if (pulse_number - 1 < ports) {
            ctx.output(kOut, pulse_number - 1) = out;
            if (!ctx.port_null(kMon)) ctx.output(kMon) = out;
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_seegen() { return std::make_unique<Seegen>(); }

}  // namespace neospice::xspice_analog
