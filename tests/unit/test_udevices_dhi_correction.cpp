// The plain-gate `$d_hi` correction (src/parser/udevices_dhi_correction.hpp,
// design section 4.6). The three evidence decks of
// docs/evidence/mixed-signal/d_hi-defect.md: the translate stage keeps
// ngspice 47's text, and only the plain-gate deck is corrected, by connecting
// its `$d_hi` input to the high helper that compound gates use.

#include <gtest/gtest.h>

#include "parser/netlist_parser.hpp"
#include "parser/udevices_dhi_correction.hpp"

#include <algorithm>
#include <filesystem>

namespace {

namespace fs = std::filesystem;
namespace ud = neospice::udevices;
using neospice::NetlistParser;
using neospice::PreparedNetlist;
using neospice::TokenizedLine;
using Tokens = std::vector<std::string>;

const fs::path kDc = fs::path(TEST_CIRCUITS_DIR) / "mixed_signal" / "dc";

PreparedNetlist prepare_psa(const std::string& deck) {
    NetlistParser parser;
    parser.set_force_pspice_compat(true);
    parser.set_force_ps_mode(true);
    parser.set_force_a_mode(true);
    testing::internal::CaptureStdout();
    PreparedNetlist p = parser.prepare_file((kDc / (deck + ".cir")).string());
    testing::internal::GetCapturedStdout();
    return p;
}

const TokenizedLine* card(const std::vector<TokenizedLine>& body, const std::string& name) {
    auto it = std::find_if(body.begin(), body.end(), [&](const TokenizedLine& l) {
        return !l.tokens.empty() && l.tokens[0] == name;
    });
    return it == body.end() ? nullptr : &*it;
}

std::size_t count_cards(const std::vector<TokenizedLine>& body, const Tokens& tokens) {
    return static_cast<std::size_t>(std::count_if(
        body.begin(), body.end(), [&](const TokenizedLine& l) { return l.tokens == tokens; }));
}

// The helper cards of replacement_udevice_cards (udevices.c:828-849).
const std::vector<Tokens> kHelpers = {
    {".subckt", "hilo_dollar___lo", "drive___0"},
    {"a1", "0", "drive___0", "dbuf1"},
    {".ends", "hilo_dollar___lo"},
    {".subckt", "hilo_dollar___hi", "drive___1"},
    {"a2", "0", "drive___1", "dinv1"},
    {".ends", "hilo_dollar___hi"},
    {"x8100000", "hilo_drive___1", "hilo_dollar___hi"},
    {"x8100001", "hilo_drive___0", "hilo_dollar___lo"},
};

// The body of translated subcircuit `name` as it goes on to expansion:
// pass 0's definition of it.
std::vector<TokenizedLine> corrected_body(const PreparedNetlist& p, const std::string& name) {
    // Without the `.param temp`/`.param vt` lines that pspice_compat adds
    // after every .subckt line once the translator has run
    // (inpcompat.c:725-751; add_pspice_predefined_params).
    std::vector<TokenizedLine> body;
    for (const auto& l : p.subcircuit_defs.at(name).body)
        if (l.tokens.empty() || l.tokens[0] != ".param") body.push_back(l);
    return body;
}

TEST(DhiCorrection, PlainNand3IsConnectedToTheHighHelper) {
    const auto p = prepare_psa("dhi_plain_nand3");
    const auto& rec = p.udevice_stage;
    // The translate stage is ngspice 47's text.
    ASSERT_EQ(rec.translated.size(), 1u);
    EXPECT_EQ(rec.translated[0].lines[1].tokens,
              (Tokens{"au1", "[", "a", "b", "$d_hi", "]", "y", "d_au1_nand"}));
    EXPECT_EQ(rec.translated[0].lines.size(), 4u);  // header, card, model, .ends
    // The corrected card and the helpers go on to expansion.
    const auto body = corrected_body(p, "test");
    const TokenizedLine* au1 = card(body, "au1");
    ASSERT_NE(au1, nullptr);
    EXPECT_EQ(au1->tokens, (Tokens{"au1", "[", "a", "b", "hilo_drive___1", "]", "y", "d_au1_nand"}));
    EXPECT_EQ(count_cards(body, {"x8100000", "hilo_drive___1", "hilo_dollar___hi"}), 1u);
    EXPECT_EQ(count_cards(body, {"x8100001", "hilo_drive___0", "hilo_dollar___lo"}), 1u);
    // The record.
    ASSERT_EQ(rec.dhi_corrections.size(), 1u);
    const auto& c = rec.dhi_corrections[0];
    EXPECT_EQ(c.subckt, "test");
    EXPECT_EQ(c.instance, "u1");
    EXPECT_EQ(c.type, "nand");
    EXPECT_EQ(c.cards, (Tokens{"au1"}));
    EXPECT_EQ(c.inputs, 1);
    EXPECT_TRUE(c.helpers_added);
    // New cards take the .subckt line's line number and source file.
    for (const auto& l : body) {
        EXPECT_EQ(l.line_number, rec.translated[0].lines[0].line_number);
        EXPECT_EQ(l.source_file, rec.translated[0].lines[0].source_file);
    }
}

TEST(DhiCorrection, TiedNand3IsNotChanged) {
    const auto p = prepare_psa("dhi_tied_nand3");
    EXPECT_TRUE(p.udevice_stage.dhi_corrections.empty());
    const auto body = corrected_body(p, "test");
    const TokenizedLine* au1 = card(body, "au1");
    ASSERT_NE(au1, nullptr);
    EXPECT_EQ(au1->tokens, (Tokens{"au1", "[", "a", "b", "a", "]", "y", "d_au1_nand"}));
    EXPECT_EQ(count_cards(body, {"x8100000", "hilo_drive___1", "hilo_dollar___hi"}), 0u);
}

TEST(DhiCorrection, RepeatedProductAoiIsNotChanged) {
    // The compound path already treats $d_hi as 1: neutral inputs are
    // removed, so no card carries $d_hi.
    const auto p = prepare_psa("dhi_aoi_repeated");
    EXPECT_TRUE(p.udevice_stage.dhi_corrections.empty());
    const auto& t = p.udevice_stage.translated.at(0).lines;
    const auto body = corrected_body(p, "test");
    ASSERT_EQ(body.size() + 2, t.size());
    for (std::size_t i = 0; i < body.size(); ++i) EXPECT_EQ(body[i].tokens, t[i + 1].tokens);
}

TEST(DhiCorrection, GateArrayInputIsCorrected) {
    const auto p = prepare_psa("dhi_array_nanda");
    ASSERT_EQ(p.udevice_stage.dhi_corrections.size(), 1u);
    EXPECT_EQ(p.udevice_stage.dhi_corrections[0].cards, (Tokens{"au1_1"}));
    const auto body = corrected_body(p, "test");
    EXPECT_EQ(card(body, "au1_0")->tokens, (Tokens{"au1_0", "[", "a", "b", "]", "y", "d_au1_nanda"}));
    EXPECT_EQ(card(body, "au1_1")->tokens,
              (Tokens{"au1_1", "[", "hilo_drive___1", "b", "]", "z", "d_au1_nanda"}));
}

TEST(DhiCorrection, DloIsLeftAsNgspice47Writes) {
    const auto p = prepare_psa("dlo_plain_nand3");
    EXPECT_TRUE(p.udevice_stage.dhi_corrections.empty());
    const auto body = corrected_body(p, "test");
    const TokenizedLine* au1 = card(body, "au1");
    ASSERT_NE(au1, nullptr);
    EXPECT_NE(std::find(au1->tokens.begin(), au1->tokens.end(), "$d_lo"), au1->tokens.end());
}

// Direct cases: helpers already present (a compound gate in the same
// subcircuit), a tristate enable, an untranslated instance.
TEST(DhiCorrection, ExistingHelpersAreReusedAndEnableIsKept) {
    auto line = [](std::initializer_list<const char*> t) {
        TokenizedLine l;
        for (const char* s : t) l.tokens.emplace_back(s);
        l.line_number = 7;
        return l;
    };
    std::vector<TokenizedLine> body = {
        line({"au1", "[", "$d_hi", "b", "]", "y", "d_au1_and"}),
        line({"au2", "$d_hi", "$d_hi", "z", "d_au2_buf3"}),  // buf3: input, enable
        line({"au3", "[", "a", "$d_hi", "]", "w", "d_au3_nor"}),
        line({".subckt", "hilo_dollar___hi", "drive___1"}),
        line({"x8100000", "hilo_drive___1", "hilo_dollar___hi"}),
    };
    std::vector<ud::InstanceOutcome> inst(3);
    inst[0].instance = "u1"; inst[0].type = "and"; inst[0].status = ud::InstanceStatus::Translated;
    inst[1].instance = "u2"; inst[1].type = "buf3"; inst[1].status = ud::InstanceStatus::Translated;
    inst[2].instance = "u3"; inst[2].type = "aoi";  inst[2].status = ud::InstanceStatus::Translated;
    const auto c = neospice::correct_plain_gate_dhi("s", body, inst, body[0]);
    ASSERT_EQ(c.size(), 2u);
    EXPECT_FALSE(c[0].helpers_added);
    EXPECT_EQ(body.size(), 5u);  // no second helper set
    EXPECT_EQ(body[0].tokens[2], "hilo_drive___1");
    EXPECT_EQ(body[1].tokens, (Tokens{"au2", "hilo_drive___1", "$d_hi", "z", "d_au2_buf3"}));
    EXPECT_EQ(body[2].tokens[3], "$d_hi");  // not a plain gate
}

TEST(DhiCorrection, HelpersMatchNgspiceText) {
    TokenizedLine h;
    h.tokens = {".subckt", "s", "a", "y"};
    h.line_number = 3;
    h.source_file = 2;
    std::vector<TokenizedLine> body(1);
    body[0].tokens = {"au1", "a", "$d_hi", "y", "d_au1_xor"};  // not vector: tokens[1] only
    body[0].tokens = {"au1", "[", "a", "$d_hi", "]", "y", "d_au1_xor"};
    std::vector<ud::InstanceOutcome> inst(1);
    inst[0].instance = "u1";
    inst[0].type = "xor";
    inst[0].status = ud::InstanceStatus::Translated;
    (void)neospice::correct_plain_gate_dhi("s", body, inst, h);
    ASSERT_EQ(body.size(), 11u);
    std::size_t k = 0;
    for (std::size_t i = 1; i < body.size(); ++i) {
        EXPECT_EQ(body[i].line_number, 3);
        EXPECT_EQ(body[i].source_file, 2);
        if (body[i].tokens[0] == ".model") continue;
        EXPECT_EQ(body[i].tokens, kHelpers.at(k++));
    }
    EXPECT_EQ(k, kHelpers.size());
}

}  // namespace
