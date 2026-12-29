// The shared library that the d_cosim tests load. ngspice 47 and neospice load
// the same file; it uses only event/cosim.h.
//
// sim_args[0] names the design, sim_args[1...] are its arguments, and
// lib_args[0], when given and not "-", is a log file that gets every call
// the simulator makes, with exact times.
//
// Designs that are the Verilog examples of ngspice 47
// (examples/xspice/verilator) written in C++, driven as its Verilator shim
// (src/xspice/verilog/verilator_shim.cpp) drives them:
//   ff      555.v: Trigger Threshold Reset -> Q Qbar
//   adc     adc.v: Clk Comp Start -> Sample Done Result[5:0]
//   delay   delay.v: a ring of 5 outputs, one step per microsecond
//   pwm     pwm.v; arguments Cycles Samples
//   mc      mc.vhd of examples/xspice/ghdl; argument Target
// Others:
//   gate    an oscillator (argument: half period in ns) that runs while its
//           input is 1
//   wires   copies each input with its strength to an output, then drives
//           each inout from input 0: 1 and 0 strong, otherwise high impedance
//   past    like gate, but reports each output 5 ns before its own time
//   broken  sets no step function
#include "event/cosim.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

class Design {
public:
    virtual ~Design() = default;
    virtual void input(unsigned bit, const Digital_t& value) = 0;
    virtual void step() = 0;

    co_info* info = nullptr;
    std::FILE* log = nullptr;

protected:
    // Reports bit `bit` when it differs from the last report.
    bool drive(unsigned bit, Digital_t value) {
        if (bit >= previous_.size()) previous_.resize(bit + 1, Digital_t{ZERO, STRONG});
        Digital_t& old = previous_[bit];
        if (old.state == value.state && old.strength == value.strength) return false;
        old = value;
        info->out_fn(info, bit, &value);
        return true;
    }
    bool drive(unsigned bit, bool value) { return drive(bit, Digital_t{value ? ONE : ZERO, STRONG}); }

private:
    std::vector<Digital_t> previous_;
};

class FlipFlop final : public Design {
public:
    FlipFlop(co_info& i) { i.in_count = 3, i.out_count = 2, i.method = After_input; }
    void input(unsigned bit, const Digital_t& v) override {
        if (bit < 3 && v.state != UNKNOWN) in_[bit] = v.state == ONE;
    }
    void step() override {
        const bool go = in_[0] && in_[2];
        const bool ireset = (in_[1] && !in_[0]) || !in_[2];
        if ((go && !go_) || (ireset && !ireset_)) q_ = go;
        go_ = go;
        ireset_ = ireset;
        drive(0, q_);
        drive(1, !q_);
    }

private:
    bool in_[3] = {}, go_ = false, ireset_ = false, q_ = false;
};

class Adc final : public Design {
public:
    Adc(co_info& i) { i.in_count = 3, i.out_count = 8, i.method = After_input; }
    void input(unsigned bit, const Digital_t& v) override {
        if (bit < 3 && v.state != UNKNOWN) in_[bit] = v.state == ONE;
    }
    void step() override {
        if (in_[0] && !clk_) edge();
        clk_ = in_[0];
        drive(0, sample_);
        drive(1, done_);
        for (unsigned i = 0; i < 6; ++i) drive(2 + i, ((result_ >> (5 - i)) & 1) != 0);
    }

private:
    void edge() {
        const bool comp = in_[1];
        if (running_) {
            if (sample_) {
                sample_ = false;
                sr_ |= 0x20;
                result_ |= 0x20;
            } else if (sr_ != 0) {
                result_ = (comp ? (result_ & ~sr_) : result_) | (sr_ >> 1);
                if (sr_ == 1) {
                    running_ = false;
                    done_ = true;
                }
                sr_ >>= 1;
            }
        } else if (in_[2]) {
            running_ = sample_ = true;
            done_ = false;
            sr_ = result_ = 0;
        }
    }
    bool in_[3] = {}, clk_ = false, sample_ = false, done_ = false, running_ = false;
    unsigned sr_ = 0, result_ = 0;
};

// A design with delays: step() of verilator_shim.cpp WITH_TIMING.
class Timed : public Design {
public:
    Timed(co_info& i, double tick) : tick_(tick) { i.method = Both; }
    void step() override {
        const auto target = static_cast<std::uint64_t>(info->vtime / tick_);
        std::uint64_t next = target;
        bool stop = false;
        do {
            next = pending() ? next_ : target;
            if (next >= target) {
                stop = true;
                next = target;
            }
            now_ = next;
            if (pending() && next_ <= now_) event();
            if (outputs()) stop = true;
        } while (!stop);
        if (next < target) info->vtime = static_cast<double>(next) * tick_;
    }

protected:
    virtual bool pending() const { return true; }
    virtual void event() = 0;
    virtual bool outputs() = 0;
    double tick_;
    std::uint64_t now_ = 0, next_ = 0;
};

class Ring final : public Timed {
public:
    Ring(co_info& i) : Timed(i, 1e-7) { i.out_count = 5, next_ = 10; }
    void input(unsigned, const Digital_t&) override {}

private:
    void event() override {
        const unsigned top = (out_ >> 4) & 1;
        out_ = ((out_ << 1) & 0x1f) | (top ^ 1);
        next_ += 10;
    }
    bool outputs() override {
        bool any = false;
        for (unsigned i = 0; i < 5; ++i)
            if (drive(i, ((out_ >> (4 - i)) & 1) != 0)) any = true;
        return any;
    }
    unsigned out_ = 0;
};

class Pwm final : public Timed {
public:
    Pwm(co_info& i, int cycles, int samples)
        : Timed(i, 1e-7), cycles_(cycles), samples_(samples), width_(cycles / 2) {
        i.out_count = 1, next_ = 10;
    }
    void input(unsigned, const Digital_t&) override {}

private:
    void event() override {
        ++i_;
        if (i_ == width_) out_ = false;
        if (i_ == cycles_) {
            i_ = 0;
            if (++j_ == samples_) j_ = 0;
            const double sine = std::sin(j_ * 6.28318530717958647652 / samples_);
            width_ = static_cast<int>(samples_ * (1.0 + sine) / 2.0);
            out_ = width_ != 0;
        }
        next_ += 10;
    }
    bool outputs() override { return drive(0, out_); }
    int cycles_, samples_, width_, i_ = 0, j_ = 0;
    bool out_ = false;
};

class MotorController final : public Design {
public:
    MotorController(co_info& i, int target) : target_(target) {
        i.in_count = 2, i.out_count = 1, i.method = After_input;
    }
    void input(unsigned bit, const Digital_t& v) override {
        if (bit < 2 && v.state != UNKNOWN) in_[bit] = v.state == ONE;
    }
    void step() override {
        if (in_[1] != tach_) {
            const double now = std::round(info->vtime * 1e9) * 1e-9;
            speed_ = 30.0 / (now - last_pulse_);
            last_pulse_ = now;
        }
        tach_ = in_[1];
        if (in_[0] && !zero_) crossing();
        zero_ = in_[0];
        drive(0, trigger_);
    }

private:
    void crossing() {
        even_ = !even_;
        trigger_ = count_ >= skip_ && even_ != was_even_;
        if (trigger_) {
            was_even_ = even_;
            count_ = count_ > skip_ ? 0 : -1;
        }
        ++count_;
        const double error = std::round(speed_) - target_;
        if (error > 600) skip_ = 1, count_ = 0;
        else if (error < -600) skip_ = 0;
        else if (error > 200) ++skip_;
        else if (error < -200 && skip_ > 0) --skip_;
    }
    int target_, skip_ = 0, count_ = 0;
    bool in_[2] = {}, zero_ = false, tach_ = false, trigger_ = false;
    bool even_ = true, was_even_ = true;
    double speed_ = 0.0, last_pulse_ = 0.0;
};

class Gate final : public Timed {
public:
    Gate(co_info& i, int half_period_ns, bool past)
        : Timed(i, 1e-9), half_(static_cast<std::uint64_t>(half_period_ns)), past_(past) {
        i.in_count = i.out_count = 1;
    }
    void input(unsigned bit, const Digital_t& v) override {
        if (bit != 0) return;
        const bool on = v.state == ONE;
        if (on && !on_) next_ = static_cast<std::uint64_t>(info->vtime / tick_) + half_;
        if (!on) out_ = false;
        on_ = on;
    }

private:
    bool pending() const override { return on_; }
    void event() override {
        out_ = !out_;
        next_ += half_;
    }
    bool outputs() override {
        if (!drive(0, out_)) return false;
        if (past_ && now_ > 5) info->vtime = static_cast<double>(now_ - 5) * tick_;
        return true;
    }
    std::uint64_t half_;
    bool past_, on_ = false, out_ = false;
};

class Wires final : public Design {
public:
    Wires(co_info& i, int count, int inouts) : in_(static_cast<std::size_t>(count)), inouts_(inouts) {
        i.in_count = i.out_count = static_cast<unsigned>(count);
        i.inout_count = static_cast<unsigned>(inouts);
        i.method = After_input;
    }
    void input(unsigned bit, const Digital_t& v) override {
        if (bit < in_.size()) in_[bit] = v;
    }
    void step() override {
        for (unsigned i = 0; i < in_.size(); ++i) drive(i, in_[i]);
        const bool known = in_[0].state != UNKNOWN && in_[0].strength == STRONG;
        for (int i = 0; i < inouts_; ++i)
            drive(static_cast<unsigned>(in_.size()) + static_cast<unsigned>(i),
                  known ? in_[0] : Digital_t{ZERO, HI_IMPEDANCE});
    }

private:
    std::vector<Digital_t> in_;
    int inouts_;
};

Design& design(co_info* info) { return *static_cast<Design*>(info->handle); }

void on_input(co_info* info, unsigned bit, Digital_t* value) {
    Design& d = design(info);
    if (d.log)
        std::fprintf(d.log, "in %u %d %d at %a\n", bit, value->state, value->strength, info->vtime);
    d.input(bit, *value);
}

void on_step(co_info* info) {
    Design& d = design(info);
    const double to = info->vtime;
    d.step();
    if (d.log) std::fprintf(d.log, "step %a -> %a\n", to, info->vtime);
}

void on_cleanup(co_info* info) {
    Design& d = design(info);
    if (d.log) {
        std::fprintf(d.log, "cleanup\n");
        std::fclose(d.log);
    }
    delete &d;
}

}  // namespace

extern "C" void Cosim_setup(co_info* info) {
    const auto arg = [&](unsigned i, int fallback) {
        return i < info->sim_argc ? std::atoi(info->sim_argv[i]) : fallback;
    };
    const std::string name = info->sim_argc > 0 ? info->sim_argv[0] : "";
    std::unique_ptr<Design> d;
    if (name == "ff") d = std::make_unique<FlipFlop>(*info);
    else if (name == "adc") d = std::make_unique<Adc>(*info);
    else if (name == "delay") d = std::make_unique<Ring>(*info);
    else if (name == "pwm") d = std::make_unique<Pwm>(*info, arg(1, 1000), arg(2, 1000));
    else if (name == "mc") d = std::make_unique<MotorController>(*info, arg(1, 4000));
    else if (name == "gate") d = std::make_unique<Gate>(*info, arg(1, 100), false);
    else if (name == "past") d = std::make_unique<Gate>(*info, arg(1, 100), true);
    else if (name == "wires") d = std::make_unique<Wires>(*info, arg(1, 1), arg(2, 0));
    else return;  // "broken"
    d->info = info;
    if (info->lib_argc > 0 && std::string(info->lib_argv[0]) != "-")
         d->log = std::fopen(info->lib_argv[0], "a");
    if (d->log)
        std::fprintf(d->log, "setup %s %u %u\n", name.c_str(), info->lib_argc, info->sim_argc);
    info->handle = d.release();
    info->in_fn = on_input;
    info->step = on_step;
    info->cleanup = on_cleanup;
}
