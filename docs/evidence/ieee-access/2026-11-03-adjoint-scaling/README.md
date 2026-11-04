# Adjoint AC gradient cost against ngspice 47 `.sens` and finite differences

Status: **development measurement on a contended machine.** The ratios are
large (tens to hundreds of times), and both engines ran interleaved in one
process pinned to one core. The absolute times come from a heavily loaded
development box (load average about 21 on 24 cores). Treat them as indicative
only.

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

ngspice runs in-process through its shared library
(`scripts/ngshared.py`, ctypes), so no ngspice column includes process start
or parse time. Each method had one warmup and then 31 timed repetitions. The
method order alternated forward and reverse on each repetition. The table
gives medians. `results*.json` also has the minimum, the maximum and every raw
sample.

## Results: P-core 3 (`results-pcore3.json`, primary)

Times are in ms. Ratios are the median of the slower method divided by the
median of the faster method.

| Params | neo adjoint | neo load+adjoint | neo FD | ng `.sens` | ng FD | `.sens`/adjoint | `.sens`/(load+adjoint) | ng FD/adjoint | neo FD/adjoint | ng FD/neo FD | ng vectors |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0.010 | 0.034 | 0.015 | 0.74 | 0.08 | 72× | 22× | 7× | 1.5× | 5.3× | 79 |
| 5 | 0.021 | 0.061 | 0.056 | 2.1 | 0.27 | 102× | 35× | 13× | 2.7× | 4.7× | 157 |
| 20 | 0.057 | 0.149 | 0.43 | 8.5 | 1.4 | 149× | 57× | 24× | 7.6× | 3.2× | 447 |
| 50 | 0.132 | 0.291 | 2.59 | 27.6 | 8.0 | 209× | 95× | 61× | 20× | 3.1× | 1032 |
| 100 | 0.271 | 0.492 | 10.4 | 74.9 | 29.6 | 277× | 152× | 109× | 38× | 2.9× | 2007 |
| 201 | 0.581 | 0.873 | 43.1 | 251 | 126 | **432×** | **288×** | **218×** | 74× | 2.9× | 3979 |

## Repeat on E-core 10 (`results.json`)

This run was made one minute earlier on a less loaded efficiency core. At 201
parameters it gives `.sens`/adjoint 465×, `.sens`/(load+adjoint) 294×,
ng FD/adjoint 170× and ng FD/neo FD 2.6×. At every order the ratios are within
about 25% of the P-core run. The ratios do not depend on the core type. The
absolute times do.

## Solver-choice check (`results-pcore3-markowitz.json`)

With `NEOSPICE_SOLVER=markowitz`, the 20-, 100- and 201-parameter results are
the same as the default within noise. At 201 parameters the adjoint takes
0.584 ms against 0.581 ms. The result therefore does not depend on the
post-benchmark AMD-LU commit `3fd9ca3`.

## Gradient agreement (untimed pass, identical in both runs)

Each figure is the maximum over frequencies and parameters of
|a − b| / max|b|, where max|b| is taken per parameter column.

| Params | adjoint vs ng `.sens` | adjoint vs neo FD | adjoint vs ng FD | neo FD vs ng FD | v(out) neo vs ng |
|---:|---:|---:|---:|---:|---:|
| 1 | 1.4e-10 | 7.6e-07 | 7.6e-07 | 0 | 1.7e-15 |
| 5 | 1.4e-10 | 1.9e-06 | 1.9e-06 | 8.7e-10 | 9.0e-15 |
| 20 | 1.6e-10 | 3.7e-06 | 3.7e-06 | 8.8e-09 | 3.6e-14 |
| 50 | 1.7e-10 | 5.9e-06 | 5.9e-06 | 1.2e-07 | 9.0e-14 |
| 100 | 2.0e-10 | 8.3e-06 | 8.3e-06 | 5.0e-07 | 1.8e-13 |
| 201 | 2.3e-10 | 1.2e-05 | 1.2e-05 | 3.9e-06 | 3.6e-13 |

The adjoint agrees with ngspice's analytic `.sens` to about 2e-10 for every
element. The FD differences (1e-6 to 1e-5) are the expected truncation error of
a 1e-6 relative forward step. Both engines' FD gradients agree with each other.

## Reading the numbers

- **Like-for-like analysis cost.** Neither column includes a parse.
  `.sens`/adjoint grows from 72× at one parameter to 432× at 201 parameters.
  Part of the growth comes from ngspice `.sens` computing about 20 sensitivities
  per element (3,979 vectors at 201 elements). It is not a pure algorithmic
  N-versus-1 comparison.
- **Same-work comparison.** ngspice FD and the adjoint both produce only the N
  element derivatives. ng FD/adjoint grows from 7× to 218×. This is the
  N-solves-versus-one-solve scaling.
- **Conservative figure.** This includes the neospice parse:
  `.sens`/(load+adjoint) is 288× at 201 parameters.
- `ng FD/neo FD` (2.6–5.3×) compares in-session incremental AC re-solve per
  parameter. See also the
  [incremental re-solve measurement](../2026-11-03-incremental-resolve/README.md).

### Relation to the earlier figure (161× at 201 parameters)

`examples/filter_design/results.json` was measured at `906930c` (load
average about 6). It reported `.sens`/adjoint as 161× and FD/adjoint as 60×.
That method differed in two ways:

1. The neospice time came from `ns.sensitivity_ac(path)`, which includes the
   file read and the parse: 1.45 ms at 201 parameters. The comparable
   measurement here is 0.87 ms.
2. The ngspice times were CLI process wall time minus a separate start/parse
   baseline run. The value was 234 ms for `.sens`, against 251 ms in-process
   here.

The ngspice side reproduces to within 7%. The neospice side is about 1.7×
faster than at `906930c`. This measurement did not establish whether code
changes or the load conditions cause that. The earlier 161× is therefore a
conservative lower figure. Do not mix figures from the two methods in one
table.

## Revision and environment

- neospice: `main` at `3fd9ca3` with clean `src/`, `include/` and `python/`.
  This is after the release benchmark. The Python extension was built in
  Release mode by scikit-build-core from the main working tree with GCC 13.3.
- ngspice: the checksum-pinned 47 shared library. The banner is recorded in
  each JSON file. `set num_threads=1` was used.
- Host: Intel Core Ultra 9 285K (cores 0–7 are P-cores, 8–23 are E-cores),
  Linux 6.17. The `uptime` load average was 20–23 during all runs. The main
  sources were Vivado and ML jobs. Sampled just before the runs, all P-cores
  were 100% busy. See `environment.txt`.
- `OMP_NUM_THREADS=1`, `OPENBLAS_NUM_THREADS=1`.

## Reproduce

```sh
export SPICE_SCRIPTS=$PWD/third_party/ngspice47-reference/shared/share/ngspice/scripts
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
taskset -c 3 python docs/evidence/ieee-access/scripts/adjoint_scaling.py OUT.json 31 1,5,20,50,100,201
```

`work/` holds the generated ladder netlists. For order 1, the script connects
`RS` to `out`. `ladder.py` writes the order-1 source resistor to `n0`, a node
that no element uses, which leaves v(out) at zero. This affects only order 1,
and `examples/` is unchanged.
