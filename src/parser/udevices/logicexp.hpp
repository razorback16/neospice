#pragma once

// LOGICEXP and PINDLY translation: a port of ngspice 47 frontend/logicexp.c.
//
// u_process_instance hands every LOGICEXP and PINDLY card of a subcircuit to
// the BehavioralTranslator of its TranslationContext (udevices.c:4504-4533).
// LogicexpTranslator is the production implementation of that interface:
//  - f_logicexp lexes the card, reads the pin lists and the timing model,
//    turns each `out = {expr}` statement into postfix, then into a chain of
//    two-input gates, merges the chain (scan_gates) and emits one A card per
//    remaining gate plus the nine fixed gate models.
//  - f_pindly reads the PINDLY: and TRISTATE: sections, estimates one delay
//    per output from its DELAY(min,typ,max) functions and emits a buffer or a
//    tristate buffer with its own .model per output.
//
// Relation to logicexp.c:
//  - The functions keep their names, statement order, message texts and
//    float arithmetic, each with a `logicexp.c:NNN-MMM` citation.
//  - Every static and global of logicexp.c is a member of one
//    LogicexpTranslator. Two of them live for the whole ngspice process: the
//    tmp__N counter of evaluate_postfix (logicexp.c:894) and the a_N counter
//    of get_inst_name (logicexp.c:1010). They are never reset, so the names a
//    subcircuit gets depend on every LOGICEXP/PINDLY translated before it in
//    the same run. One LogicexpTranslator must therefore serve one ngspice
//    run: the TranslationContext owns one by default (one translate_deck
//    call), and a caller that translates one run in several translate_deck
//    calls (ngbehavior=ps, one call per included file) passes the same
//    LogicexpTranslator to each call.
//  - printf becomes TranslationContext::out and fprintf(stderr) becomes
//    TranslationContext::err, one message per call.
//  - The card text is the token line joined with single spaces (see
//    udevices.hpp); messages that copy raw card text therefore have single
//    inner spaces where ngspice may print several.
//  - Two loops of logicexp.c never end when the card lacks a closing '}'
//    (logicexp.c:1145-1147, 1728-1803). The port leaves them at the end of
//    the card instead; see the comments there. With ps_scan_gates_optimize=0
//    an empty expression (`y = {}`) makes ngspice 47 read through a NULL
//    gate (logicexp.c:578-583); the port emits no gate for it, as the
//    optimizing path does.

#include "parser/udevices/context.hpp"

#include <memory>
#include <string>

namespace neospice::udevices {

class LogicexpTranslator final : public BehavioralTranslator {
public:
    LogicexpTranslator();
    ~LogicexpTranslator() override;
    LogicexpTranslator(const LogicexpTranslator&) = delete;
    LogicexpTranslator& operator=(const LogicexpTranslator&) = delete;

    // f_logicexp (logicexp.c:1262-1365).
    BehavioralResult logicexp(TranslationContext& ctx, const std::string& line,
                              int optimize) override;
    // f_pindly (logicexp.c:1963-2078).
    BehavioralResult pindly(TranslationContext& ctx, const std::string& line) override;

    struct State;

private:
    std::unique_ptr<State> state_;
};

// The translator a TranslationContext uses when it is given none.
std::unique_ptr<BehavioralTranslator> make_default_behavioral_translator();

}  // namespace neospice::udevices
