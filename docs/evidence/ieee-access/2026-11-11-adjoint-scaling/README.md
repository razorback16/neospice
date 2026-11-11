# Adjoint AC gradient cost against ngspice 47 `.sens` and finite differences

Status: **measured on 2026-11-11 at `ieee-access-evidence-2026-11-11`
(`cf883ba`).** Both engines ran interleaved in one process. The machine was
lightly loaded (see `uptime.txt`). `results.json` records no core affinity
(`affinity: null`), so the process was not pinned.

## Task

The circuit is the doubly terminated Butterworth LC ladder from
`examples/filter_design/ladder.py` (50 Ω, fc = 1 MHz). Each L or C element is
one parameter, so the parameter count equals the filter order. The output is
the complex derivative dv(out)/dp for every element at 21 frequencies
(`ac dec 10 1e5 1e7`). The orders measured are 1, 5, 20, 50, 100 and 201.

| Column | What is timed |
|---|---|
| `neo_adjoint` | `Simulator.sensitivity_ac` on an already loaded `Circuit`: one AC adjoint solve per frequency (21 solves). |
| `neo_load_adjoint` | `Simulator.load(path)` and then the adjoint. This includes the netlist parse, so it is conservative for neospice. |
| `neo_fd` | In-session forward differences in neospice: `update_param`, `re_solve_ac` and restore, for each element (N+1 AC sweeps). |
| `ng_sens` | libngspice `sens v(out) ac dec 10 1e5 1e7` on a loaded circuit. ngspice computes every instance and model parameter (`ng vectors` column), not only the N element values. |
| `ng_fd` | In-session forward differences in libngspice: `alter`, `ac`, `alter` back and `destroy all`, for each element (N+1 AC sweeps). |

ngspice runs in-process through its shared library (`scripts/ngshared.py`,
ctypes), so no ngspice column includes process start or parse time. Each method
had one warmup and then 31 timed repetitions. The method order alternated
forward and reverse on each repetition. The tables give medians; `results.json`
also has the minimum, the maximum and every raw sample.

## Results

Times are in ms. Ratios are the median of the slower method divided by the
median of the faster method.

| Params | neo adjoint | neo load+adjoint | neo FD | ng `.sens` | ng FD | `.sens`/adjoint | `.sens`/(load+adjoint) | ng FD/adjoint | neo FD/adjoint | ng FD/neo FD | ng vectors |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0.015 | 0.067 | 0.014 | 1.303 | 0.085 | 88× | 20× | 5.8× | 0.9× | 6.2× | 79 |
| 5 | 0.022 | 0.068 | 0.052 | 2.908 | 0.244 | 130× | 43× | 11× | 2.3× | 4.7× | 157 |
| 20 | 0.063 | 0.129 | 0.514 | 11.6 | 1.349 | 184× | 89× | 21× | 8.2× | 2.6× | 447 |
| 50 | 0.142 | 0.255 | 2.899 | 35.3 | 5.508 | 248× | 139× | 39× | 20× | 1.9× | 1032 |
| 100 | 0.306 | 0.489 | 11.5 | 94.2 | 19.1 | 308× | 193× | 62× | 38× | 1.7× | 2007 |
| 201 | 0.701 | 1.052 | 46.9 | 289 | 73.7 | 413× | 275× | 105× | 67× | 1.6× | 3979 |

At 201 parameters, `.sens`/adjoint is **413×**,
`.sens`/(load+adjoint) is **275×** and ng FD/adjoint is
105×. The 2026-11-10 run at the previous tag measured 416×, 287× and 104×;
see [`../2026-11-10-adjoint-scaling/`](../2026-11-10-adjoint-scaling/README.md).

## Gradient agreement

Each figure is the maximum over frequencies and parameters of
|a − b| / max|b|, where max|b| is taken per parameter column.

| Params | adjoint vs ng `.sens` | adjoint vs neo FD | adjoint vs ng FD | neo FD vs ng FD | v(out) neo vs ng |
|---:|---:|---:|---:|---:|---:|
| 1 | 1.4e-10 | 7.6e-7 | 7.6e-7 | 0 | 1.7e-15 |
| 5 | 1.4e-10 | 1.9e-6 | 1.9e-6 | 8.7e-10 | 9.0e-15 |
| 20 | 1.6e-10 | 3.7e-6 | 3.7e-6 | 8.8e-9 | 3.6e-14 |
| 50 | 1.7e-10 | 5.9e-6 | 5.9e-6 | 1.3e-7 | 9.0e-14 |
| 100 | 2.0e-10 | 8.3e-6 | 8.3e-6 | 5.3e-7 | 1.8e-13 |
| 201 | 2.3e-10 | 1.2e-5 | 1.2e-5 | 3.8e-6 | 3.6e-13 |

The adjoint agrees with ngspice's analytic `.sens` to about 2e-10 for every
element. The FD differences (1e-6 to 1e-5) are the truncation error of a 1e-6
relative forward step.

## Reading the numbers

- **Like-for-like analysis cost.** Neither column includes a parse. Part of the
  growth of `.sens`/adjoint with order comes from ngspice `.sens` computing
  about 20 sensitivities per element (3,979 vectors at 201 elements). It is not a
  pure N-versus-1 comparison.
- **Same-work comparison.** ngspice FD and the adjoint both produce only the N
  element derivatives. ng FD/adjoint grows from 5.8× to 105×.
- **Conservative figure.** `.sens`/(load+adjoint) includes the neospice parse.
- `ng FD/neo FD` compares in-session incremental AC re-solve per parameter. See
  also the [incremental re-solve measurement](../2026-11-11-incremental-resolve/README.md).

## Revision and environment

- neospice: tag `ieee-access-evidence-2026-11-11`, commit `cf883ba`. The Python
  extension was built by scikit-build-core from the tag tree.
- ngspice: the checksum-pinned 47 shared library, `set num_threads=1`.
- Host: Apple M3 Ultra (32 cores), macOS. See `environment.txt` and
  `uptime.txt`.
- This host differs from the host of the 2026-11-03 measurement (Intel Core
  Ultra 9 285K, Linux, heavily loaded), so absolute times are not comparable.

## Reproduce

```sh
export SPICE_SCRIPTS=$PWD/third_party/ngspice47-reference/shared/share/ngspice/scripts
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
python docs/evidence/ieee-access/scripts/adjoint_scaling.py OUT.json 31 1,5,20,50,100,201
```

`results.json` holds the result, `run.log` the printed lines, and `uptime.txt`
the load before and after.
