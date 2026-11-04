# IEEE Access paper evidence

This directory holds the evidence for the IEEE Access system paper
(`paper/ieee-access/`). The claim-by-claim mapping and the status of each
claim (citable, development-only or missing) are in
[`paper/ieee-access/claims.md`](../../../paper/ieee-access/claims.md).

The paper's release benchmark is **not** in this directory. It is in
[`../performance/2026-10-15-release-2/`](../performance/2026-10-15-release-2/README.md)
(`368e4eb`, 2.03×).

## New measurements at `3fd9ca3`

Each of these directories has a README, raw JSON, the commands it used, and
its environment and `uptime`.

- [`2026-11-03-adjoint-scaling/`](2026-11-03-adjoint-scaling/README.md):
  adjoint AC gradients compared with ngspice `.sens` and with in-session finite
  differences, from 1 to 201 parameters.
- [`2026-11-03-incremental-resolve/`](2026-11-03-incremental-resolve/README.md):
  DC/AC incremental re-solve compared with a full re-solve and with ngspice
  `alter` + rerun.
- [`2026-11-03-study-reproducibility/`](2026-11-03-study-reproducibility/README.md):
  bit-identical Monte Carlo results across 1–24 workers.

## Derived from archived corpus records

- [`2026-11-03-parse-robustness/`](2026-11-03-parse-robustness/README.md):
  vendor-library cases that neospice simulates and ngspice 47 cannot. The
  input is checkpoint 36.

## Archived from earlier development sessions (development-only)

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
The machine was heavily loaded during every new measurement (load average
about 20 on 24 cores). The READMEs state the caveats that apply to each
directory.
