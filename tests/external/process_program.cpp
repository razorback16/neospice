// The program that the d_process tests start. ngspice 47 and neospice run the
// same program, and its log holds every byte it received.
//
//   process_program IN OUT MODE [LOG [LIMIT]]
//
// IN and OUT are the numbers of digital inputs and outputs. LOG ("-": none)
// gets one line of hex bytes per header and request, "end" when the input
// ends. Modes:
//   count    a counter; the outputs show count ^ (inputs), reset clears it
//   parts    count, with each answer written one byte at a time
//   version  answers the header with version 2
//   silent   ends without an answer to the header
//   quit     count, but ends before it reads request number LIMIT (from 0)
//   mute     count, but answers request LIMIT with nothing and ends
//   stay     count, then ignores the end of its input and SIGTERM
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

std::FILE* g_log = nullptr;

void log_bytes(const char* what, const std::vector<std::uint8_t>& bytes) {
    if (!g_log) return;
    std::fputs(what, g_log);
    for (const std::uint8_t b : bytes) std::fprintf(g_log, " %02x", b);
    std::fputc('\n', g_log);
    std::fflush(g_log);
}

bool read_exact(std::vector<std::uint8_t>& bytes) {
    std::size_t have = 0;
    while (have < bytes.size()) {
        const ssize_t n = ::read(0, bytes.data() + have, bytes.size() - have);
        if (n <= 0) return false;
        have += static_cast<std::size_t>(n);
    }
    return true;
}

bool write_exact(const std::vector<std::uint8_t>& bytes) {
    return ::write(1, bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size());
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 4) return 2;
    const int n_in = std::atoi(argv[1]);
    const int n_out = std::atoi(argv[2]);
    const std::string mode = argv[3];
    if (argc > 4 && std::strcmp(argv[4], "-") != 0) g_log = std::fopen(argv[4], "w");
    const int limit = argc > 5 ? std::atoi(argv[5]) : -1;

    std::vector<std::uint8_t> header(3);
    if (!read_exact(header)) return 1;
    log_bytes("header", header);
    if (mode == "silent") return 0;
    header = {static_cast<std::uint8_t>(mode == "version" ? 2 : 1), static_cast<std::uint8_t>(n_in),
              static_cast<std::uint8_t>(n_out)};
    if (!write_exact(header)) return 1;

    std::vector<std::uint8_t> request(sizeof(double) + static_cast<std::size_t>((n_in + 7) / 8));
    std::vector<std::uint8_t> answer(static_cast<std::size_t>((n_out + 7) / 8));
    std::uint32_t count = 0;
    for (int number = 0;; ++number) {
        if (mode == "quit" && number == limit) return 0;
        if (!read_exact(request)) break;
        log_bytes("request", request);
        if (mode == "mute" && number == limit) return 0;
        double time = 0.0;
        std::memcpy(&time, request.data(), sizeof time);
        count = time < 0.0 ? 0 : count + 1;
        for (std::size_t i = 0; i < answer.size(); ++i) {
            answer[i] = static_cast<std::uint8_t>(count >> (8 * (i % 4)));
            if (n_in > 0) answer[i] ^= request[sizeof time + i % ((static_cast<std::size_t>(n_in) + 7) / 8)];
        }
        if (mode == "parts") {
            for (const std::uint8_t b : answer) {
                if (::write(1, &b, 1) != 1) return 1;
                ::usleep(200);
            }
        } else if (!write_exact(answer)) {
            return 1;
        }
    }
    if (g_log) {
        std::fputs("end\n", g_log);
        std::fflush(g_log);
    }
    if (mode == "stay") {
        std::signal(SIGTERM, SIG_IGN);
        for (;;) ::pause();
    }
    return 0;
}
