# IEEE Access paper evidence

This directory holds the evidence for the IEEE Access system paper
(`paper/ieee-access/`). The claim-by-claim mapping and the status of each
claim (citable, development-only or missing) are in
[`paper/ieee-access/claims.md`](../../../paper/ieee-access/claims.md).

The paper uses neospice 0.3.0. Its evidence is in
[`2026-12-31-v0.3.0/`](2026-12-31-v0.3.0/README.md), in the
[0.3.0 benchmark set](../joss/2026-12-28-v0.3.0/README.md) and in the
[corpus run](../corpus/2026-12-28-full-run-models/README.md). The sections below
describe the measurements of earlier revisions.

The October release benchmark is in
[`../performance/2026-10-15-release-2/`](../performance/2026-10-15-release-2/README.md)
(`368e4eb`, Intel Core Ultra 9 285K, Linux, 34 workloads, 2.03×). The final
benchmark at the evidence tag is in
[`2026-11-11-benchmark/`](2026-11-11-benchmark/README.md). The two ran on
different hosts and are not directly comparable.

## Measurements at the tag `ieee-access-evidence-2026-11-11` (cf883ba)

Measured on an Apple M3 Ultra (32 cores, macOS) from the clean tree at the
tag. Each has a README,
the raw results, and the environment and `uptime` records.

- [`2026-11-11-corpus/`](2026-11-11-corpus/README.md): the final KiCad corpus
  run against ngspice 47 (62,897 fixtures in scope) and its status transitions
  against the run at the previous tag.
- [`2026-11-11-reference-stability/`](2026-11-11-reference-stability/README.md):
  which ngspice 47 reference results are reproducible under a 1e-6
  perturbation of the deck, and the parity figures. On compared fixtures with a
  stable reference, outside one proven 47 defect, neospice matches 47 on
  20,836 of 20,836 (primary) and 23,409 of 23,409 (driven). Over all compared
  fixtures it matches 20,938 of 20,941 and 23,541 of 23,558.
- [`2026-11-11-known-differences/`](2026-11-11-known-differences/README.md):
  104 probe decks for inputs the corpus does not reach. None differs silently;
  3 differ through cited 47 defects (classification pending the author).
- [`2026-11-11-parse-robustness/`](2026-11-11-parse-robustness/README.md):
  vendor-library cases that neospice simulates and ngspice 47 cannot (2,362
  cases from 16 library files).
- [`2026-11-11-benchmark/`](2026-11-11-benchmark/README.md): the paired
  benchmark over 42 workloads against ngspice 47 with the Sparse solver
  (2.36×) and with KLU (1.71× over the 38 accepted workloads).
- [`2026-11-11-adjoint-scaling/`](2026-11-11-adjoint-scaling/README.md):
  adjoint AC gradients compared with ngspice `.sens` and with in-session finite
  differences, from 1 to 201 parameters.
- [`2026-11-11-incremental-resolve/`](2026-11-11-incremental-resolve/README.md):
  DC/AC incremental re-solve compared with a full re-solve and with ngspice
  `alter` + rerun.
- [`2026-11-11-study-reproducibility/`](2026-11-11-study-reproducibility/README.md):
  bit-identical Monte Carlo results across 1-24 workers.
- Derived without new simulations:
  [`2026-11-11-both-fail/`](2026-11-11-both-fail/README.md) (fixtures neither
  engine runs, by cause),
  [`2026-11-11-corpus-composition/`](2026-11-11-corpus-composition/README.md) and
  [`2026-11-11-provenance/`](2026-11-11-provenance/README.md) (translator share
  and source size).

The 2026-11-09 root-cause provenance for the changes since the trial run is in
[`2026-11-09-47-provenance-audit/`](2026-11-09-47-provenance-audit/).

## Archive (superseded or development-only)

The 2026-11-10 directories are the measurements at the previous tag
`ieee-access-evidence-2026-11-10` (`52e7418`). They are superseded by the
2026-11-11 directories above and kept for the record. The 2026-11-11 corpus
README lists the fixtures that changed between the two tags.

- [`2026-11-10-corpus/`](2026-11-10-corpus/README.md),
  [`2026-11-10-parse-robustness/`](2026-11-10-parse-robustness/README.md),
  [`2026-11-10-benchmark/`](2026-11-10-benchmark/README.md),
  [`2026-11-10-adjoint-scaling/`](2026-11-10-adjoint-scaling/README.md),
  [`2026-11-10-incremental-resolve/`](2026-11-10-incremental-resolve/README.md),
  [`2026-11-10-study-reproducibility/`](2026-11-10-study-reproducibility/README.md):
  superseded by the 2026-11-11 directory of the same kind.
- [`2026-11-03-adjoint-scaling/`](2026-11-03-adjoint-scaling/README.md),
  [`2026-11-03-incremental-resolve/`](2026-11-03-incremental-resolve/README.md),
  [`2026-11-03-study-reproducibility/`](2026-11-03-study-reproducibility/README.md):
  measured at `3fd9ca3`.
- [`2026-11-03-parse-robustness/`](2026-11-03-parse-robustness/README.md):
  the input is checkpoint 36. Its hand spot checks remain the only spot checks.
- [`2026-11-03-klu-comparison/`](2026-11-03-klu-comparison/README.md):
  ngspice 47 with `option klu`, measured 2026-10-26.
- [`2026-11-03-speedup-attribution/`](2026-11-03-speedup-attribution/README.md):
  forced-solver runs, factorization counts and profiles.
- [`2026-11-03-amdlu-postbenchmark/`](2026-11-03-amdlu-postbenchmark/README.md):
  timings for `8914cf7` and `3fd9ca3`.
- [`2026-11-03-corpus-amdlu-regression/`](2026-11-03-corpus-amdlu-regression/README.md):
  the corpus run comparing `b394d70` with the `3fd9ca3` working tree.
- [`2026-11-03-fuzzing-archive/`](2026-11-03-fuzzing-archive/README.md):
  provenance for the 2026-10-14 fuzzing campaign.

The measurement and classification scripts are in [`scripts/`](scripts/).
The 2026-11-03 measurements ran on a heavily loaded machine (load average
about 20 on 24 cores). The READMEs state the caveats that apply to each
directory.
