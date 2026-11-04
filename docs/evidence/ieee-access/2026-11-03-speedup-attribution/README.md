# Speedup attribution experiments (development run, archived)

Status: **development-only**. These are scratch experiments from 2026-10-26.
This directory archives them on 2026-11-03. They were not re-measured. They
explain where the release benchmark's speedup comes from. They are not
themselves release measurements.

## 1. Forced-solver ratios (`forced-solver-table.csv`)

The paired harness `bench_comprehensive` ran each workload twice. One run used
the default solver selection (`NEOSPICE_SOLVER=auto`). The other run forced
neospice's Markowitz solver (`NEOSPICE_SOLVER=markowitz`). The ngspice side is
the same in both runs (ngspice 47, default Sparse). Each ratio is
ngspice/neospice median total time within the same run.

| Workload | Unknowns | auto | forced Markowitz |
|---|---:|---:|---:|
| `dc_mesh_10` | 100 | 1.42× | 1.39× (auto already uses Markowitz) |
| `dc_mesh_32` | 1,024 | 2.33× | 1.15× |
| `dc_mesh_71` | 5,041 | 5.69× | 1.02× |
| `dc_mesh_141` | 19,881 | 18.62× | 1.02× |
| `tran_rc_grid_24` | 578 | 2.85× | 3.55× |
| `tran_rc_grid_48` | 2,306 | 5.21× | 4.84× |
| `ac_rc_grid_48` | 2,306 | 1.09× | 1.10× |

Interpretation:

- The large linear DC mesh speedup comes from AMD ordering. With Markowitz
  forced, the meshes are at near parity (1.02–1.15×).
- The large linear transient speedup does not depend on ordering. It is still
  there with Markowitz forced.

Samples: 10 measured pairs and 1 warmup per run (5 for `dc_mesh_141`). Every
run passed the numerical checks (`forced-solver-logs.txt`; the `NVARS` lines
show the solver actually selected). The `dc_mesh_141` ratio of 18.6× is higher
than the release benchmark's 13.9×. Load inflates ngspice's mesh time, as the
earlier 22.8× contended run also showed.

## 2. Factorization counts (`gdb-factorization-counts-transcribed.txt`)

gdb breakpoint hit counts on `tran_rc_grid_48` (verification-only run):

- Both engines perform 1,127 numeric factorizations.
  - neospice auto: `AmdLuSolver::refactor_replay_` (1,127 hits).
  - ngspice: `spFactor` (1,127 hits). NIiter runs 565 times in both engines.
- With Markowitz forced, neospice's `NeoSolver::refactorize` is entered 1,127
  times, but only 115 calls do numeric work (`SparseMatrix::factor`). The
  other calls reuse a bit-identical factor.

## 3. CPU profiles (`perf-profiles-transcribed.txt`)

`perf record -e cpu_core/cycles/` was pinned to core 6. The profiled workloads
are `tran_rc_grid_48`, `tran_rc`, `dc_diode_ladder_20000`,
`tran_diode_rc_grid_24` and `dc_divider`. Self-time shares per DSO:

- `tran_rc_grid_48`: ngspice `spFactor` 79.8% of its time. neospice
  `refactor_replay_` 74.4% of its time. Together with the equal factorization
  counts, this supports the statement that each AMD-LU refactor is cheaper than
  `spFactor`. The archived data do not give the exact per-refactor cost ratio
  (about 5.7× in the author's notes).
- `tran_rc`, `dc_divider`: ngspice time is in the per-step and frontend
  overhead: `CKTload`, `CKTconvTest`, `CKTtrunc`, `CKTaccept`, `ciprefix`,
  `tmalloc`, `cp_getvar` and `cp_lexer`. It is not in the solver.
- `tran_diode_rc_grid_24`: both engines are factor-bound. ngspice `spFactor` is
  63% of its time and neospice `SparseMatrix::factor` is 65%. This is
  consistent with the near-parity ratio of 1.06× in the release benchmark.

These files are transcribed from the session log of that day (the tool output
as printed). The `perf.data` files are still in the author's scratch space.
They are not copied here. Long C++ symbol names are truncated to 150
characters.

## Phase split (from the citable release benchmark, not from this directory)

From `docs/evidence/performance/2026-10-15-release-2/timings.csv`, the
geometric mean of ngspice/neospice per phase over 34 workloads:

| Phase | Geomean | Range |
|---|---:|---:|
| load | 1.80× | 0.99–2.72 |
| analysis | 1.98× | 0.92–14.96 |
| cleanup | 6.48× | 2.08–14.01 |
| total | 2.03× | 1.01–13.88 |

The analysis phase is slower than ngspice on `ac_rc_grid_24` (0.92×),
`ac_diode_rc_grid_24` (0.93×) and `dc_diode_ladder_1000` (0.99×). The load
phase is at parity (0.99–1.00×) on the three THS4131 AC workloads.

## Revisions

- Section 1 binary: `bench_comprehensive` built on 2026-10-15 at 12:50 PDT
  from the main working tree, in a CMake Release build. This is between
  commits `b83d973` (12:41) and `368e4eb` (12:53). The working tree probably
  already held the uncommitted `92f2f83`/`368e4eb` changes, but the exact
  source state was not recorded. Treat it as "about `368e4eb`".
- Sections 2 and 3 binary: Release build with `-g -fno-omit-frame-pointer` from
  `b394d70`. Its source tree is identical to `368e4eb` (see
  [the KLU README](../2026-11-03-klu-comparison/README.md)).
- Reference: the checksum-pinned ngspice 47 shared library. Raw metadata
  records "ngspice-47" and `num_threads 1`.

## Environment

The machine is a 24-core Intel Core Ultra 9 285K with Linux 6.17. The load
average was 6.71 at the start of section 1 and 4.76 at the end. All runs were
pinned with `taskset`. Treat the absolute times as numbers from a contended
development machine.

## Not archived (still "missing")

- "ngspice Sparse spends 92% of `dc_mesh_141` in reorder". The archived tool
  output does not contain this profile.
- The exact "5.7× cheaper per refactor" factor.
