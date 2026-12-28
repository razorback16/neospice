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

## Evidence and CI state

- **Evidence revision:** `cf883ba`, tag `ieee-access-evidence-2026-11-11`. The
  [paper evidence table](../paper/README.md) maps each claim to its record.
- **`main` is ahead of the evidence revision.** It adds digital and mixed-signal
  simulation, the BSIM4 4.5.0 model and speed work. The paper's numbers do not
  cover them.
- **CI on `main`:** the last run (December 12) passed the C++, Python, migration
  and WebAssembly tests and failed the check that no test is skipped. The test
  that skipped now uses a deck that does not depend on rounding; a CI run has to
  confirm it. The macOS wheel job gets no runner for the `macos-14` label.

## Remaining work

| Area | Status | Required work | Owner |
|---|---|---|---|
| Numerical coverage | Open | Extend model-option and transient coverage. Resolve or explicitly scope the findings below. | Engineering (J3) |
| Corpus | **Done for `cf883ba`** | [Final run](evidence/ieee-access/2026-11-11-corpus/README.md) and [reference stability](evidence/ieee-access/2026-11-11-reference-stability/README.md). A [later run](evidence/corpus/2026-12-14-full-run-v2/README.md) includes the digital cases. | — |
| Performance | **Done for `cf883ba`** | [Final benchmark](evidence/ieee-access/2026-11-11-benchmark/README.md). | — |
| CI on `main` | Fixed, not yet confirmed | Confirm a green CI run on `main`. Restore a runner for the macOS wheel job (`macos-14` gets none). | Engineering |
| Attribution | Open: residual risk | See the [audit](joss-attribution-audit.md). Closed on November 4: A1 BTF label, A2 Sparse 1.3 notice, A3 ngspice Modified BSD text, A4 wheel license file, A7 sdist agent files. Author decisions: A5 keep the vendor models with their notices for non-commercial testing (`NOTICE` §11); A6 no corpus archive. Open: six of the seven vendor files have no explicit redistribution grant (only `lm358_ns.lib` has one), and the wheel inventory must be rechecked per release (A4 follow-up). | User (A5 residual risk); engineering (A4 follow-up) |
| Research use | Open | Supply one research use of the engine. Outside reuse of the circuits is documented in the paper. | User |
| Eligibility | Met; development-spread risk remains | Author statement: public since GitHub creation on 2026-04-18 (six months completed 2026-10-18). Third-party evidence: public at least since 2026-05-02 23:03 UTC (first star) and never made private since (six months completed 2026-11-02). Risk: commit concentration (about 87% of source insertions before May 3), no July commits, no issues or PRs. See the [history audit](joss-public-history.md). | User (paper narrative on commit concentration) |
| Open practice | One gap | GitHub has no release objects. The changelog and the support statement exist. | User |
| Installation | Partly done | The PyPI 0.2.0 wheel installs in a clean venv and the README example prints `5.0`. Not yet done: an independent tester, and checks of the final candidate. | User (tester) |
| Release | Open | A release that contains the measured revision: PyPI 0.2.0 is older. Author confirmations. | User |

## Open numerical findings

- **Corpus:** the [latest recorded run](kicad-experiment.md#recorded-experiments)
  has 3 primary and 23 driven mismatches. The
  [reference stability check](evidence/ieee-access/2026-11-11-reference-stability/README.md)
  shows which reference results are reproducible.
- **Known differences:** every known difference from ngspice 47 is in
  [source compatibility](source-compatibility.md#known-differences-from-ngspice-47),
  and the unported parts of each device are in
  [device integration](device-migration-status.md).
- **RFF70N06:** both engines fail the fixture. The [regression contract](rff70n06-investigation.md)
  classifies it as reference-inconclusive. The underlying convergence diagnosis
  remains open.
- **CoolMOS:** investigate source-step state transfer and stationary fallback
  solutions. See
  [open diode questions](diode-coolmos-investigation.md).
- **TLV3201:** its edge/DC-port contract passes. The strict pointwise check
  fails only on four near-zero internal nodes, at picovolt level, caused by
  ULP differences at the first transient step. See [validation scope](tlv3201-validation.md).
- **Sanitizers:** the recorded GCC 14.2 `-O2` run reported a null-store warning
  at thread-local guard resets. `-O0` did not reproduce it. Neither a changed
  TLS model nor UBSan without ASan removed it. A compiler artifact is a
  hypothesis, not an established explanation. Reference-library leaks also
  need separate accounting in the final sanitizer run.

## Evidence records

These dated records establish their own checkpoint state, not the state of
all later revisions:

- [KiCad corpus experiment](kicad-experiment.md): method and recorded runs.
- [Paired benchmark](performance-analysis.md): results and recorded runs.
- [Checkpoint 39 triage and sanitizer record](evidence/joss/2026-09-17-checkpoint39-milestone3.json)
  and [checkpoint 38 validation](evidence/joss/2026-09-17-checkpoint38-milestone2.json).
- [Public-history capture, November 3](joss-public-history.md); the raw API
  responses are not yet archived.

## Required author information

Subhagato Dutta, Carnegie Mellon University, ORCID 0009-0007-7724-8863, and use
of Codex and Claude Code are author-supplied facts. Still pending: research
use, contributions, AI assistance details, funding and conflicts, human
review and an independent installation tester. The
[author information](joss-author-information.md) page has a one-pass
questionnaire.
