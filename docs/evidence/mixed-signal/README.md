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
  `tools/accepted_log_changes.py` builds the translator and casefix entries
  from the changed decks. It runs the frozen binary and the new one, and
  ngspice 47 where needed; `--merge` keeps the other entries.
- `success-to-failure.md`: the decks whose outcome a port of ngspice 47's UTF-8
  check would change (594 successes that 47 stops at that check, three raw
  files that would take 47's micro-sign values), with the ngspice 47 result of
  each. The port is not in the tree.

Run the check with `scripts/analog-baseline-check.sh` after rebuilding
`build/neospice` (`--repo-only` checks only the repository decks, in seconds).
The frozen KiCad inputs live in `third_party/mixed-signal-baseline/kicad-inputs`
(gitignored, 480 MB); regenerate them with `tools/kicad_experiment.py freeze`.
The regenerated manifest's SHA-256 differs from the archived scope manifest
because the manifest embeds the hash of `tools/compare_kicad_models.py`; the
case count, fixture count and excluded case IDs match, which `analog_baseline.py`
checks.
