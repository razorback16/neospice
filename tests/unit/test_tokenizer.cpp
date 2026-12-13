#include <gtest/gtest.h>
#include "parser/tokenizer.hpp"
#include "parser/model_cards.hpp"
#include "parser/netlist_parser.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <unistd.h>

using namespace neospice;

TEST(Tokenizer, SimpleLine) {
    auto lines = tokenize("R1 net1 0 1k\n");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].tokens.size(), 4u);
    EXPECT_EQ(lines[0].tokens[0], "r1");
    EXPECT_EQ(lines[0].tokens[3], "1k");
}

TEST(Tokenizer, NumericSuffixes) {
    EXPECT_DOUBLE_EQ(parse_spice_number("1k"), 1e3);
    EXPECT_DOUBLE_EQ(parse_spice_number("2.2meg"), 2.2e6);
    EXPECT_DOUBLE_EQ(parse_spice_number("100u"), 100e-6);
    EXPECT_DOUBLE_EQ(parse_spice_number("47n"), 47e-9);
    EXPECT_DOUBLE_EQ(parse_spice_number("10p"), 10e-12);
    EXPECT_DOUBLE_EQ(parse_spice_number("1f"), 1e-15);
    EXPECT_DOUBLE_EQ(parse_spice_number("1e-3"), 1e-3);
    EXPECT_DOUBLE_EQ(parse_spice_number("3.3"), 33.0 * std::pow(10.0, -1.0));
    EXPECT_DOUBLE_EQ(parse_spice_number("115.8"), 1158.0 * std::pow(10.0, -1.0));
}

// Found by fuzzing: a huge exponent overflowed the int accumulator.
TEST(Tokenizer, HugeExponentSaturates) {
    EXPECT_TRUE(std::isinf(parse_spice_number("1e99999999999")));
    EXPECT_EQ(parse_spice_number("1e-99999999999"), 0.0);
    EXPECT_DOUBLE_EQ(parse_spice_number("2.5e300"), 2.5e300);
}

TEST(Tokenizer, LineContinuation) {
    auto lines = tokenize("R1 net1\n+ 0 1k\n");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].tokens.size(), 4u);
}

// SPICE allows leading whitespace before the '+' continuation marker; vendor
// libraries frequently indent continuation lines. The tokenizer must look past
// the indentation, not at raw_line[0].
TEST(Tokenizer, IndentedLineContinuation) {
    auto lines = tokenize("R1 net1\n        + 0 1k\n");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].tokens.size(), 4u);
}

// Leading whitespace before a '*' comment must also be recognised.
TEST(Tokenizer, IndentedComment) {
    auto lines = tokenize("    * indented comment\nR1 net1 0 1k\n");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].tokens.size(), 4u);
}

// A .control ... .endc block is an ngspice script, never circuit elements:
// "let out 0 1" must not become an inductor.
// ngspice 47 runs a .control block in batch mode; neospice refuses it.
TEST(Tokenizer, ControlBlockIsRefused) {
    EXPECT_THROW(tokenize("title\nR1 in out 1k\n  .CONTROL\nlet out 0 1\n+ 2\nrun\n.endc\nR2 out 0 1k\n"),
                 UnsupportedInputError);
    // A card that only starts with the letters (.controlled) is not a block.
    EXPECT_NO_THROW(tokenize("title\nR1 in out 1k\n.controlled\n"));
}

TEST(Tokenizer, Comments) {
    auto lines = tokenize("* This is a comment\nR1 net1 0 1k\n");
    ASSERT_EQ(lines.size(), 1u);
}

TEST(Tokenizer, InlineCommentSemicolon) {
    // ';' is an inline comment anywhere on the line (ngspice, all modes).
    auto lines = tokenize("R1 net1 0 1k ; this is inline\n");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].tokens.size(), 4u);
}

TEST(Tokenizer, DollarLineStartComment) {
    // Under ngbehavior=psa (the mode the comparison harness runs, and the one
    // neospice targets), '$' begins a comment ONLY when it is the first token
    // of the line. A mid-line / trailing space-separated '$' is a valid
    // identifier char (PSpice auto-named nodes like "$N_0002") and is NOT a
    // comment — ngspice-psa errors on a bare trailing "$" rather than stripping
    // it. So the trailing tokens must survive.
    const TokenizeOptions ps{.ps_mode = true};
    auto c = tokenize("$ this whole line is a comment\nR1 a b 1k\n", ps);
    ASSERT_EQ(c.size(), 1u);
    EXPECT_EQ(c[0].tokens[0], "r1");

    auto node = tokenize("* t\nR1 a $N_0002 1k\n", ps);
    ASSERT_EQ(node.size(), 1u);
    EXPECT_EQ(node[0].tokens.size(), 4u);
    EXPECT_EQ(node[0].tokens[2], "$n_0002");
}

// ---------------------------------------------------------------------------
// End-of-line comments and continuation lines as ngspice 47 reads them:
// readline() drops leading blanks (inpcom.c:2304-2341), then
// inp_stripcomments_line (inpcom.c:3581-3678) strips end-of-line comments of
// each physical line, inp_stitch_continuation_lines (inpcom.c:674-753) joins
// the '+' lines, skipping lines that begin with '#', '$' or '*', and
// inp_check_syntax (inpcom.c:9063-9091) turns a joined card that begins with
// ';' or one of "=[]?()&%$\"!:,\f" into a comment. Every expectation below
// was checked with the ngspice 47 CLI (`listing physical` on the card inside
// an unused .subckt), in the default mode and with -D ngbehavior=ps / psa.
// ---------------------------------------------------------------------------
namespace {
const TokenizeOptions kDefaultMode{};
const TokenizeOptions kPsMode{.ps_mode = true};

std::vector<std::vector<std::string>> cards(const std::string& body,
                                            const TokenizeOptions& options) {
    std::vector<std::vector<std::string>> out;
    for (auto& line : tokenize("title\n" + body + "\n.end\n", options))
        out.push_back(line.tokens);
    return out;
}

using Cards = std::vector<std::vector<std::string>>;
} // namespace

// The real case: Models/uncategorized/spice_complete/dig195.lib:38 continues
// a U card with "+ $D_HI ...". In ps mode the '$' is an ordinary character,
// so the line is kept (tests/circuits/mixed_signal/dc/continuation_dhi.cir).
TEST(TokenizerComments, DollarContinuationKeptInPsMode) {
    const std::string u = "U1 NAND(3) DPWR DGND A B\n+ $D_HI Y d0_gate io_std";
    EXPECT_EQ(cards(u, kPsMode),
              (Cards{{"u1", "nand(3)", "dpwr", "dgnd", "a", "b", "$d_hi", "y", "d0_gate",
                      "io_std"}}));
    EXPECT_EQ(cards("r1 1 0\n+$glued5 tc1=0", kPsMode),
              (Cards{{"r1", "1", "0", "$glued5", "tc1=0"}}));
    EXPECT_EQ(cards("r1 1 0\n+ $ cont dollar\n+ 1k", kPsMode),
              (Cards{{"r1", "1", "0", "$", "cont", "dollar", "1k"}}));
}

// Outside ps mode a '$' after a blank on the '+' line starts a comment; the
// line keeps only its '+'. A '$' right after the '+' does not.
TEST(TokenizerComments, DollarContinuationInDefaultMode) {
    EXPECT_EQ(cards("U1 NAND(3) DPWR DGND A B\n+ $D_HI Y d0_gate io_std", kDefaultMode),
              (Cards{{"u1", "nand(3)", "dpwr", "dgnd", "a", "b"}}));
    EXPECT_EQ(cards("r1 1 0\n+ $ cont dollar\n+ 1k", kDefaultMode),
              (Cards{{"r1", "1", "0", "1k"}}));
    EXPECT_EQ(cards("r1 1 0\n+$glued5 tc1=0", kDefaultMode),
              (Cards{{"r1", "1", "0", "$glued5", "tc1=0"}}));
}

// After white space, a tab or ',' on an element line: a comment outside ps
// mode (with the blanks before it), text in ps mode. Inside a token it is
// never a comment.
TEST(TokenizerComments, DollarOnElementLine) {
    EXPECT_EQ(cards("r1 1 0 1k $ trailing comment", kDefaultMode), (Cards{{"r1", "1", "0", "1k"}}));
    EXPECT_EQ(cards("r1 1 0 1k\t$tab", kDefaultMode), (Cards{{"r1", "1", "0", "1k"}}));
    EXPECT_EQ(cards("r1 1 0 1k,$comma", kDefaultMode), (Cards{{"r1", "1", "0", "1k,"}}));
    EXPECT_EQ(cards("r1 1 0 1k $", kDefaultMode), (Cards{{"r1", "1", "0", "1k"}}));

    EXPECT_EQ(cards("r1 1 0 1k $ trailing comment", kPsMode),
              (Cards{{"r1", "1", "0", "1k", "$", "trailing", "comment"}}));
    EXPECT_EQ(cards("r1 1 0 1k\t$tab", kPsMode), (Cards{{"r1", "1", "0", "1k", "$tab"}}));
    EXPECT_EQ(cards("r1 1 0 1k,$comma", kPsMode), (Cards{{"r1", "1", "0", "1k,$comma"}}));

    for (const auto& mode : {kDefaultMode, kPsMode}) {
        EXPECT_EQ(cards("r1 1 0 1k$glued", mode), (Cards{{"r1", "1", "0", "1k$glued"}}));
        EXPECT_EQ(cards("r1 1 0 1k ($x)", mode), (Cards{{"r1", "1", "0", "1k", "($x)"}}));
    }
}

// .model and .param lines follow the same rule; there is no special case.
TEST(TokenizerComments, DollarOnModelAndParamLines) {
    const std::string model = ".model dm d is=1e-14 $ model comment\n+ n=1.5 $ more";
    EXPECT_EQ(cards(model, kDefaultMode), (Cards{{".model", "dm", "d", "is=1e-14", "n=1.5"}}));
    EXPECT_EQ(cards(model, kPsMode),
              (Cards{{".model", "dm", "d", "is=1e-14", "$", "model", "comment", "n=1.5", "$",
                      "more"}}));
    EXPECT_EQ(cards(".param p3=3 $ param comment", kDefaultMode), (Cards{{".param", "p3=3"}}));
    EXPECT_EQ(cards(".param p3=3 $ param comment", kPsMode),
              (Cards{{".param", "p3=3", "$", "param", "comment"}}));
}

// Braces do not protect a '$' (outside ps mode) or a ';'; quotes protect both.
TEST(TokenizerComments, BracesAndQuotes) {
    EXPECT_EQ(cards("r1 1 0 {1k $ inbrace}", kDefaultMode), (Cards{{"r1", "1", "0", "{1k"}}));
    EXPECT_EQ(cards("r1 1 0 {1k $ inbrace}", kPsMode),
              (Cards{{"r1", "1", "0", "{1k $ inbrace}"}}));
    for (const auto& mode : {kDefaultMode, kPsMode}) {
        EXPECT_EQ(cards("r1 1 0 {1k;x}", mode), (Cards{{"r1", "1", "0", "{1k"}}));
        EXPECT_EQ(cards(".param p1='1 $ inquote'", mode), (Cards{{".param", "p1={1 $ inquote}"}}));
        EXPECT_EQ(cards(".param p1='1 ; inquote'", mode), (Cards{{".param", "p1={1 ; inquote}"}}));
        // The scan never looks for ';' at the character right after a closing
        // quote (inpcom.c:3603-3623), so this ';' stays.
        EXPECT_EQ(cards(".param p2='2';afterquote", mode), (Cards{{".param", "p2={2};afterquote"}}));
    }
}

// ';' and "//" start a comment in every mode, also inside a token.
TEST(TokenizerComments, SemicolonAndDoubleSlash) {
    for (const auto& mode : {kDefaultMode, kPsMode}) {
        EXPECT_EQ(cards("r1 1 0 1k;semi", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0 1k ;semi", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0\n+ ;semi\n+ 1k", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0 1k // slashes", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0 1k//slashes", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards(".ends*////////", mode), (Cards{{".ends*"}}));
        EXPECT_EQ(cards("// only a comment\nr1 1 0 1k", mode), (Cards{{"r1", "1", "0", "1k"}}));
    }
}

// A line that begins with '$', '#' or '*' (after leading blanks) is a comment
// that does not end the card before it: a later '+' line still continues it.
TEST(TokenizerComments, CommentLinesInsideContinuation) {
    for (const auto& mode : {kDefaultMode, kPsMode}) {
        EXPECT_EQ(cards("r1 1 0\n$ col0 dollar\n+ 1k", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0\n  $ indented dollar\n+ 1k", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0\n#hash line\n+ 1k", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0\n  #hash ind\n+ 1k", mode), (Cards{{"r1", "1", "0", "1k"}}));
        EXPECT_EQ(cards("r1 1 0\n* star\n+ 1k", mode), (Cards{{"r1", "1", "0", "1k"}}));
        // '#' inside a line is text.
        EXPECT_EQ(cards("r1 1 0 1k #hash", mode), (Cards{{"r1", "1", "0", "1k", "#hash"}}));
    }
}

// A line that begins with ';' is a card of its own: it ends the card before
// it, takes the '+' lines that follow, and is then a comment.
TEST(TokenizerComments, SemicolonLineTakesContinuation) {
    for (const auto& mode : {kDefaultMode, kPsMode}) {
        EXPECT_EQ(cards("r1 1 0\n;semi line\n+ 1k\nr2 1 0 2k", mode),
                  (Cards{{"r1", "1", "0"}, {"r2", "1", "0", "2k"}}));
        EXPECT_EQ(cards("r1 1 0\n  ;semi indented\n+ 1k\nr2 1 0 2k", mode),
                  (Cards{{"r1", "1", "0"}, {"r2", "1", "0", "2k"}}));
        EXPECT_EQ(cards("r1 1 0\n(0,0) (1,1)\n+ 1k\nr2 1 0 2k", mode),
                  (Cards{{"r1", "1", "0"}, {"r2", "1", "0", "2k"}}));
    }
}

// ---------------------------------------------------------------------------
// File of origin: resolve_includes() writes the path after kLibraryTextBegin.
// ---------------------------------------------------------------------------
TEST(TokenizerSourceFile, NestedInclusions) {
    const std::string b = kLibraryTextBegin;
    const std::string e = kLibraryTextEnd;
    const std::string text = "title\nr0 1 0 1k\n" + b + " /lib/a.lib\nra 1 0 1k\n" + b +
                             " /lib/b.lib\nrb 1 0\n" + e + "\n+ 2k\nrc 1 0 1k\n" + e +
                             "\nrd 1 0 1k\n" + b + " /lib/a.lib\nre 1 0 1k\n" + e + "\n.end\n";
    std::vector<SourceFile> files;
    auto lines = tokenize(text, {}, &files);
    ASSERT_EQ(files.size(), 4u);
    EXPECT_EQ(files[0].path, "");
    EXPECT_EQ(files[0].parent, -1);
    EXPECT_EQ(files[1].path, "/lib/a.lib");
    EXPECT_EQ(files[1].parent, 0);
    EXPECT_EQ(files[2].path, "/lib/b.lib");
    EXPECT_EQ(files[2].parent, 1);
    EXPECT_EQ(files[3].path, "/lib/a.lib");
    EXPECT_EQ(files[3].parent, 0);

    ASSERT_EQ(lines.size(), 6u);
    const std::vector<std::pair<std::string, int>> want = {
        {"r0", 0}, {"ra", 1}, {"rb", 2}, {"rc", 1}, {"rd", 0}, {"re", 3}};
    for (std::size_t i = 0; i < want.size(); ++i) {
        EXPECT_EQ(lines[i].tokens[0], want[i].first);
        EXPECT_EQ(lines[i].source_file, want[i].second) << want[i].first;
        EXPECT_EQ(lines[i].library_text, want[i].second != 0) << want[i].first;
    }
    // A continuation line in the including file still joins the card that
    // the included file ended with (ngspice 47 stitches after the include).
    EXPECT_EQ(lines[2].tokens, (std::vector<std::string>{"rb", "1", "0", "2k"}));

    // A begin line without a path still opens a file.
    std::vector<SourceFile> bare;
    auto plain = tokenize("title\n" + b + "\nr1 1 0 1k\n" + e + "\n", {}, &bare);
    ASSERT_EQ(bare.size(), 2u);
    EXPECT_EQ(bare[1].path, "");
    ASSERT_EQ(plain.size(), 1u);
    EXPECT_EQ(plain[0].source_file, 1);
}

TEST(Tokenizer, DotCommand) {
    auto lines = tokenize(".tran 1u 1m\n");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].tokens[0], ".tran");
}

TEST(Tokenizer, TitleLine) {
    auto lines = tokenize("My Circuit\nR1 a b 1k\n.end\n");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].tokens[0], "r1");
}

TEST(Tokenizer, CaseInsensitive) {
    auto lines = tokenize("r1 NET1 GND 1K\n");
    ASSERT_EQ(lines.size(), 1u);
}

// The include resolution of a file parse records the canonical path of every
// inclusion, and the cards keep library_text as before.
TEST(TokenizerSourceFile, PrepareFileRecordsInclusions) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() /
                         ("neospice_tok_src_" + std::to_string(::getpid()));
    fs::create_directories(dir / "lib");
    auto write = [](const fs::path& p, const std::string& text) { std::ofstream(p) << text; };
    write(dir / "lib" / "inner.inc", "rinner 1 0 3k\n");
    write(dir / "lib" / "outer.lib",
          "* outer\n.lib typ\nrouter 1 0 2k\n.include inner.inc\n.endl typ\n");
    write(dir / "deck.cir", "title\nv1 1 0 1\n.lib lib/outer.lib typ\nrtop 1 0 1k\n.op\n.end\n");

    NetlistParser parser;
    const auto prepared = parser.prepare_file((dir / "deck.cir").string());
    const std::string outer = fs::canonical(dir / "lib" / "outer.lib").string();
    const std::string inner = fs::canonical(dir / "lib" / "inner.inc").string();
    ASSERT_EQ(prepared.source_files.size(), 3u);
    EXPECT_EQ(prepared.source_files[1].path, outer);
    EXPECT_EQ(prepared.source_files[1].parent, 0);
    EXPECT_EQ(prepared.source_files[2].path, inner);
    EXPECT_EQ(prepared.source_files[2].parent, 1);

    std::map<std::string, std::pair<int, bool>> seen;
    for (const auto& line : prepared.lines)
        seen[line.tokens[0]] = {line.source_file, line.library_text};
    EXPECT_EQ(seen.at("v1"), std::make_pair(0, false));
    EXPECT_EQ(seen.at("router"), std::make_pair(1, true));
    EXPECT_EQ(seen.at("rinner"), std::make_pair(2, true));
    EXPECT_EQ(seen.at("rtop"), std::make_pair(0, false));
    EXPECT_EQ(prepared.title, "title");
    fs::remove_all(dir);
}

// tests/circuits/mixed_signal/dc/continuation_dhi.cir under -D ngbehavior=psa
// (ps mode forced): the U card keeps the continuation line that begins with
// $D_HI, as in ngspice 47.
TEST(TokenizerComments, ContinuationDhiFixtureInPsMode) {
    NetlistParser parser;
    parser.set_force_pspice_compat(true);
    parser.set_force_ps_mode(true);
    const auto prepared =
        parser.prepare_file(std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/dc/continuation_dhi.cir");
    // The U card is translated (psa): the `$d_hi` token from the
    // continuation line reaches the translated card, as in ngspice 47
    // ("au1 [ a b $d_hi ] y d_au1_nand"). The translate stage keeps it
    // literally; the plain-gate correction then connects it to the high
    // helper in the cards that go on (udevices_dhi_correction.hpp).
    const auto& translated = prepared.udevice_stage.translated;
    ASSERT_EQ(translated.size(), 1u);
    ASSERT_GE(translated[0].lines.size(), 2u);
    EXPECT_EQ(translated[0].lines[1].tokens,
              (std::vector<std::string>{"au1", "[", "a", "b", "$d_hi", "]", "y", "d_au1_nand"}));
    const auto& body = prepared.subcircuit_defs.at("test").body;
    ASSERT_FALSE(body.empty());
    EXPECT_EQ(body[0].tokens, (std::vector<std::string>{"au1", "[", "a", "b", "hilo_drive___1", "]",
                                                        "y", "d_au1_nand"}));
}

// ngspice 47 INPfindLev (inpfindl.c) rounds LEVEL with (int)(x + 0.5) and
// replaces a level below 0 or above 99 with 1. Found by fuzzing: LEVEL=1e12
// was cast to int (undefined behavior); it is now range-checked first.
TEST(ModelCards, OutOfRangeLevelIsLevelOne) {
    EXPECT_EQ(model_level_value(49.0), 49);
    EXPECT_EQ(model_level_value(2.6), 3);
    EXPECT_EQ(model_level_value(2.4), 2);
    EXPECT_EQ(model_level_value(-1.0), 0);
    EXPECT_EQ(model_level_value(99.4), 99);
    EXPECT_EQ(model_level_value(99.5), 1);
    EXPECT_EQ(model_level_value(150.0), 1);
    EXPECT_EQ(model_level_value(1e12), 1);
    EXPECT_EQ(model_level_value(-1e12), 1);
    EXPECT_EQ(model_level_value(std::nan("")), 1);
}

// ngspice 47 inp_casefix (inpcom.c:3476-3535).
TEST(InpCasefix, NonPrintableCharacters) {
    std::string s = "r1 a\x7f" "b 0 1K";
    inp_casefix(s);
    EXPECT_EQ(s, "r1 a_b 0 1k");
    s = "r1 \"A\x7f\" 0 1";  // quoted text is skipped, the quotes become blanks
    inp_casefix(s);
    EXPECT_EQ(s, "r1  A\x7f  0 1");
    s = "r1 \"A\x7f\" 0 1";
    inp_casefix(s, false);
    EXPECT_EQ(s, "r1 \"A\x7f\" 0 1");
    s = "x1 a\x01 \"B\x02\" sub";  // keepquotes: no quoted string
    inp_casefix(s);
    EXPECT_EQ(s, "x1 a_ \"b_\" sub");
    s = ".model m d_state(state_file=\"Q\x7f.TXT\" A=\x7f)";
    inp_casefix(s);
    EXPECT_EQ(s, ".model m d_state(state_file=\"Q\x7f.TXT\" a=_)");
    s = "\xc2\xb5" "x 1";
    inp_casefix(s);
    EXPECT_EQ(s, "__x 1");
    s = "\x1a";
    inp_casefix(s);
    EXPECT_EQ(s, "*");
    s = "\x1a 1 2";
    inp_casefix(s);
    EXPECT_EQ(s, "* 1 2");
    s = "\x1a" "a 1 2";
    inp_casefix(s);
    EXPECT_EQ(s, "_a 1 2");
}

// inp_spsource (inp.c:813-817) casefixes every card but .plot and .print and
// drops a card that became a comment.
TEST(InpCasefix, Cards) {
    std::vector<TokenizedLine> lines(4);
    lines[0].tokens = {"r1", "a\x7f", "0", "1"};
    lines[1].tokens = {"\x1a"};
    lines[2].tokens = {".print", "v(a\x7f)"};
    lines[3].tokens = {"x1", "\"n\x7f", "m\"", "sub"};
    casefix_cards(lines);
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0].tokens, (std::vector<std::string>{"r1", "a_", "0", "1"}));
    EXPECT_EQ(lines[1].tokens, (std::vector<std::string>{".print", "v(a\x7f)"}));
    EXPECT_EQ(lines[2].tokens, (std::vector<std::string>{"x1", "\"n_", "m\"", "sub"}));
}

// ngspice 47 utf8_check (inpcom.c:9686-9747).
TEST(Utf8Check, MalformedSequencesAndMicro) {
    auto bad = [](std::string s) {
        std::size_t to = s.size();
        return utf8_check(s, 0, to);
    };
    EXPECT_EQ(bad("c1 1 2 1\xce\xb5"), std::string::npos);  // epsilon: valid
    EXPECT_EQ(bad("x \xb1" "5"), 2u);                          // Latin-1 plus-minus
    EXPECT_EQ(bad("\xc0\x80"), 0u);                             // overlong
    EXPECT_EQ(bad("a\xed\xa0\x80"), 1u);                        // surrogate
    EXPECT_EQ(bad("a\xef\xbf\xbe"), 1u);                        // U+FFFE
    EXPECT_EQ(bad("a\xf4\x90\x80\x80"), 1u);                    // above U+10FFFF
    EXPECT_EQ(bad("a\xe2\x82"), 1u);                            // truncated
    std::string s = "c1 1 2 1\xb5" " 2\xc2\xb5" "f";
    std::size_t to = s.size();
    EXPECT_EQ(utf8_check(s, 0, to), std::string::npos);
    EXPECT_EQ(s, "c1 1 2 1u 2uf");
    EXPECT_EQ(to, s.size());
}

// utf8_syntax_check (inpcom.c:9749-9771) on inp_read's cards: comments and
// end-of-line comments are not checked, '+' lines belong to their card, and
// the message names the card's first line and the rest of the card.
TEST(Utf8Check, DeckCards) {
    Utf8SyntaxCheck check(true);
    std::string lines[] = {"* comment \xb1", "R1 a b 1 ; note \xb1", "C1 a 0 1\xc2\xb5",
                           "X1 A \xb1" "5   B", "+ SUB  ", "R2 a 0 1"};
    int n = 0;
    for (auto& l : lines) check.line(l, ++n, "lib.lib");
    check.flush();
    EXPECT_EQ(lines[2], "C1 a 0 1u");
    ASSERT_TRUE(check.failed());
    EXPECT_EQ(check.message(),
              "Error: UTF-8 syntax error in input deck,\n    line 4 at token/word \xb1" "5   b  sub\n"
              "    input file lib.lib\n");
}

// inp_readall runs the UTF-8 check on the deck inp_read returns: a bad byte in
// an included file stops the run with exit status 1 and 47's message (the
// line of the card in its own file, the path as opened); the title is not
// checked; a micro sign reads as 'u'. An include file that cannot be read
// stops inp_read first, so the UTF-8 error is not raised then.
TEST(Utf8Check, FileParse) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() /
                         ("neospice_utf8_" + std::to_string(::getpid()));
    fs::create_directories(dir);
    auto write = [](const fs::path& p, const std::string& text) { std::ofstream(p) << text; };
    write(dir / "bad.lib", "* lib\n.subckt s\xb1 1\nr1 1 0 1k\n.ends\n");
    write(dir / "deck.cir", "title \xb1\nv1 1 0 1\n.include " + (dir / "bad.lib").string() +
                                "\nr2 1 0 1k\n.op\n.end\n");
    write(dir / "micro.cir", "title \xb1\nv1 1 0 1\nr2 1 0 2\xb5\n.op\n.end\n");
    write(dir / "missing.cir", "title\nv1 1 0 1\n.include " + (dir / "nope.lib").string() +
                                   "\n.include " + (dir / "bad.lib").string() + "\nr2 1 0 1k\n.op\n.end\n");
    {
        NetlistParser parser;
        testing::internal::CaptureStderr();
        try {
            (void)parser.prepare_file((dir / "deck.cir").string());
            ADD_FAILURE() << "no UTF-8 error";
        } catch (const ControlledExitError& e) {
            EXPECT_EQ(e.status(), 1);
        }
        const std::string err = testing::internal::GetCapturedStderr();
        EXPECT_EQ(err, "Error: UTF-8 syntax error in input deck,\n    line 2 at token/word \xb1 1\n"
                       "    input file " + (dir / "bad.lib").string() +
                       "\n\nERROR: fatal error in ngspice, exit(1)\n");
    }
    {
        NetlistParser parser;
        const auto prepared = parser.prepare_file((dir / "micro.cir").string());
        bool found = false;
        for (const auto& l : prepared.lines)
            if (l.tokens[0] == "r2") {
                found = true;
                EXPECT_EQ(l.tokens[3], "2u");
            }
        EXPECT_TRUE(found);
    }
    {
        NetlistParser parser;
        try {
            (void)parser.prepare_file((dir / "missing.cir").string());
        } catch (const ControlledExitError&) {
            ADD_FAILURE() << "UTF-8 error raised although an include file is missing";
        } catch (const std::exception&) {
        }
    }
    fs::remove_all(dir);
}

TEST(Utf8Check, ReadErrorComesFirst) {
    Utf8SyntaxCheck check(true);
    std::string line = "x1 a \xb1 b";
    check.line(line, 3, "f.lib");
    check.flush();
    EXPECT_TRUE(check.failed());
    check.read_error();
    EXPECT_FALSE(check.failed());
}

// ngspice 47 inp_read (inpcom.c:1460-1470): in ps (or lt) mode a card whose
// text starts with .lib is read as .inc, with the first token after the
// first word as the file; elsewhere a one-word .lib is a section delimiter.
namespace {
namespace fs = std::filesystem;
fs::path write_lib_as_inc_deck(const char* tag, const std::string& lib_cards) {
    const fs::path dir = fs::temp_directory_path() / (std::string("neospice_lib_as_inc_") + tag);
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "res.lib") << "R1 a b 1k\n";
    std::ofstream(dir / "main.cir") << "title\nV1 a 0 1\nRL b 0 1k\n" << lib_cards << ".op\n.end\n";
    return dir;
}
size_t device_count(const std::string& path, bool ps) {
    NetlistParser parser;
    if (ps) {
        parser.set_force_pspice_compat(true);
        parser.set_force_ps_mode(true);
    }
    return parser.parse_file(path).devices().size();
}
}  // namespace

TEST(LibAsInc, OneWordLibIsIncludeInPsMode) {
    const auto dir = write_lib_as_inc_deck("one", ".lib res.lib\n");
    EXPECT_EQ(device_count((dir / "main.cir").string(), true), 3u);
    EXPECT_EQ(device_count((dir / "main.cir").string(), false), 2u);
    fs::remove_all(dir);
}

TEST(LibAsInc, TwoWordLibAndCaseAndQuotesInPsMode) {
    const auto dir = write_lib_as_inc_deck("two", ".LIB \"res.lib\" sect\n");
    EXPECT_EQ(device_count((dir / "main.cir").string(), true), 3u);
    fs::remove_all(dir);
}

TEST(LibAsInc, MissingFileIsAnErrorInPsModeOnly) {
    const auto dir = write_lib_as_inc_deck("missing", ".lib nothere.dio\n");
    EXPECT_THROW(device_count((dir / "main.cir").string(), true), std::exception);
    EXPECT_EQ(device_count((dir / "main.cir").string(), false), 2u);
    fs::remove_all(dir);
}
