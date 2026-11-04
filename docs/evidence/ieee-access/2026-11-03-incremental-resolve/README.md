# Incremental DC/AC re-solve latency after a parameter change

Status: **development measurement on a contended machine**. These are
same-process, interleaved paired timings pinned to one P-core. The
one-minute load average was about 20 on 24 cores. The ratios marked as large
below hold up on this machine. Ratios below about 1.5× are reported for
completeness only. Do not cite them from this run.

## Method

Each case alternates one element between two values on every call, so every
re-solve sees a changed matrix. The script is `scripts/incremental_resolve.py`.
All methods run in one process. ngspice runs in-process through libngspice
(`scripts/ngshared.py`). There was one warmup per method and then 21 timed
repetitions, with the method order reversed on every other repetition.

| Method | Timed work |
|---|---|
| `neo_incremental` | `Circuit.update_param` + `Simulator.re_solve` / `re_solve_ac`. This is the documented incremental API, which keeps the cached symbolic analysis and workspaces on the same `Circuit`. |
| `neo_fresh` | `update_param` + `run_dc` / `run_ac` on the same `Circuit`. This is the ordinary path: a fresh solver and no reuse cache. |
| `neo_reload` | `Simulator.load(path)` + `update_param` + `run_dc` / `run_ac`. This is a full re-parse and re-solve. |
| `ng_alter` | `alter <elem> = v` followed by `op` / `ac …` in one ngspice session. This is ngspice's in-session incremental path. |
| `ng_reload` | `source <path>`, `alter`, then `op` / `ac …`. This is a full re-parse and re-solve in ngspice. |

`destroy all` runs untimed after each ngspice analysis.

## Results (P-core 3, `results-pcore3.json`)

Medians are in ms.

| Case | Changed | neo incr. | neo fresh | neo reload | ng alter | ng reload | fresh/incr. | reload/incr. | **ng alter / neo incr.** | ng reload / neo reload |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `dc_mesh_32` (linear, 1,024 nodes) | R1000 | 0.746 | 1.79 | 3.54 | 10.4 | 13.6 | 2.4× | 4.7× | **14.0×** | 3.9× |
| `dc_mesh_71` (linear, 5,041 nodes) | R5000 | 6.08 | 16.7 | 27.8 | 613 | 634 | 2.7× | 4.6× | **101×** | 22.8× |
| `dc_diode_ladder_1000` (nonlinear) | Rs2 | 1.11 | 1.26 | 3.44 | 1.78 | 5.52 | 1.13× | 3.1× | 1.6× | 1.6× |
| `dc_ths4131` (op-amp macromodel OP) | Rf1 | 0.051 | 0.127 | 0.433 | 0.182 | 0.421 | 2.5× | 8.4× | 3.6× | 0.97× |
| `ac_rc_grid_24` (linear, 578 unknowns, 61 freq) | C12_12 | 6.62 | 7.64 | 9.48 | 19.2 | 22.1 | 1.15× | 1.4× | 2.9× | 2.3× |
| `ac_ths4131` (OP + 81-point AC) | Rf1 | 0.279 | 0.379 | 0.703 | 0.436 | 0.688 | 1.36× | 2.5× | 1.6× | 0.98× |

`reuse_statistics()` reports one DC symbolic analysis (and one AC symbolic
analysis for the AC cases) over all 24 incremental calls. This confirms that
the cache was reused.

## Accuracy

The probe was compared with ngspice 47 at both parameter values. For AC, the
error is the maximum over frequencies, normalized by the largest ngspice
magnitude.

| Case | max rel. error vs ngspice | incremental == fresh (bitwise) |
|---|---:|---|
| `dc_mesh_32` | 8.7e-14 | yes |
| `dc_mesh_71` | 7.7e-13 | yes |
| `dc_diode_ladder_1000` | 0 | yes |
| `dc_ths4131` | 5.4e-11 | at one of the two values; 3.8e-12 vs 1.1e-11 at the other |
| `ac_rc_grid_24` | 7.5e-14 | yes |
| `ac_ths4131` | 7.8e-13 | at one of the two values; 6.8e-13 vs 6.3e-13 at the other |

On the nonlinear op-amp, the incremental and ordinary paths can converge to
results that differ at the 1e-11 level. Both are within Newton tolerance of
each other and of ngspice. Linear cases are bit-identical.

## Reading the numbers

- **Within neospice**, the incremental API saves 2.4–2.7× over an ordinary
  re-solve of the same circuit on linear DC meshes. It saves 2.5× on the op-amp
  OP. On a 1,000-stage diode ladder or an AC sweep, the saving is only about
  1.1–1.4×. There, Newton iterations or the per-frequency factorizations
  dominate, and each call still restamps the full matrix and recomputes every
  frequency (see [incremental simulation](../../../incremental-simulation.md)).
  Do not cite ratios below 1.5× from this machine.
- **Against ngspice's `alter` + rerun**, neospice's incremental re-solve is
  14× and 101× faster on the two meshes. ngspice's `alter` barely helps ngspice
  itself here (ng reload/alter is 1.03–1.3×). Most of the mesh ratio is
  therefore neospice's AMD ordering plus its symbolic reuse, not reuse alone.
  On the op-amp it is 3.6× (DC) and 1.6× (AC). On the AC grid it is 2.9×.
- `ng reload / neo reload` is the full-path comparison. On the op-amp it is at
  parity (0.97–0.98×). The release benchmark's `dc_ths4131` is only 1.22×, so
  this is consistent.

## Revision and environment

- neospice: `main` at `3fd9ca3` (clean `src/`, `include/`, `python/`). The
  Python extension is a Release build from the main working tree. This is a
  **post-release-benchmark** revision.
- ngspice: the checksum-pinned 47 shared library, with `set num_threads=1`.
- Host: Intel Core Ultra 9 285K with Linux 6.17, pinned to P-core 3. The load
  average was 19.4–19.7 (see `environment.txt`). The background load came from
  Vivado and ML jobs.
- Circuits: `tests/circuits/paired/*.cir` (the release benchmark's generated
  population) and `tests/circuits/ths4131_diff_amp.cir`.

## Reproduce

```sh
export SPICE_SCRIPTS=$PWD/third_party/ngspice47-reference/shared/share/ngspice/scripts
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
taskset -c 3 python docs/evidence/ieee-access/scripts/incremental_resolve.py OUT.json 21
```
