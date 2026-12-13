// Tests of the U-device translator's result API: typed options, outcomes per
// subcircuit and instance, the fatal outcome, deck splicing, the I/O
// metadata record, the LOGICEXP/PINDLY hook and the absence of shared state.
// Expected texts are ngspice 47 output (see the decks under
// tests/circuits/mixed_signal/udevices/).

#include <gtest/gtest.h>

#include "udevices_test_support.hpp"
#include "parser/udevices/logicexp.hpp"

#include <filesystem>

namespace {

namespace ud = neospice::udevices;
using namespace udevices_test;

ud::VariableTable psa_vars() {
    ud::VariableTable v;
    v["ngbehavior"] = ud::Variable::string("psa");
    v["ps_ports_and_pins"] = ud::Variable::number(2);
    return v;
}

ud::DeckTranslation translate_text(const std::string& deck,
                                   const ud::VariableTable& vars = psa_vars(),
                                   ud::BehavioralTranslator* hook = nullptr) {
    return ud::translate_deck(psa_cards(deck, true), vars, hook);
}

ud::DeckTranslation translate_file(const std::string& name,
                                   const ud::VariableTable& vars = psa_vars(),
                                   ud::BehavioralTranslator* hook = nullptr) {
    const std::string path =
        std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/udevices/" + name;
    return translate_text(read_text_file(path), vars, hook);
}

const ud::SubcktOutcome* find_subckt(const ud::DeckTranslation& r, const std::string& name) {
    for (const auto& o : r.subckts)
        if (o.name == name) return &o;
    return nullptr;
}

const ud::InstanceOutcome* find_instance(const ud::DeckTranslation& r, const std::string& sub,
                                         const std::string& inst) {
    for (const auto& i : r.instances)
        if (i.subckt == sub && i.instance == inst) return &i;
    return nullptr;
}

TEST(UdevicesOptions, NumericOptionsComeOnlyFromTypedVariables) {
    // cp_getvar(CP_NUM) (frontend/variable.c:720-772).
    ud::VariableTable v;
    v["n"] = ud::Variable::number(3);
    v["r"] = ud::Variable::real_number(2.9);
    v["s"] = ud::Variable::string("1");
    v["b"] = ud::Variable::boolean();
    int out = -7;
    EXPECT_TRUE(ud::get_numeric_variable(v, "n", out));
    EXPECT_EQ(out, 3);
    EXPECT_TRUE(ud::get_numeric_variable(v, "r", out));
    EXPECT_EQ(out, 2);
    out = -7;
    EXPECT_FALSE(ud::get_numeric_variable(v, "s", out));
    EXPECT_FALSE(ud::get_numeric_variable(v, "b", out));
    EXPECT_FALSE(ud::get_numeric_variable(v, "missing", out));
    EXPECT_EQ(out, -7);
}

TEST(UdevicesOptions, DashDStringDoesNotEnableGlobalModels) {
    const char* deck =
        "t\n"
        ".subckt gl a b y1\n"
        "u1 nand(2) dpwr dgnd a b y1 outside_gate io_std\n"
        ".ends gl\n"
        ".model outside_gate ugate (tplhty=10ns tphlty=12ns)\n";
    auto vars = psa_vars();
    vars["ps_global_tmodels"] = ud::Variable::string("1");
    auto r = translate_text(deck, vars);
    EXPECT_EQ(find_instance(r, "gl", "u1")->status, ud::InstanceStatus::TranslatedWithoutTimingModel);
    vars["ps_global_tmodels"] = ud::Variable::number(1);
    r = translate_text(deck, vars);
    EXPECT_EQ(find_instance(r, "gl", "u1")->status, ud::InstanceStatus::Translated);
    // initialize_udevice(NULL) prints the search note (udevices.c:969-973).
    EXPECT_EQ(r.messages.front().text, "NOTE using global models hash table search\n");
}

TEST(UdevicesOutcomes, ReasonsPerSubcircuit) {
    auto vars = psa_vars();
    vars["ps_udevice_msgs"] = ud::Variable::number(2);
    const auto r = translate_file("driver_untranslated.cir", vars);
    ASSERT_EQ(r.subckts.size(), 5u);
    EXPECT_EQ(find_subckt(r, "unsup")->reason, ud::UntranslatedReason::CardNotAccepted);
    EXPECT_EQ(find_subckt(r, "analogcard")->reason, ud::UntranslatedReason::CardNotAccepted);
    EXPECT_EQ(find_subckt(r, "badmodel")->reason, ud::UntranslatedReason::ModelNotAccepted);
    EXPECT_EQ(find_subckt(r, "syntax")->reason, ud::UntranslatedReason::SecondPassFailed);
    EXPECT_EQ(find_subckt(r, "ok")->status, ud::SubcktStatus::Translated);
    for (const char* s : {"unsup", "analogcard", "badmodel", "syntax"}) {
        EXPECT_EQ(find_subckt(r, s)->status, ud::SubcktStatus::Untranslated) << s;
        EXPECT_EQ(find_instance(r, s, "u1")->status, ud::InstanceStatus::Untranslated) << s;
    }
    EXPECT_EQ(find_instance(r, "ok", "u1")->status, ud::InstanceStatus::Translated);
    EXPECT_FALSE(r.fatal);

    // Untranslated cards go on unchanged.
    bool found = false;
    for (const auto& l : r.lines)
        if (l.tokens == std::vector<std::string>{"u2", "ram(2,2)", "dpwr", "dgnd", "a", "b", "y",
                                                 "d0_gate", "io_std"})
            found = true;
    EXPECT_TRUE(found);
}

TEST(UdevicesOutcomes, NameCollisionLeavesSubcircuitUntranslated) {
    const auto r = translate_file("driver_collision.cir");
    EXPECT_EQ(find_subckt(r, "coll")->reason, ud::UntranslatedReason::NameCollision);
    EXPECT_EQ(find_subckt(r, "coll2")->reason, ud::UntranslatedReason::NameCollision);
    EXPECT_TRUE(ud::trans_out_lines(r.messages).empty());
}

TEST(UdevicesOutcomes, TimingModelNotFoundIsPerInstance) {
    const auto r = translate_file("tmodel_missing.cir");
    EXPECT_EQ(find_subckt(r, "tmiss")->status, ud::SubcktStatus::Translated);
    EXPECT_EQ(find_instance(r, "tmiss", "u1")->status,
              ud::InstanceStatus::TranslatedWithoutTimingModel);
    for (const char* i : {"u2", "u3", "u4", "u5"})
        EXPECT_EQ(find_instance(r, "tmiss", i)->status, ud::InstanceStatus::Translated) << i;
    // No .model card is emitted for u1's d_au1_nand.
    for (const auto& b : find_subckt(r, "tmiss")->body_text)
        EXPECT_EQ(b.find(".model d_au1_nand"), std::string::npos) << b;
}

TEST(UdevicesOutcomes, UdeviceExitIsFatal) {
    const auto r = translate_file("driver_exit.cir", [] {
        auto v = psa_vars();
        v["ps_udevice_exit"] = ud::Variable::number(1);
        return v;
    }());
    EXPECT_TRUE(r.fatal);
    EXPECT_EQ(r.exit_status, 1);
    EXPECT_EQ(find_subckt(r, "first")->status, ud::SubcktStatus::Translated);
    EXPECT_EQ(find_subckt(r, "bad")->reason, ud::UntranslatedReason::Fatal);
    EXPECT_EQ(find_subckt(r, "after"), nullptr);  // never reached
    EXPECT_EQ(ud::stream_text(r.messages, ud::Stream::Stderr),
              "ERROR parsing gate\n"
              "ERROR in .subckt bad a b y\n"
              "ERROR U* device syntax error\n"
              "ERROR at line  \"u1 nand(3) dpwr dgnd a b\"\n");
}

TEST(UdevicesOutcomes, PendingTranslatorLeavesLogicexpUntranslated) {
    ud::PendingBehavioralTranslator pending;
    const auto r = translate_file("driver_logicexp.cir", psa_vars(), &pending);
    EXPECT_EQ(find_subckt(r, "lx")->reason, ud::UntranslatedReason::BehavioralNotTranslated);
    EXPECT_EQ(find_subckt(r, "nx")->status, ud::SubcktStatus::Translated);
    EXPECT_TRUE(ud::stream_text(r.messages, ud::Stream::Stderr).empty());
}

TEST(UdevicesOutcomes, LogicexpIsTranslatedByDefault) {
    const auto r = translate_file("driver_logicexp.cir");
    const auto* lx = find_subckt(r, "lx");
    ASSERT_EQ(lx->status, ud::SubcktStatus::Translated);
    ASSERT_EQ(lx->body_text.size(), 10u);  // one gate and gen_models' nine models
    EXPECT_EQ(lx->body_text[0], "a_1 [ a b ] y d__and__1");
    EXPECT_EQ(find_instance(r, "lx", "u1")->status, ud::InstanceStatus::Translated);
    EXPECT_EQ(find_subckt(r, "nx")->status, ud::SubcktStatus::Translated);
}

// The a_N and tmp__N counters of logicexp.c are process-wide statics
// (logicexp.c:894,1010): one LogicexpTranslator keeps counting across
// translate_deck calls, and a fresh translation starts again at a_1.
TEST(UdevicesLogicexp, CountersBelongToOneTranslator) {
    const char* deck =
        "t\n"
        ".subckt lx a b y\n"
        "u1 logicexp(2,1) dpwr dgnd a b y d0_gate io_std\n"
        "+ logic: t = {a & b} y = {~t | ~(a ^ b)}\n"
        ".ends lx\n";
    ud::LogicexpTranslator shared;
    const auto r1 = translate_text(deck, psa_vars(), &shared);
    const auto r2 = translate_text(deck, psa_vars(), &shared);
    const auto r3 = translate_text(deck);
    ASSERT_EQ(find_subckt(r1, "lx")->status, ud::SubcktStatus::Translated);
    const std::vector<std::string> first = {"a_1 [ a b ] t d__and__1",
                                            "a_2 [ a b ] tmp__3 d__xnor__1",
                                            "a_3 [ ~t tmp__3 ] y d__or__1"};
    const std::vector<std::string> second = {"a_4 [ a b ] t d__and__1",
                                             "a_5 [ a b ] tmp__7 d__xnor__1",
                                             "a_6 [ ~t tmp__7 ] y d__or__1"};
    const auto& b1 = find_subckt(r1, "lx")->body_text;
    const auto& b2 = find_subckt(r2, "lx")->body_text;
    const auto& b3 = find_subckt(r3, "lx")->body_text;
    EXPECT_EQ(std::vector<std::string>(b1.begin(), b1.begin() + 3), first);
    EXPECT_EQ(std::vector<std::string>(b2.begin(), b2.begin() + 3), second);
    EXPECT_EQ(std::vector<std::string>(b3.begin(), b3.begin() + 3), first);
}

// A hook that translates LOGICEXP like a one-gate translator would, through
// the context interface that logicexp.c uses.
class FakeLogicexp : public ud::BehavioralTranslator {
public:
    ud::BehavioralResult logicexp(ud::TranslationContext& ctx, const std::string& line,
                                  int optimize) override {
        seen_line = line;
        seen_optimize = optimize;
        ctx.u_remember_pin("a", 1);
        ctx.u_remember_pin("y", 2);
        ctx.u_add_instance("a_1 [ a b ] y d__and__1");
        ctx.u_add_logicexp_model("missing_tmodel", "d_and", "d__and__1");
        ctx.u_add_logicexp_model("d0_gate", "d_and", "d__and__2");
        return ud::BehavioralResult::Translated;
    }
    ud::BehavioralResult pindly(ud::TranslationContext&, const std::string&) override {
        return ud::BehavioralResult::Failed;
    }
    std::string seen_line;
    int seen_optimize = -1;
};

TEST(UdevicesHook, BehavioralTranslatorAddsCards) {
    FakeLogicexp hook;
    const char* deck =
        "t\n"
        ".subckt lx a b y\n"
        "u1 logicexp(2,1) dpwr dgnd a b y d0_gate io_std\n"
        "+ logic: y = {a & b}\n"
        ".ends lx\n";
    const auto r = translate_text(deck, psa_vars(), &hook);
    EXPECT_EQ(hook.seen_line,
              "u1 logicexp(2,1) dpwr dgnd a b y d0_gate io_std logic: y = {a & b}");
    EXPECT_EQ(hook.seen_optimize, 1);  // ps_scan_gates_optimize default
    const auto* o = find_subckt(r, "lx");
    ASSERT_EQ(o->status, ud::SubcktStatus::Translated);
    ASSERT_EQ(o->body_text.size(), 2u);
    EXPECT_EQ(o->body_text[0], "a_1 [ a b ] y d__and__1");
    EXPECT_EQ(o->body_text[1],
              ".model d__and__2 d_and(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
    // A missing LOGICEXP timing model prints nothing (udevices.c:922-930).
    EXPECT_EQ(find_instance(r, "lx", "u1")->status,
              ud::InstanceStatus::TranslatedWithoutTimingModel);
    EXPECT_TRUE(ud::stream_text(r.messages, ud::Stream::Stderr).empty());
}

TEST(UdevicesHook, FailedPindlyReportsTheSubcircuit) {
    FakeLogicexp hook;
    const char* deck =
        "t\n"
        ".subckt pd a y\n"
        "u1 pindly(1,0,0) dpwr dgnd a y io_std\n"
        ".ends pd\n";
    const auto r = translate_text(deck, psa_vars(), &hook);
    EXPECT_EQ(find_subckt(r, "pd")->reason, ud::UntranslatedReason::SecondPassFailed);
    EXPECT_EQ(ud::stream_text(r.messages, ud::Stream::Stderr), "ERROR in .subckt pd a y\n");
}

TEST(UdevicesSplice, NewCardsTakeTheSubcktLineOrigin) {
    std::vector<neospice::TokenizedLine> deck;
    auto add = [&](std::vector<std::string> t, int line, bool lib) {
        neospice::TokenizedLine l;
        l.tokens = std::move(t);
        l.line_number = line;
        l.library_text = lib;
        deck.push_back(l);
    };
    add({".subckt", "s", "a", "y", "optional:", "dpwr=$g_dpwr", "params:", "k=1"}, 10, true);
    add({"u1", "inv", "dpwr", "dgnd", "a", "y", "d0_gate", "io_std"}, 11, true);
    add({".ends"}, 12, true);
    add({"r1", "1", "0", "1k"}, 20, false);
    const auto r = ud::translate_deck(deck, psa_vars());
    ASSERT_EQ(r.lines.size(), 5u);
    EXPECT_EQ(r.lines[0].tokens,
              (std::vector<std::string>{".subckt", "s", "a", "y", "params:", "k=1"}));
    EXPECT_EQ(r.lines[1].tokens,
              (std::vector<std::string>{"au1", "a", "y", "d_au1_inv"}));
    EXPECT_EQ(r.lines[2].tokens[0], ".model");
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(r.lines[i].line_number, 10);
        EXPECT_TRUE(r.lines[i].library_text);
    }
    EXPECT_EQ(r.lines[3].tokens, std::vector<std::string>{".ends"});
    EXPECT_EQ(r.lines[3].line_number, 12);
    EXPECT_EQ(r.lines[4].line_number, 20);
    EXPECT_FALSE(r.lines[4].library_text);
}

TEST(UdevicesSplice, XOnlySubcircuitDropsOptional) {
    const auto r = translate_file("driver_xonly.cir");
    EXPECT_EQ(find_subckt(r, "xo")->status, ud::SubcktStatus::Translated);
    EXPECT_EQ(find_subckt(r, "xo")->header_text, ".subckt xo a b params: k=2");
    EXPECT_EQ(find_subckt(r, "inner")->status, ud::SubcktStatus::NotCandidate);
}

TEST(UdevicesMetadata, KeepsWhatTheTranslationDiscards) {
    const char* deck =
        "t\n"
        ".subckt g a b y optional: dpwr=$g_dpwr dgnd = $g_dgnd params: mntymxdly=0 io_level=0\n"
        "u1 and(2) dpwr dgnd a b y tg io_std mntymxdly={mntymxdly} io_level={io_level}\n"
        "u2 pullup(1) dpwr dgnd y io_pu\n"
        ".model tg ugate (tplhty=5ns)\n"
        ".model io_local uio (drvh=50)\n"
        ".ends g\n"
        ".model io_std uio (drvh=96.4 drvl=104)\n";
    const auto r = translate_text(deck);
    ASSERT_EQ(r.io.subckts.size(), 1u);
    const auto& s = r.io.subckts[0];
    EXPECT_EQ(s.name, "g");
    EXPECT_EQ(s.ports, (std::vector<std::string>{"a", "b", "y"}));
    ASSERT_EQ(s.optional_bindings.size(), 2u);
    EXPECT_EQ(s.optional_bindings[0], (std::pair<std::string, std::string>{"dpwr", "$g_dpwr"}));
    EXPECT_EQ(s.optional_bindings[1], (std::pair<std::string, std::string>{"dgnd", "$g_dgnd"}));
    EXPECT_EQ(s.params, (std::vector<std::string>{"mntymxdly=0", "io_level=0"}));

    ASSERT_EQ(r.io.instances.size(), 2u);
    const auto& u1 = r.io.instances[0];
    EXPECT_EQ(u1.subckt, "g");
    EXPECT_EQ(u1.type, "and");
    EXPECT_EQ(u1.power_node, "dpwr");
    EXPECT_EQ(u1.ground_node, "dgnd");
    EXPECT_EQ(u1.timing_model, "tg");
    EXPECT_EQ(u1.io_model, "io_std");
    EXPECT_EQ(u1.mntymxdly.value_or(""), "{mntymxdly}");
    EXPECT_EQ(u1.io_level.value_or(""), "{io_level}");
    const auto& u2 = r.io.instances[1];
    EXPECT_EQ(u2.timing_model, "");
    EXPECT_EQ(u2.io_model, "io_pu");

    ASSERT_EQ(r.io.uio_models.size(), 2u);
    EXPECT_EQ(r.io.uio_models[0].subckt, "g");
    EXPECT_EQ(r.io.uio_models[0].name, "io_local");
    EXPECT_EQ(r.io.uio_models[1].subckt, "");
    EXPECT_EQ(r.io.uio_models[1].name, "io_std");
    // The uio .model inside the subcircuit is accepted and ignored.
    EXPECT_EQ(find_subckt(r, "g")->status, ud::SubcktStatus::Translated);
}

TEST(UdevicesState, ContextsShareNothing) {
    // A run with other options must not change a later default run.
    const std::string path =
        std::string(TEST_CIRCUITS_DIR) + "/mixed_signal/udevices/timing_mntymx.cir";
    const auto cards = psa_cards(read_text_file(path), true);
    const auto first = ud::translate_deck(cards, psa_vars());
    auto vars = psa_vars();
    vars["ps_use_mntymx"] = ud::Variable::number(1);
    vars["ps_global_tmodels"] = ud::Variable::number(1);
    vars["ps_with_inverters"] = ud::Variable::number(1);
    const auto other = ud::translate_deck(cards, vars);
    const auto again = ud::translate_deck(cards, psa_vars());
    EXPECT_NE(ud::trans_out_lines(first.messages), ud::trans_out_lines(other.messages));
    EXPECT_EQ(ud::trans_out_lines(first.messages), ud::trans_out_lines(again.messages));
    EXPECT_EQ(ud::stream_text(first.messages, ud::Stream::Stdout),
              ud::stream_text(again.messages, ud::Stream::Stdout));
}

}  // namespace
