// Per-feature tests of the U-device translator: every deck of
// tests/circuits/mixed_signal/udevices/ and of the dedicated DC fixtures
// (tests/circuits/mixed_signal/dc/) is translated and compared with what
// ngspice 47 printed for it (the .expected files): the TRANS_OUT lines token
// by token, and the translator's warnings and errors.

#include <gtest/gtest.h>

#include "udevices_test_support.hpp"

#include <algorithm>
#include <filesystem>
#include <set>

namespace {

namespace fs = std::filesystem;
namespace ud = neospice::udevices;
using namespace udevices_test;

struct DeckCase {
    std::string deck;
    std::string expected;
    std::string name;
};

std::vector<DeckCase> deck_cases() {
    std::vector<DeckCase> cases;
    const fs::path base = fs::path(TEST_CIRCUITS_DIR) / "mixed_signal";
    auto add_dir = [&](const fs::path& decks, const fs::path& expected, const std::string& prefix) {
        if (!fs::exists(decks)) return;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(decks))
            if (e.path().extension() == ".cir") files.push_back(e.path());
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            const fs::path exp = expected / (f.stem().string() + ".expected");
            if (fs::exists(exp)) cases.push_back({f.string(), exp.string(), prefix + f.stem().string()});
        }
    };
    add_dir(base / "udevices", base / "udevices", "");
    add_dir(base / "dc", base / "udevices" / "dc_expected", "dc_");
    return cases;
}

// Names of subcircuits that hold a LOGICEXP or PINDLY card.
std::set<std::string> behavioral_subckts(const std::vector<neospice::TokenizedLine>& cards) {
    std::set<std::string> names;
    std::string sub;
    for (const auto& c : cards) {
        const auto& t = c.tokens;
        if (t[0] == ".subckt" && t.size() > 1) {
            sub = t[1];
        } else if (t[0].rfind(".ends", 0) == 0) {
            sub.clear();
        } else if (!sub.empty() && t[0][0] == 'u' && t.size() > 1) {
            const std::string type = t[1].substr(0, t[1].find('('));
            if (type == "logicexp" || type == "pindly") names.insert(sub);
        }
    }
    return names;
}

void expect_same_lines(const std::vector<std::string>& want, const std::vector<std::string>& got,
                       const std::string& what) {
    ASSERT_EQ(want.size(), got.size()) << what;
    for (std::size_t i = 0; i < want.size(); ++i)
        EXPECT_TRUE(same_tokens(want[i], got[i]))
            << what << " line " << i << "\n  ngspice: " << want[i] << "\n  neospice: " << got[i];
}

class UdevicesDeck : public ::testing::TestWithParam<DeckCase> {};

TEST_P(UdevicesDeck, MatchesNgspice47) {
    const DeckCase& c = GetParam();
    const Expected exp = read_expected(c.expected);
    const auto cards = psa_cards(read_text_file(c.deck), /*has_title=*/true);
    const ud::DeckTranslation result = ud::translate_deck(cards, exp.variables);

    // TRANS_OUT, without the blocks of subcircuits whose LOGICEXP/PINDLY
    // translation is not ported yet.
    const auto behavioral = behavioral_subckts(cards);
    std::vector<std::string> want_trans;
    for (const auto& l : exp.out)
        if (l.rfind("TRANS_OUT", 0) == 0) want_trans.push_back(l.substr(11));
    std::vector<Block> want_blocks;
    for (auto& b : split_blocks(want_trans))
        if (!behavioral.count(b.name)) want_blocks.push_back(b);
    const auto got_blocks = split_blocks(ud::trans_out_lines(result.messages));
    ASSERT_EQ(want_blocks.size(), got_blocks.size());
    for (std::size_t i = 0; i < want_blocks.size(); ++i) {
        EXPECT_EQ(want_blocks[i].name, got_blocks[i].name);
        expect_same_lines(want_blocks[i].lines, got_blocks[i].lines, "block " + want_blocks[i].name);
    }

    // The spliced deck carries the same cards as TRANS_OUT.
    for (const auto& o : result.subckts) {
        if (o.status != ud::SubcktStatus::Translated) continue;
        auto it = std::find_if(result.lines.begin(), result.lines.end(), [&](const auto& l) {
            return l.tokens.size() > 1 && l.tokens[0] == ".subckt" && l.tokens[1] == o.name;
        });
        ASSERT_NE(it, result.lines.end()) << o.name;
        EXPECT_EQ(it->tokens, neospice::split_card_tokens(o.header_text));
        for (const auto& body : o.body_text) {
            ++it;
            ASSERT_NE(it, result.lines.end());
            EXPECT_EQ(it->tokens, neospice::split_card_tokens(body));
        }
    }

    // Messages. A deck with LOGICEXP/PINDLY prints that translator's output
    // too; only its TRANS_OUT blocks are compared.
    if (!behavioral.empty()) return;
    std::vector<std::string> got_out, got_err;
    filtered_messages(result.messages, got_out, got_err);
    expect_same_lines(exp.out, got_out, "stdout");
    std::vector<std::string> want_err;
    bool want_fatal = false;
    // Only ps_udevice_exit makes the translator itself end the run; a later
    // fatal error (probe_alli_event: '.probe alli' with digital nodes) is
    // not the translator's.
    const bool udevice_exit = exp.variables.count("ps_udevice_exit") > 0;
    for (const auto& l : exp.err) {
        if (l.rfind("ERROR: fatal error in ngspice", 0) == 0)
            want_fatal = udevice_exit;
        else
            want_err.push_back(l);
    }
    expect_same_lines(want_err, got_err, "stderr");
    EXPECT_EQ(want_fatal, result.fatal);
    if (want_fatal) EXPECT_EQ(exp.exit_status, result.exit_status);
}

INSTANTIATE_TEST_SUITE_P(Decks, UdevicesDeck, ::testing::ValuesIn(deck_cases()),
                         [](const ::testing::TestParamInfo<DeckCase>& info) {
                             std::string n = info.param.name;
                             for (char& ch : n)
                                 if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
                             return n;
                         });

}  // namespace
