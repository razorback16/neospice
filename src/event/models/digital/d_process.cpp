// Translated from ngspice 47 src/xspice/icm/digital/d_process/cfunc.mod
// (cm_d_process and its helpers sendheader, dprocess_exchangedata, start and
// cm_d_process_callback) and ifspec.ifs.
//
// Copyright 2017-2018 Isotel d.o.o. http://www.isotel.eu
// PROJECT http://isotel.eu/mixedsim
//
// License: 3-clause BSD
//
// 1. Redistributions of source code must retain the above copyright notice, this
//    list of conditions and the following disclaimer.
//
// 2. Redistributions in binary form must reproduce the above copyright notice,
//    this list of conditions and the following disclaimer in the documentation
//    and/or other materials provided with the distribution.
//
// 3. Neither the name of the copyright holder nor the names of its contributors
//   may be used to endorse or promote products derived from this software without
//   specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//
// Runs an external program and exchanges digital values with it over its
// standard input and output, or over the named pipes <file>_in and
// <file>_out when process_file ends with '|'.
//
// Bytes on the pipes, as in 47:
//   header   0x01, number of inputs, number of outputs; the program answers
//            with the same three bytes
//   request  double TIME (-TIME while reset is ONE), then the inputs, 8 per
//            byte, input 0 in bit 0; sent on each rising edge of clk
//   answer   the outputs, 8 per byte
//
// Differences from 47:
//   - the caller must allow the model (event/external_code.hpp);
//   - 47 never waits for its programs and leaves their pipes open; here both
//     are released at the end of the run;
//   - when the program has ended, the next request ends the run with an
//     error. 47 is killed by SIGPIPE there;
//   - an input that is neither ZERO nor ONE is sent as a random bit. 47 seeds
//     random() with its process number, so its bits differ in every run. The
//     bits here are the same in every run;
//   - a program that cannot be started gives "didn't respond to the header".
//     47's forked child flushes the parent's buffered output into the pipe,
//     so 47 may report an invalid version instead;
//   - an answer that arrives in parts is read to its end. 47 reads once.
#include "event/external_code.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/models/digital/common.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace neospice::event::models::digital {

namespace {

[[maybe_unused]] constexpr bool kEventReadsAnalogState = false;

// ifspec.ifs positions.
constexpr int kIn = 0;
constexpr int kClk = 1;
constexpr int kReset = 2;
constexpr int kOut = 3;
constexpr int kClkDelay = 0;
constexpr int kProcessFile = 2;
constexpr int kProcessParams = 3;
constexpr int kInputLoad = 5;
constexpr int kClkLoad = 6;
constexpr int kResetLoad = 7;
constexpr int kProcess = 0;  // static variable

constexpr std::uint8_t kFormatVersion = 0x01;
constexpr std::size_t kDinSizeMax = 256;

// DLEN: bytes for x bits.
constexpr int dlen(int x) { return x == 0 ? 0 : (x - 1) / 8 + 1; }

// Process_t (cfunc.mod:159-166).
struct Process {
    ProgramLink link;
    unsigned int error_count = 0;
    int n_din = 0, n_dout = 0;    // number of input/output bytes
    DigitalState dout_old[256]{}; // to track output changes
    std::uint32_t random_state = 1;

    // The bit of an undefined input: one step of a 32-bit xorshift.
    std::uint8_t random_bit() {
        random_state ^= random_state << 13;
        random_state ^= random_state >> 17;
        random_state ^= random_state << 5;
        return static_cast<std::uint8_t>((random_state >> 16) & 1);
    }
};

// sendheader (cfunc.mod:175-228). True on an error.
bool send_header(CallContext& ctx, Process& process, int n_din, int n_dout) {
    if (n_din > 255 || n_dout > 255) {
        ctx.message_send("ERROR: d_process supports max 255 input and output and 255 output signals");
        return true;
    }
    std::uint8_t header[3] = {kFormatVersion, static_cast<std::uint8_t>(n_din),
                              static_cast<std::uint8_t>(n_dout)};
    if (!process.link.write_all(header, sizeof header)) {
        ctx.message_send("ERROR: d_process when sending header");
        return true;
    }
    // Wait for echo which must return the same header to ack transfer
    if (!process.link.read_all(header, sizeof header)) {
        ctx.message_send("ERROR: d_process didn't respond to the header");
        return true;
    }
    if (header[0] != kFormatVersion) {
        ctx.message_send("ERROR: d_process returned invalid version: " + std::to_string(header[0]));
        return true;
    }
    if (header[1] != n_din || header[2] != n_dout) {
        ctx.message_send("ERROR: d_process I/O mismatch: in " + std::to_string(n_din) +
                         " vs. returned " + std::to_string(header[1]) + ", out " +
                         std::to_string(n_dout) + " vs. returned " + std::to_string(header[2]));
        return true;
    }
    process.n_din = dlen(n_din);
    process.n_dout = dlen(n_dout);
    return false;
}

// dprocess_exchangedata (cfunc.mod:231-287). 47 ignores a missing answer and
// drives the bytes it has, which start as zero.
void exchange_data(CallContext& ctx, Process& process, double time,
                   const std::vector<std::uint8_t>& din, std::vector<std::uint8_t>& dout) {
    std::uint8_t packet[sizeof(double) + kDinSizeMax];
    std::memcpy(packet, &time, sizeof time);
    std::copy(din.begin(), din.end(), packet + sizeof time);
    if (!process.link.write_all(packet, sizeof time + din.size())) {
        ctx.message_send("ERROR: d_process when writing exchange data");
        ctx.message_send("ERROR: the program of d_process has ended before the simulation");
        ctx.cm_cexit(1);
    }
    if (!process.link.read_all(dout.data(), dout.size()))
        ctx.message_send("ERROR: d_process received invalid dout count, expected " +
                         std::to_string(process.n_dout));
}

// start (cfunc.mod:291-389), the form for systems with fork. True on an error.
bool start(CallContext& ctx, const std::string& command, char* const argv[], Process& process) {
    if (command.empty()) {
        ctx.message_send("ERROR: d_process process_file argument is not given");
        return true;
    }
    // PSpice compatibility replaces a single | with ||.
    if (command.back() == '|') {
        const std::size_t len = command.size();
        std::size_t endpt = 1;
        if (len >= 2 && command[len - 2] == '|') endpt = 2;
        if (len <= endpt) {
            ctx.message_send("ERROR: d_process process_file argument is not given");
            return true;
        }
        const std::string base = command.substr(0, len - endpt);
        bool err = false;
        if (!process.link.open_to(base + "_in")) {
            ctx.message_send("ERROR: d_process failed to open in fifo " + base + "_in\n");
            err = true;
        }
        if (!process.link.open_from(base + "_out")) {
            ctx.message_send("ERROR: d_process failed to open out fifo " + base + "_out\n");
            err = true;
        }
        return err;
    }
    switch (process.link.start(command.c_str(), argv)) {
    case ProgramLink::Start::Ok: return false;
    case ProgramLink::Start::NoPipes:
        ctx.message_send("ERROR: d_process cannot create pipes and fork");
        return true;
    case ProgramLink::Start::NoProgram: break;
    }
    ctx.kernel().add_diagnostic(
        true, "\nERROR: d_process failed to fork or start process " + command + "\n");
    ctx.message_send("ERROR: d_process didn't respond to the header");
    return true;
}

// cm_d_process_callback (cfunc.mod:392-408)
void callback(MifInstance& inst, int reason) {
    if (reason != kMifCbDestroy) return;
    MifValue& v = inst.inst_var[kProcess].element[0];
    delete static_cast<Process*>(v.pvalue);
    v.pvalue = nullptr;
}

class DProcess final : public EventModel {
public:
    // cm_d_process (cfunc.mod:411-587)
    void call(CallContext& ctx) const override {
        const int in_size = ctx.port_null(kIn) ? 0 : ctx.port_size(kIn);
        const int out_size = ctx.port_size(kOut);
        DigitalState *reset, *reset_old, *clk, *clk_old;
        Process* process;

        if (ctx.init()) {
            ctx.event_alloc(0, static_cast<int>(sizeof(DigitalState)));
            ctx.event_alloc(1, static_cast<int>(sizeof(DigitalState)));

            clk = clk_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            reset = reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));

            process = new Process;
            ctx.static_var(kProcess).pvalue = process;
            ctx.callback() = callback;

            if (const std::string why =
                    external_code_refusal("d_process", ctx.kernel().external_code_allowed());
                !why.empty()) {
                ctx.message_send("ERROR: " + why);
                ctx.cm_cexit(1);
            }

            constexpr int kArgvSize = 1024;
            std::vector<char*> argv;
            argv.push_back(const_cast<char*>(ctx.param_string(kProcessFile).c_str()));
            if (!ctx.param_null(kProcessParams)) {
                const int limit = std::min(ctx.param_size(kProcessParams), kArgvSize - 2);
                for (int i = 0; i < limit; i++)
                    argv.push_back(const_cast<char*>(ctx.param_string(kProcessParams, i).c_str()));
            }
            argv.push_back(nullptr);

            if (start(ctx, ctx.param_string(kProcessFile), argv.data(), *process) ||
                send_header(ctx, *process, in_size, out_size)) {
                process->error_count++;
                return;
            }

            for (int i = 0; i < in_size; i++) ctx.load(kIn, i) = ctx.param_real(kInputLoad);
            ctx.load(kClk) = ctx.param_real(kClkLoad);
            if (!ctx.port_null(kReset)) ctx.load(kReset) = ctx.param_real(kResetLoad);
        } else {
            process = static_cast<Process*>(ctx.static_var(kProcess).pvalue);
            // Null after the run that owned the program: nothing to drive.
            if (process == nullptr) {
                for (int i = 0; i < out_size; i++) ctx.output_changed(kOut, i) = false;
                return;
            }
            if (process->error_count > 0) ctx.cm_cexit(1);
            clk = static_cast<DigitalState*>(ctx.event_get_ptr(0, 0));
            clk_old = static_cast<DigitalState*>(ctx.event_get_ptr(0, 1));
            reset = static_cast<DigitalState*>(ctx.event_get_ptr(1, 0));
            reset_old = static_cast<DigitalState*>(ctx.event_get_ptr(1, 1));
        }

        if (0.0 == ctx.time()) { /****** DC analysis...output w/o delays ******/
            for (int i = 0; i < out_size; i++) {
                process->dout_old[i] = DigitalState::Unknown;
                ctx.output_state(kOut, i) = DigitalState::Unknown;
                ctx.output_strength(kOut, i) = DigitalStrength::HiImpedance;
            }
            return;
        }

        /****** Transient Analysis ******/
        *clk = ctx.input_state(kClk);
        if (ctx.port_null(kReset))
            *reset = *reset_old = DigitalState::Zero;
        else
            *reset = ctx.input_state(kReset);

        if (*clk == *clk_old || DigitalState::One != *clk) {
            for (int i = 0; i < out_size; i++) ctx.output_changed(kOut, i) = false;
            return;
        }

        std::vector<std::uint8_t> din(static_cast<std::size_t>(process->n_din), 0);
        std::vector<std::uint8_t> dout(static_cast<std::size_t>(process->n_dout), 0);
        for (int i = 0; i < in_size; i++) {
            std::uint8_t b;
            switch (ctx.input_state(kIn, i)) {
            case DigitalState::Zero: b = 0; break;
            case DigitalState::One: b = 1; break;
            default: b = process->random_bit(); break;
            }
            din[static_cast<std::size_t>(i >> 3)] |= static_cast<std::uint8_t>(b << (i & 7));
        }

        exchange_data(ctx, *process, DigitalState::One != *reset ? ctx.time() : -ctx.time(), din,
                      dout);

        for (int i = 0; i < out_size; i++) {
            const DigitalState new_state = ((dout[static_cast<std::size_t>(i >> 3)] >> (i & 7)) & 0x01)
                                               ? DigitalState::One
                                               : DigitalState::Zero;
            if (new_state != process->dout_old[i]) {
                ctx.output_state(kOut, i) = new_state;
                ctx.output_strength(kOut, i) = DigitalStrength::Strong;
                ctx.output_delay(kOut, i) = ctx.param_real(kClkDelay);
                process->dout_old[i] = new_state;
            } else {
                ctx.output_changed(kOut, i) = false;
            }
        }
    }
};

}  // namespace

std::unique_ptr<EventModel> make_d_process() { return std::make_unique<DProcess>(); }

}  // namespace neospice::event::models::digital
