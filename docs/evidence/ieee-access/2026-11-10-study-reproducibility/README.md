# Bit-identical study reproducibility at the evidence tag

> Superseded by [`../2026-11-11-study-reproducibility/`](../2026-11-11-study-reproducibility/README.md), measured at the tag `ieee-access-evidence-2026-11-11`.

Status: **reproduced on 2026-11-10 at `ieee-access-evidence-2026-11-10`
(`52e7418`).** This check verifies correctness, not timing, so machine load
does not affect the result. It repeats the check documented in
[parallel studies](../../../parallel-studies.md#reproducibility-check).

`neospice_study_repro` hashes every sample's full result: all node voltages at
every time or frequency point, plus the sample's parameters or error. It runs
each Monte Carlo batch twice at 1, 2, 4, 8, 16 and 24 workers, which gives 12
batches, and compares every batch bit for bit with the first. With
`standalone`, it also re-parses and re-simulates each sample alone on one
thread and compares that result too. In every batch the number of workers used
equals the number requested.

All four netlists exit 0, use 1,000 samples, have no failed samples, and give
results identical across worker counts.

| Netlist | Randomness | Samples | Distinct results | Bit-identical batches | Standalone mismatches |
|---|---|---:|---:|---:|---:|
| `lt1001_op.cir` (vendor library, `.op`) | sampled `.param rf` (10 k ± 100) | 1,000 | 1000 of 1000 | 12 of 12 | 0 of 1000 |
| `ths_ac.cir` (THS4131, `.ac`) | sampled `.param rf` (1 k ± 10) | 1,000 | 1000 of 1000 | 12 of 12 | 0 of 1000 |
| `rc_tran.cir` (`.tran`) | sampled `.param rval` (1 k ± 10) | 1,000 | 1000 of 1000 | 12 of 12 | 0 of 1000 |
| `rc_agauss.cir` (`.tran`) | netlist `agauss()` only | 1,000 | 1000 of 1000 | 12 of 12 | not run (per-job expression seeds) |

## Commands

```sh
cd tests/stress/repro
neospice_study_repro lt1001_op.cir rf 10000 100 1000 standalone
neospice_study_repro ths_ac.cir rf 1000 10 1000 standalone
neospice_study_repro rc_tran.cir rval 1000 10 1000 standalone
neospice_study_repro rc_agauss.cir - 0 0 1000
```

The binary comes from the CMake Release build of `52e7418` with
`-DNEOSPICE_BUILD_SWEEP_STRESS=ON`. The `*.log` files hold each command's full
output. The `*.stderr` files hold the `/usr/bin/time -l` output. The wall time
of each command was `lt1001_op` 71.09 s, `ths_ac` 3.65 s, `rc_tran` 7.52 s, `rc_agauss` 2.50 s.

## Revision and environment

- Tag `ieee-access-evidence-2026-11-10`, commit `52e7418`. The binary SHA-256
  is `59e9dfd54ede24a453302031b872882b6dd8dfafcef3bb96dc86c459919ad278`.
- Host: Apple M3 Ultra (32 cores), macOS, Apple clang. See `environment.txt`.
  This covers one build, one platform and one standard library. Other standard
  libraries can draw different random values, as `docs/parallel-studies.md`
  notes.
- The `environment.txt` of this step lists an untracked
  `tests/circuits/results.json`. It is the output of the incremental re-solve
  step (see `../2026-11-10-incremental-resolve/README.md`) and does not affect
  this check.
