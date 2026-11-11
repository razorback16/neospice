# Adjoint AC gradient cost against ngspice 47 `.sens` and finite differences

> Superseded by [`../2026-11-11-adjoint-scaling/`](../2026-11-11-adjoint-scaling/README.md), measured at the tag `ieee-access-evidence-2026-11-11`.

Status: **measured on 2026-11-10 at `ieee-access-evidence-2026-11-10`
(`52e7418`).** Both engines ran interleaved in one process. The machine was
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
| 1 | 0.015 | 0.076 | 0.014 | 1.343 | 0.088 | 91× | 18× | 6.0× | 0.9× | 6.3× | 79 |
| 5 | 0.021 | 0.065 | 0.051 | 2.875 | 0.243 | 135× | 44× | 11× | 2.4× | 4.7× | 157 |
| 20 | 0.061 | 0.122 | 0.513 | 11.5 | 1.354 | 188× | 94× | 22× | 8.4× | 2.6× | 447 |
| 50 | 0.142 | 0.239 | 2.854 | 35.3 | 5.524 | 248× | 148× | 39× | 20× | 1.9× | 1032 |
| 100 | 0.305 | 0.469 | 11.3 | 94.1 | 18.8 | 308× | 201× | 62× | 37× | 1.7× | 2007 |
| 201 | 0.689 | 1.001 | 46.7 | 287 | 72 | 416× | 287× | 104× | 68× | 1.5× | 3979 |

At 201 parameters, `.sens`/adjoint is **416×**,
`.sens`/(load+adjoint) is **287×** and ng FD/adjoint is
104×.

## Gradient agreement

Each figure is the maximum over frequencies and parameters of
|a − b| / max|b|, where max|b| is taken per parameter column.

| Params | adjoint vs ng `.sens` | adjoint vs neo FD | adjoint vs ng FD | neo FD vs ng FD | v(out) neo vs ng |
|---:|---:|---:|---:|---:|---:|
| 1 | 1.4e-10 | 7.6e-07 | 7.6e-07 | 0 | 1.7e-15 |
| 5 | 1.4e-10 | 1.9e-06 | 1.9e-06 | 8.7e-10 | 9.0e-15 |
| 20 | 1.6e-10 | 3.7e-06 | 3.7e-06 | 8.8e-09 | 3.6e-14 |
| 50 | 1.7e-10 | 5.9e-06 | 5.9e-06 | 1.3e-07 | 9.0e-14 |
| 100 | 2.0e-10 | 8.3e-06 | 8.3e-06 | 5.3e-07 | 1.8e-13 |
| 201 | 2.3e-10 | 1.2e-05 | 1.2e-05 | 3.8e-06 | 3.6e-13 |

The adjoint agrees with ngspice's analytic `.sens` to about 2e-10 for every
element. The FD differences (1e-6 to 1e-5) are the truncation error of a 1e-6
relative forward step.

## Reading the numbers

- **Like-for-like analysis cost.** Neither column includes a parse. Part of the
  growth of `.sens`/adjoint with order comes from ngspice `.sens` computing
  about 20 sensitivities per element (3,979 vectors at 201 elements). It is not a
  pure N-versus-1 comparison.
- **Same-work comparison.** ngspice FD and the adjoint both produce only the N
  element derivatives. ng FD/adjoint grows from 6× to 104×.
- **Conservative figure.** `.sens`/(load+adjoint) includes the neospice parse.
- `ng FD/neo FD` compares in-session incremental AC re-solve per parameter. See
  also the [incremental re-solve measurement](../2026-11-10-incremental-resolve/README.md).

## Revision and environment

- neospice: tag `ieee-access-evidence-2026-11-10`, commit `52e7418`. The Python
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
