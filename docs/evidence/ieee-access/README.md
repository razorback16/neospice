# IEEE Access paper evidence

This directory holds the evidence for the IEEE Access system paper
(`paper/ieee-access/`). The claim-by-claim mapping and the status of each
claim (citable, development-only or missing) are in
[`paper/ieee-access/claims.md`](../../../paper/ieee-access/claims.md).

The October release benchmark is in
[`../performance/2026-10-15-release-2/`](../performance/2026-10-15-release-2/README.md)
(`368e4eb`, Intel Core Ultra 9 285K, Linux, 34 workloads, 2.03×). The final
benchmark at the evidence tag is in
[`2026-11-10-benchmark/`](2026-11-10-benchmark/README.md). The two ran on
different hosts and are not directly comparable.

## Final measurements at the tag `ieee-access-evidence-2026-11-10` (52e7418)

Measured on an Apple M3 Ultra (32 cores, macOS) from the clean tree at the
tag. These are the final measurements. Each has a README,
the raw results, and the environment and `uptime` records.

- [`2026-11-10-corpus/`](2026-11-10-corpus/README.md): the final KiCad corpus
  run against ngspice 47 (62,897 fixtures in scope) and its status transitions
  against `trial-run-1`.
- [`2026-11-10-parse-robustness/`](2026-11-10-parse-robustness/README.md):
  vendor-library cases that neospice simulates and ngspice 47 cannot (2,356
  cases from 17 library files).
- [`2026-11-10-benchmark/`](2026-11-10-benchmark/README.md): the paired
  benchmark over 42 workloads against ngspice 47 with the Sparse solver
  (2.45×) and with KLU (1.79× over the 38 accepted workloads).
- [`2026-11-10-adjoint-scaling/`](2026-11-10-adjoint-scaling/README.md):
  adjoint AC gradients compared with ngspice `.sens` and with in-session finite
  differences, from 1 to 201 parameters.
- [`2026-11-10-incremental-resolve/`](2026-11-10-incremental-resolve/README.md):
  DC/AC incremental re-solve compared with a full re-solve and with ngspice
  `alter` + rerun.
- [`2026-11-10-study-reproducibility/`](2026-11-10-study-reproducibility/README.md):
  bit-identical Monte Carlo results across 1-24 workers.

The 2026-11-09 root-cause provenance for the changes since the trial run is in
[`2026-11-09-47-provenance-audit/`](2026-11-09-47-provenance-audit/).

## Archive (superseded or development-only)

The 2026-11-03 adjoint, incremental, reproducibility, parse-robustness and KLU
directories are superseded by the 2026-11-10 directories above. They are kept
for the record.

- [`2026-11-03-adjoint-scaling/`](2026-11-03-adjoint-scaling/README.md):
  superseded by `2026-11-10-adjoint-scaling/`. Measured at `3fd9ca3`.
- [`2026-11-03-incremental-resolve/`](2026-11-03-incremental-resolve/README.md):
  superseded by `2026-11-10-incremental-resolve/`. Measured at `3fd9ca3`.
- [`2026-11-03-study-reproducibility/`](2026-11-03-study-reproducibility/README.md):
  superseded by `2026-11-10-study-reproducibility/`. Measured at `3fd9ca3`.
- [`2026-11-03-parse-robustness/`](2026-11-03-parse-robustness/README.md):
  superseded by `2026-11-10-parse-robustness/`. The input is checkpoint 36.
  Its hand spot checks remain the only spot checks.
- [`2026-11-03-klu-comparison/`](2026-11-03-klu-comparison/README.md):
  superseded by `2026-11-10-benchmark/klu/`. ngspice 47 with `option klu`,
  measured 2026-10-26.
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
