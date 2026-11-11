# Incremental DC/AC re-solve latency after a parameter change

Status: **measured on 2026-11-11 at `ieee-access-evidence-2026-11-11`
(`cf883ba`).** These are same-process, interleaved paired timings. The machine
was lightly loaded (see `uptime.txt`). `results.json` records no core affinity
(`affinity: null`), so the process was not pinned. Ratios below about 1.5× are
reported for completeness only.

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

## Results

Medians are in ms. The 2026-11-10 run at the previous tag measured 21× and 69×
for `ng alter / neo incr.` on the two meshes and 0.77× on the diode ladder; see
[`../2026-11-10-incremental-resolve/`](../2026-11-10-incremental-resolve/README.md).

| Case | Changed | neo incr. | neo fresh | neo reload | ng alter | ng reload | fresh/incr. | reload/incr. | **ng alter / neo incr.** | ng reload / neo reload |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `dc_mesh_32` (linear, 1,024 nodes) | `r1000` | 0.625 | 1.61 | 4.33 | 13.3 | 18.3 | 2.6× | 6.9× | **21×** | 4.2× |
| `dc_mesh_71` (linear, 5,041 nodes) | `r5000` | 4.09 | 13.7 | 27 | 288 | 313 | 3.3× | 6.6× | **70×** | 12× |
| `dc_diode_ladder_1000` (nonlinear) | `rs2` | 1.32 | 1.41 | 4.02 | 1.05 | 6.52 | 1.07× | 3.1× | **0.79×** | 1.6× |
| `dc_ths4131` (op-amp macromodel OP) | `rf1` | 0.0444 | 0.0699 | 0.359 | 0.0882 | 0.468 | 1.6× | 8.1× | **2.0×** | 1.30× |
| `ac_rc_grid_24` (linear, 578 unknowns, 61 freq) | `c12_12` | 7.3 | 7.98 | 10.3 | 18.4 | 22.6 | 1.09× | 1.41× | **2.5×** | 2.2× |
| `ac_ths4131` (OP + 81-point AC) | `rf1` | 0.26 | 0.3 | 0.603 | 0.356 | 0.737 | 1.15× | 2.3× | **1.37×** | 1.22× |

`reuse_statistics()` reports one DC symbolic analysis (and one AC symbolic
analysis for the AC cases) over all 24 incremental calls in every case. This
confirms that the cache was reused.

## Accuracy

The probe was compared with ngspice 47 at both parameter values. For AC, the
error is the maximum over frequencies, normalized by the largest ngspice
magnitude.

| Case | max rel. error vs ngspice | incremental == fresh (bitwise) |
|---|---:|---|
| `dc_mesh_32` | 8.7e-14 | yes |
| `dc_mesh_71` | 7.7e-13 | yes |
| `dc_diode_ladder_1000` | 0 | yes |
| `dc_ths4131` | 9.1e-11 | at one of the two values; incremental vs fresh error against ngspice: 0 vs 0 and 9.1e-11 vs 0 |
| `ac_rc_grid_24` | 5.1e-13 | yes |
| `ac_ths4131` | 8.6e-13 | at one of the two values; incremental vs fresh error against ngspice: 6.1e-16 vs 6.1e-16 and 8.6e-13 vs 1.2e-15 |

On the nonlinear op-amp and the AC op-amp, the incremental and ordinary paths
can converge to results that differ at the 1e-11 level and below
(`dc_ths4131`, `ac_ths4131`). The other cases are bit-identical.

## Reading the numbers

- **Within neospice**, the incremental API saves 2.6× and 3.3× over an ordinary re-solve on the two linear DC meshes. On the
  diode ladder, the op-amp OP and the two AC cases the saving is
  1.07×, 1.6×, 1.09× and 1.15×. On the diode ladder and the AC cases,
  Newton iterations or the per-frequency factorizations dominate, and each call
  still restamps the full matrix and recomputes every frequency (see
  [incremental simulation](../../../incremental-simulation.md)).
- **Against ngspice's `alter` + rerun**, neospice's incremental re-solve is
  21× and 70× faster on the two meshes. ngspice's `alter` barely helps ngspice itself
  there (ng reload / ng alter is 1.38× and 1.09×). Most of the mesh ratio is therefore
  neospice's AMD ordering plus its symbolic reuse, not reuse alone. On the
  1,000-stage diode ladder, ngspice's `alter` + rerun is faster than neospice's
  incremental call (ng alter / neo incr. is 0.79×).
- `ng reload / neo reload` is the full-path comparison.

## Revision and environment

- neospice: tag `ieee-access-evidence-2026-11-11`, commit `cf883ba`. The Python
  extension is a Release build from the tag tree.
- ngspice: the checksum-pinned 47 shared library, with `set num_threads=1`.
- Host: Apple M3 Ultra (32 cores), macOS. See `environment.txt` and
  `uptime.txt`.
- Circuits: `tests/circuits/paired/*.cir` and `tests/circuits/ths4131_diff_amp.cir`.
- This host differs from the host of the 2026-11-03 measurement (Intel Core
  Ultra 9 285K, Linux, heavily loaded), so absolute times are not comparable.

## Reproduce

```sh
export SPICE_SCRIPTS=$PWD/third_party/ngspice47-reference/shared/share/ngspice/scripts
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
python docs/evidence/ieee-access/scripts/incremental_resolve.py OUT.json 21
```
