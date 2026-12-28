# Mixed-signal evidence

Index of the evidence for the digital and mixed-signal work. It has two parts:
the analog invariant (analog results do not change) and the digital gates
(neospice matches ngspice 47). Directories are dated records of the run they
name. The cases and their ngspice 47 observations are described in the
[digital reference set](../corpus/2026-12-digital-reference/README.md), and the
scope rule in [digital scope v2](../corpus/2026-12-12-digital-scope-v2/README.md).

## Analog invariant

Check with `scripts/analog-baseline-check.sh` after rebuilding `build/neospice`
(`--repo-only` checks only the repository decks, in seconds).

| File | Proves |
| --- | --- |
| `phase0/ctest-baseline.txt` | The full test suite at the branch point: 1,931 passed, 1 self-skipped |
| `analog-baseline.json` | The frozen analog invariant: 63,372 decks (477 repository decks under `tests/circuits` and `tests/regression`, excluding `tests/circuits/mixed_signal/`, and 62,895 in-scope KiCad fixtures in both variants). Per deck: exit status and hashes of the normalized raw file, stdout/stderr, signal names and time grid (`tools/deterministic_output.py`). Every deck ran twice at freeze, none nondeterministic. Every record is from the binary at the branch point (`neospice_sha256`) |
| `failure-to-success.md` | Decks that failed in the baseline and now succeed, each with its ngspice 47 comparison. `check` accepts no other change |
| `accepted-log-changes.json` | Decks whose logs may differ from the baseline (categories below) |
| `accepted-outcome-changes.json` | Frozen successes whose outcome may differ (categories below) |
| `success-to-failure.md` | The outcome changes of the UTF-8 check (594 successes that stop at the check, as in 47; three raw files that take 47's micro-sign values) and the log-only UTF-8 changes, with the ngspice 47 result of each |
| `optran-constants-analog-impact.json` | The 993 baseline records that change if the analog OPtran took ngspice 47's default step and final time (`100 * 1e-9`, `10 * 1e-6`) instead of the literals it keeps, each with its ngspice 47 comparison. See "Results differ: neospice deviations not yet fixed" in `docs/source-compatibility.md` |
| `d_hi-defect.md` | The plain-gate `$D_HI` reference defect |

The frozen KiCad inputs are in `third_party/mixed-signal-baseline/kicad-inputs`
(gitignored, 480 MB, manifest `c9ed0320...0f4b033e`). Regenerate them with
`tools/kicad_experiment.py freeze`. The check names the v1 scope overlay, whose
manifest is an earlier freeze: `analog_baseline.py` accepts it when every
excluded case ID is a case of the inputs and the in-scope KiCad decks are
exactly the decks of the baseline.

The baseline was refrozen with the binary of the subcircuit pin parsing
([`../corpus/2026-12-14-subckt-pins/`](../corpus/2026-12-14-subckt-pins/)),
recorded under `refrozen`:

- the KiCad decks of the 96 cases whose fixtures the pin parsing changed: 190
  decks run twice, none nondeterministic, and the two decks of `IR21064A`
  (which no longer has a fixture) removed;
- the 76 cases whose fixtures then lost a repeated tie resistor: 152 decks,
  none nondeterministic; the records of the two `NTJD1155L` decks changed.

### Accepted changes

`check --accepted` and `--accepted-outcomes` pass a deck only when the listed
hashes match exactly; any other change fails, and so does an entry whose change
did not happen. A deck is in one of the two files at most. Every entry carries
the ngspice 47 comparison of the same deck.

Log changes (`tools/accepted_log_changes.py` builds the translator, casefix
and UTF-8 entries; `--merge` keeps the others). The exit status, raw file,
signal names and grid must be identical:

| Category | Change |
| --- | --- |
| `translator-warning-ngspice47` | stdout gains 47's U-device translator lines; they match 47's, or 47 stops before it translates |
| `inp-casefix-ngspice47` | characters that are neither printable nor white space become `_` in messages, as `inp_casefix` does (`inp.c:813-817`). Evidence: `match`, `fails-before-casefix` or `fails-before-card` |
| `a-card-model-name-mif-gettok` | an `A` card's model name as `MIF_INP2A` reads it; the deck still fails |
| `numparam-code-model-value-ngspice47` | a code-model `.model` value that numparam cannot evaluate stops the deck as in 47 |
| `utf8-syntax-check-ngspice47` | a failing deck stops at 47's UTF-8 check (`inpcom.c:9749-9771`), byte for byte |
| `utf8-micro-sign-ngspice47` | a message that quoted a micro sign is gone (`utf8_check` reads it as `u`) |
| `a-card-numparam-substitute-ngspice47`, `a-card-too-few-nodes-ngspice47`, `a-card-poly-coef-mif-ngspice47` | an `A` deck now stops where 47 stops, with 47's message |
| `duplicate-instance-ngspice47`, `poly-coef-mif-ngspice47` | a failing deck stops at a repeated instance name or at a POLY coefficient that is not a number, as in 47. One `fairchild_NMOS.lib` deck never finishes in 47 (an endless loop in `get_number_terminals`) |
| `library-duplicate-ignored` | a failing deck gains the warning for a repeated top-level instance name in an included library; the second card is ignored |

Outcome changes (`tools/accepted_outcome_changes.py` builds the entries). Kinds:
`success-to-failure`, `raw-change`, `raw-change-ngspice47-fails`. Each entry
holds the hash of the frozen record, the exact new record and its hash, and the
47 evidence (exit status and message lines, or the frozen, new and 47 values of
every changed signal). Besides the UTF-8 categories: `duplicate-instance-ngspice47`
and `poly-coef-mif-ngspice47` (successes that now stop as 47 does) and
`library-duplicate-ignored` (the 44 `NECbjt.lib` decks; 47 stops at line 986,
neospice ignores the second cards), and `amd-lu-row-weighted-pivots`
(`tests/circuits/opa1632_test.cir`, written by hand: other pivots change the
rounding of the AC values, and the entry summarizes their distance from 47).

## Digital gates

Each gate directory holds per-case JSONL (`*.jsonl.gz`, with the first
difference and the evidence of every case), a summary (`*-summary.json`) and a
table (`*-table.md`).

### `phase2-gate/`: `.op`

Reference set: the fixtures with the full subcircuit pin list.

- `digital-reference.jsonl.gz`, `digital-reference-summary.json`:
  `tools/compare_digital_reference.py --cli build/neospice -j 8`. 4,768 case
  fixtures: 4,430 exact match, 98 front-end failure parity, 62 analysis failure
  parity, 178 excluded interface, 0 mismatch. Per variant: `U` 2,071 exact, 40
  front end, 31 analysis; `A` 144 exact, 9 front end.
- `front-end-expand.json.gz`, `front-end-expand-summary.json`:
  `tools/compare_front_end.py --stage expand`. 4,376 match, 276 stage match, 116
  mismatches, all the known difference for analysis cards of included files.

### `phase3-gate/`: transient

- `transient-reference.*`, `transient-reference-table.md`:
  `tools/compare_transient_reference.py --cli build/neospice --set
  tran_reference --set tran --set trace_smoke --set models -j 8`. 201 cases: 198
  exact, 1 front-end failure parity, 2 analysis failure parity, 0 analog-step
  difference, 0 mismatch. By set: 150 of 150 `tran_reference`, 32 of 35 `tran`,
  4 of 4 `trace_smoke`, 12 of 12 `models`.
- `digital-reference-rerun.*`: the `.op` gate on this tree, with the fixtures of
  that time (manifest `7c205dd8...46e1cf`): 2,834 exact, 1,716 front-end failure
  parity, 40 analysis failure parity, 178 excluded interface, 0 mismatch.
- `baseline-check.txt`: output of `scripts/analog-baseline-check.sh`.
- The opt-in ctest `digital_transient_subset`
  (`-DNEOSPICE_DIGITAL_REFERENCE_GATE=ON`, `ctest -L digital_reference`) runs
  the comparison on `tests/regression/digital_transient_subset.txt`.

### `phase6-gate/`: `.dc`, AC, noise, code models, `eprint`

- `analysis-reference`: `tools/compare_analysis_reference.py --cli build/neospice`
  over every set (`dc`, `ac`, `noise`, `order`, `eprint`, `defects`,
  `dc_reference`, `ac_reference`, `noise_reference`; `-j 6`). 241 cases: 105
  exact, 132 reference defect (125 `hybrid_truncation`, 3 `res_sweep_label`, 1
  `optran_label`, 2 `unchecked_ac_op`, 1 `real_to_v_gain`), 1 excluded interface
  (`hertz_operating_point`), 3 analysis failure parity, 0 mismatch. By set:
  `dc_reference` 2 exact and 122 defects of 124; `ac_reference` 50 and
  `noise_reference` 20 exact; the 47 `analyses/` decks 33 exact, 10 defects, 1
  excluded, 3 failure parities.
- `transient-reference`: `compare_transient_reference.py --set tran_reference
  --set tran --set trace_smoke --set models -j 6`. 214 cases: 211 exact (the 198
  above and the 13 decks of `tran/examples`), 1 front-end failure parity, 2
  analysis failure parity, 0 mismatch. The two `pll` examples are excluded in
  `tran/examples/excluded.ndjson`: their `uic` start is an ngspice 47 defect
  ([detail](../../source-compatibility.md#repeated-uic-load-in-event-circuits)).
  Their `-noopalter` twins are cases and match exactly.
- `model-fixtures-analysis`: `compare_analysis_reference.py --dir` each of
  `tests/circuits/mixed_signal/models/{file_sources,lut_pwm,real}`, every deck.
  68 cases: 58 exact, 4 reference defect (2 `hybrid_truncation`, 2
  `real_to_v_gain`), 1 front-end failure parity, 5 analysis failure parity, 0
  mismatch.
- `model-fixtures-transient`: `compare_transient_reference.py --dir` the same
  directories, restricted with `--subset` to their 59 `.op` and `.tran` decks
  (the 9 `.dc` and AC decks are the analysis tool's). 59 cases: 51 exact, 2
  reference defect (`real_to_v_gain`), 1 front-end failure parity, 5 analysis
  failure parity, 0 mismatch.
- Every `eprint` comparison of these runs is equal; the one case without
  neospice text is the excluded `ac/ac_hertz`, which neospice refuses.
- `reference-defects.md`: every `reference_defect` case with its reason and
  evidence, and the two proven 47 output defects that no case status shows (the
  AC frequency's imaginary part, `.options interp` raw rows).
- `digital-reference-rerun.*`: the `.op` gate on this tree; same counts as the
  transient gate.
- `baseline-check.txt`: `scripts/analog-baseline-check.sh` (`JOBS=6`): 63,374
  decks, the 154 failure-to-success decks of `failure-to-success.md` (as at the
  transient gate) and no other difference.
- The opt-in ctest `digital_analysis_subset` runs the analysis comparison on
  `tests/regression/digital_analysis_subset.txt`.

### `phase6-defects/`: ngspice 47 defects not copied

`README.md` gives the source lines and measured results per item:

- hybrid calls cut short outside transient;
- the step label of event results in a resistance sweep and at an OPtran sweep
  point;
- AC and noise continuing after a failed event operating point;
- `d_source` with an empty table, where neospice gives 47's result.

`reference/` holds the reference CLI output of every run of the decks in
`tests/circuits/mixed_signal/analyses/defects/`, which that directory's
`reproduce_evidence.py` regenerates and checks (needs `NGSPICE47_ROOT` and gdb).
