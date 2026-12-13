// Kernel replay of the ngspice 47 transient event-trace goldens (task 3.6 of
// the mixed-signal phase 3 plan).
//
// The replay drives the real event kernel, the real code models (event side
// in the kernel, analog side through XspiceHybridDevice) and the real
// TranEventHooks / TranBreakServices from one golden trace; no analog solver
// runs. The circuit comes from the neospice front end, as in a simulation.
//
// - Each analysis record starts a job: EVTsetup, each node's `save` from the
//   golden's node record (plan decision D5) and the trace header.
// - The operating point (EVTop, and OPtran inside it) is replayed record by
//   record as the earlier replays do (test_event_models_osc.cpp): the
//   golden's iter_begin, dequeue, hybrids and analog_call records drive the
//   kernel and the hybrids; the analog driver records (op_begin, op_solve,
//   op_alter, marker, optran_*) are copied from the golden.
// - The transient is replayed by a copy of DCtran (spicelib/analysis/
//   dctran.c:270-935) that keeps CKTtime, CKTdelta, CKTsaveDelta, CKTorder,
//   CKTmode, CKTbreak and CKTdeltaOld itself and calls TranEventHooks at every
//   XSPICE site. The golden supplies only what the analog solver would
//   (GoldenAnalog): the analog_call inputs of the hybrids in each NIiter, the
//   attempt's convergence, the CKTtrunc results and the CKTsetBreak calls of
//   the analog devices in CKTaccept. Everything else, the time points, the
//   cut deltas, the temporary breakpoint state and the breakpoint table, is
//   computed and written as trace records.
//
// Every record goes through EventTraceWriter (the production trace writer)
// and must equal the golden record at the same position, field by field,
// except the record counter `n` and the `noncon` of analog_call records (it
// sums every analog device of the deck). The replay stops at the first
// difference. The final node histories must also equal the history golden,
// and the code-model messages the golden stdout.
#pragma once

#include <string>
#include <vector>

namespace neospice::test::tran_replay {

// One golden.
struct Case {
    std::string set;         // tran_reference, trace_smoke, models or tran
    std::string stem;        // golden base name
    std::string deck;        // deck path (may carry __KICAD_MODELS_ROOT__ / __DECK_DIR__)
    std::string golden_dir;  // directory of <stem>.trace.jsonl.gz and the other goldens
    bool needs_corpus = false;
};

// Every transient golden under `circuits_dir`/mixed_signal: the 150 decks of
// tran_reference (index.json order), the trace_smoke and models decks with a
// .tran card, and every deck of tran/ and tran/examples with a trace golden,
// except a deck named in an excluded.ndjson beside it or in its set directory.
std::vector<Case> discover(const std::string& circuits_dir);

// The pinned KiCad-Spice-Library Models directory, or "" when not found:
// $NEOSPICE_KICAD_MODELS_DIR, else the build's NEOSPICE_KICAD_MODELS_DIR,
// else the main checkout's third_party copy when the source tree is a
// worktree under <main>/.claude/worktrees.
std::string models_dir();

struct Options {
    // D5: each node's save from the golden node record. With false every node
    // keeps the elaboration default (save = true); the history record then
    // holds the full retained history and is not compared, and the node
    // records' save field is not compared either.
    bool save_from_golden = true;
};

struct Result {
    bool skipped = false;
    std::string skip_reason;
    bool exact = false;           // every record and the history and messages equal
    // Changes made to a copy of the deck because the neospice front end
    // refused the original (first line: its error), empty when it loaded.
    std::vector<std::string> deck_notes;
    long golden_records = 0;
    long records_compared = 0;    // records produced and equal
    // First difference (when !exact).
    long first_diff_n = -1;       // golden "n" (-1: none, or past the golden's end)
    std::string first_diff;       // description: golden and produced record, context
    // Counts from the replayed transient.
    long time_points = 0;         // tran_plan records produced
    long attempts = 0;            // tran_step records produced
    // Final retained history per node (node name -> lines "step op val[ drv]"),
    // from the kernel after the last job.
    std::vector<std::pair<std::string, std::vector<std::string>>> history;
};

Result replay(const Case& c, const Options& opts = {});

}  // namespace neospice::test::tran_replay
