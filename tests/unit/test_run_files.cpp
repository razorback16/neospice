// The run's file context (plan D9, task 6.6): ngdirname, fopen_with_path's
// search order (xspice/icm/dlmain.c:487-552), the Infile_Path the parser and
// the API give a run (main.c:1431-1434, U4), and cm_cexit ending a
// run (xspice/cm/cmutil.c:528-531, frontend/error.c:28-44).
#include <gtest/gtest.h>

#include "api/neospice.hpp"
#include "event/cm_file.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/run_files.hpp"
#include "event/types.hpp"
#include "parser/netlist_parser.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace neospice;
using namespace neospice::event;

namespace {

// A fresh directory, removed at the end of the test.
struct TempDir {
    fs::path path;
    explicit TempDir(const std::string& tag) {
        path = fs::temp_directory_path() /
               ("neospice_run_files_" + tag + "_" + std::to_string(::getpid()));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

// Runs the test body in `dir` as the process working directory.
struct CwdGuard {
    fs::path saved = fs::current_path();
    explicit CwdGuard(const fs::path& dir) { fs::current_path(dir); }
    ~CwdGuard() { fs::current_path(saved); }
};

// Sets or clears NGSPICE_INPUT_DIR for the test body.
struct EnvGuard {
    std::optional<std::string> saved;
    explicit EnvGuard(const std::optional<std::string>& value) {
        if (const char* v = std::getenv("NGSPICE_INPUT_DIR")) saved = v;
        if (value) ::setenv("NGSPICE_INPUT_DIR", value->c_str(), 1);
        else ::unsetenv("NGSPICE_INPUT_DIR");
    }
    ~EnvGuard() {
        if (saved) ::setenv("NGSPICE_INPUT_DIR", saved->c_str(), 1);
        else ::unsetenv("NGSPICE_INPUT_DIR");
    }
};

void write_file(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

// The first line of the file fopen_with_path opens, "<null>" when it opens none.
std::string open_and_read(const RunFiles& files, const std::string& path) {
    std::FILE* fp = fopen_with_path(files, path.c_str(), "r");
    if (!fp) return "<null>";
    char buf[256] = {0};
    const char* got = std::fgets(buf, sizeof buf, fp);
    std::fclose(fp);
    std::string line = got ? buf : "";
    while (!line.empty() && line.back() == '\n') line.pop_back();
    return line;
}

RunFiles files_of(std::optional<std::string> infile, std::optional<std::string> input_dir) {
    RunFiles f;
    f.infile_path = std::move(infile);
    f.input_dir = std::move(input_dir);
    return f;
}

}  // namespace

// misc/util.c:241-258.
TEST(RunFiles, NgdirnameKeepsThePathAsGiven) {
    EXPECT_EQ(ngdirname("deck.cir"), ".");
    EXPECT_EQ(ngdirname("sub/deck.cir"), "sub");
    EXPECT_EQ(ngdirname("./deck.cir"), ".");
    EXPECT_EQ(ngdirname("../a/b/deck.cir"), "../a/b");
    EXPECT_EQ(ngdirname("/deck.cir"), "/");
    EXPECT_EQ(ngdirname("/tmp/x/deck.cir"), "/tmp/x");
    EXPECT_EQ(ngdirname("a//deck.cir"), "a/");
    EXPECT_EQ(ngdirname("dir/"), "dir");
    EXPECT_EQ(ngdirname(""), ".");
}

TEST(RunFiles, CaptureReadsNgspiceInputDirOnce) {
    {
        EnvGuard env(std::string("/some/where"));
        const RunFiles f = RunFiles::capture(std::string("decks"));
        EXPECT_EQ(f.infile_path, std::optional<std::string>("decks"));
        EXPECT_EQ(f.input_dir, std::optional<std::string>("/some/where"));
        // Read at capture time only.
        ::setenv("NGSPICE_INPUT_DIR", "/elsewhere", 1);
        EXPECT_EQ(f.input_dir, std::optional<std::string>("/some/where"));
    }
    {
        EnvGuard env(std::nullopt);
        const RunFiles f = RunFiles::capture(std::nullopt);
        EXPECT_FALSE(f.infile_path);
        EXPECT_FALSE(f.input_dir);
    }
}

// The search order of fopen_with_path (dlmain.c:487-552).
TEST(RunFiles, FopenWithPathPrecedence) {
    TempDir tmp("precedence");
    const fs::path cwd = tmp.path / "cwd";
    const fs::path deck = tmp.path / "deck";
    const fs::path env = tmp.path / "env";
    write_file(cwd / "both.txt", "cwd");
    write_file(deck / "both.txt", "deck");
    write_file(env / "both.txt", "env");
    write_file(cwd / "cwd_only.txt", "cwd");
    write_file(env / "env_only.txt", "env");
    write_file(env / "sub" / "nested.txt", "env nested");
    write_file(deck / "sub" / "nested.txt", "deck nested");
    CwdGuard in_cwd(cwd);

    const std::string deck_s = deck.string();
    const std::string env_s = env.string();

    // Absolute path: opened as given, the deck directory is not tried.
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), (env / "both.txt").string()), "env");

    // Relative path with a deck directory that holds it: <infile_path>/<path>.
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), "both.txt"), "deck");
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), "sub/nested.txt"), "deck nested");
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), "./both.txt"), "deck");

    // The deck directory lacks it, NGSPICE_INPUT_DIR holds it.
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), "env_only.txt"), "env");
    // A trailing slash on the variable is not doubled (dlmain.c:515-521).
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s + "/"), "env_only.txt"), "env");

    // Neither holds it: the path as given, relative to the working directory.
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), "cwd_only.txt"), "cwd");
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), "missing.txt"), "<null>");

    // An empty NGSPICE_INPUT_DIR counts as unset (`y && *y`, dlmain.c:509).
    EXPECT_EQ(open_and_read(files_of(deck_s, std::string()), "env_only.txt"), "<null>");

    // No deck directory: NGSPICE_INPUT_DIR is not used (it is tried only
    // inside the cm_get_path() branch, dlmain.c:494-546).
    EXPECT_EQ(open_and_read(files_of(std::nullopt, env_s), "env_only.txt"), "<null>");
    EXPECT_EQ(open_and_read(files_of(std::nullopt, env_s), "both.txt"), "cwd");

    // The Windows drive form "C:x" counts as absolute (path[1] == ':'): it is
    // opened as given, relative to the working directory, not in the deck
    // directory.
    write_file(cwd / "C:x", "cwd drive");
    write_file(deck / "C:x", "deck drive");
    EXPECT_EQ(open_and_read(files_of(deck_s, env_s), "C:x"), "cwd drive");
}

// The parser gives the run Infile_Path = ngdirname(<deck path as given>)
// (main.c:1431-1434) and NGSPICE_INPUT_DIR; text input has no
// Infile_Path unless the caller names a directory (U4).
namespace {

const char* kDeck = R"(run file context
v1 in 0 1
r1 in 0 1k
abr [in] [d] adc1
.model adc1 adc_bridge (in_low=0.3 in_high=0.7)
ainv d dn inv1
.model inv1 d_inverter
.op
.end
)";

}  // namespace

TEST(RunFiles, ParserGivesTheRunItsFileContext) {
    TempDir tmp("parser");
    write_file(tmp.path / "sub" / "deck.cir", kDeck);
    CwdGuard in_tmp(tmp.path);
    EnvGuard env(std::string("/input/dir"));

    Simulator sim;
    {
        Circuit ckt = sim.load("sub/deck.cir");
        ASSERT_NE(ckt.event_kernel(), nullptr);
        EXPECT_EQ(ckt.event_kernel()->files().infile_path, std::optional<std::string>("sub"));
        EXPECT_EQ(ckt.event_kernel()->files().input_dir, std::optional<std::string>("/input/dir"));
    }
    {
        Circuit ckt = sim.load("./sub/deck.cir");
        ASSERT_NE(ckt.event_kernel(), nullptr);
        EXPECT_EQ(ckt.event_kernel()->files().infile_path, std::optional<std::string>("./sub"));
    }
    {
        CwdGuard in_sub(tmp.path / "sub");
        Circuit ckt = sim.load("deck.cir");
        ASSERT_NE(ckt.event_kernel(), nullptr);
        EXPECT_EQ(ckt.event_kernel()->files().infile_path, std::optional<std::string>("."));
    }
    {
        Circuit ckt = sim.parse(kDeck);
        ASSERT_NE(ckt.event_kernel(), nullptr);
        EXPECT_FALSE(ckt.event_kernel()->files().infile_path);
        EXPECT_EQ(ckt.event_kernel()->files().input_dir, std::optional<std::string>("/input/dir"));
    }
    {
        Circuit ckt = sim.parse_with_input_dir(kDeck, "data/dir");
        ASSERT_NE(ckt.event_kernel(), nullptr);
        EXPECT_EQ(ckt.event_kernel()->files().infile_path, std::optional<std::string>("data/dir"));
    }
    {
        // prepare_file() + parse_prepared() on another parser (the sweep path).
        NetlistParser front;
        const PreparedNetlist prepared = front.prepare_file("sub/deck.cir");
        NetlistParser back;
        Circuit ckt = back.parse_prepared(prepared);
        ASSERT_NE(ckt.event_kernel(), nullptr);
        EXPECT_EQ(ckt.event_kernel()->files().infile_path, std::optional<std::string>("sub"));
    }
}

TEST(RunFiles, CallContextReachesTheRunFiles) {
    TempDir tmp("context");
    write_file(tmp.path / "deck" / "state.in", "from deck");
    NodeTypeRegistry types;
    EventKernel kernel(types);
    kernel.set_files(files_of((tmp.path / "deck").string(), std::nullopt));
    MifInstance inst;
    inst.name = "a1";
    MifCircuitData circuit;
    CallContext ctx(kernel, inst, circuit);

    ASSERT_NE(ctx.get_path(), nullptr);
    EXPECT_EQ(std::string(ctx.get_path()), (tmp.path / "deck").string());
    EXPECT_EQ(&ctx.files(), &kernel.files());
    std::FILE* fp = ctx.fopen_with_path("state.in", "r");
    ASSERT_NE(fp, nullptr);
    std::fclose(fp);

    kernel.set_files(RunFiles{});
    EXPECT_EQ(ctx.get_path(), nullptr);  // cm_get_path() of a run without a deck path
}

TEST(RunFiles, CmCexitThrowsRunTerminatedWithTheMessages) {
    NodeTypeRegistry types;
    EventKernel kernel(types);
    MifInstance inst;
    inst.name = "a_state";
    kernel.mif().instance = &inst;
    MifCircuitData circuit;
    CallContext ctx(kernel, inst, circuit);
    ctx.message_send("\nError:\n  D_STATE: failed to open state file.\n");
    try {
        ctx.cm_cexit(1);
        FAIL() << "cm_cexit returned";
    } catch (const RunTerminated& t) {
        EXPECT_EQ(t.code, 1);
        ASSERT_EQ(t.messages.size(), 1u);
        EXPECT_FALSE(t.messages[0].to_stderr);
        EXPECT_EQ(t.messages[0].text,
                  "\nInstance: a_state   Message: \nError:\n  D_STATE: failed to open state file.\n\n");
    }
}

namespace {

// A code model whose INIT call prints a message and calls cm_cexit(1), as
// d_state does when its state file cannot be opened
// (icm/digital/d_state/cfunc.mod:1701-1705).
class ExitingModel final : public EventModel {
public:
    void call(CallContext& ctx) const override {
        if (ctx.init()) {
            ctx.message_send("\nError:\n  TEST: exit requested.\n");
            ctx.cm_cexit(1);
        }
    }
};

}  // namespace

TEST(RunFiles, CmCexitEndsTheRunWithAFailedStatus) {
    Simulator sim;
    Circuit ckt = sim.parse(kDeck);
    EventKernel* kernel = ckt.event_kernel();
    ASSERT_NE(kernel, nullptr);
    ExitingModel exiting;
    bool replaced = false;
    for (int i = 0; i < kernel->counts().num_insts; ++i) {
        if (kernel->instance(i).name == "ainv") {
            kernel->instance(i).model = &exiting;
            replaced = true;
        }
    }
    ASSERT_TRUE(replaced);
    try {
        (void)sim.run(ckt);
        FAIL() << "the run did not end";
    } catch (const RunTerminatedError& e) {
        EXPECT_EQ(e.exit_code(), 1);
        EXPECT_FALSE(e.status().converged);
        ASSERT_FALSE(e.messages().empty());
        EXPECT_FALSE(e.messages().back().to_stderr);
        EXPECT_EQ(e.messages().back().text,
                  "\nInstance: ainv   Message: \nError:\n  TEST: exit requested.\n\n");
        ASSERT_FALSE(e.status().warnings.empty());
        EXPECT_EQ(e.status().warnings.back(), e.messages().back().text);
    }
}

// The same exit from a hybrid's analog call, which runs inside the Newton
// load (MIFload): no driver handler stops it.
TEST(RunFiles, CmCexitFromAnAnalogCallEndsTheRun) {
    Simulator sim;
    Circuit ckt = sim.parse(kDeck);
    EventKernel* kernel = ckt.event_kernel();
    ASSERT_NE(kernel, nullptr);
    ExitingModel exiting;
    bool replaced = false;
    for (int i = 0; i < kernel->counts().num_insts; ++i) {
        if (kernel->instance(i).name == "abr") {
            kernel->instance(i).model = &exiting;
            replaced = true;
        }
    }
    ASSERT_TRUE(replaced);
    try {
        (void)sim.run(ckt);
        FAIL() << "the run did not end";
    } catch (const RunTerminatedError& e) {
        EXPECT_EQ(e.exit_code(), 1);
        ASSERT_FALSE(e.messages().empty());
        EXPECT_EQ(e.messages().back().text,
                  "\nInstance: abr   Message: \nError:\n  TEST: exit requested.\n\n");
    }
}
