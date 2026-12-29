// The services of the two code models that start code the netlist names:
// d_process (a program behind two pipes) and d_cosim (a shared library).
//
// Permission. ngspice 47 starts whatever the netlist names. neospice refuses
// both models unless the caller allows them (Simulator::set_allow_external_code,
// `neospice --allow-external-code`). The permission is never read from the
// netlist. The parser refuses the A card; EventKernel::external_code_allowed()
// is the second check, in the models' INIT call.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace neospice::event {

// False on WebAssembly and Windows, where neospice has neither model.
#if defined(__EMSCRIPTEN__) || defined(_WIN32)
inline constexpr bool kExternalCodeSupported = false;
#else
inline constexpr bool kExternalCodeSupported = true;
#endif

// d_process or d_cosim (lowercase).
bool starts_external_code(std::string_view code_model);

// Why `code_model` may not run, or "" when `allowed` and supported.
std::string external_code_refusal(std::string_view code_model, bool allowed);

// The descriptors and the process of one d_process instance. The destructor
// releases both.
class ProgramLink {
public:
    ProgramLink() = default;
    ProgramLink(const ProgramLink&) = delete;
    ProgramLink& operator=(const ProgramLink&) = delete;
    ~ProgramLink() { release(); }

    // Starts `path` with `argv` (null-terminated) behind two pipes on its
    // standard input and output. As execv in ngspice 47, `path` is used as
    // given: relative to the working directory, no PATH search.
    enum class Start { Ok, NoPipes, NoProgram };
    Start start(const char* path, char* const argv[]);
    // Opens the named pipe `path` for writing to, or reading from, the
    // program. Waits for the other end, as open() does.
    bool open_to(const std::string& path);
    bool open_from(const std::string& path);

    // False on an error; a program that has ended gives an error, not SIGPIPE.
    bool write_all(const void* data, std::size_t size);
    // False when the data ends before `size` bytes.
    bool read_all(void* data, std::size_t size);

    // Closes the descriptors and waits for the program, which sees the end of
    // its input. A program that does not end in time is stopped with SIGTERM,
    // then SIGKILL.
    void release();

private:
    // The program closed its output, so a later write fails, also when the
    // system has not closed the program's input yet.
    bool ended_ = false;
    int to_program_ = -1;
    int from_program_ = -1;
    long pid_ = 0;
};

// cosim_dlopen (d_cosim/cfunc.mod:150-185): dlopen of `name`, then of the same
// file in ngspice's library directory, without and with the extension ".so"
// (also ".dylib" on macOS). ngspice compiles that directory in
// (NGSPICELIBDIR); neospice reads the environment variable NGSPICELIBDIR,
// else uses /usr/local/lib/ngspice. Returns nullptr and sets `error` to
// ngspice's message.
void* open_cosim_library(const char* name, std::string& error);
void* library_symbol(void* library, const char* name);
// "" or the dlclose error.
std::string close_library(void* library);
std::string library_error();

}  // namespace neospice::event
