# Mixed-signal branch evidence

- `phase0/ctest-baseline.txt`: the full test suite at the branch point (1,931
  passed, 1 self-skipped).
- `analog-baseline.json`: the frozen analog invariant (design section 5). 63,372
  decks: 477 repository decks under `tests/circuits` and `tests/regression`
  (excluding `tests/circuits/mixed_signal/`) and 62,895 in-scope KiCad
  fixtures in both variants. Per deck: exit status and hashes of the normalized
  raw file, normalized stdout/stderr, signal names and time grid
  (`tools/deterministic_output.py`). Every deck was run twice at freeze; none was
  nondeterministic. Every record is the result of the binary built at the
  branch point (`neospice_sha256`). The KiCad decks of the 96 cases whose
  fixtures the subcircuit pin parsing changed
  (`../corpus/2026-12-14-subckt-pins/`) were frozen again with that binary
  (`tools/analog_baseline.py refreeze`, recorded under `refrozen`): 190 decks
  run twice, none nondeterministic, and the two decks of `IR21064A`, which no
  longer has a fixture, removed. The 76 cases whose fixtures then lost a
  repeated tie resistor were frozen again the same way (152 decks, none
  nondeterministic; the records of the two `NTJD1155L` decks changed).
- `failure-to-success.md` (when present): decks that failed in the baseline and
  now succeed, each with its ngspice 47 comparison. `check` accepts no other
  change.
- `d_hi-defect.md`: evidence for the plain-gate `$D_HI` reference defect.
- `accepted-log-changes.json`: deck logs that may differ from the baseline.
  Each entry names a deck, the stream that changed (`stdout` or `stderr`), a
  category, the reason, the frozen io hash and the exact new io hash; `check
  --accepted` passes such a deck only when its exit status, raw file, signal
  names and grid are identical and its log has exactly the listed hash. Any
  other change still fails, and so does an entry whose change did not happen.
  Every entry records the ngspice 47 comparison for the same deck and
  invocation. The categories:
  - `translator-warning-ngspice47`: stdout gains ngspice 47's U-device
    translator lines; they match 47's, or 47 stops before it translates, with
    the stage named.
  - `inp-casefix-ngspice47`: names in neospice's messages have the characters
    that are neither printable nor white space replaced by `_`, as ngspice 47
    `inp_casefix` does to every card before expansion (`inp.c:813-817`). The
    evidence is `match` (each changed name is a token of 47's output or of a
    raw variable name), `fails-before-casefix` (47 stops at its UTF-8 check or
    at an include file it cannot read) or `fails-before-card` (47 stops in the
    numparam substitution, before any card is parsed). A translator entry whose
    log also changed this way keeps its category and records the casefix
    evidence under `inp_casefix`.
  - `a-card-model-name-mif-gettok`: an `A` card's model name as `MIF_INP2A`
    reads it; the deck still fails with "unable to find definition of model".
  - `numparam-code-model-value-ngspice47`: a code-model `.model` value that
    numparam cannot evaluate stops the deck as in 47.
  - `utf8-syntax-check-ngspice47`: a deck that already failed now stops at
    ngspice 47's UTF-8 check (`utf8_syntax_check`, `inpcom.c:9749-9771`) with
    47's three message lines and exit status, byte for byte.
  - `utf8-micro-sign-ngspice47`: a message that quoted a micro sign is gone,
    because `utf8_check` reads the sign as `u`, as in 47.
  - `a-card-numparam-substitute-ngspice47`, `a-card-too-few-nodes-ngspice47`,
    `a-card-poly-coef-mif-ngspice47`: an `A` deck that stopped at the A-device
    refusal now stops where 47 stops, with 47's message (`Cannot compute
    substitute`, `too few nodes`, the POLY `MIF-ERROR`).
  - `duplicate-instance-ngspice47`, `poly-coef-mif-ngspice47`: a deck that
    already failed now stops at a repeated instance name ("device already
    exists, bail out") or at a POLY coefficient that is not a number
    (`MIF-ERROR ... Bad real value`), as 47 does
    (`../corpus/2026-12-14-subckt-pins/`). 47 fails every one of these decks;
    the evidence says whether it stops with the same message or earlier.
    One `fairchild_NMOS.lib` deck never finishes in 47 (an endless loop in
    `get_number_terminals`, recorded in its entry).
  - `library-duplicate-ignored`: a deck that already failed gains the warning
    for a repeated instance name at the top level of an included library,
    whose second card neospice ignores (library-text policy).
  `tools/accepted_log_changes.py` builds the translator, casefix and UTF-8
  entries from the changed decks. It runs the frozen binary and the new one,
  and ngspice 47 where needed; `--merge` keeps the other entries.
- `accepted-outcome-changes.json`: frozen successes whose outcome may differ
  from the baseline. Each entry names a deck, a kind (`success-to-failure`,
  `raw-change` or `raw-change-ngspice47-fails`), a category, the reason, the
  hash of the frozen record, the exact new record (every field) and its hash,
  and the ngspice 47 evidence (exit status and message lines for a failure;
  the frozen, new and 47 values of every changed signal for a raw change; for
  `raw-change-ngspice47-fails`, a success whose values change on a deck that
  47 fails, 47's nonzero exit status and message). The categories besides the
  UTF-8 ones: `duplicate-instance-ngspice47` and `poly-coef-mif-ngspice47`
  (successes that now stop as 47 does) and `library-duplicate-ignored` (the
  44 `NECbjt.lib` decks whose library repeats top-level cards; 47 stops at
  line 986, neospice ignores the second cards). `check --accepted-outcomes`
  passes such a deck only when both hashes agree. Any other change of a
  success still fails, and so does an entry whose change did not happen. A deck
  is listed in one of the two files at most. `tools/accepted_outcome_changes.py`
  builds the entries.
- `success-to-failure.md`: the outcome changes that the UTF-8 check makes
  (594 successes that stop at the check, as in 47; three raw files that take
  47's micro-sign values) and the log-only UTF-8 changes, with the ngspice 47
  result of each.
- `optran-constants-analog-impact.json`: the 993 analog baseline records that
  change if the analog OPtran takes ngspice 47's default step and final time
  (`100 * 1e-9`, `10 * 1e-6`) in place of the literals it keeps, each with its
  ngspice 47 comparison (values closer, farther or tied, within the KiCad
  tolerances before and after, or no 47 values). The analog path keeps the
  literals on this branch; see "Results differ: neospice deviations not yet
  fixed" in `docs/source-compatibility.md`.
- `phase2-gate/`: the phase 2 gate (plan task 2.11) on the reference set of
  the fixtures with the full subcircuit pin list
  (`../corpus/2026-12-14-subckt-pins/`). `digital-reference.jsonl.gz` and
  `digital-reference-summary.json` are the output of
  `tools/compare_digital_reference.py --cli build/neospice -j 8` (4,768 case
  fixtures: 4,430 exact match, 98 front-end failure parity, 62 analysis
  failure parity, 178 excluded interface, 0 mismatch; per variant `U` 2,071
  exact, 40 front end, 31 analysis and `A` 144 exact, 9 front end).
  `front-end-expand.json.gz` and `front-end-expand-summary.json` are the
  output of `tools/compare_front_end.py --stage expand` (4,376 match, 276
  stage match, 116 mismatches, all the known difference for analysis cards of
  included files).
- `phase3-gate/`: the phase 3 gate (plan task 3.11) for the tree with the
  transient event engine. `transient-reference.jsonl.gz`,
  `transient-reference-summary.json` and `transient-reference-table.md` are the
  output of `tools/compare_transient_reference.py --cli build/neospice --set
  tran_reference --set tran --set trace_smoke --set models -j 8` (201 cases:
  198 exact match, 1 front-end failure parity, 2 analysis failure parity, 0
  analog-step difference, 0 mismatch; by set: 150 of 150 `tran_reference`, 32
  of 35 `tran`, 4 of 4 `trace_smoke`, 12 of 12 `models`).
  `digital-reference-rerun.jsonl.gz` and `digital-reference-rerun-summary.json`
  are the phase 2 `.op` gate (`tools/compare_digital_reference.py`) run again
  on this tree, with the fixtures of that time (manifest `7c205dd8...46e1cf`):
  2,834 exact match, 1,716 front-end failure parity, 40 analysis failure
  parity, 178 excluded interface, 0 mismatch. `baseline-check.txt` is the output of
  `scripts/analog-baseline-check.sh`. The opt-in ctest `digital_transient_subset`
  (`-DNEOSPICE_DIGITAL_REFERENCE_GATE=ON`, `ctest -L digital_reference`) runs the
  comparison on `tests/regression/digital_transient_subset.txt`.
- `phase6-defects/`: the evidence for the ngspice 47 defects in event `.dc`,
  AC and noise that neospice does not copy (hybrid calls cut short outside
  transient; the step label of event results in a resistance sweep and at an
  OPtran sweep point; AC and noise continuing after a failed event operating
  point), and for `d_source` with an empty table, where neospice gives 47's
  result. `README.md` gives the source lines and measured results per item;
  `reference/` holds the reference CLI output of every run of the decks in
  `tests/circuits/mixed_signal/analyses/defects/`, which that directory's
  `reproduce_evidence.py` regenerates and checks (it needs `NGSPICE47_ROOT`
  and gdb).
- `phase6-gate/`: the phase 6 gate (plan task 6.14) for the tree with event
  `.dc`, AC and noise, the phase 6 code models and `eprint`. Each run has a
  per-case JSONL (`*.jsonl.gz`, the tool's `--out`, with the first difference
  and the evidence of every case), a summary (`*-summary.json`) and a table
  (`*-table.md`):
  - `analysis-reference`: `tools/compare_analysis_reference.py --cli
    build/neospice` over every set it knows (`--set` `dc`, `ac`, `noise`,
    `order`, `eprint`, `defects`, `dc_reference`, `ac_reference`,
    `noise_reference`, `-j 6`). 241 cases: 105 exact match, 132 reference
    defect (125 `hybrid_truncation`, 3 `res_sweep_label`, 1 `optran_label`,
    2 `unchecked_ac_op`, 1 `real_to_v_gain`), 1 excluded interface
    (`hertz_operating_point`), 3 analysis failure parity, 0 mismatch. By set:
    `dc_reference` 2 exact and 122 defects of 124; `ac_reference` 50 and
    `noise_reference` 20 exact; the 47 `analyses/` decks 33 exact, 10
    defects, 1 excluded, 3 failure parities.
  - `transient-reference`: `tools/compare_transient_reference.py --set
    tran_reference --set tran --set trace_smoke --set models -j 6`. 211
    cases: 208 exact match (the 198 of phase 3 and the ten ngspice example
    decks of `tran/examples`; the two `pll` examples are excluded in
    `tran/examples/excluded.ndjson`: BSIM4 4.5.0, an analog gap), 1
    front-end failure parity, 2 analysis failure parity, 0 mismatch.
  - `model-fixtures-analysis`: `compare_analysis_reference.py --dir` each of
    `tests/circuits/mixed_signal/models/{file_sources,lut_pwm,real}`, every
    deck (`.op`, `.dc`, AC, `.tran`). 68 cases: 58 exact match, 4 reference
    defect (2 `hybrid_truncation`, 2 `real_to_v_gain`), 1 front-end failure
    parity, 5 analysis failure parity, 0 mismatch.
  - `model-fixtures-transient`: `compare_transient_reference.py --dir` the
    same directories, restricted with `--subset` to their 59 `.op` and
    `.tran` decks (the tool compares a plot as a transient or an operating
    point and an `eprint` with the cold golden, so the 9 `.dc` and AC decks
    are the analysis tool's). 59 cases: 51 exact match, 2 reference defect
    (`real_to_v_gain`), 1 front-end failure parity, 5 analysis failure
    parity, 0 mismatch.
  - Every `eprint` comparison of these runs is equal; the one case without
    neospice text is the excluded `ac/ac_hertz`, which neospice refuses.
  - `reference-defects.md`: every `reference_defect` case with its reason
    and evidence, and the two proven 47 output defects that no case status
    shows (the AC frequency's imaginary part, `.options interp` raw rows).
  - `digital-reference-rerun.jsonl.gz` and
    `digital-reference-rerun-summary.json`: the phase 2 `.op` gate
    (`tools/compare_digital_reference.py -j 6`) on this tree, with the
    fixtures of that time: the same counts as at the phase 3 gate.
  - `baseline-check.txt`: the output of `scripts/analog-baseline-check.sh`
    (`JOBS=6`): 63,374 decks, the 154 failure->success decks listed in
    `failure-to-success.md` (the same as at the phase 3 gate) and no other
    difference; the accepted log and outcome changes are those of the
    phase 3 gate.
  The opt-in ctest `digital_analysis_subset` (`-DNEOSPICE_DIGITAL_REFERENCE_GATE=ON`,
  `ctest -L digital_reference`) runs the analysis comparison on
  `tests/regression/digital_analysis_subset.txt`.

Run the check with `scripts/analog-baseline-check.sh` after rebuilding
`build/neospice` (`--repo-only` checks only the repository decks, in seconds).
The frozen KiCad inputs live in `third_party/mixed-signal-baseline/kicad-inputs`
(gitignored, 480 MB, manifest `c9ed0320...0f4b033e`); regenerate them with
`tools/kicad_experiment.py freeze`. The check names the v1 scope overlay, whose
manifest is an earlier freeze: `analog_baseline.py` accepts it when every
excluded case ID is a case of the inputs and the in-scope KiCad decks are
exactly the decks of the baseline.
