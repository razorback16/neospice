# Final KiCad corpus run at the evidence tag

> Superseded by [`../2026-11-11-corpus/`](../2026-11-11-corpus/README.md), measured at the tag `ieee-access-evidence-2026-11-11`.

Status: **measured on 2026-11-10 at `ieee-access-evidence-2026-11-10` (`52e7418`),
clean tree.** This is the final corpus run. It compares neospice
with the checksum-pinned ngspice 47 on the frozen KiCad corpus. It checks
agreement and input robustness. It is not performance evidence.

## Results

62,897 fixtures are in scope. The run completed
(`complete: true`, 62,897 of 62,897 fixtures).
The runner excluded 2,231 PSpice digital-primitive fixtures per variant by the
static scope criterion `pspice-digital-primitives-v1`, which reads only the
input text and no simulator outcome.

Primary variant (the library as shipped):

| Status | Final run | trial-run-1 |
|---|---:|---:|
| MATCH | 20,934 | 20,463 |
| MISMATCH | 7 | 537 |
| NEO_ONLY | 3,555 | 3,862 |
| NEO_TRIVIAL | 1,151 | 4,039 |
| NG_ONLY | 60 | 1 |
| BOTH_FAIL | 6,970 | 3,775 |

Isolated driven variant (the device extracted with its dependency closure and
driven by a stimulus):

| Status | Final run | trial-run-1 |
|---|---:|---:|
| MATCH | 23,522 | 23,061 |
| MISMATCH | 37 | 539 |
| NEO_ONLY | 2,010 | 5,346 |
| NG_ONLY | 60 | 19 |
| BOTH_FAIL | 4,591 | 1,255 |

`trial-run-1` is an earlier run of the same corpus manifest on a dirty tree at
`ce54724`, on the same machine with the same `--jobs 24 --timeout 120`. The per-status transitions of the primary and driven variants
together are in `diff-vs-trial-run-1.txt` and `diff-vs-trial-run-1.json` (the
JSON has example fixtures for each transition):

| Transition | Fixtures |
|---|---:|
| NEO_TRIVIAL to BOTH_FAIL | 2,895 |
| NEO_ONLY to BOTH_FAIL | 4,105 |
| MISMATCH to MATCH | 912 |
| BOTH_FAIL to NEO_ONLY | 457 |
| MISMATCH to NG_ONLY | 120 |
| NG_ONLY to MATCH | 20 |
| BOTH_FAIL to NEO_TRIVIAL | 12 |
| NEO_ONLY to NEO_TRIVIAL | 1 |
| NEO_TRIVIAL to NEO_ONLY | 6 |

## What the counts mean

- **No fixture moved to MISMATCH.** Every remaining MISMATCH was already
  MISMATCH in `trial-run-1`. 912 fixtures moved from MISMATCH to MATCH.
- **NG_ONLY: all 120 fixtures (60 per variant) are XSPICE digital A devices.**
  neospice rejects them explicitly because it has no XSPICE code models (author
  decision, see [`docs/capabilities.md`](../../../capabilities.md)).
  120 fixtures moved from MISMATCH to NG_ONLY. They are part of this group.
- **BOTH_FAIL grows from 3,775 to 6,970 (primary).** Most of the growth comes
  from the input rule "strict if the circuit uses it"
  ([`docs/source-compatibility.md`](../../../source-compatibility.md), section
  "Input errors"). Defective input inside the instantiated subcircuit is a
  hard error, as in ngspice 47, which also fails every such fixture. Unbuildable
  text at the top level of a library file is ignored with a warning. The
  neospice error groups of the fixtures that moved to NG_ONLY or BOTH_FAIL are
  in `group-moved-to-ng-only-both-fail.txt`.
- **`transil_ST.lib` (493 primary fixtures, NEO_TRIVIAL to BOTH_FAIL) is the
  largest exception.** The file has binary bytes at its top level. neospice
  ignores the lines it cannot build, but some binary lines happen to read as
  cards. Those cards leave floating nodes, so the operating point fails.
  ngspice 47 rejects the file with a UTF-8 syntax error. The driven variant
  extracts the device without that text and is unaffected. Treating a
  top-level library line with invalid UTF-8 as unbuildable would restore the
  previous (trivial) result; it is listed as a known difference in
  [`docs/source-compatibility.md`](../../../source-compatibility.md).
- **Remaining primary MISMATCH (7):** `tube.lib` 6l6, 6146, 6kg6;
  `rhr801_pspice_beginning_of_life.mod` rhr801; `harprmos.lib`
  mcta75p60e1_ha and mctv75p60e1_ha; `tsh94b.lib` tsh94.
- **Remaining driven MISMATCH (37) by library:** `CoolMOSsimp.lib` 8,
  `fairch.lib` 6, `fairchild_NMOS.lib` 5, `tube.lib` 3, `OpAmp_ST.lib` 3,
  `irf.lib` 3, `anlg_dev.lib` 3, `harprmos.lib` 2, `elantec.lib` 1,
  `rhr801` 1, the Infineon RF transistor library 1, `tsh94b.lib` 1.
- **A neospice-only rescue change.** `analog.lib` AD605 (driven) is no longer
  rescued by the post-47 convergence aids, while the five LTC1541 fixtures are
  ([`docs/device-migration-status.md`](../../../device-migration-status.md)).
  ngspice 47 fails all six.
- **`control.lib` `ustep` (both variants)** is rejected because its PWL has
  fewer than two values, as ngspice 47 rejects it.
- The root-cause provenance for the changes since `trial-run-1` is in
  [`../2026-11-09-47-provenance-audit/`](../2026-11-09-47-provenance-audit/).

## Method

- Runner: `tools/run_kicad_experiment.py` over the frozen corpus manifest
  (SHA-256 `19c52c747a7aab5d22604dc545881e0bbca62786a794c10aa6e1c1001e7e320f`, 99,127,060 bytes),
  `--jobs 24 --timeout 120`.
- Reference: ngspice 47 CLI. The reference tarball SHA-256 is
  `894e649651f1838a14095e5a5439e7d3aa63e87ede14d283173fda4fcdef675f`.
- neospice: commit `52e7418` (`ieee-access-evidence-2026-11-10`), clean
  (`source_revisions` in `run.json`: 0 tracked changes, 0 untracked files;
  `source_revisions_unchanged: true`).
- Comparison: `abs(neo - ng) <= reltol * max(abs(neo), abs(ng)) + absolute_tolerance`
  with reltol 0.001, vntol 1e-06 and abstol 1e-09.
- `NEO_TRIVIAL`: neospice succeeded but every node is below 1e-6 V (an
  unexcited, undriven fixture).
- Host: Apple M3 Ultra, macOS, with 24 concurrent jobs. The timing in
  `run.json` is subprocess wall time from a concurrent throughput run. It is
  not performance evidence.

## Caveats

- The corpus runs only `.op`. It cannot gate transient or AC solver changes.
- A reference timeout depends on machine load. This run used 120 s. The
  checkpoint 36 archive used 10 s. See the parse-robustness class `X_timeout`
  in [`../2026-11-10-parse-robustness/`](../2026-11-10-parse-robustness/README.md).
- The per-fixture run directories are not copied. `run.json.gz` is the
  runner's record (statuses, scope, source revisions, comparison settings).

## Files

- `summary.json`: counts by variant, run settings, transitions, and the SHA-256
  and size of the uncompressed `run.json`
  (`9778faae8e44a67e336c857b5eb3f9f166da246cb92c8cffa77cdc5634f90e50`, 18,861,002 bytes).
- `run.json.gz`: the runner's run record.
- `diff-vs-trial-run-1.txt`, `diff-vs-trial-run-1.json`: status transitions
  against `trial-run-1`.
- `group-moved-to-ng-only-both-fail.txt`: neospice error groups of the
  fixtures that moved to NG_ONLY or BOTH_FAIL.
