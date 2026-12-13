// Golden test of the U-device translator against ngspice 47's TRANS_OUT text
// for the digital reference set (docs/evidence/corpus/2026-12-digital-reference).
//
// Every library of the reference set is translated once as a whole (the
// primary decks .include the whole library; the isolated_driven decks use a
// dependency-closed extract, and a subcircuit's translation depends only on
// its own body because ps_global_tmodels is 0). For each case and variant
// with a trans_out golden, each golden block (.subckt NAME .. .ends NAME) is
// compared token by token with the block of the same name and occurrence in
// the library's translation. Blocks of subcircuits that hold a LOGICEXP or
// PINDLY card are skipped and counted: that translation is not ported yet.
// A primary case must also not translate a subcircuit that ngspice left
// alone, and a library without any trans_out must translate nothing.
//
// The corpus is not in the repository: the test is skipped when the
// KiCad-Spice-Library Models directory (CMake NEOSPICE_KICAD_MODELS_DIR or the
// environment variable of the same name) or zlib is missing.

#include <gtest/gtest.h>

#include "udevices_test_support.hpp"

#include <cstdio>
#include <filesystem>
#include <map>
#include <regex>
#include <set>

#ifdef NEOSPICE_HAVE_ZLIB
#include <zlib.h>
#endif

namespace {

namespace fs = std::filesystem;
namespace ud = neospice::udevices;
using namespace udevices_test;

#ifdef NEOSPICE_HAVE_ZLIB

std::string gunzip_file(const std::string& path) {
    gzFile f = gzopen(path.c_str(), "rb");
    if (!f) return {};
    std::string out;
    char buf[1 << 16];
    int n;
    while ((n = gzread(f, buf, sizeof buf)) > 0) out.append(buf, static_cast<std::size_t>(n));
    gzclose(f);
    return out;
}

// The string value of "key" in one JSON line ("" for null or missing).
std::string json_field(const std::string& line, const std::string& key) {
    const std::string pat = "\"" + key + "\": ";
    const std::size_t p = line.find(pat);
    if (p == std::string::npos) return {};
    std::size_t i = p + pat.size();
    if (i >= line.size() || line[i] != '"') return {};
    std::string v;
    for (++i; i < line.size() && line[i] != '"'; ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) ++i;
        v += line[i];
    }
    return v;
}

std::string models_dir() {
    if (const char* e = std::getenv("NEOSPICE_KICAD_MODELS_DIR"); e && *e) return e;
    return NEOSPICE_KICAD_MODELS_DIR;
}

struct LibraryTranslation {
    std::map<std::string, std::vector<Block>> blocks;  // by subcircuit name, in order
    std::size_t block_count = 0;
    std::set<std::string> behavioral;                  // subcircuits with LOGICEXP/PINDLY
};

LibraryTranslation translate_library(const std::string& path) {
    LibraryTranslation lt;
    const auto cards = psa_cards(read_text_file(path), /*has_title=*/false);
    std::string sub;
    for (const auto& c : cards) {
        const auto& t = c.tokens;
        if (t[0] == ".subckt" && t.size() > 1) {
            sub = t[1];
        } else if (t[0].rfind(".ends", 0) == 0) {
            sub.clear();
        } else if (!sub.empty() && t[0][0] == 'u' && t.size() > 1) {
            const std::string type = t[1].substr(0, t[1].find('('));
            if (type == "logicexp" || type == "pindly") lt.behavioral.insert(sub);
        }
    }
    ud::VariableTable vars;
    vars["ngbehavior"] = ud::Variable::string("psa");
    vars["ps_ports_and_pins"] = ud::Variable::number(2);
    vars["auto_bridge"] = ud::Variable::number(3);
    const auto result = ud::translate_deck(cards, vars);
    for (auto& b : split_blocks(ud::trans_out_lines(result.messages))) {
        ++lt.block_count;
        lt.blocks[b.name].push_back(std::move(b));
    }
    return lt;
}

std::string block_mismatch(const Block& want, const Block& got) {
    const std::size_t n = std::max(want.lines.size(), got.lines.size());
    for (std::size_t i = 0; i < n; ++i) {
        const std::string w = i < want.lines.size() ? want.lines[i] : "<none>";
        const std::string g = i < got.lines.size() ? got.lines[i] : "<none>";
        if (i >= want.lines.size() || i >= got.lines.size() || !same_tokens(w, g))
            return "line " + std::to_string(i) + "\n  ngspice:  " + w + "\n  neospice: " + g;
    }
    return {};
}

TEST(UdevicesGolden, DigitalReferenceTransOut) {
    const fs::path evidence =
        fs::path(NEOSPICE_SOURCE_DIR) / "docs/evidence/corpus/2026-12-digital-reference";
    const fs::path models = models_dir();
    if (models.empty() || !fs::exists(models))
        GTEST_SKIP() << "KiCad-Spice-Library Models directory not found (NEOSPICE_KICAD_MODELS_DIR)";
    ASSERT_TRUE(fs::exists(evidence / "reference.jsonl"));

    std::map<std::string, std::pair<std::string, std::string>> cases;  // id -> file, stage
    {
        std::istringstream in(read_text_file((evidence / "reference.jsonl").string()));
        std::string l;
        while (std::getline(in, l))
            cases[json_field(l, "case_id")] = {json_field(l, "file"), json_field(l, "golden_last_stage")};
    }

    std::map<std::string, LibraryTranslation> libraries;
    std::map<std::string, bool> library_has_trans_out;
    auto library = [&](const std::string& file) -> const LibraryTranslation& {
        auto it = libraries.find(file);
        if (it == libraries.end())
            it = libraries.emplace(file, translate_library((models / file).string())).first;
        return it->second;
    };

    std::map<std::string, std::vector<Block>> blob_cache;
    std::size_t case_runs = 0, cases_passed = 0, cases_failed = 0, cases_partly_skipped = 0,
                cases_all_skipped = 0, cases_read_stage = 0, cases_no_trans_out = 0;
    std::size_t blocks_compared = 0, blocks_passed = 0, blocks_skipped = 0;
    std::vector<std::string> failures;

    std::istringstream index(read_text_file((evidence / "text-goldens/index.jsonl").string()));
    std::string l;
    while (std::getline(index, l)) {
        const std::string id = json_field(l, "case_id");
        const std::string variant = json_field(l, "variant");
        const std::string blob = json_field(l, "trans_out");
        const auto c = cases.find(id);
        ASSERT_NE(c, cases.end()) << id;
        const std::string& file = c->second.first;
        if (c->second.second == "read") {
            ++cases_read_stage;
            continue;
        }
        library_has_trans_out[file] = library_has_trans_out[file] || !blob.empty();
        if (blob.empty()) {
            ++cases_no_trans_out;
            continue;
        }
        ++case_runs;
        auto bc = blob_cache.find(blob);
        if (bc == blob_cache.end()) {
            const std::string text =
                gunzip_file((evidence / "text-goldens/blobs" / (blob + ".txt.gz")).string());
            std::vector<std::string> lines;
            std::istringstream ts(text);
            std::string t;
            while (std::getline(ts, t))
                if (t.rfind("TRANS_OUT", 0) == 0) lines.push_back(t.size() > 11 ? t.substr(11) : "");
            bc = blob_cache.emplace(blob, split_blocks(lines)).first;
        }
        const LibraryTranslation& lt = library(file);
        std::map<std::string, std::size_t> occurrence;
        std::size_t in_scope = 0, skipped = 0;
        bool ok = true;
        for (const Block& want : bc->second) {
            const std::size_t k = occurrence[want.name]++;
            if (lt.behavioral.count(want.name)) {
                ++skipped;
                continue;
            }
            ++in_scope;
            const auto it = lt.blocks.find(want.name);
            std::string why;
            if (it == lt.blocks.end() || k >= it->second.size())
                why = "not translated by neospice";
            else
                why = block_mismatch(want, it->second[k]);
            if (why.empty()) {
                ++blocks_passed;
            } else {
                ok = false;
                if (failures.size() < 20)
                    failures.push_back(file + " " + variant + " " + want.name + ": " + why);
            }
        }
        blocks_compared += in_scope;
        blocks_skipped += skipped;
        // A primary deck includes the whole library: neospice must translate
        // exactly the subcircuits ngspice translated.
        if (variant == "primary") {
            std::size_t expected = 0;
            for (const auto& [name, list] : lt.blocks) expected += list.size();
            if (expected != in_scope) {
                ok = false;
                if (failures.size() < 20)
                    failures.push_back(file + " primary: neospice translated " + std::to_string(expected) +
                                       " in-scope subcircuits, ngspice " + std::to_string(in_scope));
            }
        }
        if (in_scope == 0)
            ++cases_all_skipped;
        else if (skipped > 0)
            ++cases_partly_skipped;
        if (in_scope > 0) (ok ? cases_passed : cases_failed)++;
    }

    // Libraries for which ngspice printed no TRANS_OUT at all.
    std::size_t silent_libraries = 0;
    for (const auto& [file, has] : library_has_trans_out) {
        if (has) continue;
        ++silent_libraries;
        const LibraryTranslation& lt = library(file);
        EXPECT_EQ(lt.block_count, 0u) << file << ": ngspice translated nothing";
    }

    std::printf(
        "[udevices golden] case runs with trans_out: %zu; passed %zu, failed %zu; "
        "with skipped LOGICEXP/PINDLY blocks: %zu partly, %zu wholly\n"
        "[udevices golden] blocks compared %zu, passed %zu, skipped (LOGICEXP/PINDLY) %zu\n"
        "[udevices golden] runs without trans_out: %zu (stage read: %zu); libraries %zu, "
        "silent libraries checked: %zu\n",
        case_runs, cases_passed, cases_failed, cases_partly_skipped, cases_all_skipped, blocks_compared,
        blocks_passed, blocks_skipped, cases_no_trans_out, cases_read_stage, libraries.size(),
        silent_libraries);
    for (const auto& f : failures) ADD_FAILURE() << f;
    EXPECT_EQ(cases_failed, 0u);
    EXPECT_EQ(blocks_compared, blocks_passed);
}

#else

TEST(UdevicesGolden, DigitalReferenceTransOut) { GTEST_SKIP() << "zlib not available"; }

#endif

}  // namespace
