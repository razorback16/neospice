# Frozen KiCad experiment inputs

The JOSS compatibility experiment is in preparation. Input freezing, runtime
preflight and execution with separate fixture outcomes are implemented. The full
checksum-pinned ngspice47 runs are complete. This is the sole reference target.
Binding/dependency audits, honest evaluation grouping and
final reporting remain required. The old
operating-point percentages are historical measurements, not validation of the
current simulator or the new experiment.

## Freeze before simulation

Use the KiCad Spice Library checkout at
`a8688952bcaab19f567bc4db237b60bde03ef310`. From the neospice checkout:

```sh
python tools/kicad_experiment.py freeze \
  --corpus /path/to/KiCad-Spice-Library/Models \
  --output /path/to/new-experiment
python tools/kicad_experiment.py verify \
  --corpus /path/to/KiCad-Spice-Library/Models \
  --output /path/to/new-experiment
```

`freeze` requires the pinned, clean Git checkout and a new output directory.
It does not invoke either simulator. It writes `manifest.json` and content-hashed
files under `assets/`, verifies their bytes, and rejects corpus or generator
changes during generation. A failed freeze may leave a partial directory.
Use a new directory for a new attempt. A partial directory without a successfully
verified manifest is not an experiment input package.

The manifest contains all source-file hashes under Models, generator hashes,
declaration identities and source locations, generated fixture hashes, planned
rescue availability and declarations without generated fixtures. Paths in generated
netlists use `__KICAD_MODELS_ROOT__` and `__FROZEN_ASSETS_ROOT__` placeholders.
The execution script materializes these explicitly and retains the actual
runtime paths/configuration. Do not pass the templates directly to a simulator.

`verify` checks the exact source-file inventory, case IDs, required primary
variant, fixture IDs and every referenced asset's size/hash. Save the manifest's
own SHA-256 in the execution record: its internal hashes are integrity checks,
not a signature or proof of an independently trustworthy input selection.
The source inventory does not establish closure of `.include` dependencies
outside Models or capture simulator startup files. Those remain preflight work.

## Declaration identity and coverage

A case ID hashes the corpus-relative file, declaration kind, lexical scope,
case-insensitive declared name and occurrence within that namespace. Scope
includes repeated enclosing subcircuits and named `.lib` sections. Source line
numbers are retained as provenance. Inserting blank lines does not change the
identity. Paths and simulator results are not used to choose a case ID.

Scope is a lexical annotation from exact `.subckt`/`.ends` and `.lib`/`.endl`
directive tokens. It is not ngspice's resolved namespace. Malformed terminators,
concatenated decks and vendor dialects require further interpretation. Some
recorded scopes are deeply nested and must be audited before making binding
or per-definition coverage claims.

The existing generator's population is retained, including repeated declarations
and its fixture limitations. Adding source provenance does not change the
generator's existing tuple interface. Declarations for which it produces no
fixture are listed separately with a reason. Any parser or population
correction requires a new freeze and explicit reconciliation with the previous
population: the changed case and fixture IDs are recorded, and case IDs do not
change.

The generator reads a `.subckt` card as ngspice 47 stitches it
(`inp_stitch_continuation_lines`, `frontend/inpcom.c:674-758`): the following
`+` lines belong to the card, blank lines and `*`, `#` and `$` comment lines
between them are skipped, and any other line ends it. Pins end at `OPTIONAL:`,
`PARAMS:`, `TEXT:` or the first `key=value`; `OPTIONAL:` nodes are not wired.
A pin name the card repeats gets one `X1` node per declared pin and one tie
resistor per distinct name, because ngspice 47 rejects a second instance of a name
("device already exists, bail out"). The default parameters passed on the
fixture's `X1` card come from the card's first line. The reconciliation of
these rules with the previous inputs is in
[`2026-12-14-subckt-pins`](evidence/corpus/2026-12-14-subckt-pins/README.md).

A generated case includes the whole library and instantiates a name. Its origin
at a specific declaration does **not** prove that the simulator resolves that
particular declaration when names repeat, declarations are nested, or library
sections require selection. The manifest records lexical scope and the number
of generated cases sharing a file/kind/name. These cases must remain visible.
Do not count them as independently validated model definitions without resolving
and checking those semantics. Distinct case IDs may share identical fixture
bytes, which must also be disclosed in the eventual coverage report.

Legacy `(file, name)` baseline dictionaries cannot recover these distinctions.
The old harness now rejects ambiguous status-transition/isolation baselines
instead of silently overwriting rows. Historical JSON remains unchanged.

## Primary and rescue fixtures

Every generated case has one `primary` fixture. For every subcircuit, the freeze
also attempts the existing isolation/driving transformation before any outcome
is known. Successful generation produces an `isolated_driven` variant. Failed
extraction is recorded. Dependency block ordering is deterministic across Python
hash seeds. Selection cannot depend on neospice succeeding.

The isolation helper remains heuristic: its dependency and lexical-scope handling
need further audit. A generated rescue is neither proof of equivalent circuitry
nor proof that a simulation will succeed. The runner retains both outcomes, including failed rescues. It never replaces a
primary failure with a successful rescue or uses an outcome to select a variant.

`compare_kicad_models.py` retains its historical adaptive rescue workflow for
older diagnostic work. It is not the execution path for the paper experiment.
No new paper compatibility percentage or performance claim is supported by
freezing alone. Timings collected during concurrent builds/corpus preparation
are not benchmark evidence.

## Reproduction and redistribution

The local freeze contains source-derived isolated libraries. It is not published
or committed as a redistributable vendor-model archive. Preserve upstream notices
and resolve the actual vendor redistribution terms before preparing an archive.
The compact checkpoint evidence records hashes and generation results. A reviewer
will still need the pinned source checkout or a suitably licensed input archive.
Runtime provenance, current ngspice baseline, full outcome retention, evaluation
splits and clean-checkout reproduction remain part of the active JOSS goal.

## Required reference

Use the checksum-pinned ngspice47 CLI and its stock startup file from the
[reference build](building.md). Preflight rejects other versions before corpus
fixtures execute. The stock startup requests eight simulator threads. Preserve
this runtime setting in the manifest. Concurrent corpus timings are not
controlled performance measurements.

## Frozen inputs

The current manifest (`c9ed0320...0f4b033e`, in
`third_party/mixed-signal-baseline/kicad-inputs`) has **34,907 cases**, with
**34,907 primary** and **32,450 isolated/driven** fixtures. Six subcircuits
could not be isolated by the existing helper. It is the historical cohort
(checkpoint 11 evidence) with the subcircuit pin lists read from the whole
`.subckt` card and one tie resistor per distinct pin name: 849 cases have new
fixtures and one (`IR21064A`, a `.SUBCKT` line without pins) has none
([reconciliation](evidence/corpus/2026-12-14-subckt-pins/README.md)).

There are **34,763 distinct primary fixture byte sequences**, **169 excess
occurrences under the old file/name key**, and **652 cases with a recorded
lexical scope**. The source inventory covers 2,073 files.
Another 61,287 recorded declarations have no generated fixture: 57,520 are not
selected by the historical extractors and 3,767 are extracted but receive no
fixture from the generator. These are generator/lexical inventory counts, not
simulator outcome categories.

All current cases were already exposed through the historical experiment.
Freezing them now does not make them untouched hold-outs. A later evaluation
split must disclose that history and identify any newly designed, previously
untested validation inputs.


## Declared scope: PSpice digital interface devices

**89 of the 34,907 cases use PSpice digital interface devices. They are out
of scope and excluded: 89 primary and 89 isolated driven fixtures.** The
in-scope experiment has 34,818 cases and 67,179 fixture runs: 34,818 primary
and 32,361 driven.

The criterion is `pspice-digital-interface-v2`, implemented in
`tools/digital_scope.py`. A fixture is out of scope when its expanded
subcircuit hierarchy contains an `N` or `O` instance with `DGTLNET=`. The
hierarchy is the deck, its includes and every subcircuit body reachable
through `X` cards. A case is out of scope when any of its fixtures is. The
test reads only netlist and library text and uses no simulator outcome.

PSpice digital primitives (`U` cards) are compared. In PSpice compatibility
mode neospice translates them to XSPICE code models as ngspice 47 does and
runs the `.op` in its event engine
([capabilities](capabilities.md)). The 2,142 cases that
reach one are in scope; the digital reference comparison
(`tools/compare_digital_reference.py`, the analog columns within the DC
tolerances and every event value exact) gives them, per variant, 2,071 exact
matches, 40 front-end failure parities and 31 analysis failure parities, with
no mismatch ([phase 2 gate](evidence/mixed-signal/phase2-gate/)). The 153
in-scope cases with XSPICE digital `A` devices give, per variant, 144 exact
matches and 9 front-end failure parities. The
transient comparison (`tools/compare_transient_reference.py`) runs the 150
transient reference cases (PULSE-driven corpus parts with a `.tran`,
`tests/circuits/mixed_signal/tran_reference`) and the dedicated transient fixtures: 150 of 150 reference cases are exact matches
and the 45 fixtures and examples give 42 exact matches, 1 front-end failure
parity and 2 analysis failure parities, with no mismatch
([phase 6 gate](evidence/mixed-signal/phase6-gate/)). From the same 150 parts,
`tools/digital_analysis_set.py` derives 124 `.dc`, 50 AC and 20 noise
reference cases, which `tools/compare_analysis_reference.py` compares: no
mismatch (2 exact `.dc` matches and 122 reference defects of ngspice 47's
hybrid calls outside transient, 50 and 20 exact AC and noise matches). No
corpus case loads a code model added after the `.op` and transient phases, so
the corpus counts above do not change. The scanner
reports them as `pspice_digital`. XSPICE `A` devices with digital code models
reach 153 in-scope cases; the scanner reports them as `xspice_digital`.

The scope is a versioned overlay. It does not edit the frozen manifest:

```sh
python tools/kicad_experiment.py scope --corpus ... --output /path/to/experiment \
  --scope scope.json          # writes neospice-kicad-scope-v1
python tools/kicad_experiment.py verify-scope --corpus ... --output /path/to/experiment \
  --scope scope.json          # rescans; rejects a stale or edited list
```

The overlay names the input manifest by SHA-256. It records the criterion,
the implementation hash and the excluded case IDs. The current overlay is
[`scope-digital-v2.json`](evidence/corpus/2026-12-14-subckt-pins/scope-digital-v2.json),
on manifest `c9ed0320...0f4b033e`.

`run_kicad_experiment.py` evaluates the criterion before preflight. It does
not execute excluded fixtures. It records them in `run.json` as
`out_of_scope_fixtures` and `out_of_scope_by_variant` (category
`digital_interface`), never in `counts_by_variant`. With `--scope FILE`, the
file must reproduce for the selected cases. `compare_kicad_models.py`
reports the same fixtures on a separate `OUT_OF_SCOPE` line and in the saved
`out_of_scope` block. Every corpus summary must state the excluded count
next to the scoped counts.

## Execute with retained outcomes

For the required ngspice47 installation:

```sh
python tools/run_kicad_experiment.py \
  --inputs /path/to/new-experiment \
  --corpus /path/to/KiCad-Spice-Library/Models \
  --output /path/to/new-run \
  --neospice /path/to/neospice \
  --ngspice "$PWD/third_party/ngspice47-reference/cli/bin/ngspice" \
  --spinit "$PWD/third_party/ngspice47-reference/cli/share/ngspice/scripts/spinit" \
  --neospice-source "$PWD" \
  --ngspice-source "$PWD/third_party/ngspice47-reference/ngspice-47.tar.gz" \
  --jobs 2 --timeout 120
```

`--timeout` is the per-simulator wall-clock limit in seconds. The default is
10 s, which is the historical value. On a loaded machine, slow but convergent
decks can exceed 10 s. `run.json` records the limit in `timeout_seconds`.
It also records `source_revisions` for both binaries. For a Git tree, this is
`git describe --always --dirty --tags`, the commit and whether tracked files
are clean. A release archive is recorded by its SHA-256. A binary does not
name its source, so pass the tree it was built from. The neospice tree
otherwise defaults to the Git tree that contains the binary, and the record
marks it `inferred`. The reference is never inferred. The revisions are
checked again at completion. `source_revisions_unchanged` says whether the
tree moved during the run. `tools/compare_kicad_models.py` accepts the same
`--timeout`, `--neospice-source` and `--ngspice-source` options, and its
`--save` output records them.

Use the actual startup file for the selected reference installation. Output must
be new and outside the input/corpus directories. `--case-id case-v1-...` selects
an exact declaration for development checks and always runs all its planned
variants. Omit selectors to run the complete frozen cohort. The chosen case and
fixture list is saved before preflight. Unknown/empty selections fail.

Preflight hashes both binaries, resolved ELF libraries, the explicit system
`spinit` and its static code-model paths. It records reference version output,
runner source hashes, OS/Python information and the selected environment values.
The reference uses `SPICE_SCRIPTS` to locate that startup file and `-n` to disable
personal/local startup files. The system startup still loads. Both simulators use
`ngbehavior=psa`, matching the historical corpus mode. The checked workstation has
no local or user `.spiceinit`/`spice.rc` files. These are declared configuration
choices, not options selected to improve numerical agreement.

Analytical divider and POLY probes must succeed in both engines before any corpus
fixture runs. A real negative control with code models omitted passes the divider
but fails the reference POLY check, correctly rejecting the installation. Static
code-model paths are inventoried. This is not a trace proving every module loaded.
Recursive/dynamic startup dependencies are rejected pending explicit support.
The OSDI branch is not certified by these probes. Full build provenance and any
additional runtime dependency audit still belong in the final release evidence.

The runner derives required public nodes and voltage-source currents from the
limited generated-fixture grammar before execution. All 67,357 frozen fixture
runs (34,907 declaration cases: 34,907 primary runs plus 32,450 isolated driven
variants) pass this grammar check. A required node is named as ngspice 47
`INPgetNetTok` reads the token, so `net_(analog)` requires `v(net_(analog)`.
Matching requires these signals in both
results, plus all non-internal reference outputs. A public name resembling an
internal node still receives a value comparison. The existing symmetric additive
corpus formula is retained: `abs(neo-ng) <= 1e-3*max(abs(neo),abs(ng)) + floor`,
with floor 1e-6 V for voltages and 1e-9 A for currents. This is distinct from
the C++ reference-normalized waveform comparison documented in validation
methods.

### Run record fields

Each simulator record keeps separate facts, none derived from another:

| Field | Meaning |
| --- | --- |
| `diagnostics` | Message lines of stdout and stderr in order (`lines` with `stream`, `count`, `truncated`; at most 50 lines) |
| `last_stage` | `launch`, `read`, `translate`, `expand`, `bind`, `op` or `unknown`, inferred from message text only; `op` for a complete plot |
| `exit_status` | `returncode`, `timed_out`, `launch_error` |
| `plot_complete` | A real Operating Point plot is present, every announced point is in the file and every value is finite |
| `op_columns` | Ordered columns of the Operating Point plot (`index`, `name`, `occurrence`, `key`, `type`, `value`); `null` without a plot |
| `extra_analyses` | Every other plot in the file (`plotname`, `flags`, `num_vars`, `num_points`, `complete`), for example the transient of an analysis card inside an included library |
| `suppressed_failure_class` | A message class that did not reject the run (below), else `null` |

ngspice 47 cuts XSPICE branch vectors at `#branch` when it writes a raw file
(`frontend/outitf.c:1022-1041`), so two auto-bridged DACs give two columns named
`i(auto_dac3)`. Columns are never merged. The `occurrence` of a repeated name is its
ordinal in file order. `values` keys a repeated name as `name#<occurrence>` for every
occurrence; a name that occurs once keeps its plain key. The raw file does not carry the
internal name. `assign_internal_names` in `tools/compare_kicad_models.py` maps each column
to the full vector name (`auto_dac3#branch_1_0`) from the shared library's vector list.
That list is the reverse of the file order, so the k-th column of a name takes the k-th
vector of that name counted from the end of the library list. The C++ runner
(`NgspiceRunner::run_op_columns`) keeps full name, display name and raw-file ordinal for
each column, and `read_dc()` additionally keeps them in `last_dc_columns()`.

A plot with zero columns (a pure digital `.op`) is valid and gives `values == {}`. The
Operating Point plot is chosen by plot name. No other plot substitutes for it.

With `--tolerate-definition-messages`, message-only failure classes (`input_file_error`,
`parse_error`, `reported_error`) do not reject a run that exits 0 with a complete Operating
Point plot: the run did not depend on the definition the message names. The message stays
in `diagnostics`, and the class is recorded in `suppressed_failure_class`. The option is
off by default because the analog gate classifies such runs as failures. On a deterministic
2,514-case in-scope sample (every 13th case ID, 4,837 fixtures) it changes eight fixtures:
seven where neospice exits 0 with a complete plot and warnings that contain the word
"unknown", one where ngspice 47 prints `Error: Bad switch model` and completes. Analysis,
runtime-environment and process failures, timeouts and runs without a complete plot are
rejected either way.

## Parity accounting after a run

Two tools read a finished run and simulate nothing with neospice.

`tools/reference_stability.py` reruns ngspice 47, with the same binary,
startup file and options, on two copies of each fixture that has a reference
operating point. One copy scales every top-level numeric R value by 1+1e-6; the
other scales every top-level numeric DC V/I value by the same factor. A fixture
is UNSTABLE when a perturbed reference result fails the corpus comparison
against the unperturbed one in either direction, or when ngspice 47 fails on a
perturbed deck. The rule ignores the neospice result.

`tools/parity_report.py` combines the run, the stability output and
`tools/ngspice47_corpus_defects.json`, the list of proven ngspice 47 defects.
Each defect has a pattern. A fixture belongs to a defect when a card reachable
from it matches the pattern, whatever the fixture's outcome. The one listed
defect is 47's PSpice-mode `pwrs`; `ParserPsaCompare.PwrsNegativeBaseIsPspiceNotNgspice47`
pins its values.

Static criteria explain NG_ONLY fixtures. Each criterion names an input
construct that neospice rejects with an `UnsupportedInputError`:

- `xspice-code-models-v1`: an A instance with a resolvable model;
- `unimplemented-device-types-v1`: an N, P, U or Y instance that names a model;
- `unimplemented-model-selection-v1`: an M instance whose NMOS/PMOS model, after
  the PSpice-mode level remap, selects BSIM3v0/v1, BSIM4v5/v6, HiSIM_HV 1.x or
  MOS levels 55, 56, 57 or 60;
- `switch-control-not-v-source-v1`: a W instance controlled by an E, H or B
  instance;
- `voltage-source-rf-port-v1`: a V instance with a `PORTNUM`, `PWR` or `FREQ`
  parameter after its nodes (47 builds an RF port or replaces the waveform by the
  port source);
- `temperature-expression-model-v1`: a model whose LEVEL or `T_*` selector, or
  any LTRA parameter, is an expression of TEMPER;
- `device-head-separators-v1`: an E, F, G or H card whose `MIFgettok` and
  white-space readings disagree on POLY, or a top-level card whose name or node
  tokens hold zero or several `INPgetNetTok` fields and whose model no card
  with one field per such token names (an S or W card with a PSpice switch
  model that becomes a code model is exempt).

The `ngbehavior` refusals (`hs`, `lt`, `ki`, `s3`, `eg`, `spe`) have no static
criterion: they depend on the run command, and the corpus always runs
`-D ngbehavior=psa`, so no fixture reaches them.

A compared fixture is MATCH, MISMATCH, or NG_ONLY with no criterion. An
unexplained NG_ONLY counts as a failure. The report gives
`MATCH / compared` per variant over:

- all compared fixtures;
- STABLE fixtures outside every defect;
- UNSTABLE fixtures;
- each defect.

It lists every failure by name, and every compared fixture that a criterion
flags.

## Generated internal observables

`is_internal_var` in `tools/compare_kicad_models.py` decides which reference
outputs are generated internals rather than circuit observables. Subcircuit
expansion names (`.x`, `x1.`, `x2.` prefixes) are excluded, and so are the
VDMOS nodes ngspice 47 creates in `vdmosset.c` through
`CKTmkVolt(ckt, VDMOSname, ...)`:

```
v\(m[^()#]*#(?:gate|body_diode)\)      case-insensitive, full match
```

The rule is bounded by what ngspice 47 actually prints, enumerated by running
the reference over the VDMOS option space rather than inferred from the source:

| Model option | Generated raw variable |
|---|---|
| `Rg>0` | `v(<inst>#gate)` |
| `Rb>0` | `v(<inst>#body_diode)` |
| `Rd>0`, `Rs>0` | none printed, although `show` confirms both resistances are applied |
| `Rds`, `Rq` | none |
| `thermal` with `Rthjc` | `v(<inst>#cktTemp)`, `v(<inst>#VdevTemp)` |

The thermal names are deliberately **not** excluded. Exclusion is only valid
where neospice models the same node and merely keeps it private, which
`ucb_declare_internal_nodes` does for the gate and body-diode nodes
(`__<inst>_gate`, `__<inst>_body_diode`, both marked internal and therefore not
exported). neospice has no thermal network and explicitly rejects active self-heating.
See the [VDMOS boundary](vdmos-compatibility.md#thermal-vdmos-self-heating-is-rejected-explicitly).
No corpus model declares `Rthjc`/`Rthca`, so this affects no frozen fixture.

Two properties keep the exclusion honest on the paper execution path,
`run_kicad_experiment.compare_outcomes`. An explicitly required fixture port is
always compared even when its name matches the pattern, so the filter can never
remove a signal the fixture declares. And every excluded reference signal is
listed per fixture in `excluded_reference_signals`, so the comparison set is
auditable rather than implicit. Only names the reference emits are affected.
Neospice never produces these names.

`compare_kicad_models.compare_values(external_only=True)` shares the same
`is_internal_var` classifier but has no required-port override: it drops every
matching name unconditionally. That is the historical adaptive rescue workflow
described above, not the paper experiment path, and no reported corpus outcome
comes from it.

At an operating point the excluded values carry no information: the gate node
sits exactly at the gate terminal voltage because no DC gate current flows, and
the body-diode node sits within 1e-13 V of ground. `Rg`/`Rb` are unobservable
at DC in either engine. VDMOS AC and noise, where these nodes would matter,
fail explicitly as unsupported.

`VDMOSValidation.GeneratedInternalNodesAreModeledButPrivate` holds both halves
of this argument: that neospice allocates exactly the two internal nodes and
keeps them private, and that ngspice 47 prints no generated name for that deck
outside the documented pattern. A new generated observable fails that test
rather than becoming an unexplained corpus mismatch.

Each `cases/<case-id>/<variant>/` directory retains the materialized deck,
commands, process statuses, stdout/stderr, raw output when produced, parsed
operating-point values and comparisons. Process/analysis failures, timeouts and
invalid results remain failures even if partial raw data exists. A fixture result
is never replaced by its rescue. Failure labels are diagnostic classifications.
Raw evidence remains available to refine them during triage.

Work submission and result retention are bounded in memory. `progress.json`
reports live counts every 100 fixtures. `run.json` is the authoritative plan and
completion record. It starts with `complete: false` and becomes complete only
after all planned fixtures finish and input/runtime/source integrity checks pass.
Partial runs keep their evidence and must not be summarized as full experiments.
There is no resume command yet: inspect the live process before considering a
new run, and never treat a temporary observation timeout as process termination.

`OPENBLAS_NUM_THREADS` and `OMP_NUM_THREADS` are set to 1 and recorded. Subprocess
wall times include startup and may overlap other jobs. They are diagnostic
throughput measurements, not paired benchmark samples or paper speedup evidence.
The final compatibility report must retain primary/rescue denominators, failed
rescues, nontrivial excitation, duplicate/scoped binding limitations and all
outcome categories. A MATCH is not independent physical-model validation.


Reference acquisition and source hashes are documented in the
[reference setup](ngspice47-reference.md).

## Recorded experiments

[Checkpoint 29 summary](evidence/joss/2026-09-11-checkpoint29-stage2-corpus-run47-summary.json)
and its [ledger](evidence/joss/2026-09-11-checkpoint29-stage2-corpus-run47-records.json.gz)
retain the dated run. The [corpus triage](corpus-mismatch-triage.md) classifies
checkpoint 36 mismatches.

The [digital scope recomputation](evidence/corpus/2026-11-04-digital-scope/README.md)
applies the v1 scope (`pspice-digital-primitives-v1`, which also excluded
every case with PSpice digital primitives) to checkpoint 36 and to the
2026-10-28 run without new simulation. In both runs, 2,231 cases are out of
scope and excluded.

The [v2 corpus run](evidence/corpus/2026-12-14-full-run-v2/README.md)
(2026-12-14, branch `mixed-signal`) runs every case under the v2 scope: 89
cases per variant are out of scope. Its comparison with the run at the
evidence tag, per fixture, is in that README.

| Run | Variant | MATCH | MISMATCH | NEO_ONLY | NEO_TRIVIAL | NG_ONLY | BOTH_FAIL | In scope | Out of scope |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| checkpoint 36 | primary | 19,923 | 866 | 3,852 | 3,809 | 224 | 4,003 | 32,677 | 2,231 |
| checkpoint 36 | driven | 22,340 | 781 | 5,324 | 0 | 493 | 1,282 | 30,220 | 2,231 |
| 2026-10-28 | primary | 20,117 | 864 | 3,856 | 4,052 | 30 | 3,758 | 32,677 | 2,231 |
| 2026-10-28 | driven | 22,773 | 779 | 5,339 | 0 | 59 | 1,270 | 30,220 | 2,231 |
| 2026-12-14 (v2) | primary | 22,843 | 3 | 2,937 | 1,142 | 0 | 7,893 | 34,818 | 89 |
| 2026-12-14 (v2) | driven | 25,755 | 23 | 1,994 | 0 | 1 | 4,588 | 32,361 | 89 |

The 2026-10-28 run used a 10 s timeout on a loaded host and is
development-only. [JOSS progress](joss-progress.md) tracks final-candidate
validation. Do not pool primary and driven outcomes into one matched-model
percentage. Minimal OP fixtures do not certify transient, AC or noise behavior.
