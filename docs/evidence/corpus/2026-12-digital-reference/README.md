# Digital reference set (ngspice 47, phase 0)

The frozen set of digital cases and the ngspice 47 observations of them: the
comparison run of every case, its text goldens, and the identity gate of the
instrumented CLI with its traces. Design: section 5 of
`docs/superpowers/specs/2026-12-12-mixed-signal-design.md`; plan tasks 0.5 to 0.7.

## Cases

2,384 cases, each in two fixture variants (primary, isolated-driven): 4,768 runs.

| Category | Cases | Definition |
|---|---:|---|
| `U` | 2,142 | digital-scope exclusions whose first matching card is a `U` primitive |
| `N/O` | 89 | exclusions whose first matching card is an `N` or `O` interface device |
| `A` | 153 | cases of `Digital Logic/{54hcxx,54ALS,54fxx,74fxx,54actxx,54hctxx}.lib` that the scope scanner marks `xspice_digital` and the scope does not exclude |

The 2,231 exclusions are the case IDs of
`../2026-11-04-digital-scope/scope-digital-v1.json`.

Input provenance. The archived asset manifest (`c2c94732...`, 99 MB) is not in the
repository, so the manifest was regenerated with the frozen generator
(`tools/kicad_experiment.py freeze`, corpus revision `a8688952...`,
generator file hashes recorded in `summary.json`, equal to the manifest's).
The regenerated manifest has `sha256 7c205dd8...e1cf`; it has the same 34,908 cases
and 67,359 fixtures as the scope's `base_manifest`, and contains all 2,231
scope case IDs. Its hash differs from `c2c94732...`; the generator hashes recorded in the manifest
include `compare_kicad_models.py` and `kicad_experiment.py`, which changed after
the archived manifest was written (the earlier diff in
`../2026-11-04-ngonly-investigation/data/manifest-diff.json` shows a hash change
of the same kind with unchanged fixture IDs). Fixture equality with the archived
manifest cannot be shown, because that manifest is missing. Every record carries `fixture_id` (the manifest's hash of the
fixture assets), `netlist_sha256` (of the template) and `deck_sha256` (of the deck
written to `in.cir`, with the corpus and asset paths filled in).

Regenerate (the tools verify the corpus and every asset hash):

```
python3 tools/kicad_experiment.py freeze --corpus <Models> --output <inputs>
python3 tools/digital_reference_set.py run --manifest <inputs>/manifest.json \
  --corpus <Models> --scope docs/evidence/corpus/2026-11-04-digital-scope/scope-digital-v1.json \
  --cli $NGSPICE47_ROOT/cli/bin/ngspice --out <out> --work <tmp> --jobs 12
python3 tools/digital_text_goldens.py run ... --reference <out>/reference.jsonl --out <goldens>
python3 tools/digital_reference_set.py finalize --out <out> --goldens <goldens>
```

## Comparison run

`ngspice -n -D ngbehavior=psa -b in.cir -r op.raw`, pinned CLI, fresh directory per
case, 60 s limit, `tolerate_definition_messages=True` (a run that exits 0 and wrote
a complete OP plot is not rejected for messages about unrelated definitions; the
message is kept in `diagnostics` and `suppressed_failure_class`). Run twice: the two
`reference.jsonl` files were byte-identical.

Files:

- `reference.jsonl`: one record per case and variant. Fields: `case_id`, `variant`,
  `category`, `file`, `name`, `fixture_id`, `netlist_sha256`, `deck_sha256`, `invocation`,
  `exit_status` (`returncode`, `timed_out`, `launch_error`; a segfault is `-11`),
  `failure_class`, `suppressed_failure_class`, `last_stage` (the harness's message-based
  stage), `golden_last_stage` (stage from the text goldens, see below), `completed_op`,
  `plot_complete`, `duplicate_labels` (OP column names that occur more than once),
  `port_count` (kind, subckt, instance, stream, stage, source line, message; or null),
  `diagnostics`, `extra_analyses`, `op_columns` (index, full name, occurrence, key, type,
  value as hex float, in file order), `code_models` (type to count over the `.model` cards of the
  expanded listing; null where no listing exists), `status`.
- `summary.json`, `counts.md`: counts. `gate-summary.json`: identity-gate results.
- `text-goldens/`, `traces/`: below.

### Counts per status

`completed_op` counts every completed `.op`; `completed_duplicate_labels` is the
subset whose OP plot has a repeated name (two auto-bridged DACs give two
`i(auto_dac3)` columns). Port-count failures are classified from the message
(`Too few/many parameters for subcircuit type ...`, `frontend/subckt.c:1163-1174`),
the stream it appeared on (stderr) and the stage in which the golden run stopped.
`other_failure` is everything else.

| Category | Variant | Cases | completed_op | of which duplicate labels | too few ports | too many ports | other failure |
|---|---|---:|---:|---:|---:|---:|---:|
| U | primary | 2,142 | 1,340 | 742 | 542 | 227 | 33 |
| U | isolated_driven | 2,142 | 1,340 | 742 | 545 | 227 | 30 |
| N/O | primary | 89 | 0 | 0 | 0 | 0 | 89 |
| N/O | isolated_driven | 89 | 0 | 0 | 0 | 0 | 89 |
| U+N/O | primary | 2,231 | 1,340 | 742 | 542 | 227 | 122 |
| U+N/O | isolated_driven | 2,231 | 1,340 | 742 | 545 | 227 | 119 |
| A | primary | 153 | 77 | 17 | 75 | 0 | 1 |
| A | isolated_driven | 153 | 77 | 17 | 75 | 0 | 1 |

### Comparison with the design's table

| Design (per variant) | Completed | Duplicate DAC labels | Too few | Too many | Measured |
|---|---:|---:|---:|---:|---|
| 2,231 excluded, primary | 1,340 | 742 | 542 | 227 | identical |
| 2,231 excluded, driven | 1,340 | 742 | 545 | 227 | identical |
| 153 `A`, primary | 77 | 17 | 75 | 0 | identical |
| 153 `A`, driven | 77 | 17 | 75 | 0 | identical |

No difference. Further numbers that the design states: 187 primary runs complete
with a rejected-by-default definition message (`suppressed_failure_class =
reported_error`: `Digdemo.lib`, `dig381.lib`); 91 primary completed runs also wrote a
transient plot (`dig167.lib`), kept in `extra_analyses` and never mixed into the OP
columns; the 89 `N/O` cases all fail (excluded interface). Exit codes over the 4,768
runs: 2,834 exit 0, 240 exit 1, 1,694 exit -11. There is no timeout.

The 'other failure' runs (122 + 119 for U and N/O, 1 + 1 for A) by golden stage:
`N/O` 174 in expansion and 4 in reading; `U` 40 in the analysis (singular matrix at
`auto_dac*#branch`, convergence, a `bstmt_postfix` syntax error), 12 in binding (`unable
to find tmodel`), 8 in reading (UTF-8 syntax error in the deck), 3 in expansion
(exit -11, `can't find model`, a redefined `.subckt`); `A` 2 in expansion: `54hc393`
(`Cannot compute substitute` at the `d_state` model `ls_count16`, `.model` line 1081 of
`54hcxx.lib`), which is the design's `d_state` case that fails before reaching the
model.

### Port-count failures and the segfault

All 1,691 port-count runs (`U`: 769 primary + 772 driven; `A`: 75 + 75) print the message on stderr, are in stage `expand` (the
`Circuit:` line is printed, `TRANS_OUT` is printed where the library has translated
subcircuits, no expanded listing and no auto-bridge deck exist) and end with
**exit -11** (SIGSEGV after the message, in the `-n -b` comparison run). The text
golden run (pipe mode) survives the same error and prints `Error: no circuit
loaded.`. The classification used the message, stream and stage; the segfault is
recorded as the exit status and was not used to classify.

## Text goldens (task 0.6)

Chosen invocation (`text-goldens/summary.json`, `tools/digital_text_goldens.py`):

```
HOME=<run dir> ngspice -p -D ngbehavior=psa      # run dir holds in.cir and .spiceinit
.spiceinit:  set ngbehavior=psa / set ps_ports_and_pins=2 / set auto_bridge=3
stdin:       source in.cir / listing expand / run op.raw / quit
```

Three cases were tried first against the comparison run (a completed U case, a
`too few` case and a `too many` case, then nine more). Findings:

- `-b in.cir -r op.raw` with the same `.spiceinit` (no `-n`; startup file found in
  the deck's directory) prints `TRANS_OUT` and the auto-bridge deck and gives the
  same OP columns, but it cannot print `listing expand`, and its block-buffered
  stdout loses the already printed `TRANS_OUT` text when the port-count error
  segfaults (8,507 of 8,550 lines kept on one case).
- `-p` with commands on stdin is line-buffered, runs the same `source` path, and
  `run op.raw` writes the OP plot in the same column order as `-r op.raw`; the
  segfault does not occur, so the text up to the failure is complete. `-r op.raw`
  has no effect in `-p` mode, and `write op.raw` reorders vectors, so `run op.raw`
  is the form to use.
- Same translation as the comparison run: for all 4,768 runs the OP columns (names,
  order, hex-float values) are equal to the comparison run's, and for the failures the
  port-count message is equal (`op_matches_reference` and
  `port_count_matches_reference` are true for every case).

Per case and variant the index (`text-goldens/index.jsonl`) lists the blobs of
`trans_out` (the `TRANS_OUT` lines, replaced subcircuits only, with their own `.ends`),
`autobridge` (the `99999xxxx:` auto-bridge sub-deck lines) and `expand` (the `listing
expand` output), `last_stage` and the harness's. A blob exists exactly for the stages
the run printed, so a case that stops earlier has no later-stage golden. Texts are
stored once per distinct content (`blobs/<sha256>.txt.gz`, because the
whole-library includes make most cases share them: 5,199 blobs for 4,768 cases,
24 MB). `python3 tools/digital_text_goldens.py materialize --out text-goldens --case
<case_id>.<variant> --dest DIR` writes the per-case `trans_out.txt`, `autobridge.txt`,
`expand.txt`. Corpus, asset and run directories are replaced by `<corpus>`,
`<assets>` and `<run>`.

`golden_last_stage`: `Circuit:` printed means reading and translation finished; a
`listing expand` output means expansion finished; a complete OP plot means `op`.
Counts: `op` 2,874 (completed 2,834 + 40 analysis failures), `expand` 1,870
(port-count 1,691, `N/O` 174, 3 others, 2 `A`), `bind` 12, `read` 12. The harness's
message-based `last_stage` calls those 12 reads `expand` (`infer_last_stage` is
only a text heuristic); the evidence-based value is `golden_last_stage`. No case
stopped in `translate` or `bridge` by this evidence (the bridge step is observable only as the
auto-bridge deck, which exists in all 2,874 `op` runs).
Goldens present: `trans_out` 4,382, `expand` 2,886, `autobridge` 2,874.

Repeatability: two full runs produced identical directories (`diff -r`).

## Identity gate (task 0.7)

`tools/check_trace_build.py --deck-list` over all 4,768 decks, comparison
invocation, 60 s limit: unpatched CLI twice (normalized output equal), patched CLI
once with `NGSPICE_EVT_TRACE` set (normalized raw payload in column order, names,
exit status, stdout and stderr equal to the first unpatched run).

**4,768 of 4,768 pass; 0 not repeatable; 0 trace-build differences** (including the
1,694 exit -11 runs, whose status and diagnostics are equal in all three runs).
`gate-summary.json` has each deck's hash, normalized raw SHA-256, trace SHA-256
and record counts.

Storage: the compressed traces total 28 MB, below the 150 MB limit, so they are in
`traces/` (`<case>.<variant>.trace.jsonl.gz` and `.history.jsonl.gz`, reproducible gzip
without name or time stamp). 2,874 cases write a trace (the runs that reach the
analysis: 2,834 completed + 40 analysis failures); the others stop earlier and
write none.

## Comparison with neospice (task 2.11)

`tools/compare_digital_reference.py --cli build/neospice [-j N] [--case ID[.variant]]
[--case-list FILE] [--category A] [--out results.jsonl] [--summary summary.json]`
rebuilds each deck from the frozen manifest (the template hash must equal the
record's), runs `neospice in.cir -D ngbehavior=psa -o op.raw --events events.json`
(the translated comparison invocation) and gives each case one status of design
section 5: `exact_match` (same OP column labels in the same order, values within
the existing DC tolerances, every event node value, strength, op flag and step
identical to `traces/<case>.<variant>.history.jsonl.gz`), `reference_defect` (the
reference simulated a literal plain-gate `$d_hi` node that neospice replaces),
`excluded_interface` (`N/O`, not run), `front_end_failure_parity`,
`analysis_failure_parity` or `mismatch` with a reason. The exit status is 1 when
any case is a mismatch. The ctest entry `digital_reference_subset` (configure with
`-DNEOSPICE_DIGITAL_REFERENCE_GATE=ON`, label `digital_reference`) runs it on
`tests/regression/digital_reference_subset.txt`.

No reference history holds a literal `$d_hi` node, so no corpus case can take the
`reference_defect` status; the dedicated fixtures in
`tests/circuits/mixed_signal/dc/` carry that defect.
