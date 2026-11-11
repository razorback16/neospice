# Final KiCad corpus run at the evidence tag

Status: **measured on 2026-11-11 at `ieee-access-evidence-2026-11-11`
(`cf883ba`), clean tree.** This is the final corpus run. It compares neospice
with the checksum-pinned ngspice 47 on the frozen KiCad corpus. It checks
agreement and input robustness. It is not performance evidence.

The parity figures computed from this run, and the reference-stability check
they use, are in
[`../2026-11-11-reference-stability/`](../2026-11-11-reference-stability/README.md).

## Results

62,897 fixtures are in scope. The run completed
(`complete: true`, 62,897 of 62,897 fixtures).
The runner excluded 2,231 PSpice digital-primitive fixtures per variant by the
static scope criterion `pspice-digital-primitives-v1`, which reads only the
input text and no simulator outcome.

Primary variant (the library as shipped):

| Status | This run | 2026-11-10 run |
|---|---:|---:|
| MATCH | 20,938 | 20,934 |
| MISMATCH | 3 | 7 |
| NEO_ONLY | 3,542 | 3,555 |
| NEO_TRIVIAL | 1,147 | 1,151 |
| NG_ONLY | 60 | 60 |
| BOTH_FAIL | 6,987 | 6,970 |

Isolated driven variant (the device extracted with its dependency closure and
driven by a stimulus):

| Status | This run | 2026-11-10 run |
|---|---:|---:|
| MATCH | 23,541 | 23,522 |
| MISMATCH | 17 | 37 |
| NEO_ONLY | 1,993 | 2,010 |
| NG_ONLY | 61 | 60 |
| BOTH_FAIL | 4,608 | 4,591 |

The 2026-11-10 run is the corpus run at the previous tag
([`../2026-11-10-corpus/`](../2026-11-10-corpus/README.md)), with the same
manifest, host and `--timeout`; that run used `--jobs 24` and this one
`--jobs 12`. The transitions of both variants
together:

| Transition | Fixtures |
|---|---:|
| MISMATCH to MATCH | 24 |
| NEO_ONLY to BOTH_FAIL | 30 |
| NEO_TRIVIAL to BOTH_FAIL | 4 |
| MATCH to NG_ONLY | 1 |

No fixture moved to MISMATCH, and no fixture moved away from MATCH except the
one MATCH to NG_ONLY below.

## What the counts mean

- **MISMATCH to MATCH (24).** `CoolMOSsimp.lib` 8; `harprmos.lib`
  mcta75p60e1_ha and mctv75p60e1_ha, both variants (4); `OpAmp_ST.lib` tsh93,
  tsh94, tsh95 (3); `anlg_dev.lib` op196g, op296g, op496g (3); `tsh94b.lib`
  tsh94, both variants (2); `rhr801_pspice_beginning_of_life.mod` rhr801,
  both variants (2); `elantec.lib` el4089 (1); `fairchild_NMOS.lib` ndp408be
  (1). All are driven unless a variant count is given.
- **MATCH to NG_ONLY (1): `mch3383` driven.** Its model card sets
  `VERSION=4.5.0`, which selects BSIM4v5 in ngspice 47. neospice implements
  only BSIM4 4.8.3 and now rejects the card with an UnsupportedInputError. It
  matched before because neospice ran the card on 4.8.3. The primary fixture of
  the same device moved from NEO_TRIVIAL to BOTH_FAIL for the same reason. The
  static criterion `unimplemented-model-selection-v1` of
  `tools/parity_report.py` explains this NG_ONLY fixture.
- **NEO_ONLY or NEO_TRIVIAL to BOTH_FAIL (34).** ngspice 47 fails every one of
  these fixtures. The neospice error groups (from `error-groups-vs-2026-11-10.txt`):

  | neospice error | Fixtures |
  |---|---:|
  | Unknown instance parameter `tbl`, `load`, `rser=` or `i=` on the card, which 47 also rejects | 24 |
  | DC operating point does not converge (five driven LTC1541 `_ref` fixtures, see below) | 5 |
  | `.control` block refused | 3 |
  | Model `VERSION=4.5.0` refused | 2 |

  The `.control` group: `psmdeval.cir`, `bsim3test2.cir` and `tswitch.cir` contain ngspice control scripts. neospice does not run control
  scripts and now refuses them instead of ignoring them. ngspice 47 reports
  "circuit not parsed" on all three primary fixtures. The driven `tswitch`
  fixture is unaffected and still matches.
- **The five driven LTC1541 `_ref` fixtures** (`lin_tech.lib`, `linear.lib`,
  `LTC_ampliop.lib`, `Ltc_Old_Big.lib`, `LinearTech.lib`) were neospice-only
  rescues by the post-47 convergence aids at the previous tag. At this tag the
  aids no longer find an operating point. ngspice 47 fails all five, so no
  compared fixture changes. The library's `LTC1541_REF/LT` subcircuit carries
  `.NODESET V(412)=1.2`. Without that line the same deck converges through the
  aids (`OptranPsaCompare.AidsAfterAFailedOptranStartFromTheStateBeforeIt`
  uses that form). `6705330`, which reads `.nodeset` items as ngspice 47
  does, is in the commit range where the rescue stopped. The cause is not
  confirmed further.
- **NG_ONLY (60 primary, 61 driven).** 120 are XSPICE digital A devices.
  neospice rejects them explicitly because it has no XSPICE code models (author
  decision, see [`docs/capabilities.md`](../../../capabilities.md)). The 121st
  is `mch3383` above.
- **Remaining primary MISMATCH (3):** `tube.lib` 6l6, 6146, 6kg6. Their
  models call `pwrs` with a negative base. This is a proven ngspice 47 defect,
  listed in
  [`docs/source-compatibility.md`](../../../source-compatibility.md#known-differences-from-ngspice-47).
- **Remaining driven MISMATCH (17):** the same three `tube.lib` devices; the
  Fairchild thermal models of `fairch.lib` (7030blthm, 7030plthm, 7030lthm,
  6670althm, 832pthm, 8304pthm) and `fairchild_NMOS.lib` (705thmal, 706thmal,
  7060lthm, 708thmal); the `irf.lib` IGBTs irg4bc10ud, irg4rc10ud and
  irgbc30ud2; and `bfp740` of the Infineon RF transistor library. The 14
  non-tube fixtures have an UNSTABLE reference: a 1e-6 change to the deck moves
  ngspice 47's own result past the corpus tolerance. See
  [`../2026-11-11-reference-stability/`](../2026-11-11-reference-stability/README.md).
- `remaining-mismatch-ng-only.tsv` lists every MISMATCH and NG_ONLY fixture
  with its case id. `transitions-vs-2026-11-10.tsv` lists every fixture whose
  status changed.

## Method

- Runner: `tools/run_kicad_experiment.py` over the frozen corpus manifest
  (SHA-256 `19c52c747a7aab5d22604dc545881e0bbca62786a794c10aa6e1c1001e7e320f`, 99,127,060 bytes),
  `--jobs 12 --timeout 120`.
- Reference: ngspice 47 CLI. The reference tarball SHA-256 is
  `894e649651f1838a14095e5a5439e7d3aa63e87ede14d283173fda4fcdef675f`.
- neospice: commit `cf883ba` (`ieee-access-evidence-2026-11-11`), clean
  (`source_revisions` in `run.json`: 0 tracked changes, 0 untracked files;
  `source_revisions_unchanged: true`).
- Comparison: `abs(neo - ng) <= reltol * max(abs(neo), abs(ng)) + absolute_tolerance`
  with reltol 0.001, vntol 1e-06 and abstol 1e-09.
- `NEO_TRIVIAL`: neospice succeeded but every node is below 1e-6 V (an
  unexcited, undriven fixture).
- Runner change since the previous tag: `0c8b0a4` names the required fixture
  nodes as ngspice 47's `INPgetNetTok` reads them. The runner at the previous
  tag required `v(net_(analog))`, which 47 never writes, for nodes written
  `net_(analog)`. The `anlg_dev.lib` op196g, op296g and op496g transitions to
  MATCH depend on this change and on the matching neospice parser change in
  the same commit.
- Host: Apple M3 Ultra, macOS, with 12 concurrent jobs. The timing in
  `run.json` is subprocess wall time from a concurrent throughput run. It is
  not performance evidence.

## Caveats

- The corpus runs only `.op`. It cannot gate transient or AC solver changes.
- A reference timeout depends on machine load. This run used 120 s. See the
  parse-robustness class `X_timeout` in
  [`../2026-11-11-parse-robustness/`](../2026-11-11-parse-robustness/README.md).
- The per-fixture run directories are not copied. `run.json.gz` is the
  runner's record (statuses, scope, source revisions, comparison settings).

## Files

- `summary.json`: counts by variant, the 2026-11-10 counts, run settings,
  transitions, and the SHA-256 and size of the uncompressed `run.json`
  (`af831c16c3ac02eb4053bfe99aaf631f4d3d0fb9d124515837e4b83c83b105bc`, 18,861,002 bytes).
- `run.json.gz`: the runner's run record.
- `diff-vs-2026-11-10.txt`, `diff-vs-2026-11-10.json`: status transitions
  against the 2026-11-10 run (the JSON has example fixtures for each
  transition).
- `transitions-vs-2026-11-10.tsv`: every fixture whose status changed.
- `remaining-mismatch-ng-only.tsv`: every MISMATCH and NG_ONLY fixture.
- `error-groups-vs-2026-11-10.txt`: the neospice error groups of the fixtures
  that moved to NG_ONLY or BOTH_FAIL.
