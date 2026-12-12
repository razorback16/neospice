# JOSS readiness status

**Not ready for submission.** This page tracks open publication work.
The [roadmap](ROADMAP.md) tracks product development. The [JOSS goal](joss-readiness-goal.md)
and [requirements checklist](joss-requirements-checklist.md) define acceptance.

## Current scope

ngspice 47 is the reference for numerical comparisons, corpus evaluation,
benchmarks, and migration source. The generated [support matrix](support-matrix.md)
records per-device analysis coverage. The [capabilities guide](capabilities.md)
distinguishes implemented features from verified combinations.

Parallel studies, adjoint gradients, incremental DC/AC, WebAssembly, and Circuit
Lab are implemented. Their [API guides](README.md#simulation-workflows) define
supported behavior. Final publication evidence must cover the selected release.

## Candidate and evidence state (December 11, 2026)

- **Evidence revision:** `cf883ba`, tag `ieee-access-evidence-2026-11-11`, pushed.
  The [paper evidence table](../paper/README.md) maps each claim to its record.
  One engine change follows the tag: `3783d5b`, a netlist load-time fix.
- **CI on `main`:** the runs of November 12 and 16 failed, from five causes in the
  tests: a vendor library that CI does not fetch, a VDMOS AC test older than the
  feature, a sensitivity test older than ngspice 47's persistent `CKTdiagGmin`,
  migration tests that ignored `NGSPICE_DIR`, and
  `OptranPsaCompare.AidsAfterAFailedOptranStartFromTheStateBeforeIt`, which
  skipped on x86-64. That test used the LTC1541 macromodel, where whether OPtran
  converges depends on rounding: 47 converges, fails or does not return
  depending on the order of the deck's lines, and its converged points spread
  over 3.9 mV. It now uses a deck where every 47 stage fails for a structural
  reason. All five are fixed; CI has not yet run with the last fix.
  The macOS wheel job has had no runner for the `macos-14` label since
  November 7 and is cancelled on every push.

## Remaining work

| Area | Status | Required work | Owner |
|---|---|---|---|
| Numerical coverage | Open | Extend model-option and transient coverage. Resolve or explicitly scope the findings below. | Engineering (J3) |
| Corpus | **Done for `cf883ba`** | [Final run](evidence/ieee-access/2026-11-11-corpus/README.md) and [reference stability](evidence/ieee-access/2026-11-11-reference-stability/README.md). | — |
| Performance | **Done for `cf883ba`** | [Final benchmark](evidence/ieee-access/2026-11-11-benchmark/README.md). | — |
| CI on `main` | Fixed, not yet confirmed | Confirm a green CI run on `main` with the OPtran test fix. Restore a runner for the macOS wheel job (`macos-14` gets none). | Engineering |
| Attribution | Open: residual risk | See the [audit](joss-attribution-audit.md). Closed on November 4: A1 BTF label, A2 Sparse 1.3 notice, A3 ngspice Modified BSD text, A4 wheel license file, A7 sdist agent files. Author decisions: A5 keep the vendor models with their notices for non-commercial testing (`NOTICE` §11); A6 no corpus archive. Open: six of the seven vendor files have no explicit redistribution grant (only `lm358_ns.lib` has one), and the wheel inventory must be rechecked per release (A4 follow-up). | User (A5 residual risk); engineering (A4 follow-up) |
| Research use | Open | Supply one research use of the engine. Outside reuse of the circuits is documented in the paper. | User |
| Eligibility | Met; development-spread risk remains | Author statement: public since GitHub creation on 2026-04-18 (six months completed 2026-10-18). Third-party evidence: public at least since 2026-05-02 23:03 UTC (first star) and never made private since (six months completed 2026-11-02). Risk: commit concentration (about 87% of source insertions before May 3), no July commits, no issues or PRs. See the [history audit](joss-public-history.md). | User (paper narrative on commit concentration) |
| Open practice | One gap | GitHub has no release objects. The changelog and the support statement exist. | User |
| Installation | Partly done | The PyPI 0.2.0 wheel installs in a clean venv and the README example prints `5.0`. Not yet done: an independent tester, and checks of the final candidate. | User (tester) |
| Release | Open | A release that contains the measured revision: PyPI 0.2.0 is older. Author confirmations. | User |

## Open numerical findings

Resolved on 2026-11-03 (regression tests compare against ngspice 47): the
`OPTIONAL:` interface-node handling behind the `dpwr` diagnostic, LTRA
transient port currents (now at the standard 1e-3/1e-9 tolerance), MOSFET
instance `TEMP`/`DTEMP`/`OFF`, VDMOS temperature update and `PCHAN`, and diode
`M=1` and instance geometry.

- **Pre-47 translations:** the diode, VDMOS, JFET, MES, MOS1, MOS2, MOS3,
  MOS9, BJT and VBIC are re-migrated from the pinned 47 source (2026-11-04)
  with ngspice 47 regression tests. Three proven ngspice 47 diode defects and
  two VBIC noise defects are not copied
  ([diode](diode-coolmos-investigation.md), [VBIC](vbic-compatibility.md)). The
  DC sweep loop now follows `dctrcurv.c` (2026-11-04). The
  [migration audit](device-migration-status.md) records the source,
  resistor, BSIM4v7 `dtemp`, Z-card and integration-option fixes
  (2026-11-04). B-source `hertz` in AC and noise is refused (no
  per-frequency operating-point re-solve).
- **Corpus mismatches:** the [triage](corpus-mismatch-triage.md) groups the
  recorded failures by cause. Re-evaluate them against the final candidate.
  2,231 cases that use PSpice digital primitives are out of scope and excluded
  (author decision, 2026-11-04; static criterion `pspice-digital-primitives-v1`,
  [scope evidence](evidence/corpus/2026-11-04-digital-scope/README.md)). In
  scope, checkpoint 36 has 866 primary and 781 driven mismatches, and 224
  primary and 493 driven NG_ONLY. The 2026-10-28 run has 30 primary and 59
  driven NG_ONLY in scope. These are the fixtures that were already NG_ONLY at
  checkpoint 36, and none is a timeout or numerical regression
  ([investigation](evidence/corpus/2026-11-04-ngonly-investigation/README.md)).
  The unscoped rise from 224 to 541 was the digital rejection (`a7deb42`).
  XSPICE digital `A` devices (153 cases) stay in scope. neospice still drops
  them silently.
- **RFF70N06:** both engines fail the fixture. The [regression contract](rff70n06-investigation.md)
  classifies it as reference-inconclusive. The underlying convergence diagnosis
  remains open; re-check it after the diode re-migration.
- **CoolMOS:** investigate source-step state transfer and stationary fallback
  solutions. Diode `M=1` and instance geometry are resolved. See
  [open diode questions](diode-coolmos-investigation.md).
- **TLV3201:** its edge/DC-port contract passes. The strict pointwise check
  fails only on four near-zero internal nodes, at picovolt level, caused by
  ULP differences at the first transient step. See [validation scope](tlv3201-validation.md).
- **VBIC and VDMOS:** VDMOS instance TEMP/DTEMP/OFF/IC and PCHAN now follow
  ngspice 47. VBIC is re-migrated from ngspice 47, including queries,
  multiplier scaling, noise temperature and the thermal terminal; two
  ngspice 47 noise defects are documented and not copied. See
  [VBIC](vbic-compatibility.md) and [VDMOS](vdmos-compatibility.md).
- **Sanitizers:** the recorded GCC 14.2 `-O2` run reported a null-store warning
  at thread-local guard resets. `-O0` did not reproduce it. Neither a changed
  TLS model nor UBSan without ASan removed it. A compiler artifact is a
  hypothesis, not an established explanation. Reference-library leaks also
  need separate accounting in the final sanitizer run.

## Evidence records

These dated records establish their own checkpoint state, not the state of
all later revisions:

- [Checkpoint 39 triage and sanitizer record](evidence/joss/2026-09-17-checkpoint39-milestone3.json)
- [Checkpoint 38 validation](evidence/joss/2026-09-17-checkpoint38-milestone2.json)
- [Frozen experiment](kicad-experiment.md): 67,359 runs over 34,908 declaration
  cases, including 32,451 separately driven variants.
- [Release benchmark at `368e4eb`](evidence/performance/2026-10-15-release-2/README.md):
  the citable performance record.
- [Development performance results](performance-analysis.md)
- [Public-history capture, November 3](joss-public-history.md); the raw API
  responses are not yet archived.

## Required author information

Subhagato Dutta, Carnegie Mellon University, ORCID 0009-0007-7724-8863, and use
of Codex and Claude Code are author-supplied facts. Still pending: research
use, contributions, AI assistance details, funding and conflicts, human
review and an independent installation tester. The
[author information](joss-author-information.md) page has a one-pass
questionnaire.
