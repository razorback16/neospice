// Golden test of the U-device translator against ngspice 47's TRANS_OUT text
// for the digital reference set (docs/evidence/corpus/2026-12-digital-reference).
//
// Each case runs in two fixture variants, and each run is one ngspice
// process. The translation of a subcircuit depends only on its own body
// (ps_global_tmodels is 0), except for the a_N and tmp__N names that
// LOGICEXP and PINDLY take from process-wide counters (logicexp.c:894,1010).
// The test therefore translates what each variant's deck includes:
//  - primary: the deck .includes the whole library, which is translated once
//    as a whole;
//  - isolated_driven: the deck .includes a dependency-closed extract of the
//    library, rebuilt here as tools/compare_kicad_models.py build_isolated_lib
//    builds it, and translated once per target subcircuit.
// Every golden block (.subckt NAME .. .ends NAME) is compared token by token
// with the block of the same name and occurrence, and neospice must
// translate exactly as many subcircuits as ngspice did. A library without
// any trans_out must translate nothing.
//
// The corpus is not in the repository: the test is skipped when the
// KiCad-Spice-Library Models directory (CMake NEOSPICE_KICAD_MODELS_DIR or the
// environment variable of the same name) or zlib is missing.

#include <gtest/gtest.h>

#include "udevices_test_support.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <unordered_map>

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

// --- tools/compare_kicad_models.py build_isolated_lib ------------------------
// Python's str methods on the ASCII range: split()/strip() whitespace and
// splitlines() boundaries.
bool py_space(unsigned char c) { return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1c && c <= 0x1f); }

std::vector<std::string> py_splitlines(const std::string& text) {
    std::vector<std::string> lines;
    std::string cur;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\n' || c == '\r' || c == '\v' || c == '\f' || c == '\x1c' || c == '\x1d' ||
            c == '\x1e') {
            lines.push_back(cur);
            cur.clear();
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

std::string py_strip(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && py_space(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && py_space(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::vector<std::string> py_split(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (py_space(static_cast<unsigned char>(c))) {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string py_lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::string py_upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

// _subckt_blocks: every .subckt (nested ones too, also inside their parent)
// and every .model line, by lowercase name; a later duplicate wins.
struct LibraryBlocks {
    std::unordered_map<std::string, std::vector<std::string>> blocks;
    std::unordered_map<std::string, std::string> models;
};

LibraryBlocks subckt_blocks(const std::string& text) {
    LibraryBlocks lb;
    std::vector<std::string> namestack;
    std::vector<std::vector<std::string>> bufstack;
    static const std::regex model_re(R"(^\.model\s+(\S+))");
    for (const std::string& ln : py_splitlines(text)) {
        const std::string s = py_strip(ln);
        const std::string low = py_lower(s);
        if (low.rfind(".subckt", 0) == 0) {
            const auto parts = py_split(s);
            if (parts.size() >= 2) {
                namestack.push_back(parts[1]);
                bufstack.push_back({ln});
            }
        } else if (low.rfind(".ends", 0) == 0) {
            if (!namestack.empty()) {
                bufstack.back().push_back(ln);
                const std::string nm = namestack.back();
                namestack.pop_back();
                std::vector<std::string> blk = std::move(bufstack.back());
                bufstack.pop_back();
                if (!bufstack.empty()) bufstack.back().insert(bufstack.back().end(), blk.begin(), blk.end());
                lb.blocks[py_lower(nm)] = std::move(blk);
            }
        } else {
            if (!bufstack.empty()) bufstack.back().push_back(ln);
            std::smatch m;
            if (std::regex_search(low, m, model_re)) lb.models[m[1].str()] = ln;
        }
    }
    return lb;
}

// _x_subckt_name
std::optional<std::string> x_subckt_name(const std::vector<std::string>& toks) {
    std::size_t cut = toks.size() - 1;
    for (std::size_t i = 1; i < toks.size(); ++i) {
        if (py_upper(toks[i]) == "PARAMS:" || toks[i].find('=') != std::string::npos) {
            cut = i - 1;
            break;
        }
    }
    if (cut > 0) return py_lower(toks[cut]);
    return std::nullopt;
}

// _block_deps
std::set<std::string> block_deps(const std::vector<std::string>& block) {
    std::set<std::string> refs;
    for (const auto& ln : block) {
        const std::string s = py_strip(ln);
        if (s.empty() || s[0] == '*' || s[0] == '.') continue;
        const auto toks = py_split(s);
        const char c = py_lower(s.substr(0, 1))[0];
        if (c == 'x') {
            if (auto nm = x_subckt_name(toks)) refs.insert(*nm);
        } else if (c != '\0' && std::strchr("qmdjzw", c) && toks.size() >= 3) {
            for (std::size_t i = 1; i < toks.size(); ++i) {
                const std::string& t = toks[i];
                if (std::isalpha(static_cast<unsigned char>(t[0])) && t.find('=') == std::string::npos)
                    refs.insert(py_lower(t));
            }
        }
    }
    return refs;
}

// build_isolated_lib: the target and its dependency closure, models first,
// both sorted by name; nullopt when the target is not in the library.
std::optional<std::string> build_isolated_lib(const LibraryBlocks& lb, const std::string& target) {
    const std::string tgt = py_lower(target);
    if (!lb.blocks.count(tgt)) return std::nullopt;
    std::set<std::string> want;
    std::vector<std::string> stack{tgt};
    while (!stack.empty()) {
        const std::string n = stack.back();
        stack.pop_back();
        if (want.count(n) || !lb.blocks.count(n)) continue;
        want.insert(n);
        for (const auto& dep : block_deps(lb.blocks.at(n)))
            if (lb.blocks.count(dep) && !want.count(dep)) stack.push_back(dep);
    }
    std::set<std::string> needed_models;
    for (const auto& n : want)
        for (const auto& dep : block_deps(lb.blocks.at(n)))
            if (lb.models.count(dep)) needed_models.insert(dep);
    std::vector<std::string> out;
    for (const auto& m : needed_models) out.push_back(lb.models.at(m));
    for (const auto& n : want) {
        const auto& b = lb.blocks.at(n);
        out.insert(out.end(), b.begin(), b.end());
        out.push_back("");
    }
    std::string text;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (i) text += '\n';
        text += out[i];
    }
    return text;
}

// --- Translation of one deck's library ------------------------------------

struct LibraryTranslation {
    std::map<std::string, std::vector<Block>> blocks;  // by subcircuit name, in order
    std::size_t block_count = 0;
    std::set<std::string> behavioral;                  // subcircuits with LOGICEXP/PINDLY
};

LibraryTranslation translate_library_text(const std::string& text) {
    LibraryTranslation lt;
    const auto cards = psa_cards(text, /*has_title=*/false);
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

    struct CaseInfo {
        std::string file, stage, name;
    };
    std::map<std::string, CaseInfo> cases;  // id -> library file, golden stage, subckt name
    {
        std::istringstream in(read_text_file((evidence / "reference.jsonl").string()));
        std::string l;
        while (std::getline(in, l))
            cases[json_field(l, "case_id")] = {json_field(l, "file"),
                                               json_field(l, "golden_last_stage"),
                                               json_field(l, "name")};
    }

    // Whole libraries (primary decks) and isolated extracts (isolated_driven decks).
    std::map<std::string, std::string> library_text;
    std::map<std::string, LibraryBlocks> library_blocks;
    std::map<std::string, LibraryTranslation> libraries;
    std::map<std::pair<std::string, std::string>, std::optional<LibraryTranslation>> isolated;
    std::map<std::string, bool> library_has_trans_out;
    auto text_of = [&](const std::string& file) -> const std::string& {
        auto it = library_text.find(file);
        if (it == library_text.end())
            it = library_text.emplace(file, read_text_file((models / file).string())).first;
        return it->second;
    };
    auto library = [&](const std::string& file) -> const LibraryTranslation& {
        auto it = libraries.find(file);
        if (it == libraries.end()) it = libraries.emplace(file, translate_library_text(text_of(file))).first;
        return it->second;
    };
    auto isolated_library = [&](const std::string& file,
                                const std::string& name) -> const std::optional<LibraryTranslation>& {
        const auto key = std::make_pair(file, name);
        auto it = isolated.find(key);
        if (it == isolated.end()) {
            auto bt = library_blocks.find(file);
            if (bt == library_blocks.end()) bt = library_blocks.emplace(file, subckt_blocks(text_of(file))).first;
            std::optional<LibraryTranslation> lt;
            if (auto text = build_isolated_lib(bt->second, name)) lt = translate_library_text(*text);
            it = isolated.emplace(key, std::move(lt)).first;
        }
        return it->second;
    };

    std::map<std::string, std::vector<Block>> blob_cache;
    std::size_t case_runs = 0, cases_passed = 0, cases_failed = 0, cases_read_stage = 0,
                cases_no_trans_out = 0, runs_with_behavioral = 0, runs_behavioral_passed = 0;
    std::size_t blocks_compared = 0, blocks_passed = 0, behavioral_compared = 0, behavioral_passed = 0;
    std::vector<std::string> failures;

    std::istringstream index(read_text_file((evidence / "text-goldens/index.jsonl").string()));
    std::string l;
    while (std::getline(index, l)) {
        const std::string id = json_field(l, "case_id");
        const std::string variant = json_field(l, "variant");
        const std::string blob = json_field(l, "trans_out");
        const auto c = cases.find(id);
        ASSERT_NE(c, cases.end()) << id;
        const std::string& file = c->second.file;
        if (c->second.stage == "read") {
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
        const LibraryTranslation* ltp = nullptr;
        if (variant == "primary") {
            ltp = &library(file);
        } else {
            const auto& iso = isolated_library(file, c->second.name);
            if (!iso) {
                ++cases_failed;
                if (failures.size() < 20)
                    failures.push_back(file + " " + variant + " " + c->second.name +
                                       ": no isolated extract");
                continue;
            }
            ltp = &*iso;
        }
        const LibraryTranslation& lt = *ltp;
        std::map<std::string, std::size_t> occurrence;
        std::size_t compared = 0, behavioral = 0, behavioral_ok = 0;
        bool ok = true;
        for (const Block& want : bc->second) {
            const std::size_t k = occurrence[want.name]++;
            const bool is_behavioral = lt.behavioral.count(want.name) > 0;
            ++compared;
            const auto it = lt.blocks.find(want.name);
            std::string why;
            if (it == lt.blocks.end() || k >= it->second.size())
                why = "not translated by neospice";
            else
                why = block_mismatch(want, it->second[k]);
            if (is_behavioral) ++behavioral;
            if (why.empty()) {
                ++blocks_passed;
                if (is_behavioral) ++behavioral_ok;
            } else {
                ok = false;
                if (failures.size() < 20)
                    failures.push_back(file + " " + variant + " " + want.name + ": " + why);
            }
        }
        blocks_compared += compared;
        behavioral_compared += behavioral;
        behavioral_passed += behavioral_ok;
        // The deck's library: neospice must translate exactly the
        // subcircuits ngspice translated.
        if (lt.block_count != compared) {
            ok = false;
            if (failures.size() < 20)
                failures.push_back(file + " " + variant + " " + c->second.name + ": neospice translated " +
                                   std::to_string(lt.block_count) + " subcircuits, ngspice " +
                                   std::to_string(compared));
        }
        if (behavioral > 0) {
            ++runs_with_behavioral;
            if (ok) ++runs_behavioral_passed;
        }
        (ok ? cases_passed : cases_failed)++;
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
        "runs with LOGICEXP/PINDLY blocks: %zu, passed %zu\n"
        "[udevices golden] blocks compared %zu, passed %zu; LOGICEXP/PINDLY blocks compared %zu, "
        "passed %zu\n"
        "[udevices golden] runs without trans_out: %zu (stage read: %zu); libraries %zu, "
        "isolated extracts %zu, silent libraries checked: %zu\n",
        case_runs, cases_passed, cases_failed, runs_with_behavioral, runs_behavioral_passed,
        blocks_compared, blocks_passed, behavioral_compared, behavioral_passed, cases_no_trans_out,
        cases_read_stage, libraries.size(), isolated.size(), silent_libraries);
    for (const auto& f : failures) ADD_FAILURE() << f;
    EXPECT_EQ(cases_failed, 0u);
    EXPECT_EQ(blocks_compared, blocks_passed);
}

#else

TEST(UdevicesGolden, DigitalReferenceTransOut) { GTEST_SKIP() << "zlib not available"; }

#endif

}  // namespace
