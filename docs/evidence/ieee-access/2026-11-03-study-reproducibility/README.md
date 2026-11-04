# Bit-identical study reproducibility at 3fd9ca3

Status: **reproduced on 2026-11-03 at `3fd9ca3`.** This check verifies
correctness, not timing, so machine load does not affect the result. It repeats
the check documented in
[parallel studies](../../../parallel-studies.md#reproducibility-check), which
was first run on 2026-10-14 at an earlier revision. No raw log of that run was
archived.

`neospice_study_repro` hashes every sample's full result: all node voltages at
every time or frequency point, plus the sample's parameters or error. It runs
each Monte Carlo batch twice at 1, 2, 4, 8, 16 and 24 workers, which gives 12
batches, and compares every batch bit for bit with the first. With
`standalone`, it also re-parses and re-simulates each sample alone on one
thread and compares that result too.

| Netlist | Randomness | Samples | Distinct results | Bit-identical batches | Standalone mismatches |
|---|---|---:|---:|---:|---:|
| `lt1001_op.cir` (500 KB vendor library, `.op`) | sampled `.param rf` (10 k ± 100) | 1,000 | 1,000 | 12 of 12 | 0 of 1,000 |
| `ths_ac.cir` (THS4131, `.ac`) | sampled `.param rf` (1 k ± 10) | 1,000 | 1,000 | 12 of 12 | 0 of 1,000 |
| `rc_tran.cir` (`.tran`) | sampled `.param rval` (1 k ± 10) | 1,000 | 1,000 | 12 of 12 | 0 of 1,000 |
| `rc_agauss.cir` (`.tran`) | netlist `agauss()` only | 1,000 | 1,000 | 12 of 12 | not run (per-job expression seeds) |

This agrees with the 2026-10-14 table in `docs/parallel-studies.md`.

## Commands

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DNEOSPICE_BUILD_TESTS=OFF -DNEOSPICE_BUILD_SWEEP_STRESS=ON
cmake --build build --target neospice_study_repro -j8
cd tests/stress/repro
neospice_study_repro lt1001_op.cir rf 10000 100 1000 standalone
neospice_study_repro ths_ac.cir rf 1000 10 1000 standalone
neospice_study_repro rc_tran.cir rval 1000 10 1000 standalone
neospice_study_repro rc_agauss.cir - 0 0 1000
```

The `*.log` files hold each command's full output. The `*.stderr` files hold
the `/usr/bin/time -v` output.

## Revision and environment

- `main` at `3fd9ca3`, with clean `src/`, `include/` and `tests/stress/`. The
  build is CMake Release with GCC 13.3, made from the main working tree. The
  binary SHA-256 is in `environment.txt`.
- Host: 24-core Intel Core Ultra 9 285K, Linux 6.17, with a load average of
  about 21. The process affinity covered all 24 CPUs. This covers one build,
  one platform and one standard library. Other standard libraries can draw
  different random values, as `docs/parallel-studies.md` notes.
- The LT1001 netlist includes the KiCad Spice Library checkout under
  `third_party/`.
