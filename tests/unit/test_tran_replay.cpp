// Kernel replay of every transient golden (task 3.6 of the mixed-signal
// phase 3 plan): tran_reference (150 decks), the trace_smoke and models
// decks with a .tran card, and the dedicated fixtures and examples of tran/.
// The replay (tests/framework/tran_replay.hpp) drives the real kernel, the
// real models, XspiceHybridDevice and TranEventHooks through a copy of
// DCtran from the golden's analog decisions; every trace record must equal
// the golden's, and the node histories the history golden.
//
// TranReplay/Golden.Replay/<set>_<stem> is one case per golden. A case of
// tran_reference skips when the KiCad-Spice-Library corpus is not found
// (tran_replay::models_dir()).
#include <gtest/gtest.h>

#include "framework/evt_trace.hpp"
#include "framework/tran_replay.hpp"

#include <array>
#include <cstdio>
#include <map>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

namespace tr = neospice::test::tran_replay;
namespace et = neospice::test::evt_trace;

namespace neospice::test::tran_replay {
// gtest prints the parameter of a failing case with this.
void PrintTo(const Case& c, std::ostream* os) { *os << c.set << "/" << c.stem; }
}  // namespace neospice::test::tran_replay

namespace {

const std::vector<tr::Case>& all_cases() {
    static const std::vector<tr::Case> cases = tr::discover(TEST_CIRCUITS_DIR);
    return cases;
}

std::string param_name(const testing::TestParamInfo<tr::Case>& info) {
    std::string s = info.param.set + "_" + info.param.stem;
    for (char& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    return s;
}

class Golden : public testing::TestWithParam<tr::Case> {};

TEST_P(Golden, Replay) {
    const tr::Case& c = GetParam();
    const tr::Result r = tr::replay(c);
    if (r.skipped) GTEST_SKIP() << r.skip_reason;
    EXPECT_TRUE(r.exact) << c.set << "/" << c.stem << ": first difference after "
                         << r.records_compared << " of " << r.golden_records << " records\n  "
                         << r.first_diff;
    for (const std::string& note : r.deck_notes)
        std::printf("[ tran replay ] %s/%s: deck copy: %s\n", c.set.c_str(), c.stem.c_str(),
                    note.c_str());
    if (r.exact)
        std::printf("[ tran replay ] %s/%s: %ld records, %ld time points, %ld attempts\n",
                    c.set.c_str(), c.stem.c_str(), r.records_compared, r.time_points, r.attempts);
}

INSTANTIATE_TEST_SUITE_P(TranReplay, Golden, testing::ValuesIn(all_cases()), param_name);

// Every set is present: 150 tran_reference decks, the four *_tran decks of
// trace_smoke, the transient models decks and the tran/ fixtures.
TEST(TranReplay, DiscoversEveryTransientGolden) {
    std::map<std::string, int> per_set;
    for (const tr::Case& c : all_cases()) ++per_set[c.set];
    EXPECT_EQ(per_set["tran_reference"], 150);
    EXPECT_EQ(per_set["trace_smoke"], 4);
    EXPECT_GE(per_set["models"], 12);
    EXPECT_GE(per_set["tran"], 32);
}

const tr::Case* find_case(const std::string& set, const std::string& stem) {
    for (const tr::Case& c : all_cases())
        if (c.set == set && c.stem == stem) return &c;
    return nullptr;
}

// The full retained history (save = true) of `trace` as event_history.py
// rebuilds it (tools/event_history.py --save), in the replay's line format.
// Empty with `ok` false when python3 or the tool cannot run.
std::map<std::string, std::vector<std::string>> rebuilt_history(const std::string& trace, bool& ok) {
    ok = false;
    std::map<std::string, std::vector<std::string>> out;
    const std::string cmd = "python3 '" + std::string(NEOSPICE_SOURCE_DIR) +
                            "/tools/event_history.py' '" + trace + "' --save 2>/dev/null";
    std::unique_ptr<FILE, int (*)(FILE*)> pipe(popen(cmd.c_str(), "r"), pclose);
    if (!pipe) return out;
    std::string text;
    std::array<char, 65536> buf{};
    std::size_t n;
    while ((n = std::fread(buf.data(), 1, buf.size(), pipe.get())) > 0) text.append(buf.data(), n);
    if (text.empty()) return out;
    const et::Value v = et::Value::parse(text);
    for (const et::Value& node : v["nodes"].array()) {
        std::vector<std::string> lines;
        for (const et::Value& e : node["entries"].array()) {
            char step[64];
            std::snprintf(step, sizeof step, "%a", e["step"].real());
            std::string s = std::string(step) + (e["op"].boolean() ? " op " : " - ") + e["val"].dump();
            if (e.has("drv"))
                for (const et::Value& d : e["drv"].array()) s += " " + d.dump();
            lines.push_back(s);
        }
        out[node["name"].str()] = lines;
    }
    ok = true;
    return out;
}

// Plan decision D5: a node's save flag changes no trace record but the
// history. With save = true on every node (the neospice default) the replay
// still reproduces every other record, and the retained history equals the
// rebuild of tools/event_history.py with save = true.
TEST(TranReplay, SaveChangesOnlyTheHistory) {
    const std::vector<std::pair<std::string, std::string>> decks = {
        {"trace_smoke", "xspice_inv_tran"},
        {"trace_smoke", "xspice_dff_tran"},
        {"tran", "rejected_steps"},
        {"tran", "feedback_divider"},
        {"tran", "dac_ramp_breaks"},
        {"models", "d_osc_forced"},
    };
    for (const auto& [set, stem] : decks) {
        SCOPED_TRACE(set + "/" + stem);
        const tr::Case* c = find_case(set, stem);
        ASSERT_NE(c, nullptr);
        tr::Options opts;
        opts.save_from_golden = false;
        const tr::Result r = tr::replay(*c, opts);
        ASSERT_FALSE(r.skipped);
        EXPECT_TRUE(r.exact) << r.first_diff;

        bool ok = false;
        const auto rebuilt = rebuilt_history(c->golden_dir + "/" + c->stem + ".trace.jsonl.gz", ok);
        if (!ok) {
            std::printf("[ tran replay ] python3 tools/event_history.py not available; "
                        "history rebuild not compared\n");
            continue;
        }
        ASSERT_EQ(rebuilt.size(), r.history.size());
        for (const auto& [name, lines] : r.history) {
            auto it = rebuilt.find(name);
            ASSERT_NE(it, rebuilt.end()) << name;
            EXPECT_EQ(lines, it->second) << name;
        }
    }
}

}  // namespace
