#pragma once

// PSpice U-device translator: a port of ngspice 47 frontend/udevices.c and of
// its driver u_instances (frontend/inpcompat.c:455-632).
//
// ngspice 47 rewrites every .subckt definition that holds only U cards, X
// cards, comments and timing .model cards into XSPICE A cards and .model
// cards (d_and, d_dff, ...), before subcircuit expansion. This module does the
// same on neospice token lines and must give the token lines that
// re-tokenizing ngspice 47's translated text (its TRANS_OUT lines) gives.
//
// Relation to udevices.c:
//  - Every file-scope static of udevices.c (the ps_* option values, the name
//    lists, the timing-model caches, the generated-name flags, the current
//    subcircuit) is a member of TranslationContext (context.hpp), one per
//    parse. The module has no static or global mutable state.
//  - The functions keep their names, statement order, string formats and
//    float arithmetic, each with a `udevices.c:NNN-MMM` citation. Card text
//    is the token line joined with single spaces, which is the stitched,
//    lowercased card that ngspice hands to the translator up to inner white
//    space; every string operation of udevices.c is insensitive to that.
//  - printf and fprintf(stderr) become ordered Message records with their
//    stream and exact text. controlled_exit (ps_udevice_exit) becomes the
//    fatal outcome of DeckTranslation; the caller decides what to do.
//  - LOGICEXP and PINDLY (frontend/logicexp.c) go through the
//    BehavioralTranslator interface; LogicexpTranslator (logicexp.hpp) is the
//    port of logicexp.c and the default.
//  - Numeric ps_* options come from typed variables only (cp_getvar CP_NUM):
//    a `-D name=value` string never sets them.
//  - Besides the translation, the module keeps the passive IoMetadata record
//    of what the reference discards (uio models, supply bindings,
//    MNTYMXDLY, IO_LEVEL, instance parameters).
//
// Files: context.cpp (state, options, name lists, model caches,
// udevices.c:242-1255), instance.cpp (instance parsing, udevices.c:1256-1803,
// 3491-4133), timing.cpp (timing models and delays, udevices.c:1829-1869,
// 2822-3489), translate.cpp (generation and the per-instance entry points,
// udevices.c:1805-1827, 1872-2820, 4134-4620), driver.cpp (u_instances),
// logicexp.cpp (frontend/logicexp.c).

#include "parser/tokenizer.hpp"
#include "parser/udevices/context.hpp"

#include <string>
#include <vector>

namespace neospice::udevices {

struct DeckTranslation {
    // The deck with every translated subcircuit replaced: its .subckt line
    // without the optional: section, the translated cards, then the original
    // .ends. New cards take the line number and library_text flag of their
    // .subckt line (inpcompat.c:506-509). Other lines are unchanged.
    std::vector<TokenizedLine> lines;
    std::vector<SubcktOutcome> subckts;
    std::vector<InstanceOutcome> instances;
    std::vector<Message> messages;
    IoMetadata io;
    // ps_udevice_exit ended the translation (controlled_exit(EXIT_FAILURE)).
    // `lines` then holds the deck as far as it had been rewritten.
    bool fatal = false;
    int exit_status = 0;
};

// The card text ngspice's translator sees for one token line.
std::string card_text(const TokenizedLine& line);

// u_instances (inpcompat.c:455-632) over one deck section: the whole deck in
// ngbehavior=psa, one included file in ngbehavior=ps. `variables` are the
// typed front-end variables. `behavioral` handles LOGICEXP and PINDLY; null
// means a LogicexpTranslator that lives for this call. Its a_N and tmp__N
// counters are process-wide in ngspice 47, so a caller that translates one
// run in several calls (ngbehavior=ps, one call per included file) passes the
// same LogicexpTranslator to every call.
DeckTranslation translate_deck(const std::vector<TokenizedLine>& deck,
                               const VariableTable& variables,
                               BehavioralTranslator* behavioral = nullptr);

// The text of the TRANS_OUT lines among `messages` (prefix removed), in order.
std::vector<std::string> trans_out_lines(const std::vector<Message>& messages);

// Concatenated text of one stream.
std::string stream_text(const std::vector<Message>& messages, Stream stream);

}  // namespace neospice::udevices
