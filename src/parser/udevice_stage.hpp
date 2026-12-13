#pragma once

// The PSpice U-device translation stage of NetlistParser::prepare().
//
// ngspice 47 runs its U-device translator (u_instances, frontend/
// inpcompat.c:455-632) inside pspice_compat (inpcompat.c:664-722), and only
// under PSpice compatibility:
//  - ngbehavior=ps (no `a`): pspice_compat runs on the cards of each file
//    read through .include, right after that file is read and stitched
//    (inpcom.c:1646-1650). A file read inside an included file is part of the
//    including file's cards, so it is processed again with them. The top-level
//    deck is not processed. (In ps mode `.lib` is read as `.inc`,
//    inpcom.c:1460-1470, so a .lib inclusion is a file too.)
//  - ngbehavior=psa: pspice_compat_a runs once on the whole deck after the
//    title (inpcom.c:1103-1106, inpcompat.c:1719).
//
// Position among the pspice_compat passes neospice has. pspice_compat runs,
// in order: ako_model, do_distribution, replace_table, rem_double_braces,
// the deck-level `.param temp/vt/gmin` and `.func` insertion
// (inpcompat.c:664-708), u_instances (:710-722), then the `.param temp/vt`
// insertion after every .subckt (:725-751) and the remaining rewrites (model
// levels, params: commas, TC, `&`/`|`/`~`, T_ABS, area, VSWITCH/ISWITCH).
// Every other preparation step neospice has (inp_fix_gnd_name, numparam
// quoting and brace fixes, inp_poly_2g6_compat, inp_meas_current, inp_compat)
// runs after pspice_compat in inp_readall (inpcom.c:1106-1235). neospice
// implements the deck-level insertion and the per-.subckt insertion in one
// step, add_pspice_predefined_params, and the TC rewrite in pspice_tc_compat;
// AKO resolution happens at model binding. The deck-level lines go to top
// level and change nothing the translator reads, while a per-.subckt `.param`
// line inside a definition would block its translation (inpcompat.c:614-617).
// So the stage runs first in prepare(), right after tokenization, which is
// where ngspice runs it relative to all of those steps.
//
// The stage works on token lines. New cards take the line number, library
// flag and source file of their .subckt line (inpcompat.c:506-509).
// Translator messages are printed as ngspice prints them: printf text to
// stdout, fprintf(stderr) text to stderr. With ps_udevice_exit a U syntax
// error ends the run: the stage prints controlled_exit's message
// (frontend/error.c:39-41) and throws ControlledExitError.

#include "parser/front_end_variables.hpp"
#include "parser/tokenizer.hpp"
#include "parser/udevices/udevices.hpp"

#include <string>
#include <vector>

namespace neospice {

// One plain-gate or gate-array instance whose `$d_hi` inputs were connected
// to the high helper (udevices_dhi_correction.hpp).
struct DhiCorrection {
    std::string subckt;       // the translated subcircuit
    std::string instance;     // the U instance, e.g. u1
    std::string type;         // its type, e.g. nand
    std::vector<std::string> cards;  // the A cards changed, e.g. au1_1
    int inputs = 0;           // number of $d_hi inputs connected
    bool helpers_added = false;  // the hilo helpers were not there before
};

// One translated subcircuit as the translate stage left it (uncorrected):
// the .subckt line, the replacement cards and the .ends line.
struct TranslatedSubckt {
    std::string name;
    int source_file = 0;
    std::vector<TokenizedLine> lines;
};

// One call of the translator: the whole deck (psa) or one included file and
// the files it includes (ps).
struct UdeviceSection {
    int source_file = -1;  // -1: the whole deck
    std::vector<udevices::SubcktOutcome> subckts;
    std::vector<udevices::InstanceOutcome> instances;
    udevices::IoMetadata io;
};

struct UdeviceStageRecord {
    bool ran = false;
    bool whole_deck = false;  // psa
    std::vector<UdeviceSection> sections;
    std::vector<udevices::Message> messages;
    // Translated subcircuits in the order the translator replaced them.
    std::vector<TranslatedSubckt> translated;
    std::vector<DhiCorrection> dhi_corrections;
    bool fatal = false;
    int exit_status = 0;
};

struct UdeviceStageOptions {
    bool ps = false;  // newcompat.ps
    bool a = false;   // newcompat.a
    const FrontEndVariables* variables = nullptr;
    udevices::BehavioralTranslator* behavioral = nullptr;
    // Print the translator's messages to stdout/stderr as ngspice does.
    bool print_messages = true;
};

// Run the translator over `lines` (as tokenize() returned them) and splice
// the translated subcircuits in. Then apply the plain-gate $d_hi correction.
// Does nothing unless opts.ps. Throws ControlledExitError on a
// ps_udevice_exit stop, after printing the messages.
UdeviceStageRecord run_udevice_stage(std::vector<TokenizedLine>& lines,
                                     const std::vector<SourceFile>& source_files,
                                     const UdeviceStageOptions& opts);

// The translate-stage dump: per translated subcircuit its lines in the
// TRANS_OUT form (udevices.c:853-904): "TRANS_OUT  <card>", tokens joined
// with single spaces, and "TRANS_OUT  .ends <name>" last.
std::string format_translate_stage(const UdeviceStageRecord& record);

}  // namespace neospice
