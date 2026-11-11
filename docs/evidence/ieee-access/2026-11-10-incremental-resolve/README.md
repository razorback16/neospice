# Incremental DC/AC re-solve latency after a parameter change

> Superseded by [`../2026-11-11-incremental-resolve/`](../2026-11-11-incremental-resolve/README.md), measured at the tag `ieee-access-evidence-2026-11-11`.

Status: **measured on 2026-11-10 at `ieee-access-evidence-2026-11-10`
(`52e7418`).** These are same-process, interleaved paired timings. The machine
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

Medians are in ms.

| Case | Changed | neo incr. | neo fresh | neo reload | ng alter | ng reload | fresh/incr. | reload/incr. | **ng alter / neo incr.** | ng reload / neo reload |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `dc_mesh_32` (linear, 1,024 nodes) | `r1000` | 0.628 | 1.6 | 3.91 | 13.3 | 18.3 | 2.6× | 6.2× | **21×** | 4.7× |
| `dc_mesh_71` (linear, 5,041 nodes) | `r5000` | 4.17 | 13.7 | 25.2 | 288 | 313 | 3.3× | 6.0× | **69×** | 12× |
| `dc_diode_ladder_1000` (nonlinear) | `rs2` | 1.33 | 1.42 | 3.66 | 1.02 | 6.56 | 1.07× | 2.8× | **0.77×** | 1.8× |
| `dc_ths4131` (op-amp macromodel OP) | `rf1` | 0.0445 | 0.0703 | 0.338 | 0.088 | 0.468 | 1.6× | 7.6× | **2.0×** | 1.38× |
| `ac_rc_grid_24` (linear, 578 unknowns, 61 freq) | `c12_12` | 7.28 | 7.97 | 9.89 | 18.4 | 22.6 | 1.10× | 1.36× | **2.5×** | 2.3× |
| `ac_ths4131` (OP + 81-point AC) | `rf1` | 0.258 | 0.3 | 0.576 | 0.353 | 0.732 | 1.16× | 2.2× | **1.37×** | 1.27× |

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
  1.07×, 1.6×, 1.10× and 1.16×. On the diode ladder and the AC cases,
  Newton iterations or the per-frequency factorizations dominate, and each call
  still restamps the full matrix and recomputes every frequency (see
  [incremental simulation](../../../incremental-simulation.md)).
- **Against ngspice's `alter` + rerun**, neospice's incremental re-solve is
  21× and 69× faster on the two meshes. ngspice's `alter` barely helps ngspice itself
  there (ng reload / ng alter is 1.37× and 1.09×). Most of the mesh ratio is therefore
  neospice's AMD ordering plus its symbolic reuse, not reuse alone. On the
  1,000-stage diode ladder, ngspice's `alter` + rerun is faster than neospice's
  incremental call (ng alter / neo incr. is 0.77×).
- `ng reload / neo reload` is the full-path comparison.

## Revision and environment

- neospice: tag `ieee-access-evidence-2026-11-10`, commit `52e7418`. The Python
  extension is a Release build from the tag tree.
- ngspice: the checksum-pinned 47 shared library, with `set num_threads=1`.
- Host: Apple M3 Ultra (32 cores), macOS. See `environment.txt` and
  `uptime.txt`.
- Circuits: `tests/circuits/paired/*.cir` and `tests/circuits/ths4131_diff_amp.cir`.
- `incremental_resolve.py` wrote `results.json` into `tests/circuits/` of the
  tag tree. It was copied into this directory afterwards with the same content.
  The untracked `tests/circuits/results.json` therefore appears in the
  `environment.txt` of the later reproducibility step.
- This host differs from the host of the 2026-11-03 measurement (Intel Core
  Ultra 9 285K, Linux, heavily loaded), so absolute times are not comparable.

## Reproduce

```sh
export SPICE_SCRIPTS=$PWD/third_party/ngspice47-reference/shared/share/ngspice/scripts
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
python docs/evidence/ieee-access/scripts/incremental_resolve.py OUT.json 21
```
