# Post-benchmark AMD-LU work: development timings (archived, development-only)

Status: **development-only**. These timings come from the
`amd-lu-performance` work on 2026-10-27, which is now on local `main` as
`8914cf7`, `0245478` and `3fd9ca3`. They were measured with the paired harness
on a contended machine, using 5–10 samples. They come **after** the cited
release benchmark (`368e4eb`). They are not certified, and no release-protocol
run exists for these commits (the author chose not to rerun). They were
archived on 2026-11-03 from session `5f066451…` scratch (`e5/`, `e7/`). The raw
JSONL files are not copied. `raw-summaries/summary.json` holds their SHA-256
hashes.

`table.txt` holds all the numbers below. `raw-summaries/*-medians.csv` holds
per-phase medians for each run. `raw-summaries/*-timings.jsonl.gz` holds every
measured pair (timing fields only).

## e5: SuiteSparse AMD port and identical-factor reuse (step 1–2, about `8914cf7`)

These are analysis-phase medians in ms. Runs were pinned to core 3, with 7
samples (5 for `dc_mesh_141`) and 1 warmup. The load average was 11.2 at the
start and 6.8 at the end.

| Workload | before (about `368e4eb`) | after (about `8914cf7`) | ngspice Sparse |
|---|---:|---:|---:|
| `dc_mesh_32` | 3.85 | 1.64 | 9.64 |
| `dc_mesh_71` | 42.2 | 12.3 | 239 |
| `dc_mesh_141` | 363 | 94.5 | 7,253 |
| `tran_rc_grid_24` | 68.1 | 28.3 | 196 |
| `tran_rc_grid_48` | 614 | 161 | 3,332 |

The "before" binary is `bench_comprehensive` from session `c39196e5` (Release,
built 2026-10-15 12:50; about `368e4eb`, see
[speedup attribution](../2026-11-03-speedup-attribution/README.md)). The
"after" binary was built from the working tree about 5 minutes before commit
`8914cf7`. All runs passed the numerical checks.

## e7: AMD-LU for transient stepping and complex AC/noise (steps 3–4, about `3fd9ca3`)

These are analysis-phase medians in ms. Runs were pinned to core 3, with 10
samples and 2 warmups. The load average fell from 7.9 to 2.2 during the run
(`e7-load.log`; the command script is `e7-run.sh.txt`). There were three binaries per workload:

- `base`: commit `8914cf7`.
- `branch`: the working tree built at 20:32 on 2026-10-27, six minutes before
  commit `3fd9ca3`. 1,342/1,342 ctest tests passed on that build.
- `klu`: the `b394d70` harness with ngspice `option klu`. See
  [the KLU comparison](../2026-11-03-klu-comparison/README.md).

| Workload | neo `8914cf7` | neo about `3fd9ca3` | ngspice Sparse | ngspice KLU |
|---|---:|---:|---:|---:|
| `tran_diode_rc_grid_24` | 255 | 109 | 267 | 111 |
| `tran_diode_rc_grid_48` | 3,471 | 836 | 3,705 | 881 |
| `ac_rc_grid_24` | 14.0 | 6.4 | 13.6 | 7.5 |
| `ac_rc_grid_48` | 201 | 55.5 | 222 | 60.3 |
| `ac_diode_rc_grid_24` | 21.5 | 13.7 | 19.5 | 10.3 |
| `ac_diode_rc_grid_48` | 291 | 165 | 296 | 82.2 |
| `noise_rc_grid_24` | 15.2 | 7.5 | 16.7 | rejected (KLU refuses noise) |
| `noise_diode_rc_grid_24` | 25.3 | 16.2 | 25.5 | rejected |
| `op_ac_opa1632` | 3.24 | 3.57 | 5.84 | rejected (different OP) |

`table.txt` also lists the total-phase medians.

Reading:

- After this work, neospice's analysis phase is within about 10% of ngspice
  KLU, or faster, on the large linear and nonlinear transient and AC grids.
- KLU is still about 2× faster on `ac_diode_rc_grid_48`. There, the nonlinear
  operating point stays on Markowitz by design: forcing AMD-LU on the OP flips
  `op_ac_opa1632` into another basin.
- Ratios between 0.9× and 1.1× cannot be told apart on this machine. Do not
  claim "beats KLU" from these runs.

## Provenance caveats

- None of the three binaries is exactly a commit. Each was built from a
  working tree within minutes of the named commit. Whether the trees were
  clean was not recorded.
- 5–10 samples on a machine whose load varied from 2 to 11. The protocol in
  `docs/benchmark-methods.md` requires 30 samples on an idle machine.
