// cm_... support functions for code models (xspice/cm/cmevt.c, cm.c,
// evtload.c, icm/dlmain.c) on the per-run event kernel.
#include "event/model.hpp"

#include "event/kernel.hpp"

#include <cmath>

namespace neospice::event {

// cm_event_alloc (cmevt.c:63-139) acts on g_mif_info.instance, which EVTload
// and MIFload set to the called instance.
void CallContext::event_alloc(int tag, int bytes) {
    kernel_.event_alloc(*kernel_.mif().instance, tag, bytes);
}

// cm_event_get_ptr (cmevt.c:157-218)
void* CallContext::event_get_ptr(int tag, int timepoint) {
    return kernel_.event_get_ptr(*kernel_.mif().instance, tag, timepoint);
}

// cm_event_queue (cmevt.c:231-258): rejected when the time is before the
// current event step, or equal to it during an EVENT call. ANALOG calls may
// queue at the current step (cmevt.c:245-247).
int CallContext::event_queue(double time) {
    return kernel_.event_queue(*kernel_.mif().instance, time);
}

// cm_schedule_output (evtload.c:497-536)
bool CallContext::schedule_output(unsigned conn_index, unsigned port_index, double delay,
                                  const EventValue& value) {
    return kernel_.schedule_output(conn_index, port_index, delay, value);
}

// cm_probe_node (cm.c:887-927)
bool CallContext::probe_node(unsigned conn_index, unsigned port_index, EventValue& value) {
    return kernel_.probe_node(conn_index, port_index, value);
}

// cm_is_inertial (icm/dlmain.c:597-614); digital_delay_type values from
// include/ngspice/inertial.h:7-10.
bool CallContext::is_inertial(InertialParam param) const {
    constexpr int kDefaultTransport = 0;
    constexpr int kOverrideTransport = 2;
    const EventKernel::Options& options = kernel_.options();
    if (options.has_digital_delay_type) {
        int cvar = options.digital_delay_type;
        if (cvar >= kOverrideTransport) return cvar > kOverrideTransport;
        if (param == InertialParam::NotSet) return cvar != kDefaultTransport;
        return param != InertialParam::Off;
    }
    return param == InertialParam::On;
}

namespace {

// The sink for the transient-only breakpoint records. The ngspice 47 trace
// patch writes them only inside DCtran (EVT_TRACE_TRAN, evt_trace_in_tran);
// in neospice the transient driver is the only owner of AnalogServices
// (core/tran_event_hooks.hpp), so the records go out exactly when services
// are attached.
EventTraceSink* tran_trace(const EventKernel& kernel) {
    return kernel.analog_services() ? kernel.trace_sink() : nullptr;
}

// tr_inst_index of the patch: g_mif_info.instance->inst_index, or -1.
int current_inst_index(const EventKernel& kernel) {
    const MifInstance* here = kernel.mif().instance;
    return here ? here->inst_index : -1;
}

}  // namespace

// cm_analog_set_temp_bkpt (cm.c:419-447)
int CallContext::analog_set_temp_bkpt(double time) {
    const HostState& ckt = kernel_.host();
    MifInfo& mif = kernel_.mif();
    EventTraceSink* trace = tran_trace(kernel_);

    if (time < ((ckt.time - ckt.delta) + ckt.min_break)) {
        mif.errmsg = "ERROR - cm_analog_set_temp_bkpt() - Time < last accepted timepoint\n";
        if (trace)
            trace->temp_bkpt(current_inst_index(kernel_), time, kMifError, "before_accepted",
                             mif.breakpoint.current);
        return kMifError;
    }

    if ((ckt.has_breaks && (std::fabs(time - ckt.breaks[0]) < ckt.min_break ||
                            std::fabs(time - ckt.breaks[1]) < ckt.min_break)) ||
        std::fabs(time - ckt.time) < ckt.min_break) {
        mif.errmsg = "WARNING - time is too close to existing break.";
        if (trace)
            trace->temp_bkpt(current_inst_index(kernel_), time, kMifError, "near_break",
                             mif.breakpoint.current);
        return kMifError;
    }

    if (time < mif.breakpoint.current) {
        mif.breakpoint.current = time;
        if (trace)
            trace->temp_bkpt(current_inst_index(kernel_), time, kMifOk, "set",
                             mif.breakpoint.current);
    } else {
        if (trace)
            trace->temp_bkpt(current_inst_index(kernel_), time, kMifOk, "not_earlier",
                             mif.breakpoint.current);
    }

    return kMifOk;
}

// cm_analog_set_perm_bkpt (cm.c:468-483). Without analog services (outside
// a transient) the CKTsetBreak request is ignored.
int CallContext::analog_set_perm_bkpt(double time) {
    const HostState& ckt = kernel_.host();
    AnalogServices* services = kernel_.analog_services();
    EventTraceSink* trace = tran_trace(kernel_);
    if (time < (ckt.time + ckt.min_break)) {
        if (trace) trace->perm_bkpt(current_inst_index(kernel_), time, "temp");
        return analog_set_temp_bkpt(time);
    } else if (services) {
        if (trace) trace->perm_bkpt(current_inst_index(kernel_), time, "set");
        services->set_break(time);
    }
    return kMifOk;
}

// cm_irreversible (cm.c:749-829)
void CallContext::irreversible(unsigned place) {
    kernel_.irreversible(*kernel_.mif().instance, place);
}

// cm_analog_alloc (cm.c:89-141): the block lives in the circuit state
// vectors through the instance's analog adapter.
void CallContext::analog_alloc(int tag, int bytes) {
    if (inst_.analog_state == nullptr) {
        kernel_.mif().errmsg = "ERROR - cm_analog_alloc() - Instance has no analog state\n";
        return;
    }
    if (const char* err = inst_.analog_state->alloc(tag, bytes)) kernel_.mif().errmsg = err;
}

// cm_analog_get_ptr (cm.c:155-193)
void* CallContext::analog_get_ptr(int tag, int timepoint) {
    if (inst_.analog_state == nullptr) {
        kernel_.mif().errmsg = "ERROR - cm_analog_get_ptr() - Bad tag\n";
        return nullptr;
    }
    const char* err = nullptr;
    void* p = inst_.analog_state->get_ptr(tag, timepoint, err);
    if (err) kernel_.mif().errmsg = err;
    return p;
}

// cm_analog_not_converged (cm.c:649-652)
void CallContext::analog_not_converged() {
    if (inst_.analog_state) inst_.analog_state->not_converged();
}

// cm_analog_auto_partial (cm.c:696-699)
void CallContext::analog_auto_partial() { kernel_.mif().auto_partial.local = true; }

// cm_analog_integrate (cm.c:213-320)
int CallContext::analog_integrate(double integrand, double* integral, double* partial) {
    MifInfo& mif = kernel_.mif();
    if (mif.circuit.anal_type != Analysis::Tran) {
        mif.errmsg = "ERROR - cm_analog_integrate() - Called in non-transient analysis\n";
        *partial = 0.0;
        return kMifError;
    }
    const char* err =
        inst_.analog_state
            ? inst_.analog_state->integrate(integrand, integral, partial, mif.circuit.anal_init)
            : "ERROR - cm_analog_integrate() - Integral must be memory allocated by "
              "cm_analog_alloc()\n";
    if (err) {
        mif.errmsg = err;
        *partial = 0.0;
        return kMifError;
    }
    return kMifOk;
}

// cm_analog_converge (cm.c:333-397)
int CallContext::analog_converge(double* state) {
    const char* err = inst_.analog_state
                          ? inst_.analog_state->converge(state)
                          : "ERROR - cm_analog_converge() - Argument must be memory allocated by "
                            "cm_analog_alloc()\n";
    if (err) {
        kernel_.mif().errmsg = err;
        return kMifError;
    }
    return kMifOk;
}

// cm_smooth_corner (cmutil.c)
void CallContext::smooth_corner(double x_input, double x_center, double y_center, double domain,
                                double lower_slope, double upper_slope, double* y_output,
                                double* dy_dx) {
    double x_upper, y_upper, a, b, c, dy_dx_temp;

    x_upper = x_center + domain;
    y_upper = y_center + (upper_slope * domain);
    a = ((upper_slope - lower_slope) / 4.0) * (1 / domain);
    b = upper_slope - (2.0 * a * x_upper);
    c = y_upper - (a * x_upper * x_upper) - (b * x_upper);

    dy_dx_temp = 2.0 * a * x_input + b;

    *y_output = a * x_input * x_input + b * x_input + c;
    *dy_dx = dy_dx_temp;
}

// cm_smooth_pwl (cmutil.c)
double CallContext::smooth_pwl(double x_input, const double* x, const double* y, int size,
                               double input_domain, double* dout_din) {
    double lower_seg, upper_seg, lower_slope, upper_slope, out;
    double threshold_lower, threshold_upper;

    if (x_input <= (x[1] + x[0]) / 2.0) {
        *dout_din = (y[1] - y[0]) / (x[1] - x[0]);
        out = *y + (x_input - *x) * *dout_din;
        return out;
    }
    if (x_input >= (x[size - 2] + x[size - 1]) / 2.0) {
        *dout_din = (y[size - 1] - y[size - 2]) / (x[size - 1] - x[size - 2]);
        out = y[size - 1] + (x_input - x[size - 1]) * *dout_din;
        return out;
    }
    // The upper midpoint test above bounds i + 1; ngspice's loop runs to
    // size - 1 and reads x[size] there, which only a NaN input reaches.
    for (int i = 1; i < size - 1; i++) {
        if (x_input < (x[i] + x[i + 1]) / 2.0) {
            lower_seg = (x[i] - x[i - 1]);
            upper_seg = (x[i + 1] - x[i]);
            if (lower_seg <= upper_seg)
                input_domain = input_domain * lower_seg;
            else
                input_domain = input_domain * upper_seg;

            threshold_lower = x[i] - input_domain;
            threshold_upper = x[i] + input_domain;

            if (x_input < threshold_lower) {
                *dout_din = (y[i] - y[i - 1]) / lower_seg;
                out = y[i] + (x_input - x[i]) * *dout_din;
                return out;
            }
            if (x_input < threshold_upper) {
                lower_slope = (y[i] - y[i - 1]) / lower_seg;
                upper_slope = (y[i + 1] - y[i]) / upper_seg;
                smooth_corner(x_input, x[i], y[i], input_domain, lower_slope, upper_slope, &out,
                              dout_din);
                return out;
            }
            *dout_din = (y[i + 1] - y[i]) / upper_seg;
            out = y[i] + (x_input - x[i]) * *dout_din;
            return out;
        }
    }
    return NAN;
}

namespace {

// printf from a code model. ngspice prints the text at every load; the
// kernel keeps one copy of consecutive equal texts.
void print_once(EventKernel& kernel, std::string text) {
    if (!kernel.diagnostics().empty() && kernel.diagnostics().back().text == text) return;
    kernel.add_diagnostic(false, std::move(text));
}

}  // namespace

// cm_climit_fcn (cmutil.c)
void CallContext::climit_fcn(double in, double in_offset, double cntl_upper, double cntl_lower,
                             double lower_delta, double upper_delta, double limit_range,
                             double gain, bool percent, double* out_final,
                             double* pout_pin_final, double* pout_pcntl_lower_final,
                             double* pout_pcntl_upper_final) {
    double threshold_upper, threshold_lower, linear_range, out_lower_limit, out_upper_limit,
        limited_out, out, pout_pin, pout_pcntl_lower, pout_pcntl_upper, junk;

    out_lower_limit = cntl_lower + lower_delta;
    out_upper_limit = cntl_upper - upper_delta;

    if (percent) limit_range = limit_range * (out_upper_limit - out_lower_limit);

    threshold_upper = out_upper_limit - limit_range;
    threshold_lower = out_lower_limit + limit_range;
    linear_range = threshold_upper - threshold_lower;

    if (linear_range < 0.0)
        print_once(kernel_,
                   "\n**** ERROR ****\n* CLIMIT function linear range less than zero. *\n\n");

    out = gain * (in_offset + in);

    if (out < threshold_lower) {
        pout_pcntl_upper = 0.0;
        if (out > (out_lower_limit - limit_range)) {
            smooth_corner(out, out_lower_limit, out_lower_limit, limit_range, 0.0, 1.0,
                          &limited_out, &pout_pin);
            pout_pin = gain * pout_pin;
            smooth_discontinuity(out, out_lower_limit, 1.0, threshold_lower, 0.0,
                                 &pout_pcntl_lower, &junk);
        } else {
            limited_out = out_lower_limit;
            pout_pin = 0.0;
            pout_pcntl_lower = 1.0;
        }
    } else {
        if (out > threshold_upper) {
            pout_pcntl_lower = 0.0;
            if (out < (out_upper_limit + limit_range)) {
                smooth_corner(out, out_upper_limit, out_upper_limit, limit_range, 1.0, 0.0,
                              &limited_out, &pout_pin);
                pout_pin = gain * pout_pin;
                smooth_discontinuity(out, threshold_upper, 0.0, out_upper_limit, 1.0,
                                     &pout_pcntl_upper, &junk);
            } else {
                limited_out = out_upper_limit;
                pout_pin = 0.0;
                pout_pcntl_upper = 1.0;
            }
        } else {
            limited_out = out;
            pout_pin = gain;
            pout_pcntl_lower = 0.0;
            pout_pcntl_upper = 0.0;
        }
    }

    *out_final = limited_out;
    *pout_pin_final = pout_pin;
    *pout_pcntl_lower_final = pout_pcntl_lower;
    *pout_pcntl_upper_final = pout_pcntl_upper;
}

// cm_complex_divide (cmutil.c)
std::complex<double> CallContext::complex_divide(std::complex<double> x, std::complex<double> y) {
    double mag_y_squared = (y.real() * y.real()) + (y.imag() * y.imag());
    if (mag_y_squared < 1e-100) {
        print_once(kernel_, "\nWARNING: cm_complex_divide() - divide by zero\n");
        mag_y_squared = 1e-100;
    }
    return {((x.real() * y.real()) + (x.imag() * y.imag())) / mag_y_squared,
            ((x.imag() * y.real()) - (y.imag() * x.real())) / mag_y_squared};
}

// cm_smooth_discontinuity (cmutil.c:134-177)
void CallContext::smooth_discontinuity(double x_input, double x_lower, double y_lower,
                                       double x_upper, double y_upper, double* y_output,
                                       double* dy_dx) {
    double x_center, y_center, a, b, c, center_slope;

    x_center = (x_upper + x_lower) / 2.0;
    y_center = (y_upper + y_lower) / 2.0;
    center_slope = 2.0 * (y_upper - y_lower) / (x_upper - x_lower);

    if (x_input < x_lower) {
        *y_output = y_lower;
        *dy_dx = 0.0;
    } else {
        if (x_input < x_center) {
            a = center_slope / (x_upper - x_lower);
            b = center_slope - 2.0 * a * x_center;
            c = y_center - a * x_center * x_center - b * x_center;
            *y_output = a * x_input * x_input + b * x_input + c;
            *dy_dx = 2.0 * a * x_input + b;
        } else {
            if (x_input < x_upper) {
                a = -center_slope / (x_upper - x_lower);
                b = -2.0 * a * x_upper;
                c = y_upper - a * x_upper * x_upper - b * x_upper;
                *y_output = a * x_input * x_input + b * x_input + c;
                *dy_dx = 2.0 * a * x_input + b;
            } else {
                *y_output = y_upper;
                *dy_dx = 0.0;
            }
        }
    }
}

// cm_message_send (cm.c:665-678): printed to stdout with the instance name.
int CallContext::message_send(const std::string& msg) {
    const MifInstance* here = kernel_.mif().instance;
    kernel_.add_diagnostic(false, "\nInstance: " + (here ? here->name : std::string()) +
                                      "   Message: " + msg + "\n");
    return 0;
}

// cm_message_get_errmsg (cm.c:395-398)
const char* CallContext::errmsg() const { return kernel_.mif().errmsg; }

}  // namespace neospice::event
