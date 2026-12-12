# Mixed-signal branch evidence

- `phase0/ctest-baseline.txt`: the full test suite at the branch point (1,931
  passed, 1 self-skipped).
- `analog-baseline.json`: the frozen analog invariant (design section 5). 63,374
  decks: 477 repository decks under `tests/circuits` and `tests/regression`
  (excluding `tests/circuits/mixed_signal/`) and 62,897 in-scope KiCad
  fixtures in both variants. Per deck: exit status and hashes of the normalized
  raw file, normalized stdout/stderr, signal names and time grid
  (`tools/deterministic_output.py`). Every deck was run twice at freeze; none was
  nondeterministic.
- `failure-to-success.md` (when present): decks that failed in the baseline and
  now succeed, each with its ngspice 47 comparison. `check` accepts no other
  change.
- `d_hi-defect.md`: evidence for the plain-gate `$D_HI` reference defect.

Run the check with `scripts/analog-baseline-check.sh` after rebuilding
`build/neospice` (`--repo-only` checks only the repository decks, in seconds).
The frozen KiCad inputs live in `third_party/mixed-signal-baseline/kicad-inputs`
(gitignored, 480 MB); regenerate them with `tools/kicad_experiment.py freeze`.
The regenerated manifest's SHA-256 differs from the archived scope manifest
because the manifest embeds the hash of `tools/compare_kicad_models.py`; the
case count, fixture count and excluded case IDs match, which `analog_baseline.py`
checks.
