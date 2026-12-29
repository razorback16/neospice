#include "event/external_code.hpp"

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __APPLE__
#include <crt_externs.h>
#define environ (*_NSGetEnviron())  // a dylib has no environ symbol on macOS
#else
extern char** environ;
#endif
#endif

namespace neospice::event {

bool starts_external_code(std::string_view code_model) {
    return code_model == "d_process" || code_model == "d_cosim";
}

std::string external_code_refusal(std::string_view code_model, bool allowed) {
    const std::string name(code_model);
    const std::string what =
        code_model == "d_process" ? "starts an external program" : "loads a shared library";
    if (!kExternalCodeSupported)
        return "the code model '" + name + "' " + what +
               " and is not supported on this platform";
    if (allowed) return {};
    return "the code model '" + name + "' " + what +
           " that the netlist names, and this is off by default. If you trust the netlist, allow "
           "it with --allow-external-code (CLI) or Simulator::set_allow_external_code(true) (C++; "
           "Python: Simulator.set_allow_external_code(True))";
}

#if defined(__EMSCRIPTEN__) || defined(_WIN32)

ProgramLink::Start ProgramLink::start(const char*, char* const[]) { return Start::NoPipes; }
bool ProgramLink::open_to(const std::string&) { return false; }
bool ProgramLink::open_from(const std::string&) { return false; }
bool ProgramLink::write_all(const void*, std::size_t) { return false; }
bool ProgramLink::read_all(void*, std::size_t) { return false; }
void ProgramLink::release() {}
void* open_cosim_library(const char*, std::string& error) {
    error = "shared libraries are not supported on this platform";
    return nullptr;
}
void* library_symbol(void*, const char*) { return nullptr; }
std::string close_library(void*) { return {}; }
std::string library_error() { return {}; }

#else

namespace {

void close_fd(int& fd) {
    if (fd >= 0) ::close(fd);
    fd = -1;
}

// A pipe that no other program inherits, on descriptors above 2: the child's
// dup2 calls onto 0 and 1 must not overwrite the other pipe when the host
// runs with a closed standard stream.
bool make_pipe(int (&fds)[2]) {
#if defined(__linux__)
    if (::pipe2(fds, O_CLOEXEC) != 0) {
        fds[0] = fds[1] = -1;
        return false;
    }
#else
    if (::pipe(fds) != 0) {
        fds[0] = fds[1] = -1;
        return false;
    }
    for (const int fd : fds) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    for (int& fd : fds) {
        if (fd > 2) continue;
        const int moved = ::fcntl(fd, F_DUPFD_CLOEXEC, 3);
        ::close(fd);
        fd = moved;
    }
    if (fds[0] >= 0 && fds[1] >= 0) return true;
    close_fd(fds[0]);
    close_fd(fds[1]);
    return false;
}

// Keeps a write to a pipe without a reader from ending the host process:
// blocks SIGPIPE in this thread and takes back one that the write raised.
class SigpipeBlock {
public:
    SigpipeBlock() {
        sigset_t pending;
        sigemptyset(&pending);
        ::sigpending(&pending);
        was_pending_ = sigismember(&pending, SIGPIPE) == 1;
        sigemptyset(&set_);
        sigaddset(&set_, SIGPIPE);
        ::pthread_sigmask(SIG_BLOCK, &set_, &saved_);
    }
    ~SigpipeBlock() {
        const int saved_errno = errno;
        if (!was_pending_) {
            sigset_t pending;
            sigemptyset(&pending);
            ::sigpending(&pending);
            int sig = 0;
            if (sigismember(&pending, SIGPIPE) == 1) ::sigwait(&set_, &sig);
        }
        ::pthread_sigmask(SIG_SETMASK, &saved_, nullptr);
        errno = saved_errno;
    }

private:
    sigset_t set_;
    sigset_t saved_;
    bool was_pending_ = false;
};

// True when the process is gone (also when the host has reaped it).
bool wait_for(pid_t pid, int milliseconds) {
    for (int waited = 0;; ++waited) {
        const pid_t r = ::waitpid(pid, nullptr, WNOHANG);
        if (r == pid || (r < 0 && errno != EINTR)) return true;
        if (waited >= milliseconds) return false;
        const timespec pause{0, 1000000};
        ::nanosleep(&pause, nullptr);
    }
}

}  // namespace

ProgramLink::Start ProgramLink::start(const char* path, char* const argv[]) {
    int to[2];
    int from[2];
    if (!make_pipe(to)) return Start::NoPipes;
    if (!make_pipe(from)) {
        close_fd(to[0]);
        close_fd(to[1]);
        return Start::NoPipes;
    }
    posix_spawn_file_actions_t actions;
    ::posix_spawn_file_actions_init(&actions);
    ::posix_spawn_file_actions_adddup2(&actions, to[0], 0);
    ::posix_spawn_file_actions_adddup2(&actions, from[1], 1);
    // A host such as Python ignores SIGPIPE; the program gets the default.
    posix_spawnattr_t attr;
    ::posix_spawnattr_init(&attr);
    sigset_t defaults;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    ::posix_spawnattr_setsigdefault(&attr, &defaults);
    ::posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGDEF);
    pid_t pid = 0;
    const int rc = ::posix_spawn(&pid, path, &actions, &attr, argv, environ);
    ::posix_spawnattr_destroy(&attr);
    ::posix_spawn_file_actions_destroy(&actions);
    close_fd(to[0]);
    close_fd(from[1]);
    to_program_ = to[1];
    from_program_ = from[0];
    if (rc != 0) {
        close_fd(to_program_);
        close_fd(from_program_);
        return Start::NoProgram;
    }
    pid_ = pid;
    return Start::Ok;
}

bool ProgramLink::open_to(const std::string& path) {
    to_program_ = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
    return to_program_ >= 0;
}

bool ProgramLink::open_from(const std::string& path) {
    from_program_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    return from_program_ >= 0;
}

bool ProgramLink::write_all(const void* data, std::size_t size) {
    if (ended_) return false;
    const SigpipeBlock block;
    const char* p = static_cast<const char*>(data);
    while (size > 0) {
        const ssize_t n = ::write(to_program_, p, size);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        p += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

bool ProgramLink::read_all(void* data, std::size_t size) {
    char* p = static_cast<char*>(data);
    while (size > 0) {
        const ssize_t n = ::read(from_program_, p, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            ended_ = n == 0;
            return false;
        }
        p += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

void ProgramLink::release() {
    close_fd(to_program_);
    close_fd(from_program_);
    if (pid_ == 0) return;
    const auto pid = static_cast<pid_t>(pid_);
    pid_ = 0;
    constexpr int kEndOfInputMs = 5000;
    constexpr int kTerminateMs = 1000;
    if (wait_for(pid, kEndOfInputMs)) return;
    ::kill(pid, SIGTERM);
    if (wait_for(pid, kTerminateMs)) return;
    ::kill(pid, SIGKILL);
    while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }
}

// ------------------------------------------------------- shared libraries

std::string library_error() {
    const char* text = ::dlerror();
    return text ? text : "(null)";
}

void* open_cosim_library(const char* name, std::string& error) {
#if defined(__APPLE__)
    static const char* const exts[] = {"", ".so", ".dylib"};
    const char* const kind = "dynamic library";
#else
    static const char* const exts[] = {"", ".so"};
    const char* const kind = "shared library";
#endif
    constexpr int kFlags = RTLD_GLOBAL | RTLD_NOW;
    const char* env = std::getenv("NGSPICELIBDIR");
    const std::string libdir = env && *env ? env : "/usr/local/lib/ngspice";
    const std::string fn = name;

    for (const std::string ext : exts) {
        if (!ext.empty() && fn.size() > ext.size() &&
            fn.compare(fn.size() - ext.size(), ext.size(), ext) == 0)
            continue;  // Extension already present
        std::string path = fn + ext;
        if (void* handle = ::dlopen(path.c_str(), kFlags)) return handle;
        if (::access(path.c_str(), R_OK) == 0) break;  // File exists.
        path = libdir + "/" + fn + ext;
        if (void* handle = ::dlopen(path.c_str(), kFlags)) return handle;
        if (::access(path.c_str(), R_OK) == 0) break;
    }
    error = std::string("Cannot open ") + kind + " " + fn + ": " + library_error() + "\n";
    return nullptr;
}

void* library_symbol(void* library, const char* name) { return ::dlsym(library, name); }

std::string close_library(void* library) {
    return ::dlclose(library) == 0 ? std::string() : library_error();
}

#endif

}  // namespace neospice::event
